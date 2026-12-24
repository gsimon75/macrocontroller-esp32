# An ESP32 MicroPython board definition that reserves part of the system for low-level bare-metal code

As your goal is to develop low-level stuff for ESP32, I assume that you're already familiar with the architecture.

It's highly advised to keep the followed docs at hand:
- DS: [Datasheet](https://documentation.espressif.com/esp32_datasheet_en.pdf)
- TRM: [Technical Reference Manual](https://documentation.espressif.com/esp32_technical_reference_manual_en.pdf)
- ISA: [Instruction Set Architecture](https://0x04.net/~mwk/doc/xtensa.pdf)
- and the headers of [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/get-started/index.html)


## Summary

- ESP-IDF and MicroPython are restricted to Core0

- Core1 is unmanaged by them, stays stalled at boot

- Most peripherals are disabled for ESP-IDF and MP to prevent interfering and save RAM

- Power management is disabled, so an idle Core0 won't cause sleep or freq scaledown for the whole system

- SRAM1 is reserved for the low-level data (and code, if needed), except for 0x800 at its beginning.

  (Actually it's 0x440, and it's used as a work area for the ROM on CPU0, see `$IDF_PATH/components/heap/port/esp32/memory_layout.c`:
  `SOC_RESERVE_MEMORY_REGION(0x3ffe0000, 0x3ffe0440, rom_pro_data)`)

  Its ibus address is 0x400a0800 .. 0x400bffff

  Its dbus address is 0x3ffe0800 .. 0x3fffffff

- Core0 still sees SRAM1, so things like `uctypes.bytearray_at(0x3FFFF000, 256)` works for inter-core data access.

- Core1 still sees ROM0 and SRAM0, so the low-level code can use functions from the ROM and even from the Core0 code
  (though this latter one would be a big and bad dep).

- Core1 doesn't use its cache, so the 2nd 32k block of SRAM0 (0x40078000 .. 0x4007ffff) is available for code

- The 2nd half of the flash may be (now it's NOT) reserved for this low-level part

  Its partition name is "cpu1_bin", see [`partitions.csv`](partitions.csv)

  Its ibus address is 0x400C2000 + 0x200000 = 0x402C2000 .. 0x404C1fff 

  Its dbus address is 0x3F400000 + 0x200000 = 0x3F600000 .. 0x3F7fffff


## Credits where credits are due

Great thanks and kudos to:
- Espressif for providing a standalone gcc toolchain and not only a shiny-whiney resource hog IDE :D
- The MicroPython team for squeezing a whole Python onto esp32, and especially for doing it in a way that one can develop
  extensions to it without learning all the details.
- Google Gemini for helping me with the docs and code snippets, because even the essential info is scattered across three
  documentations (DS, TRM, ISA) and a ton of C headers, and all of these are only _describing_ things and not _explaining_
  them :)
  

## Memory layout of the Core1 part


### Code

The 2nd 32k block of SRAM0 0x40078000 .. 0x4007ffff

Not accessible on dbus, only on ibus via 32 bit rw operations.
Technically it's suitable for data too, though only via 32 bit ops.


### Data

On dbus: 0x3ffe0800 .. 0x3fffffff

On ibus: 0x400a0800 .. 0x400bffff

Technically it's suitable for code too, if needed, though it'd need some serious linker magic.


### Debug / trace

For low-level debugging scratch area we can use the 0x3ffe0440 .. 0x3ffe07ff region, beyond `rom_pro_data` and before our entry
point, but for the sake of prevention of off-by-one errors in the ROM, let's use only 0x3ffe0500 .. 0x4ffe07ff.
It's not intended for everyday use, therefore there is no section defined for it, you can access it only via direct addresses.

Ideal for smuggling out register-level values when debugging irq-related crashes :D


## Communication with the Python part

A 256-byte "mailbox" area is allocated at the end of the data region, you can place uninitialized variables there using the
`MAILBOX` modifier, eg. `MAILBOX uint32_t yadda, boo;`.

Notifications can also be sent via IPI channel 2 (from Core1 to Core0) and channel 3 (from Core0 to Core1), which triggers
an irq on the receiver side.

On the Python side I've added a module called [`inter_cpu_irq`](inter_cpu_irq.c) which lets you register a handler for incoming
notifications and trigger such a notification on the bare-metal side.

On the bare-metal side you find two helper functions in [`utils.h`](low_level_example/utils.h) for this: `ipi_notify_core0()`
and `ipi_register_handler(fn)`.



## Building the firmware

Set up ESP_IDF v5.5.5, newer ones aren't yet supported by MicroPython.

Change to `ports/esp32`.

```
make board=ESP32_RESERVE_CORE submodules`
make board=ESP32_RESERVE_CORE
```

The resulting firmware is `build-ESP32_RESERVE_CORE/firmware.bin`.


## Installing the firmware

`esptool.py -p /dev/ttyUSB0 --before default_reset --after hard_reset write_flash 0x1000 build-ESP32_RESERVE_CORE/firmware.bin`

Connect via a serial terminal, eg. `minicom`, `picocom`, `cu` (in Brazil you might want to pronounce it as "see-you" :D)

`cu -l /dev/ttyUSB0 -s 115200`

You shall see a REPL prompt, and as you're here, you may as well set up webrepl too: `import webrepl_setup`.


## Copying boot files to the flash

If you haven't already, then do a `pip install mpremote`, you'll need it anyway.

`mpremote connect /dev/ttyUSB0 fs cp -r boards/ESP32_RESERVE_CORE/fs/. :`

- `boot.py`: It's the lowest level of the bootstrap, it's not _imported_ but _sourced_, so you can't pre-compile it into .mpy.

  Among others, it's responsible for setting up the network and starting `webrepl` (without which you need to resort to
  serial/usb cables), so a typo here would be rather unpleasant, therefore *NO USER SERVICEABLE PARTS INSIDE*.

  After it ensured that you don't lock yourself out, it will `import code` in a `try ... except` block, so please do your
  stuff in `code.py`, and if you mess something up, you still can log in, do a manual `import code` and see the errors.

- `config.py`: The settings for everything, so it's a single file which is easy to back up.

  Here are the network settings, but you may put your own settings here too.

- `cpu1_loader.py`: The deep magic of setting up Core1 the way we need :)

  The most frequent mantra here will be:
  ```
  cpu1_loader.unlock_memory()
  cpu1_loader.load_code("code.bin")
  data_size = cpu1_loader.load_data("data.bin")
  cpu1_loader.zero_bss(cpu1_loader.SRAM1_DATA_BASE + data_size, cpu1_loader.SRAM1_DATA_SIZE - data_size)
  cpu1_loader.start()
  ```

- `code.py`: Your Python stuff :)

  Generally, you set up whatever things you want to set up (eg. an inter-core notification handler), load the low-level code and data, start Core1 and live happily ever after.

  (Btw., the [example](low_level_example/) here is a treadmill control protocol.)

- Don't forget to upload the low-level stuff `code.bin` and `data.bin` either.


## Testing your Python code interactively

Connect to the board via serial or via webrepl, do a `from code import *`, and then poke your variables, call your functions,
hunt your bugs, etc.


## Building the low-level stuff

Good news: You no longer need any of the MicroPython code for that, the only folder you need is `low_level_example/`, so for
your projects it's enough to copy that one. (And of course you'll need ESP-IDF for the gcc suite and the headers.)

See the example at [`low_level_example/`](low_level_example/), it shall produce a max. 32k `code.bin` and a max. 126k
`data.bin`, which also must be uploaded to the device.

You have total control over Core1 and SRAM1, nothing holds you back, but there is no safety net either, so you're assumed to
know what you're doing, down to the register-level.

However, as you're using ESP-IDF anyway for the gcc suite, you may as well use its headers for the register addresses, value
constants, macros, etc., and also a lot of common libc functions are already there in the ROM, so you may spare some RAM by
not reinventing them.


### Using ROM functions

Not all ROM functions are safe, some of them want to use a memory area in the middle of our SRAM1 (0x3ffe3f20–0x3ffe4350).

The (supposedly) safe ones:
- memcpy, memmove, memset, memcmp, bzero, strlen, strcpy, strncpy, strcmp, strncmp, NOT strtok, but maybe strtok_r,
- crc32_le, crc32_be, crc16_le, crc16_be, crc8_le, crc8_be, MD5Init, MD5Update, MD5Final, ets_sha256_init, ets_sha256_update, ets_sha256_finish, base64_encode, base64_decode

(They are defined in `$IDF_PATH/components/esp_rom/esp32/ld/esp32.rom.libc-funcs.ld`, their signatures are in
`$IDF_PATJ/components/esp_rom/esp32/include/esp32/rom/*.h`.)


### Register definitions and constants

The memory-mapped register addresses are defined at linker-level by `$(IDF_PATH)/components/esp_rom/esp32/ld/esp32.{rom,rom.api,rom.libgcc}.ld` and `$(IDF_PATH)/components/soc/esp32/ld/esp32.peripherals.ld`,
and the corresponding headers are in `$(IDF_PATH)/components/esp_rom/esp32/include/esp32/rom/*.h` and
in `$(IDF_PATH)/components/soc/esp32/register/soc/*.h`

DON'T use `ets_delay_us(uint32_t)`, it relies on a calibration value that collides with our SRAM1.


### Using peripherals

There are two ways to access the peripherals, shown on the example of UART1 below:


#### Peripherals by register address

First of all, the headers are grouped by their specificity, and are located in the following folders:
- `$(IDF_PATH)/components/esp_common/include`
- `$(IDF_PATH)/components/soc/esp32/include`
- `$(IDF_PATH)/components/soc/esp32/register`

`Makefile` adds them to the include search path, so you don't have to worry about them, but when you're tracking down some
define, you'll frequently jump between them :).

For example:
- `esp_bit_defs.h` defines constants like `BIT31` and the macro `BIT(n)`
- `soc/reg_base.h` defines `#define DR_REG_UART_BASE 0x3ff40000`
- They are included by `soc/soc.h`, which also defines rw operations like `REG_WRITE(r, v)`, `REG_READ(r)`,
  `REG_GET_BIT(r, b)`, `REG_SET_BIT(r, b)`, `REG_CLR_BIT(r, b)`, `REG_SET_BITS(r, b, m)`, etc.
- `soc/uart_reg.h` includes `soc/soc.h`, and defines macros like `UART_CLKDIV_REG(1)` and `UART_CONF0_REG(1)`
  which resolve to the correct addresses, and it also defines symbolic constants like `UART_CLK_EN` and `UART_BIT_NUM_{S,M,V}`

So, after `#include <soc/uart_reg.h>` you can do things like `REG_SET_FIELD(UART_CONF0_REG(1), UART_BIT_NUM, 3)`, or
```
#include <soc/uart_reg.h>
REG_WRITE(UART_CONF0_REG(1),
    ...
    | FIELD_TO_VALUE(UART_STOP_BIT_NUM, 1)
    | FIELD_TO_VALUE(UART_BIT_NUM, 3)
    | FIELD_TO_VALUE(UART_PARITY_EN, 1)
    | ...
);
```

And of course nothing is abstracted away from you, so `*(volatile uint32_t*)0x3ff50014 = ... (1 << 4) | (3 << 2) | (1 << 1) | ...` is always open :D


#### Peripherals by bitfield structs

`soc/uart_struct.h` defines a nice bitfield struct `uart_dev_t` that covers a complete UART register block, so if you don't
mind setting up a peripheral field by field (instead of register by register), then you can do it like
```
#include <soc/uart_struct.h>
UART1.conf0.stop_bit_num = 1;
UART1.conf0.bit_num = 3;
UART1.conf0.parity_en = 1;
```


## Notes on peripherals


### What if both the C and the Python codes need timers

The Python timers `machine.Timer(n)` are mapped to the physical timers `group = (n & 2) >> 1, unit = n & 1`, *BUT* when
initalizing `Timer(n)`, the MicroPython code actually initializes every lower-numbered timer too, overwriting all of their
prior settings.

Therefore the Python code *SHOULD* use Timers from 0 upwards, and the C code *SHOULD* use timers from group = 1, unit = 1
downwards, and of course they *MUST NOT* use the same timer...

Actually, there's no law about not using the same timer, though I can't imagine any purpose that would require that
chaos (ie. which side clears its irq flag), but again, nothing is hidden, you may do it if that's what you want.


## JTAG debugging

JTAG Pinout on the Classic ESP32

Connect your J-Link's 20-pin ARM JTAG header to the ESP32's dedicated JTAG pins (make sure your Core0 Python and Core1
firmware do not reconfigure GPIOs 12–15):

- TDI -> GPIO12 (Note: GPIO12 is also the MTDI strapping pin for flash voltage - keep it pulled low / undriven during boot)
- TCK -> GPIO13
- TMS -> GPIO14
- TDO -> GPIO15
- GND -> GND
- VTref -> 3.3V (sense pin so J-Link knows target logic level)
- (Optional) nTRST/RESET -> EN

Your ESP-IDF v5.5.5 installation (`~/.espressif/...`) already includes `openocd-esp32` and `xtensa-esp32-elf-gdb`

Start OpenOCD with J-Link: `openocd -f interface/jlink.cfg -f target/esp32.cfg`

(If J-Link fails to connect at high clock speed, pass `-c "adapter speed 1000"` to start at 1 MHz.)

Attach GDB to your Core1 cpu1.elf: `xtensa-esp32-elf-gdb cpu1.elf -ex "target remote :3333"`

Switch GDB directly to Core1:

Inside GDB, OpenOCD exposes both cores as GDB threads:

- `info threads` (shows esp32.cpu0 and esp32.cpu1)
- `thread 2` (switches gdb directly to Core1)
- `hbreak my_timer_isr` (sets a hardware breakpoint in IRAM - always use hbreak rather than software break when debugging code
  loaded dynamically into IRAM!)
