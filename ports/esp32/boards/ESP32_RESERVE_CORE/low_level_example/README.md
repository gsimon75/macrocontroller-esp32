# Low-level code example: Treadmill control

A friend showed me a treadmill, whose control panel was partly inoperable, but otherwise the Motor Control Unit (MCU) seemed to
be intact. Tracing the control panel's circuitry revealed that its 4-pin connector carries (surprise!) GND, +8V, and one signal
for each direction.


## The command packets

Attaching a logic analyzer gave a first glance about the protocol:

![Packet example](doc/packet_example.png)


### CMD packet structure

So, the time base of the command signal is 1 us, and the raw bit string of the example packet above is
`...000010110010010110110010110110010110010010000...`. Looks like some self-clocking encoding, though not the usual Manchester
because that has an edge at every 2nd time unit, and this one doesn't.

These packets were sent continuously at every 62 us, so the also function as a keepalive.

After some staring at it I noticed that it's actually a sequence of two kinds of triplets: `100` and `101`, so the packet is
actually `101 100 100 101 101 100 101 101 100 101 100 100 100`. It contains 13 such triplets, but the first one is always
`101` and the last one is always `100`, like the start and stop bits of the RS232 protocol, which left us 11 bits of
information, so it was feasible just to send those to the MCU and see what happens :).


### Physical interface

Tracing the board revealed that the MCU expect us to send the commands through a 5V pull-up driver, and it sends its responses
though a pull-down driver, so I interfaced it to the ESP32:

![Schematic of the interface](doc/schema_if.png)


### CMD packet structure cont'd

Now I was able to send my commands.

Some commands turned the motor on with various speeds, and comparing these successful commands and their speeds revealed the
packet format:
 - 0 is encoded as `101`
 - 1 is encoded as `100`
 - bit[0] is a start bit = 0
 - bits[1..3] are a command code, and `5 = 0b101` means "set speed"
 - bits[4..11] are the speed in msb bit order
 - bit[12] is a stop bit = 1

Actually it's a very nice encoding, every triplet contains a single-unit-long state, so it helps keeping a receiver PLL locked
on, and it also contains an edge, so the phase errors can't accumulate.


## The status packets

Now that was trickier :), it seemed to be a completely different protocol ... until I noticed that the STATUS line changes its
state only at the rising edges of CMD.

So, they use the CMD itself to clock out the status bits, nice trick :D !

Comparing the statuses with what the treadmill is doing revealed the status format too:
 - 4 bits category
 - 8 bits value

After a speed change command the actual speed changes only gradually, which was true only for the category == 3 status packets
so the category code of speed is 3. Slightly braking the band manually keeps the speed unchanged but increases the motor load,
which was true for the category == 2 messages, so the category code of motor load is 2.

There are messages of other categories as well, probably status messages, those I haven't checked (yet).


## The C code

`main.c` sets up the gpio lines, a 1 ms timer, registers an irq handler for the timer, one for the incoming notification (not
needed, just for the example).

The timer irq handler maintains a counter of milliseconds, sets the gpio line of CMD accordingly, samples the STATUS line,
stores the result in a mailbox array indexed by category, and if it was a change, then sends a notification to Core0.

NOTE: If you introduce new mailbox variables, or change their order, then their address may change, and you need to change it
in the Python part (`../fs/code.py`) accordingly. To dump the mailbox variales' addresses run `make dump_mailbox`.

(To make it easier to attach a scope, I also send a start-of-frame pulse on GPIO18, but that's just a convenience thing.)


## The Python code

`../fs/code.py` initializes Core1, loads `code.bin` and `data.bin`, and registers a notification handler.

This notification handler reads the motor load and speed from two mailbox variables (their addresses must be synced with
`main.c`), and prints their values as part of the REPL prompt.

And provides a function `set_speed(n)`, of course :).


## Disclaimer and Words of Wisdom

It's not a product, but a PoC, so it's not feature-rich, nor optimal, nor polished in any way.

If you make a PoC shiny enough to be of any use, someone will come and sell it as a product, and you'll never get a chance to
fix the things you meant only as a PoC, but it's still you who has to support it.

Therefore, if you want to spare yourself an imperial-grade pain in the ass, then NEVER EVER make a PoC convenient enough to be
used by anyone for any practical purpose...


## The docs

In the [`docs/'](docs/) folder you may find the KiCAD schematics of the interface and a Sigrok/PulseView capture of some traffic.

