# Watchpoints in avr8-stub

avr8-stub can stop or record the program status when the value of a variable in RAM changes.
There are three ways to use this feature:

| Mode | Set by | What happens on a hit |
|---|---|---|
| GDB watchpoint | GDB command `watch var` | Program stops, GDB shows the old and new value. |
| Local watchpoint, GDB connected | Program calls `debug_watch()` or `debug_watch_canary()` | Program stops in GDB (SIGTRAP), no old/new information displayed, needs to be retrieved manually. |
| Stand-alone | Program calls `debug_watch()` or `debug_watch_canary()`, no GDB | Hit and backtrace are recorded, program continues, can query details itself. |
| (Disabled) | AVR8_LOCAL_WATCH_SUPPORT=0<br>No watchpoint handling on AVR side. GDB can fall back to software watchpoints (*set can-use-hw-watchpoints 0*), handled on GDB side: single stepping and memory check after each step. | Depends on GDB |

## How it works

The AVR has no hardware support for data watchpoints. The stub uses the same
mechanism as for RAM breakpoints: an external interrupt (INTx) is triggered
after every instruction of the program, and the ISR compares the watched
memory with its last known value.

Consequences:

* Watchpoints require RAM breakpoints: `AVR8_BREAKPOINT_MODE 1`.
* Only **write** watchpoints exist (`watch`). Read and access watchpoints
  (`rwatch`, `awatch`) are not supported.
* A hit is detected when the **value changes**. Writing the same value again
  is not detected.
* The program stops (or the hit is recorded) after the instruction that
  wrote the value, so the PC points to the following instruction.
* While a watchpoint is active, the program runs much slower than normal.
  If speed is important, you may want to use a hardware based solution instead,
  e.g.: https://pyavrocd.io/v2.0/
* The pin of the external interrupt (see `AVR8_SWINT_SOURCE`, D2 on the Uno by
  default) cannot be used by the program.

### Why an interrupt pin is required

A watchpoint has to check the memory after **every** instruction. Otherwise
the recorded PC and backtrace point to code that ran later than the write,
not to the code that made it. On the AVR, only a level-triggered external
interrupt, that is permanently pending, fires after each instruction.

The pin-free alternatives of the stub do not work for watchpoints:

* **Watchdog timer (WDT)** or Timer0 (`AVR8_USE_TIMER0_INSTEAD_OF_WDT`): with
  flash breakpoints these interrupts only check from time to time whether
  the program has reached a breakpoint. The shortest WDT period is 16 ms,
  about 256,000 clock cycles at 16 MHz. A watchpoint based on it could only
  report that the value changed at some point during the last period.
* **`AVR8_SWINT_SOURCE = -1`** (Timer0 compare interrupt instead of an
  external interrupt): only available with flash breakpoints. The stub
  rejects it with `#error` in RAM breakpoint mode, which watchpoints need.
  This interrupt also has a low priority, so it would not reliably fire
  after each instruction.

Choosing the pin:

* **Uno, Nano, Pro Mini (ATmega328):** D2 (`AVR8_SWINT_SOURCE 0`) or
  D3 (`AVR8_SWINT_SOURCE 1`). One of them **must** stay free. See details below.
* **Mega (ATmega1280/2560):** use `AVR8_SWINT_SOURCE 6` or `7` (INT6/INT7).
  These pins are not connected on the Arduino Mega board, so no usable pin
  is lost.
* **ATmega1284(P):** PD2 (`0`), PD3 (`1`) or PB2 (`2`).

### Wiring of the interrupt pin

Not using the pin in the program is not enough. The external circuit must
also tolerate what the stub does with it. As soon as a watchpoint or RAM
breakpoint is set, or GDB single-steps, the stub configures the pin as an
**output driven LOW**. The interrupt is level-triggered and reads the actual
pin level. Disabling the interrupt only clears the enable bit in `EIMSK`;
the pin output remains on LOW level until the next reset.

**Safe:**

* Pin not connected, e.g. a bare Uno or Nano.
* Push button to GND. Pressing it changes nothing, because the pin is
  already LOW.
* Pull-up resistor to VCC that is not too small. 10 kΩ draws about 0.5 mA,
  1 kΩ about 5 mA.
* High-impedance inputs of other devices, as long as a permanent LOW does
  no harm there.

**Not safe:**

* **Anything that actively drives the pin HIGH:** the output of a sensor or
  IC (e.g. an interrupt line), a button to VCC without a resistor, another
  microcontroller. Two outputs then drive against each other, which may
  damage the pin. In addition, the interrupt may see HIGH and never fire,
  so watchpoints, RAM breakpoints and single-stepping stop working without
  any error message.
* **Inputs that react to LOW**, such as reset, chip select or enable of
  another device. That device is held permanently in that state.
* **Shields** that use D2 or D3, e.g. as the interrupt line of an Ethernet
  or radio module. Check the schematic, or use the other pin.

If something drives the pin HIGH, disconnect it while debugging or select
the other pin with `AVR8_SWINT_SOURCE`.

**Note:**
avr_debug will probably only work with real hardware.
During some tests it did <u>not</u> work with the simulator "simavr", at least not out of the box.
Maybe it would work with some additional setup / configuration, e.g. for pin 2.
But simavr has its own gdb mode anyway. So, you do not need avr_debug there.


## Configuration (avr8-stub.h)

| Option | Default | Meaning |
|---|---|---|
| `AVR8_LOCAL_WATCH_SUPPORT` | 0 | Local watchpoint handling's "main switch":<br>`0:` Local watchpoint handling disabled. Exactly like the pre-November-2026 version of avr8_stub. Saves flash space. GDB needs to handle watchpoints itself ("software watchpoints") and might refuse to set watchpoints unless you *"set can-use-hw-watchpoints 0"* before. Details: [Debugging with GDB](https://sourceware.org/gdb/current/onlinedocs/gdb#Set-Watchpoints)<br>`1:` Local watchpoint handling enabled. Only GDB can use these watchpoints and will take them as "Hardware watchpoints". Saves some flash space (compared to `2` and `3`).<br>`2:` Local watchpoint handling enabled, also compiles `debug_watch()` / `debug_unwatch()`. Application can add/remove watchpoints.<br>`3:` Like `2`, plus [Canary watchpoints](https://en.wikipedia.org/wiki/Buffer_overflow_protection#Canaries) enabled. Compiles `debug_watch_canary()` / `debug_unwatch_canary()` / `debug_canary_status()` in addition. A stray write into a large free RAM area (e.g. between heap and stack) is reported like a watchpoint hit.<br>`4:` Like `3`, provides detaild watchpoint hit count in addition: `debug_watch_hit_count()`, `debug_watch_clear_hit_counts()`<br>`5:` Like `4`, plus a new command in GDB: *monitor canary*. Costs flash and 16 bytes RAM for the internal stack. |
| `AVR8_MAX_WATCHES` | 2 | Number of watchpoints that can be active at the same time. `0` removes the watchpoint support completely. |
| `AVR8_WATCH_MAXLEN` | 4 | Maximum size of one watched variable / memory area in bytes. |
| `AVR8_STANDALONE_WATCH` | 0 | `0:` GDB mode<br>`1:` Enables the stand-alone mode (see below). |
| `AVR8_BACKTRACE_DEPTH` | 8 | Stand-alone mode: maximum number of backtrace entries to be recorded. |
| `AVR8_ISR_WINDOW` | 0 | `1:` In GDB mode with RAM breakpoints: let the program's interrupt handlers run while breakpoints/watchpoints are set, see *"cons of RAM breakpoints"* in *doc/avr_debug.pdf* and *"Interrupts of the program"* below. Always on in stand-alone mode.<br>`0:` Default. Keep the behavior of the pre-November-2026 version of avr8_stub. |
| `AVR8_ISR_WINDOW_STACK` | 64 | If `AVR8_ISR_WINDOW 1`: extra bytes of the stub's internal stack for these interrupt handlers. |
| `AVR8_STUB_SANITY_CHECK` | 0 | `1:` Compiles also `debug_test_check_stack_usage()`. Recommended, if you tweak `AVR8_ISR_WINDOW_STACK` and/or `GDB_STACKSIZE`. |
| `AVR8_CANARY_VALUE` | 0xA5 | Value the canary area is filled with. |
| `AVR8_CANARY_CHUNK` | 64 | Bytes of the canary area checked per instruction.<br>`0:` whole area every time (finds exact PC, but very slow). |
| `AVR8_CANARY_STACK_MARGIN` | 16 | Bytes below the lowest stack pointer seen which are not checked. |
| `AVR8_WATCH_IGN_GDB_MODIF` | 1 | Probably you do not want to be notified about data modifications, that you made yourself, in GDB (e.g.: *p vari=new_value*) or changes, that happened right before your eyes while single-stepping.<br>`1:` Ignore these changes.<br>`0:` Report them, just like any other. |


All options use `#ifndef`, so they can also be set as compiler flags: `-DAVR8_STANDALONE_WATCH=1` ...

**Arduino IDE:** the library's `avr8-stub.c` is compiled separately from the
sketch. A `#define` in the sketch does **not** change the library. Edit
`avr8-stub.h` in the library folder, or add the flag to the compiler options.

### Sanity check

Interrupt handlers run on the stub's internal stack. Its size can be configured
using `GDB_STACKSIZE` and `AVR8_ISR_WINDOW_STACK`.
With `AVR8_STUB_SANITY_CHECK` enabled (`1`), you can use
```c
/* Returns how many bytes are NOT used from given stack buffer. */
uint8_t debug_test_check_stack_usage (void);
```
to verify, that the provided stack size is sufficient and no stack overflow
occurred.


## Interrupts of the program (AVR8_ISR_WINDOW)

With RAM breakpoints (and `AVR8_ISR_WINDOW 0`, i.e. default), the stub's
INTx interrupt runs after every instruction while a breakpoint or watchpoint
is set. INTx has the highest priority, so normally no other interrupt handler
of the program gets a chance:
`millis()` stops, `delay()` might stop (depending on implementation),
`Serial` hangs, and `next` over a function that calls `delay()` may never return.

With `AVR8_ISR_WINDOW 1` the stub opens a short window after each check in
which the program continues (no breakpoint hit): it masks INTx, enables
interrupts for one instruction, so that one pending interrupt handler of the
program runs, and then unmasks INTx again. Stand-alone mode always works this
way.

* The interrupt handlers run nested on the stub's internal stack. It is
  enlarged by `AVR8_ISR_WINDOW_STACK` bytes (default 64). Increase it if your
  interrupt handlers use a lot of stack.
* The stub's own UART interrupt is masked during the window. A character from
  GDB (e.g. Ctrl-C) stays pending and is handled at the next instruction.
* No ISR window while the program is stopped or single-stepped (`stepi`,
  `step` inside a line). `next` over a function call runs the function with
  a temporary breakpoint, so `delay()` etc. work there.
* Breakpoints inside the program's interrupt handlers do not trigger.
  Watchpoints do: a change made by an interrupt handler is detected right
  after it, but GDB shows the PC of the interrupted main program.
* Do not call `breakpoint()` or `debug_message()` from interrupt handlers.
* `millis()` runs in real time while the program runs much slower than normal,
  so timeouts expire "earlier" in terms of executed code.
* Only one pending interrupt handler runs per instruction. This is enough
  for timers and UARTs.
* Only relevant for RAM breakpoints (`AVR8_BREAKPOINT_MODE 1`). With flash
  breakpoints the program runs at full speed and its interrupts work anyway.

## GDB watchpoints

Use `watch variable` in GDB as usual. GDB sends the packet `Z2,<addr>,<len>`
to set and `z2,<addr>,<len>` to remove the watchpoint. RAM addresses have the
offset `0x800000`. When the watchpoint triggers, the stub adds
`watch:<addr>;` to the stop reply so that GDB can show the old and new value.

## Local watchpoints

The application can add or remove watchpoints itself.

```c
#include "avr8-stub.h"

// Add a watchpoint:
uint8_t debug_watch (const volatile void* addr, uint8_t len);
// Remove a watchpoint: by watched address or by ID
uint8_t debug_unwatch (const volatile void* addr);
uint8_t debug_unwatch_id (const uint8_t watchpt_id);
```

* `addr`: RAM address of the variable, normally `&variable`.
* `len`: number of bytes to watch, normally `sizeof(variable)`,
  from 1 to `AVR8_WATCH_MAXLEN`.
* These three functions return 0 on failure.
  On success, `debug_watch()` returns a unique watchpoint ID > 0;
  `debug_unwatch()` and `debug_unwatch_id()` return 1.
  Failure means: no free slot, invalid parameters,
  `debug_init()` was not called, or watchpoints are not supported
  in this configuration.
* Calling `debug_watch()` again on the same address updates the watchpoint.
  This also takes the current value as the new reference value.

With `avr_debugger.h` you can use the macros `dbg_watch(var)` and
`dbg_unwatch(var)` instead, for convenience. They expand to 0 unless `__DEBUG__` is defined.
There are similar convenience functions for everything here:
Each `debug_xxx()` function has its `dbg_xxx()` counterpart.


Note:
GDB does not know about watchpoints set by the application.
If GDB removes a watchpoint on the same address (`z2`), the local watchpoint is removed as well.

## Canary watchpoint

A normal watchpoint watches at most `AVR8_WATCH_MAXLEN` bytes. To find a bug
that writes *somewhere* into the free RAM (wild pointer, pointer to a freed
or out-of-scope object, array index far out of range), use the canary
watchpoint. It fills a large area with a known value ("canary") and reports
every byte that later no longer contains it.

```c
// Add a canary watchpoint:
uint8_t debug_watch_canary (void* p_start, void* p_end);
uint8_t debug_watch_canary_fixed (void* p_start, void* p_end);
// Remove the first canary watchpoint:
uint8_t debug_unwatch_canary (void);
// Retrieve the current limits of the watched area:
uint8_t debug_canary_status (uint8_t watchpt_id, uint16_t* p_lo, uint16_t* p_hi);
```

* `debug_watch_canary (NULL, NULL)` fills the free RAM between the end of the
  heap and the stack, and starts watching it. You can also give the area
  explicitly. `p_start` points to the first byte in the area,
  `p_end` points to the first byte <u>after</u> the area to be watched.
  The function returns the watchpoint ID, or 0 on failure.
  `p_end` is never above the current stack pointer minus a safety margin.
  Your input would be adjusted otherwise. So, the live stack is not overwritten.
  The canary area is not fixed. Its limits follow the program (details below).
* `debug_watch_canary_fixed()` is just like `debug_watch_canary()`,
  but without the automatic limit adaptation and without the "safety net".
  Use it very carefully and only if you are sure.
* `debug_unwatch_canary()` removes the first canary watchpoint.
  You may want to use `debug_unwatch_id()` instead, if you have more than one.
* `debug_canary_status()` returns the current limits of the watched area.
  `watchpt_id` In: Watchpoint ID, for which you want details (as returned
      by `debug_watch_canary()`). Pass 0, if you do not know the ID or simply
      want to get the first canary watchpoint. Note, that this ID is mandatory,
      if you want information about a non-canary special purpose watchpoint.
  `p_lo` Out: Receives the address of the first watched byte. `&lo`
      May be NULL, e.g. if you only want the other value, `hi`.
  `p_hi` Out: Receives the address of the first byte <u>after</u> the area. `&hi`
      May be NULL, e.g. if you only want the other value, `lo`.
      `hi` tells you the stack high-water mark. This is a nice side effect:
      the deepest stack usage of the program, minus `AVR8_CANARY_STACK_MARGIN`.

Each canary watchpoint uses one of the `AVR8_MAX_WATCHES` slots and needs no
additional RAM (compared to standard watchpoints).



### Heap and stack are allowed to grow

The canary area is not fixed. Its limits follow the program:

* **Stack:** the stub sees the program's stack pointer after every instruction.
  When the stack grows into the area, the area shrinks silently. The upper
  limit is the lowest stack pointer seen so far, minus the bytes the stub
  itself pushes (return address, r0), minus `AVR8_CANARY_STACK_MARGIN`.
  Old stack frames left below the current stack pointer therefore never cause
  a hit.
* **Heap:** when `malloc()` moves the end of the heap (`__brkval`) into the
  area, the area shrinks silently. `free()` does not enlarge it again.
  The stub references the malloc symbols weakly, so a program that does not
  use `malloc()` does not get it linked in.

Every other change of a byte in the area is a hit.

### What a canary area hit looks like

* Stand-alone mode: `debug_watch_get_hit()` returns `watch_addr` = address
  of the damaged byte, `len` = 1, `old_value[0]` = the canary value,
  `new_value[0]` = the value found, plus `pc`, `sp` and backtrace as usual.
  `watchpt_id` is the ID returned by `debug_watch_canary()`. The stub then
  writes the canary value back, so the area keeps its size and repeated stray
  writes are counted.
* GDB mode: the program stops with a plain SIGTRAP (GDB does not know this
  watchpoint). The damaged byte is left untouched for inspection and becomes
  the new upper limit of the area. Its address is `hi` of
  `debug_canary_status()`, or in GDB: `p/x ctx.watches` (the canary slot has
  `len = 255`, `canary.hi` is the address).

### Speed: AVR8_CANARY_CHUNK > 0

The check runs after every instruction. Checking 1 KB takes about 5000 CPU
cycles, so a full check every time slows the program down by another factor
of several thousands. Therefore the stub usually checks only `AVR8_CANARY_CHUNK`
bytes per instruction, round robin. Consequences:

* The **address** of the damaged byte is still always exact.
* The hit is detected up to (area size / `AVR8_CANARY_CHUNK`) instructions
  late, e.g. 1500 bytes / 16 = about 94 instructions. `pc` and backtrace may
  already show code executed after the stray write. Often it is still the
  same function or its caller.

**Recommended two-step procedure:**
1. Run with the canary watchpoint and note the address of the damaged byte.
2. If the bug hits the same address again, set a normal watchpoint
   `debug_watch((void*)addr, 1)` on it in the next run. That gives you the
   exact `pc` and backtrace of the culprit.

Set `AVR8_CANARY_CHUNK 0` to check the whole area every time. Then `pc` and
backtrace are exact, but the program becomes extremely slow.


### Limitations

* A stray write of exactly `AVR8_CANARY_VALUE` is not detected.
  Recommendation: Do not use `0x00` or `0xFF`, the most common values
  written by bugs.
* While interrupts are disabled, the stub does not run and does not see the
  stack pointer. If the program calls functions inside `cli()` / `ATOMIC_BLOCK`
  sections at a new maximum stack depth, this stack usage looks like a stray
  write just below the stack. Increase `AVR8_CANARY_STACK_MARGIN` if you get
  hits close below `hi`.
* For the same reason, an interrupt handler with a higher priority than the
  stub's INTx (e.g. `INT0` when the stub uses `INT1`) runs on the program's
  stack and can cause false hits.
* `debug_watch_canary()` fills the area with interrupts enabled. Afterwards it
  refills the topmost 128 bytes with interrupts disabled, because interrupt
  handlers may have used that part of the stack meanwhile.
* Writes into variables (`.data`, `.bss`) or into heap blocks are not covered:
  only the free RAM is watched by `debug_watch_canary()`.
  Use normal watchpoints or `debug_watch_canary_fixed()` for those.


### New GDB command: monitor canary

A new command is available in GDB (if enabled via `AVR8_LOCAL_WATCH_SUPPORT`):

```
monitor canary
monitor canary on
monitor canary on <start> <end>
monitor canary fixed [<start> <end>]
monitor canary off
```

* *monitor canary* ... Shows the area of the first canary watchpoint and the damaged byte after a hit.
* *monitor canary on* ... Like `debug_watch_canary (NULL, NULL)`.
* *monitor canary on \<start\> \<end\>* ... Like `debug_watch_canary (start, end)`. Numbers: decimal or hex with "0x" prefix.
* *monitor canary fixed [\<start\> \<end\>]* ... Like `debug_watch_canary_fixed()`: The limits do not follow heap and stack, no "safety net". Be careful.
* *monitor canary off* ... Like `debug_unwatch_canary()`.


## Stack and heap growth watchpoints

It is not always easy to find the stack high water mark and the situation,
that required it.
`debug_watch_stack_growth()` can help.

If you want to find all places in your program, that increase the heap size,
you can of course analyze your source code. That could be a complex task.
Using `debug_watch_heap_growth()`, it can be a lot easier.

Like the other `debug_watch...()` functions, they return the new
watchpoint's ID, or 0 on failure.



## Stand-alone mode

This can be useful for applications, that need the (only) UART themselves.
So, GDB cannot be connected.

Set `AVR8_STANDALONE_WATCH` to 1 to find memory corruption without a debugger.
In this mode:

* The stub does not use the UART at all, so the program can use `Serial`.
* There is no GDB communication. Breakpoints and stepping are not available.
  `breakpoint()` and `debug_message()` do nothing.
* When a watchpoint triggers, the stub records the hit and the program
  continues. Only the **last** hit is kept.
* Interrupts of the program keep working. After each check, the stub briefly
  lets one pending interrupt run. Interrupt handlers of the program run on
  the stub's internal stack (default `GDB_STACKSIZE`: 160 bytes in this mode).
  Increase it if your interrupt handlers use a lot of stack.

Requirements: `AVR8_BREAKPOINT_MODE 1`, `AVR8_LOAD_SUPPORT 0`,
`AVR8_MAX_WATCHES > 0`, `AVR8_LOCAL_WATCH_SUPPORT >= 2`.
Other combinations stop the build with `#error`.

### Querying a hit

```c
uint8_t debug_watch_get_hit(debug_watch_hit_t* hit);
```

The function returns the number of hits since the previous call.
The count saturates at 255, and 0 means no hit.
If the return value is not 0, the data of the last hit is copied to `*hit`.
`hit` may be `NULL`, which only resets the counter.

| Field | Meaning |
|---|---|
| `watch_addr` | RAM address of the watchpoint that triggered |
| `len` | Number of watched bytes |
| `old_value[]`, `new_value[]` | Value before and after the change (`len` bytes) |
| `pc` | Byte address of the instruction **after** the one that changed the value |
| `sp` | Stack pointer of the program at that moment |
| `in_isr` | 1 if an interrupt handler of the program changed the value. `pc` and `backtrace` then show the interrupted code, not the handler. |
| `depth` | Number of valid entries in `backtrace[]` |
| `backtrace[]` | Return addresses (byte addresses), innermost caller first |

### Resolving the addresses

All addresses are byte addresses, the same as in `avr-objdump` and the
`.map` file. Resolve them with the `.elf` file of the program:

```
avr-addr2line -f -C -e program.elf 0x1a2c 0x0f40 0x0b12
```

The tool prints the function name and source line of each address.
For `pc` you get the line after the write. Backtrace entries point to the line after
the call.
To see the exact writing instruction, look at `pc` in `avr-objdump -d -S program.elf`;
the store instruction is directly before it.

### How the backtrace is found

The target has no frame information. The stub scans the stack from `sp` up to
`RAMEND`. A value counts as a return address if it is a valid flash address
and the instruction before it is `CALL`, `RCALL`, `ICALL` or `EICALL`.
This heuristic has limits:

* Data on the stack that happens to look like a return address produces an
  extra entry.
* Inlined functions have no entry of their own. Compile with `-O0`, or mark
  the suspicious functions `__attribute__((noinline))`.
* Return addresses of interrupts are skipped.

### Tips for finding a memory corruption

* Watch the byte that gets corrupted and set the watchpoint after the last
  legitimate write, or remove it around legitimate writes with
  `debug_unwatch()` / `debug_watch()`.
  Alternatively, you could reset the hit after each legitimate write:
  `(void)debug_watch_get_hit (NULL);`
* Query `debug_watch_get_hit()` often. A later (legitimate) write overwrites
  the recorded hit.
* If `in_isr` is 1, look for the culprit in your interrupt handlers.



## Example

See *examples/standalone_watch/standalone_watch.ino*. It contains a classic
off-by-one `strcpy()` bug, that overwrites the struct field after a `char[8]`, and
prints the hit and backtrace over `Serial`.


**Output A: watchpoint demonstration**

Some important compiler flags for the following output:
   `-D__DEBUG__ -DAVR8_STANDALONE_WATCH=1 -DAVR8_LOCAL_WATCH_SUPPORT=2`

```
avr8-stub stand-alone watchpoint example
========================================
Running in stand-alone debug mode.
setName (Init)
Local watchpoint for 'demo_vari' with ID 1 added successfully.
Local watchpoint for 'mode' with ID 2 added successfully.
demo 0, uptime: 0 s: setName (Anna)
demo 1, uptime: 2 s: setName (Bob)
demo 2, uptime: 3 s: setName (Kimberly)
Standard watchpoint #2 hit.  (1 Wp hit since last query)
  address 0x259, 1 byte(s)
  value   0x3 -> 0x0
  PC 0x1F10  SP 0x88C
  backtrace: 0xA6E 0xAE8 0x4ADA 0x4066 0x6674 0x41C0 0xE64 0x4454
demo 3, uptime: 7 s: setName (Max)
demo 4, uptime: 8 s: setName (Anna)
demo 5, uptime: 10 s: setName (Bob)
...
demo 25, uptime: 53 s: setName (Bob)
demo 26, uptime: 54 s: setName (Kimberly)
Standard watchpoint #1 hit.  (2 Wp hit since last query)
  address 0x100, 4 byte(s)
  value   0x37 0x2 0x0 0x0 -> 0x38 0x2 0x0 0x0
  PC 0xE8A  SP 0x8D7
  backtrace: 0x186E 0x372
demo 27, uptime: 57 s: setName (Max)
...
```

This shows, that after demo line 2 a data modification 0x3 -> 0x0 at address 0x231 was detected. Watchpoint hit.
It also shows, that `millis()` and `Serial` still work.

The program runs slower than normal. The more and longer watchpoints you add, the slower it will be.
Note: All watchpoints have to be checked after <u>every</u> microprocessor instruction.
So, better `debug_unwatch()` the ones, that you do not need anymore.

After demo line 26, both watchpoints triggered, but only the latest event's details were displayed.
Note: The output happens 'long' after the event. Right when it happens, we store the latest details, overwriting previous information. Remembering all details of all events would cost too much RAM.

Using *avr-addr2line,* we can find out, where those addresses belong to.
The PC after demo line 2:
```
$ avr-addr2line -f -C -e standalone_debugdemo_af 0x1F10
strcpy
??:?
```
We see: `strcpy()` modified the byte in question. "??:?" means: We do not know the source code file name of `strcpy()`.

Who called `strcpy()`? Let's decode the backtrace.
Here is the whole story:
```
$ avr-addr2line -p -f -C -e standalone_debugdemo_af 0x1F10 0xA6E 0xAE8 0x4ADA 0x4066 0x6674 0x41C0 0xE64 0x4454
strcpy at ??:?
setName(char const*) at avr_debug/examples/standalone_watch/standalone_watch.ino:97
nextUser(unsigned char) at avr_debug/examples/standalone_watch/standalone_watch.ino:107
?? ??:0
?? ??:0
?? ??:0
?? ??:0
loop at avr_debug/examples/standalone_watch/standalone_watch.ino:287
?? ??:0
```
We see, that the above mentioned heuristic returned a bit too much information.
But that is easy to skip and we have all details, that we need to fix the problem.



**Output B: Canary watchpoint demonstration with AVR8_CANARY_CHUNK > 0**

With canary watchpoints enabled, the program also demonstrates this additional feature:
`wildWrite()` writes through a wild pointer into the free RAM every tenth loop.

Some important compiler flags for the following output:
   `-D__DEBUG__ -DAVR8_STANDALONE_WATCH=1`
   `-DAVR8_LOCAL_WATCH_SUPPORT=3` ... 3 instead of 2: we want canary watchpoints.
   `-DAVR8_MAX_WATCHES=5` ... Here we use 3 watchpoints. The default value (2) would not be enough.
   `-DAVR8_CANARY_CHUNK=8` ... Increases the probability of the negative effect to be demonstrated below.

```
avr8-stub stand-alone watchpoint example
========================================
Running in stand-alone debug mode.
setName (Init)
Local watchpoint for 'demo_vari' with ID 1 added successfully.
Local watchpoint for 'mode' with ID 2 added successfully.
Canary watchpoint(area) with ID 163, range: 0x0483 .. 0x089b, added successfully.
demo 0, uptime: 1 s: setName (Anna)
demo 1, uptime: 4 s: setName (Bob)
demo 2, uptime: 6 s: setName (Kimberly)
...
demo 7, uptime: 27 s: setName (Max)
demo 8, uptime: 30 s: setName (Anna)
demo 9, uptime: 32 s: setName (Bob)
Canary auto watchpoint #163 hit.  (1 Wp hit since last query)
  Canary watchpoint hit: stray write into the free RAM
  Note: AVR8_CANARY_CHUNK is > 0. So, PC and backtrace below were recorded
        several cycles AFTER that write.
        Address and values are correct, but the PC is probably not accurate!
        You may now want to set a standard watchpoint to that address to find
        the exact PC and backtrace.
        Alternatively, you could set AVR8_CANARY_CHUNK=0.
        That would make your program run VERY slow.
  address 0x68F, 1 byte(s)
  value   0xA5 -> 0x9
  PC 0x157E  SP 0x8D4  (changed by an interrupt handler)
  backtrace: 0x11F0 0xA04 0x1BB6 0x550
demo 10, uptime: 40 s: setName (Kimberly)
...
```
Again, *avr-addr2line* shows us the details behind the addresses:
```
$ avr-addr2line -p -C -f -e standalone_debugdemo_af 0x157E 0x11F0 0xA04 0x1BB6 0x550
digitalRead at hardware/arduino/avr/cores/arduino/wiring_digital.c:166
loop at avr_debug/examples/standalone_watch/standalone_watch.ino:319
vfprintf at ??:?
main at hardware/arduino/avr/cores/arduino/main.cpp:47
__do_global_ctors at ??:?
```
Like the note in the above output said: *"Address and values are correct, but the PC is probably not accurate."*

If the PC and backtrace addresses are close enough to let you find the problem: Good.
Otherwise you may want to follow the suggestion in the output and set `AVR8_CANARY_CHUNK = 0` ...

With `AVR8_CANARY_CHUNK=8` the detection was (intentionally, for this demo) delayed so much, that PC and backtrace in the output were too far away from the location of the problem. With the default value (64), sometimes the exact location of the problem was reported.



**Output C: Canary watchpoint demonstration with AVR8_CANARY_CHUNK = 0**

Here we see the output of the alternative solution.

The compiler flags were like in B, except this one:
Setting `AVR8_CANARY_CHUNK = 0` makes the program check the whole free RAM area between the end of the heap and the beginning of the stack after <u>every</u> instruction, finding the exact location of the problem.

```
avr8-stub stand-alone watchpoint example
========================================
Running in stand-alone debug mode.
setName (Init)
Local watchpoint for 'demo_vari' with ID 1 added successfully.
Local watchpoint for 'mode' with ID 2 added successfully.
Canary watchpoint(area) with ID 163, range: 0x0483 .. 0x089b, added successfully.
demo 0, uptime: 8 s: setName (Anna)
demo 1, uptime: 36 s: setName (Bob)
demo 2, uptime: 65 s: setName (Kimberly)
...
demo 7, uptime: 277 s: setName (Max)
demo 8, uptime: 306 s: setName (Anna)
Canary auto watchpoint #163 hit.  (1 Wp hit since last query)
  Canary watchpoint hit: stray write into the free RAM
  address 0x68F, 1 byte(s)
  value   0xA5 -> 0x9
  PC 0xB94  SP 0x8D5
  backtrace: 0xFF6 0x1A00 0x3CA
demo 9, uptime: 362 s: setName (Bob)
...
```
This time, *avr-addr2line* shows us exactly, where the problem was:
```
$ avr-addr2line -p -C -f -e standalone_debugdemo_af 0xB94 0xFF6 0x1A00 0x3CA
wildWrite(unsigned char) at avr_debug/examples/standalone_watch/standalone_watch.ino:119
loop at avr_debug/examples/standalone_watch/standalone_watch.ino:287
main at hardware/arduino/avr/cores/arduino/main.cpp:47
__do_global_ctors at ??:?

```
Looking at the uptime values, we see, that there was a 'price' for getting this result.



**Output D: Stack and heap growth detection**

The compiler flags were like in B, plus `-DAVR8_HEAP_STACK_DEMO=1`.
```
avr8-stub stand-alone watchpoint example
========================================
Running in stand-alone debug mode.
setName (Init)
Local watchpoint for 'demo_vari' with ID 1 added successfully.
Local watchpoint for 'mode' with ID 2 added successfully.
Canary watchpoint(area) with ID 163, range: 0x05a3 .. 0x0869, added successfully.
Heap growth watchpoint with ID 132 added successfully.
Stack growth watchpoint with ID 149 added successfully.
demo 0, uptime: 3 s: setName (Anna)
Stack growth watchpoint #149 hit.  (26 Wp hit since last query)
  2 byte(s)
  value   0x38 0x8 -> 0x37 0x8
  PC 0x2A2E  SP 0x84A
  backtrace: 0x5AE 0x6C10 0x6C10 0x12A6 0x222A 0x100C 0x6C10 0x1204
demo 1, uptime: 11 s: setName (Bob)
demo 2, uptime: 14 s: setName (Kimberly)
...
demo 5, uptime: 28 s: setName (Bob)
malloc (50) ... ok
Heap growth watchpoint #132 hit.  (1 Wp hit since last query)
  2 byte(s)
  value   0xA3 0x5 -> 0xD7 0x5
  PC 0x26E4  SP 0x8D1
  backtrace: 0x12F0 0x1000 0x1000 0x1000 0x1CAA 0x550
demo 6, uptime: 36 s: setName (Kimberly)
...
```
This shows, that after demo line 0, the lowest ever used stack position changed:
*0x38 0x8 -> 0x37 0x8*, i.e. from 0x838 to 0x837.

The `malloc(50)` after demo line 5 increased the heap size:
*0xA3 0x5 -> 0xD7 0x5*, i.e. the heap end was moved from 0x5A3 to 0x5D7 = 52 bytes.

```
$ avr-addr2line -p -C -f -e standalone_debugdemo_af 0x26E4 0x12F0 0x1000 0x1000 0x1000 0x1CAA 0x550
malloc at ??:?
loop at avr_debug/examples/standalone_watch/standalone_watch.ino:293
setup at avr_debug/examples/standalone_watch/standalone_watch.ino:197
setup at avr_debug/examples/standalone_watch/standalone_watch.ino:197
setup at avr_debug/examples/standalone_watch/standalone_watch.ino:197
main at hardware/arduino/avr/cores/arduino/main.cpp:47
__do_global_ctors at ??:?
```
Please be aware, that the above mentioned heuristic has its limits:
The 3 lines about `setup` are false positives. Ignore/skip them.
The rest of *avr-addr2line*'s output is correct.



**Output E: Sanity check**

The compiler flags were like before, plus `-DAVR8_STUB_SANITY_CHECK=1`.
```
avr8-stub stand-alone watchpoint example
========================================
...
Stack growth watchpoint with ID 149 added successfully.
Info: 131 byte(s) left in avr8-stub's internal stack. Good.
demo 0, uptime: 3 s: setName (Anna)
...
```



**GDB sample session**

Some important compiler flags for the following output:
   `-D__DEBUG__`
   `-DAVR8_LOCAL_WATCH_SUPPORT=5` ... We want canary watchpoints and also the new *monitor canary* command.
   `-DAVR8_DEMO_NO_SELF_WATCH` ... We do not want the demo program to set watchpoints. We will do that ourselves, in GDB.
   `-DAVR8_ISR_WINDOW=1` ... `millis()` will work despite breakpoints or watchpoints and uptime will be displayed non-zero.

```
Reading symbols from standalone_debugdemo_af...
Remote debugging using /dev/ttyUSB0
setup ()
    at avr_debug/examples/standalone_watch/standalone_watch.ino:237
237	      debug_message ("avr8-stub watchpoint example");
(gdb) break loop
Breakpoint 1 at 0x2710: file avr_debug/examples/standalone_watch/standalone_watch.ino, line 350.
(gdb) continue
Continuing.
avr8-stub watchpoint example
============================
Local (simulated) hardware watchpoints and canary watchpoints are available.
setName (Init)
Canary watchpoint(area) with ID 161, range: 0x04e1 .. 0x0898, added successfully.
(Temporary) Canary watchpoint removed successfully.

Breakpoint 1, loop () at avr_debug/examples/standalone_watch/standalone_watch.ino:350
350	  nextUser (user++);                    // Every 4th call corrupts settings.mode.
(gdb) clear
Deleted breakpoint 1
(gdb) watch settings.mode
Hardware watchpoint 2: settings.mode
(gdb) continue
Continuing.
demo 0, uptime: 0 s: setName (Anna)
demo 1, uptime: 2 s: setName (Bob)
demo 2, uptime: 3 s: setName (Kimberly)

Hardware watchpoint 2: settings.mode

Old value = 3 '\003'
New value = 0 '\000'
0x00003806 in strcpy ()
(gdb) backtrace
#0  0x00003806 in strcpy ()
#1  0x00002542 in setName (newName=0x800350 "Kimberly")
    at avr_debug/examples/standalone_watch/standalone_watch.ino:99
#2  0x000026ee in nextUser (index=<optimized out>)
    at avr_debug/examples/standalone_watch/standalone_watch.ino:109
#3  0x00002720 in loop () at avr_debug/examples/standalone_watch/standalone_watch.ino:350
#4  0x00002a1e in main () at /home/apple_surf/arduino-1.8.10/hardware/arduino/avr/cores/arduino/main.cpp:46
(gdb) monitor canary on
canary 0x04e1 .. 0x089d (0x03bc bytes)
byte at end 0x089d = 0x49 (canary 0xa5)
(gdb) continue
Continuing.
demo 3, uptime: 8 s: setName (Max)
demo 4, uptime: 12 s: setName (Anna)
demo 5, uptime: 16 s: setName (Bob)
malloc (50) ... ok
demo 6, uptime: 20 s: setName (Kimberly)
demo 7, uptime: 25 s: setName (Max)
demo 8, uptime: 29 s: setName (Anna)
Performing 'stray' write of 0x09 into 0x06bd now ...

Program received signal SIGTRAP, Trace/breakpoint trap.
0x00002514 in wildWrite (count=9 '\t') at avr_debug/examples/standalone_watch/standalone_watch.ino:125
125	    *wildPtr = count;           // BUG: writes into the free RAM
(gdb) monitor canary
canary 0x05e1 .. 0x06bd (0x00dc bytes)
byte at end 0x06bd = 0x09 (canary 0xa5)
(gdb) continue
Continuing.
demo 9, uptime: 34 s: setName (Bob)
demo 10, uptime: 38 s: setName (Kimberly)
...
demo 18, uptime: 71 s: setName (Kimberly)
Performing 'stray' write of 0x13 into 0x06bd now ...
demo 19, uptime: 75 s: setName (Max)
malloc (50) ... ok
demo 20, uptime: 80 s: setName (Anna)
demo 21, uptime: 84 s: setName (Bob)
^C
Program received signal SIGINT, Interrupt.
0x00000f8c in delay (ms=415) at hardware/arduino/avr/cores/arduino/wiring.c:114
114				start += 1000;
(gdb) monitor canary off
canary off
(gdb) monitor canary on
canary 0x057d .. 0x08de (0x0361 bytes)
byte at end 0x08de = 0x38 (canary 0xa5)
(gdb) continue
Continuing.
demo 22, uptime: 88 s: setName (Kimberly)
demo 23, uptime: 92 s: setName (Max)
...
demo 28, uptime: 115 s: setName (Anna)
Performing 'stray' write of 0x1d into 0x06bd now ...

Program received signal SIGTRAP, Trace/breakpoint trap.
0x00002514 in wildWrite (count=29 '\035') at avr_debug/examples/standalone_watch/standalone_watch.ino:125
125	    *wildPtr = count;           // BUG: writes into the free RAM
(gdb)
```

Notes:
* Here, in GDB mode, the demo program did not repair the damaged byte in `settings.mode`. So, the second corruption in demo line 6 was not reported: 0 was overwritten with 0.
* In GDB mode, canary watchpoints report writes to the same address only once: in demo line 8, but not in demo line 19. Intentionally, to avoid 'noise'. The upper limit of the watched area gets reduced to one byte below the damage.
* To 'arm' the canary watchpoint for the whole area again, you can turn it off and back on, using *monitor canary off* and then *monitor canary on*. Then demo line 28 shows another SIGTRAP when `wildPtr` strikes again.
* There was a bug in *GNU gdb 13.1., 16.3, ...*: During breaks in a function with 64 .. 255 bytes stack usage, it displayed a wrong backtrace: Just "??" instead of the caller name, although the communication log between the stub and gdb showed, that avr8-stub behaved correctly. Repeatable. [GNU gdb bug 16774](https://sourceware.org/bugzilla/show_bug.cgi?id=16774) was fixed in version *19.0.50.20261226-git*. You may want to use a newer gdb version, if you face that same backtrace problem.
