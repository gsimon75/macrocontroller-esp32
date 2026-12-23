# Macrocontroller

There are computers and there are microcontrollers, what's the difference?

- Computers are general purpose machines, a uC has one purpose
- Computers run multiple programs in parallel that have to be separated from each other, a uC runs one code
- Computer programs must be portable (hw, cpu arch, etc.), a uC program has to support one hw only
- Computer programs abstract away from the low-level details, uC programs are all about those details
- Computer programs run in an environment _managed_ by an OS, uC programs have total control

The goals are different, so they require different mindsets and different practices too. Use global variables in a computer
program and the community will burn you at the stake, start using singleton instances of carefully defined classes with
inheritance and template magic in a uC program and you run out of RAM before your code reaches `main`.

Each domains have their beauty, but now I'm focusing on the uC domain only.

It just feels good to have total control over the code, no rules and conventions and APIs to adhere to, and of course own all
the mistakes too, as there's noone else to blame :).

On the other hand, classic uC-s are rather limited in resources, their clock is usually capped at 20-30 MHz, their RAM is a few
pathetic kbytes (good luck with high-speed data acquisition), for network connectivity you need some external modules (and
there's not enough RAM), and for development they need some sort of programming dongle (even if it's a plain FT232 usb-to-uart).

Of course, there are newer uC-s that have faster CPUs and more RAM, but their SDKs are usually based on FreeRTOS, which has
tasks and scheduling and memory protection and drivers and initializer structures and copying those from flash to ram and then
from buffer to buffer to finally write some ports, etc., so they are no longer big microcontrollers, but puny microcomputers.

What if I told you that there's a microcontroller
- whose CPU runs at 240 MHz
- has 32 kB for code
- has 128 kB for data
- if needed, can access the code area as data too
- has *no* overhead whatsoever, no task scheduling, no memory management, no syscalls, just your code and the hw
- has a full-blown "service processor" attached, that
  - can manage the CPU, the code, the data, the whole startup process
  - both the initial content and the actual memory state, even while running
  - if needed, can access the peripherals too
  - can send/receive notifications to/from your CPU
  - has wifi network support out-of-the-box
  - can act as a data bridge between your CPU and network services
  - has a "remote management console" which provides a Python REPL
  - which is accessible via a UART or though the network
- has a standard gcc toolchain, not another fancy proprietary IDE only
- has all this in a single chip (plus a serial flash)
- is dirt cheap and you may already have one in the drawer?

So, it's still a _controller_, but no longer _micro_, therefore let me use the term _macrocontroller_ for it :D.

Btw, we're talking about a dual-core ESP32, where Core0 runs MicroPython and is restricted to certain parts of the RAM, while
Core1 and another part of the RAM is reserved totally for your code.

And that's what this project does, and that's why it's forked from the official MicroPython repo.

Actually, this project _is_ a MicroPython with a [new board definition](ports/esp32/boards/ESP32_RESERVE_CORE), and a few
modification in the MP core that were necessary for some official MP overrides that should work, but noone was crazy enough
to actually try, so by default they don't :).

Technically this whole project could be merged back to MicroPython without hurting anything there, but the scopes are totally
different, and I don't want to clutter theirs with something that's not related to it at all.

Also, I'd like to keep the possibility to track the official MP repo, so the branch `master` is their original one, and all
our special stuff is on the branch `esp32-unicore`. It's easier to merge it back later if needed, than pollute the `master`
now and separate it if some unresolvable incompatibility comes down from upstream.
(Which may happen if _their_ scope requires it.)

Therefore this brief introduction ends here, the specifics are in the [board README](ports/esp32/boards/ESP32_RESERVE_CORE/README.md).




