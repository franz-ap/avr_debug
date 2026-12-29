/*
 * avr8-stub.h
 *
 *  Created on: 25. 3. 2015
 *      Author: Jan Dolinay
 *
 *  Header file for
 *  GDB Debugging Agent (GDB stub) for ATMega328 and ATMega1280 and ATMega2560
 * This code is actually "gdb stub" - code which runs in the debugged MCU and
 * communicates with the gdb debugger. It uses gdb RCP protocol.
 * The code needs to handle UART Receive interrupt and an interrupt for simulating
 * software interrupt (EXT INT).
 *
 * Configuration options
 * You can pass the symbols to compiler or change the value below
 * (For details see the defines in the code below)
 *
 * AVR8_BREAKPOINT_MODE - how to implement breakpoints and stepping.
 *
 * AVR8_SWINT_SOURCE - which external interrupt is used by the debugger (the corresponding pin cannot be used by user program!)
 *
 * AVR8_USE_TIMER0_INSTEAD_OF_WDT - use timer0 instead of watchdog to detect breakpoints.
 *
 * AVR8_LOAD_SUPPORT - whether the stub should support loading the program by GDB. Then you can upload the program
 *  and start debugging with single click in eclipse IDE.
 *
 * AVR8_USER_BAUDRATE - serial port baud rate for communication with the debugger.
 *   If not provided, default is 115200 for Arduino Uno, Mega, etc.
 *   Example: AVR8_USER_BAUDRATE=9600
 *
 * AVR8_UART_NUMBER - which USART is used by the debugger. Default is 0 (use USART0).
 *   On Arduino Mega, by using other USART than the UART0 you can use this debugger together with
 *   the Arduino Serial functions. On Arduino Uno and other boards based on ATmega328 only 0 is available.
 *
 *
 * The following project were used (and combined) to create this stub:
 * 1) AVR-GDBServer (https://github.com/rouming/AVR-GDBServer)
 * 2) avr-stub from uOS - embedded operating system (https://code.google.com/p/uos-embedded/)
 * 3) AVR gdbstub (http://zevv.nl/play/code/avr-gdbstub/)
 *
 * The API is inspired by the GDB documentation for stubs: (quote)
 * The debugging stub for your architecture supplies these three subroutines:
 * set_debug_traps
 * This routine arranges for handle_exception to run when your program stops. You must call this subroutine explicitly in your program's startup code.
 * handle_exception
 * This is the central workhorse, but your program never calls it explicitly - the setup code arranges for handle_exception to run when a trap is triggered.
 * handle_exception takes control when your program stops during execution (for example, on a breakpoint), and mediates communications with gdb on the host machine. This is where the communications protocol is implemented; handle_exception acts as the gdb representative on the target machine. It begins by sending summary information on the state of your program, then continues to execute, retrieving and transmitting any information gdb needs, until you execute a gdb command that makes your program resume; at that point, handle_exception returns control to your own code on the target machine.
 * breakpoint
 * Use this auxiliary subroutine to make your program contain a breakpoint. Depending on the particular situation, this may be the only way for gdb to get control. For instance, if your target machine has some sort of interrupt button, you won't need to call this; pressing the interrupt button transfers control to handle_exception - in effect, to gdb. On some machines, simply receiving characters on the serial port may also trigger a trap; again, in that situation, you don't need to call breakpoint from your own program - simply running "target remote" from the host gdb session gets control.
 * Call breakpoint if none of these is true, or if you simply want to make certain your program stops at a predetermined point for the start of your debugging session.
 * (end quote)
 *
 * Note about porting to other AVR MCUs:
 * You need to change:
 * 1) UART code in uart_init, putChar and getChar
 * 2) Code for software interrupt emulation in gdb_enable_swinterrupt and gdb_disable_swinterrupt
 *
 * Port to Atmega 1280 (2560), Arduino Mega
 * USART routines work as is; ISR name changes.
 * PC is 3 bytes on Mega2560 and 2 bytes on 1280 as follows from Stack Pointer chapter in the datasheet:
 * The ATmega48A/PA/88A/PA/168A/PA/328/P Program Counter (PC) is 11/12/13/14 bits wide
 * The ATmega640/1280/1281/2560/2561 Program Counter (PC) is 15/16/17 bits wide
 *
 *
 * This is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 3 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU Lesser General Public License for more details.
 *
 */

#ifndef DRV_DEBUG_H_
#define DRV_DEBUG_H_


#include <avr/io.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif


/*  --------- Configuration ------------ */
/** AVR8_BREAKPOINT_MODE
 * Select the mode for handling breakpoints and step command.
 * Options:
 *  0 - FLASH breakpoints with avr-stub bootloader
 *  1 - RAM only - RAM breakpoints and stepping
 *  2 - FLASH breakpoints with Optiboot bootloader (using do_spm() function)
 *
 * More info:
 * RAM breakpoints - use external interrupt to stop the program after each instruction and compare PC
 * 	with breakpoints. If any BP address is reached, the program is halted. Program runs slow with BP enabled.
 * (+) No wear of flash memory
 * (-) Debugged program runs slowly - interrupt occurs after every instruction
 * 		and in the ISR there are perhaps 100 cycles needed to save and restore context.
 * 		How much the debugged program is affected depends also on the design of the program,
 * 		for example, blinking LED with delays based of poling timer value may be affected
 * 		little, while delays using busy loop will be much much longer than expected.
 *
 * Flash breakpoints - writes special instruction at the position where program should stop.
 * (-) Flash memory is overwritten often during debug session. It should survive 10 000 erase-write cycles.
 * (+) Debugged program runs at normal (full) speed between breakpoints.
 *
 *
 * Note: The step command (going to next line) is implemented by comparing the PC register
 * with desired address even in FLASH breakpoints mode. In principle it would be possible to
 * implement it by writing to flash but it would wear the flash memory very fast. There are
 * about 10 overwrites for a single step in the debugger in such case.
 *
 * */
#ifndef	AVR8_BREAKPOINT_MODE
	#define	AVR8_BREAKPOINT_MODE	(1)
#endif

/** AVR8_USE_TIMER0_INSTEAD_OF_WDT
 * Select one of the following options for the interrupt to detect that
 * the program stopped on a breakpoint:
 * 0 - do not use TIMER0 interrupts but the watchdog timer interrupt
 * 1 - use the output compare A interrupt of timer 0 (the timer for millis and delays)
 *
 * Using the watchdog timer is the default, but it means that we cannot use the watchdog timer
 * in the user program.
 *
 * The other option is to use the output compare interrupt A of timer0 (TIMER0 COMPA).
 * To use this option your program must use the Arduino core and timer0 must be configured
 * by this core. Since the timer is used by Arduino for counting milliseconds, this is
 * usually the case.
 * With this option enabled, the user program can use watchdog timer.
 *
 * */
#ifndef AVR8_USE_TIMER0_INSTEAD_OF_WDT
        #define AVR8_USE_TIMER0_INSTEAD_OF_WDT (0)
#endif
#if AVR8_BREAKPOINT_MODE == 1
       #undef AVR8_USE_TIMER0_INSTEAD_OF_WDT
       #define AVR8_USE_TIMER0_INSTEAD_OF_WDT (0)
#endif

/**
 * AVR8_SWINT_SOURCE
 * Source for software interrupt.
 * Valid values are listed below. The pin selected here will be used for generating SW interrupt
 * by the debugger and cannot be used for anything else - it becomes reserved for the debugger.
 *
 * Supported values for Atmega328 (UNO R3, Nano, Pro Mini, ...):
 * 0 - use INT0 (pin PD2, Arduino pin 2)
 * 1 - use INT1 (pin PD3, Arduino pin 3)
 *
 * Supported values for ATmega1284(P):
 * 0 - use INT0 (pin PD2)
 * 1 - use INT1 (pin PD3)
 * 2 - use INT3 (pin PB2)
 *
 * Supported values for Atmega2560 and Atmega1280:
 * TIP: Use value 6 or 7; the pins for these INTs are not connected on Arduino
 * mega board, so you will not waste any pin.
 * 0 - INT0 (pin PD0, Arduino pin 21)
 * 1 - INT1 (pin PD1, Arduino pin 20)
 * 2 - INT2 (pin PD2, Arduino pin 19)
 * 3 - INT3 (pin PD3, Arduino pin 18)
 * 4 - INT4 (pin PE4, Arduino pin 2)
 * 5 - INT5 (pin PE5, Arduino pin 3)
 * 6 - INT6 (pin PE6, not used on Arduino)
 * 7 - INT7 (pin PE7, not used on Arduino)
 * Note to implementors
 *  INT0-3 uses EICRA reg. and port D
 *  INT4 - 7 uses EICRB reg. and port E
 *  Pins PE6 and PE7 are not connected on Arduino Mega boards.
 *
 * NOTE: Special value -1 can be defined to use output compare interrupt of timer0
 * instead of external interrupt.
 * IMPORTANT:
 *  - The debugger may not work properly if any interrupt with higher priority than the
 * timer0 compare interrupt (TIMER0 COMPA) is enabled in the debugged program.
 *  - analogWrite for the pin connected to COMPA channel of timer0 (pin 6  on Arduino Uno)
 *  may be affected by this option.
 * This option is only available if you use FLASH breakpoints (see AVR8_BREAKPOINT_MODE).
 *
 * Note: Pin Change Interrupt (PCINT) could be used also.
 * It could be one of the Arduino analog pins (PC0 - PC5) which are less likely
 * to be used by the user program.
 * Note that if PCINT is used, then INT0 and INT1 used by the user program
 * could cause troubles, because they have higher priority than PCINT and could prevent
 * the debugger from catching the program properly...
 */

#ifndef	AVR8_SWINT_SOURCE
	#define	AVR8_SWINT_SOURCE	(0)
#endif


/**
  AVR8_LOAD_SUPPORT
  Enable or disable support for loading the program from the debugger.
  If enabled you can just click the Debug button in IDE to upload new program
  and debug it.
  IMPORTANT: requires support in bootloader so the bootloader in Arduino must
   be replaced with the bootloader provided in this package.
   It doesn't work with the Optiboot bootloader

   Options:
    0 - load from GDB disabled. Load the program using avrdude as usual.
    1 - load from GDB enabled.
*/
#ifndef	AVR8_LOAD_SUPPORT
	#define	AVR8_LOAD_SUPPORT	(0)
#endif

/**
 * UART module used by the debugger.
 * This select the serial communication peripheral used for communicating with the GDB.
 *
 * This option only makes sense for Arduino Mega because the Atmega2560 and 1280
 * have 4 hardware UARTs. By using other UART than the UART0 you can use this debugger
 * together with the Arduino Serial functions.
 * For Arduino boards based on ATmega328 (like Uno, Nano,...) the only valid
 * option is 0 (to use UART0) because there are no other hardware UARTs.
 *
 * Supported values for Atmega328 (UNO):
 * 0 - use USART0 (Arduino Serial cannot be used with the debugger)
  *
 * Supported values for ATmega1284(P):
 * 0 - use USART0
 * 1 - use USART1
 *
 * Supported values for Atmega2560 and Atmega1280:
 * 0 - use USART0 (Arduino Serial cannot be used with the debugger)
 * 1 - use USART1 (Rx=PD2=D19, Tx=PD3=D18)
 * 2 - use USART2 (Rx=PH0=D17, Tx=PH1=D16)
 * 3 - use USART3 (Rx=PJ0=D15, Tx=PJ1=D14)
 *
 * Note: the number in AVR8_UART_NUMBER is used to generate register names in macros;
 * don't put it into parentheses.
 */
#ifndef AVR8_UART_NUMBER
        #define AVR8_UART_NUMBER       0
#endif

/**
 * Maximum number of breakpoints supported.
 * Note that gdb will set temporary breakpoint, for example, for step into function
 * or the Run to line command, so the actual number of breakpoints user can set will
 * be lower.
 * For flash breakpoints it is better to use lower number - each breakpoint means
 * writing to flash, user will often forget about old breakpoints and these will be
 * rewritten to flash with no need...So it is better to limit the number and make
 * the user delete breakpoints when not needed. It is quite possible to debug
 * a program with single breakpoint.
 */
#if (AVR8_BREAKPOINT_MODE == 1)	/* RAM only breakpoints; recommended 8 breakpoints */
	#define AVR8_MAX_BREAKS       (8)
#else							/* Flash breakpoints, RAM stepping; recommended 4 breakpoints */
	#define	AVR8_MAX_BREAKS       (4)
#endif

/**
 * Maximum number of (write) watchpoints which can be active at the same time.
 * Watchpoints are only supported with RAM breakpoints (AVR8_BREAKPOINT_MODE == 1).
 * They can be set either from GDB ("watch var") or from the debugged program
 * by calling debug_watch().
 * Each watchpoint needs (3 + AVR8_WATCH_MAXLEN) bytes of RAM.
 * Set to 0 to remove the watchpoint support completely (saves flash and RAM).
 */
#ifndef AVR8_MAX_WATCHES
	#define AVR8_MAX_WATCHES      (2)
#endif
#if AVR8_MAX_WATCHES < 0
#  error AVR8_MAX_WATCHES must be >= 0
#endif
#if AVR8_MAX_WATCHES > 15
   // Must be < 255 because we return watchpoint IDs 1..n in an uint8_t.
   // Just to be safe. Probably the uC would be out of RAM before somebody exceeded that limit.
   // Must be even smaller, <= 15, because the highest 4 bits are used as canary/special watchpoint indicator.
   // Even that should be enough by far.
#  error AVR8_MAX_WATCHES must be <= 15
#endif


/**
 * Maximum size in bytes of the memory area (usually a variable) watched by one watchpoint.
 */
#ifndef AVR8_WATCH_MAXLEN
	#define AVR8_WATCH_MAXLEN     (4)
#endif
#if AVR8_WATCH_MAXLEN < 1
#  error AVR8_WATCH_MAXLEN must be >= 1
#endif
#if AVR8_WATCH_MAXLEN > 63 // The two most sign. bits of len are reserved: 0x80 for Canary/special purpose watching
                           // (GDB_IS_CANARY_SPC), 0x40 marks standard watchpoints set by GDB (GDB_WATCH_FROM_GDB).
#  error AVR8_WATCH_MAXLEN must be <= 63
#endif


/**
 * Local watchpoint handling "main switch":
 * 0 - Local watchpoint handling disabled,
 *     avr8_stub behaves exactly like the pre-November-2026 version.
 *     Saves flash space.
 *     GDB needs to handle watchpoints itself ("software watchpoints") and
 *     might refuse to set watchpoints.
 * 1 - Local watchpoint handling enabled, but only GDB can use it.
 *     Saves some flash space.
 *     The dbg_watch()/dbg_unwatch() macros in avr_debugger.h then expand to 0.
 * 2 - Local watchpoint handling enabled,
 *     compiles 'debug_watch()' / 'debug_unwatch()' functions in addition.
 *     The debugged application program can add/remove watchpoints itself.
 * 3 - All of the above plus Canary watch enabled:
 *     Compiles debug_watch_canary() / debug_unwatch_canary() in addition.
 */
#ifndef AVR8_LOCAL_WATCH_SUPPORT
	#define AVR8_LOCAL_WATCH_SUPPORT  (0)
#endif

/**
 * Stand-alone watchpoint mode: debugging without GDB.
 * 1 - The stub does not use the UART at all (the program can use Serial itself)
 *     and does not communicate with GDB. Only local watchpoints work:
 *     When a watchpoint triggers, the stub records the watchpoint, the PC and
 *     a backtrace, then lets the program continue. The program can query the
 *     last hit with debug_watch_get_hit().
 *     Requires AVR8_BREAKPOINT_MODE 1, AVR8_LOAD_SUPPORT 0, AVR8_MAX_WATCHES > 0
 *     and AVR8_LOCAL_WATCH_SUPPORT >= 2.
 *     The pin of the external interrupt selected by AVR8_SWINT_SOURCE is still
 *     used by the stub.
 *     breakpoint() and debug_message...() do nothing in this mode.
 * 0 - Normal mode: debugging with GDB over UART.
 */
#ifndef AVR8_STANDALONE_WATCH
	#define AVR8_STANDALONE_WATCH  (0)
#endif

/**
 * Interrupt window in GDB mode with RAM breakpoints (AVR8_BREAKPOINT_MODE 1).
 * While a RAM breakpoint or watchpoint is set, the stub's INTx interrupt runs
 * after every instruction and - having the highest priority - normally keeps
 * all other interrupt handlers of the program from running: millis(),
 * Serial, etc. stop working.
 * 1 - After each check (if the program is not stopped), the stub lets one
 *     pending interrupt handler of the program run. It runs nested on the
 *     stub's internal stack, which is enlarged by AVR8_ISR_WINDOW_STACK bytes.
 *     Breakpoints inside these interrupt handlers do not trigger; changes of
 *     watched variables made by them are detected, but GDB shows the PC of
 *     the interrupted main program.
 *     Do not call breakpoint() or debug_message...() from interrupt handlers.
 * 0 - Original behaviour: no other interrupts while breakpoints are set.
 * In stand-alone mode (AVR8_STANDALONE_WATCH 1) the window is always used.
 * Not used with flash breakpoints: there the program runs at full speed and
 * its interrupts work anyway.
 */
#ifndef AVR8_ISR_WINDOW
	#define AVR8_ISR_WINDOW  (0)
#endif

/**
 * AVR8_ISR_WINDOW 1 only: additional bytes of the stub's internal stack for the
 * interrupt handlers of the program which run nested on it. Increase this if
 * your interrupt handlers use a lot of stack (many local variables, calls).
 */
#ifndef AVR8_ISR_WINDOW_STACK
	#define AVR8_ISR_WINDOW_STACK  (64)
#endif

/**
 * Stand-alone mode only: maximum number of return addresses recorded in the
 * backtrace when a watchpoint triggers.
 * Each entry needs 2 bytes of RAM (4 bytes on MCUs with more than 64 KB flash).
 */
#ifndef AVR8_BACKTRACE_DEPTH
	#define AVR8_BACKTRACE_DEPTH  (8)
#endif

/* Derived: '1' if local watchpoints are supported in the current configuration. Do not change. */
#if AVR8_LOCAL_WATCH_SUPPORT > 0
   #if (AVR8_BREAKPOINT_MODE == 1) && (AVR8_MAX_WATCHES > 0)
      #define AVR8_LOC_WATCH_IS_AVAIL    (1)   /* Do not change. */
   #else
      #define AVR8_LOC_WATCH_IS_AVAIL    (0)   /* Do not change. */
      #warning You requested AVR8_LOCAL_WATCH_SUPPORT, but this is not supported in the current configuration. Only for RAM breakpoints and AVR8_MAX_WATCHES > 0. This is perfectly ok, if you wanted it that way.
   #endif
#else
   #define    AVR8_LOC_WATCH_IS_AVAIL    (0)   /* Do not change. */
#endif

/**
 * Canary and other special watchpoints available?        Derived. Do not change.
 * Watch a large free RAM area (typically the gap between the heap and the stack)
 * for stray writes, see debug_watch_canary().
 * 1 - Compiles debug_watch_canary(), debug_unwatch_canary() and
 *     debug_canary_status().
 *     Also debug_watch_heap_growth() and debug_watch_stack_growth().
 *     Each canary/special watchpoint occupies one of the AVR8_MAX_WATCHES slots
 *     and needs no additional RAM.
 * 0 - No canary watchpoints (saves flash).
 */
#if (AVR8_LOCAL_WATCH_SUPPORT >= 3)  &&  AVR8_LOC_WATCH_IS_AVAIL
	#define AVR8_CANARY_WATCH_IS_AVAIL  (1)   /* Do not change. */
	#if AVR8_WATCH_MAXLEN < 4   // 4 = 2*sizeof(uint16_t) in struct gdb_watch - union - struct canary
		#warning Info: Canary watching is enabled. So, you could increase AVR8_WATCH_MAXLEN without using additional RAM.
	#endif
#else
	#define AVR8_CANARY_WATCH_IS_AVAIL  (0)   /* Do not change. */
#endif


/**
 * Detailed watchpoint hitcount available?
 * Compiles debug_watch_hit_count() and debug_clear_watch_hit_counts().
 * Costs AVR8_MAX_WATCHES bytes of RAM.
 */
#if (AVR8_LOCAL_WATCH_SUPPORT >= 4)  &&  AVR8_LOC_WATCH_IS_AVAIL
#  define AVR8_DET_WP_HITCNT_IS_AVAIL  (1)   /* Do not change. */
   // TODO
   int  debug_watch_hit_count (uint8_t slot_index_or_wp_id);
   void debug_watch_clear_hit_counts (void);
#else
#  define AVR8_DET_WP_HITCNT_IS_AVAIL  (0)   /* Do not change. */
#endif


/**
 * GDB command "monitor canary" to set, remove and query a canary watchpoint
 * from GDB while the program is stopped:
 *   monitor canary                   Show the area of the first canary watchpoint
 *                                    and the damaged byte after a hit.
 *   monitor canary on                Like debug_watch_canary(NULL, NULL).
 *   monitor canary on <start> <end>  Like debug_watch_canary(start, end).
 *                                    Numbers: decimal or hex with "0x".
 *   monitor canary fixed [<start> <end>]  Like debug_watch_canary_fixed():
 *                                    the limits do not follow heap and stack.
 *   monitor canary off               Like debug_unwatch_canary().
 * This additional GDB command will be provided / compiled, if you configure
 *   AVR8_LOCAL_WATCH_SUPPORT level >= 5 and
 *   GDB mode instead of stand-alone mode.
 * Costs flash and 16 bytes RAM for the internal stack.
 */
#if (AVR8_LOCAL_WATCH_SUPPORT >= 5)  &&  AVR8_LOC_WATCH_IS_AVAIL  &&  (! AVR8_STANDALONE_WATCH)
	#define GDB_CMD_MONITOR_CANARY_IS_AVAIL  (1)   /* Do not change. */
#else
	#define GDB_CMD_MONITOR_CANARY_IS_AVAIL  (0)   /* Do not change. */
#endif


/**
 * Probably you do not want to be notified about
 *  + data modifications, that you made yourself, in GDB (e.g.: "p vari=new_value") or
 *  + changes, that happened right before your eyes while single-stepping.
 * 1 - Ignore these changes.
 * 0 - Report them, just like any other.
 */
#ifndef AVR8_WATCH_IGN_GDB_MODIF
	#define AVR8_WATCH_IGN_GDB_MODIF  (1)
#endif



/**
 * Canary watchpoint: value used to fill the watched area.
 * Avoid 0x00 and 0xFF - these are the values most often written by bugs.
 * A stray write of exactly this value cannot be detected.
 */
#ifndef AVR8_CANARY_VALUE
	#define AVR8_CANARY_VALUE  (0xA5)
#endif

/**
 * Canary watchpoint: number of bytes checked per check (i.e. after every
 * instruction of the program). The area is checked piece by piece in a
 * round robin manner, so a stray write is detected up to about
 * (area size / AVR8_CANARY_CHUNK) instructions late: the reported address of
 * the damaged byte is exact, but PC and backtrace may show code executed
 * a little later than the writing instruction.
 * 0 - Check the whole area every time: PC and backtrace are exact, but the
 *     program runs extremely slowly (thousands of CPU cycles per instruction).
 *     Can be useful, if the problem occurs early in the program run.
 * Notes about >0:
 *  + Smaller values make your program run faster  (well, less slow),
 *    but the accuracy of the backtrace decreases.
 *  + If the approximate address of the problem code is not enough
 *    but 0 would make you wait too long, you could use these two steps:
 *     a) AVR8_CANARY_CHUNK e.g. 64 ... finds the exact address and value, but
 *                                      PC is a little bit wrong.
 *     b) Then set a 1-byte watchpoint to the address found in a) to get the
 *        exact PC address right behind the problem source code line.
 */
#ifndef AVR8_CANARY_CHUNK
	#define AVR8_CANARY_CHUNK  (64)
#endif
#if AVR8_CANARY_CHUNK < 0
	#error Invalid AVR8_CANARY_CHUNK size. Must be >= 0.
#endif


/**
 * Canary watchpoint: number of bytes directly below the lowest stack pointer
 * seen so far which are NOT checked. The stub sees the stack pointer only
 * while interrupts are enabled; stack used deeper than that while interrupts
 * are disabled (function calls inside cli()/ATOMIC_BLOCK sections) would
 * otherwise be reported as stray writes. Increase this if you get hits
 * just below the stack.
 */
#ifndef AVR8_CANARY_STACK_MARGIN
	#define AVR8_CANARY_STACK_MARGIN  (16)
#endif
#if AVR8_CANARY_STACK_MARGIN < 0
	#error Invalid AVR8_CANARY_STACK_MARGIN. Must be >= 0.
#endif



/**
 * Define this to enable some global variables to make it easier to debug this stub.
 * This is for advanced users who need to debug the debugger (gdb stub) itself.
 */
/* #define AVR8_STUB_DEBUG */




/**
 * Initialize the debugger driver
 * ? Is this our version of set_debug_traps ? (see above)
 * But the interrupts are re-directed in compile time, so we do not need such function.
 */
void debug_init(void);

/**
 * Insert breakpoint at the position where this function is called.
 * To set-up breakpoints before compilation.
*/
void breakpoint(void);


/**
 * Send text message to gdb console and append '\n' (0x0a).
 * @param msg       The message text to be sent to GDB.
 *                  NULL is ok.
 */
void debug_message(const char* msg);

/**
 * Send text message to gdb console. Optional: append '\n' (0x0a)
 * @param msg       The message text to be sent to GDB. NULL is ok.
 * @param append_nl 1: The function appends '\n' to the msg.
 *                  0: It sends only the text.
 *                  Any other value will be taken as '1'.
 * Note that GDB will queue the messages until '\n' (0x0a) is received; then
 * it displays the messages in console.
 */
void debug_message2(const char* msg, const uint8_t append_nl);

/**
 * Send text message with given length to gdb console.
 * @param msg       The message text to be sent to GDB.
 *                  NULL is ok (will ignore len).
 * @param len       # of characters to be sent, e.g. strlen(msg).
 * @param append_nl 1: The function appends '\n' to the msg.
 *                  0: It sends only the text.
 *                  Any other value will be taken as '1'.
 * Note that GDB will queue the messages until '\n' (0x0a) is received; then
 * it displays the messages in console.
 */
void debug_message_len (const char* msg, uint8_t len, const uint8_t append_nl);



#if (AVR8_LOCAL_WATCH_SUPPORT >= 2)

/**
 * Typedef: Watchpoint types
 * Will be used in struct gdb_watch.len and in watchpoint IDs.
 * The lowest 4 bits must be 0 for all non-standard watchpoint types, because
 * they may be used for additional information:
 * - Watchpoint IDs contain (slot index + 1) there.
 * Highest bit=1 indicates special, non-standard watchpoints.
 */
typedef enum enu_debug_watch
{
	dbg_wpty_standard     =          1, // Standard watchpoint:             debug_watch()
	//                        +----------- Flag: Non-standard watchpoint: GDB_IS_CANARY_SPC
	//                        |++--------- Flags==01: Is a canary watchpoint, not an other
	//                        |||                     special purpose wp. GDB_IS_CANARY_WP
	//                        Vvv
	dbg_wpty_heap_growth  = 0b10000000, // 128 Triggers on heap growth:     debug_watch_heap_growth()
	dbg_wpty_stack_growth = 0b10010000, // 144 Triggers on stack growth:    debug_watch_stack_growth()
	dbg_wpty_canary_auto  = 0b10100000, // 160 Canary wp., follows Heap+SP: debug_watch_canary(,,1)
	dbg_wpty_canary_fixed = 0b10110000  // 176 Canary wp., start+end fixed: debug_watch_canary(,,0)
	   // for future ideas: 0b11000000 .. 0b11110000
}  debug_watchpt_type_t;

/* Retrieve the watchpoint's type from hit_info. This must match GDB_WATCHPT_TYPE_ANY! */
#define AVR8_GET_WATCHPT_TYPE(hit_info)  (((hit_info).watchpt_id & 0x80) ? (debug_watchpt_type_t)((hit_info).watchpt_id & 0xf0) : dbg_wpty_standard)
/* Does hit information about a given watchpoint type provide a valid address (true) or should it be ignored (false)? */
#define AVR8_WATCHPT_HIT_W_ADDR(wp_type) ((wp_type) != dbg_wpty_heap_growth  &&  (wp_type) != dbg_wpty_stack_growth)

/**
 * Set a write watchpoint from within the debugged program.
 * This has the same effect as the GDB command "watch <variable>": after every
 * instruction the stub compares the watched memory with its last known value;
 * if the value has changed, the program is stopped (SIGTRAP) and control is
 * passed to GDB. The program stops at the instruction following the write.
 * Notes:
 * - Only available with RAM breakpoints (AVR8_BREAKPOINT_MODE == 1); in the
 *   other modes the function does nothing and returns 0.
 * - Only changes of the value are detected; writing the same value again
 *   does not trigger the watchpoint.
 * - While a watchpoint is active the program runs slowly (as with RAM breakpoints).
 * - debug_init() must have been called before.
 * - GDB does not know about watchpoints set by this function, so it reports
 *   the stop as a plain SIGTRAP.
 * - In stand-alone mode (AVR8_STANDALONE_WATCH == 1) the program is not stopped;
 *   the hit is recorded and can be read with debug_watch_get_hit() later.
 *
 * @param addr  RAM address of the memory to watch, typically &variable.
 * @param len   Number of bytes to watch, starting at addr, typically
 *              sizeof(variable); 1 to AVR8_WATCH_MAXLEN.
 * @return      Watchpoint ID > 0 if the watchpoint was set (or an existing watchpoint
 *                on the same address was updated);
 *              0 if no free watchpoint slot is available, the parameters are invalid,
 *                debug_init() was not called or watchpoints are not supported
 *                in the current mode.
 */
uint8_t debug_watch(const volatile void* addr, uint8_t len);


/**
* Remove a watchpoint set by debug_watch() or by GDB.
 *
 * @param addr  RAM address the watchpoint was set on (the same value as passed
 *              to debug_watch()).
 * @return      1 if the watchpoint was found and removed,
 *              0 otherwise: debug_init() not called.
 *                           No/zero address given.
 *                           No such watchpoint existed.
 *                           Not a standard watchpoint, e.g. canary watchpoint.
 *                           Watchpoints not supported in the current mode.
 */
uint8_t debug_unwatch(const volatile void* addr);


/**
 * Remove a watchpoint, identified by the given ID.
 * Unlike debug_unwatch(), this can remove any kind of watchpoint.
 *
 * @param watchpt_id  Watchpoint ID (as returned by debug_watch(), debug_watch_canary())
 * @return            1 if the watchpoint was removed,
 *                    0 otherwise: debug_init() not called.
 *                                 Zero or invalid Watchpoint ID given.
 *                                 No such watchpoint defined.
 *                                 Watchpoints not supported in the current mode.
 */
uint8_t debug_unwatch_id(const uint8_t watchpt_id);
#endif	/* AVR8_LOCAL_WATCH_SUPPORT >= 2 */

#if AVR8_CANARY_WATCH_IS_AVAIL
/**
 * Set a canary watchpoint: fill a free RAM area with AVR8_CANARY_VALUE and
 * later report every byte in it which no longer contains this value.
 * Intended to find stray writes into the free RAM between heap and stack.
 * The canary area is not fixed. Its limits follow the program:
 * - The upper end follows the stack: when the stack grows into the area,
 *   the area shrinks silently (no hit). The lowest stack pointer seen so far
 *   minus AVR8_CANARY_STACK_MARGIN bytes is the upper limit.
 * - The lower end follows the heap: when malloc() moves the heap end (__brkval)
 *   into the area, the area shrinks silently (no hit).
 * - It never expands back to the previous size, avoiding false alarms.
 * - A hit reports the address of the damaged byte (watch_addr), the canary
 *   value (old_value) and the found value (new_value), len = 1.
 *   Stand-alone mode: the byte is refilled with the canary value afterwards,
 *      so the area keeps its size and repeated stray writes are counted.
 *   GDB mode: the program stops with a plain SIGTRAP (GDB does not know this
 *      watchpoint); the damaged byte is left as is and becomes the new upper
 *      end of the area (see debug_canary_status()).
 * - With AVR8_CANARY_CHUNK > 0 a hit is detected some instructions late,
 *   see there.
 * - A canary watchpoint occupies one of the AVR8_MAX_WATCHES slots.
 * - debug_init() must have been called before.
 *
 * @param p_start     Pointer to the first byte of the area to be watched.
 *                    NULL for the current end of the heap (__brkval, or
 *                         the heap start if malloc() was not used yet).
 * @param p_end       First byte after the area.
 *                    NULL for the current stack pointer minus the safety
 *                         margin (higher values are reduced to that
 *                         unless you disable auto_follow).
 * @return       Watchpoint ID > 0 on success (as in debug_watch_hit_t::watchpt_id);
 *               0 if the area is empty or invalid, no watchpoint slot is free,
 *               debug_init() was not called or watchpoints are not supported
 *               in the current mode.
 */
uint8_t debug_watch_canary (void* p_start, void* p_end);


/**
 * Set a canary watchpoint: fill a free RAM area with AVR8_CANARY_VALUE and
 * later report every byte in it which no longer contains this value.
 * Intended to find stray writes into a (free) RAM area.
 * Unlike the standard debug_watch_canary(), this function adds a canary
 * watchpoint with fixed lower and upper end. There is no "safety net", that
 * would adjust the limits in case you tried to overwrite the active stack, etc.
 * This is the "Trust me, I know, what I am doing!" version.
 * Be very careful with that.
 * Everything else works exactly like with debug_watch_canary():
 * - A hit reports the address of the damaged byte (watch_addr), the canary
 *   value (old_value) and the found value (new_value), len = 1.
 *   Stand-alone mode: the byte is refilled with the canary value afterwards,
 *      so the area keeps its size and repeated stray writes are counted.
 *   GDB mode: the program stops with a plain SIGTRAP (GDB does not know this
 *      watchpoint); the damaged byte is left as is and becomes the new upper
 *      end of the area (see debug_canary_status()).
 * - With AVR8_CANARY_CHUNK > 0 a hit is detected some instructions late,
 *   see there.
 * - A canary watchpoint occupies one of the AVR8_MAX_WATCHES slots.
 * - debug_init() must have been called before.
 *
 * @param p_start     Pointer to the first byte of the area to be watched.
 *                    NULL for the current end of the heap (__brkval, or
 *                         the heap start if malloc() was not used yet).
 * @param p_end       First byte after the area.
 *                    NULL for the current stack pointer minus the safety
 *                         margin (higher values are reduced to that
 *                         unless you disable auto_follow).
 * @return       Watchpoint ID > 0 on success (as in debug_watch_hit_t::watchpt_id);
 *               0 if the area is empty or invalid, no watchpoint slot is free,
 *               debug_init() was not called or watchpoints are not supported
 *               in the current mode.
 */
uint8_t debug_watch_canary_fixed (void* p_start, void* p_end);


/**
 * Set a heap growth watchpoint.
 * Note: More than one watchpoint of this type is possible, but makes no sense.
 * @return Watchpoint ID > 0 on success; 0 on failure.
 */
uint8_t debug_watch_heap_growth (void);


/**
 * Set a stack growth watchpoint.
 * Note: More than one watchpoint of this type is possible, but makes no sense.
 * @return Watchpoint ID > 0 on success; 0 on failure.
 */
uint8_t debug_watch_stack_growth (void);


/**
 * Removes the first canary watchpoint.
 * You may want to use debug_unwatch_id() instead, if you have more than one.
 * No parameters.
 *
 * @return  1 if the canary watchpoint was removed, 0 if none was set.
 */
uint8_t debug_unwatch_canary(void);

/**
 * Get the current limits of the area watched by the canary watchpoint.
 * The limits move while the program runs (heap and stack growth),
 * depending on canary watchpoint type.
 * *p_lo is the current heap end (or start), *p_hi tells you the stack high water mark
 * (lowest stack pointer seen) minus the safety margin.
 *
 * @param watchpt_id In:  Watchpoint ID, for which you want details (as returned
 *                        by debug_watch_canary()). Pass 0, if you do not know
 *                        the ID or simply want to get the first canary wp.
 * @param p_lo       Out: Receives the address of the first watched byte.
 *                        May be NULL.
 * @param p_hi       Out: Receives the address of the first byte after the area.
 *                        May be NULL.
 * @return           1 if the requested canary watchpoint is active (p_lo/p_hi written),
 *                   0 otherwise: debug_init() not called.
 *                                Invalid watchpoint ID given.
 *                                No such canary watchpoint existed.
 *                                Watchpoints not supported in the current mode.
 */
uint8_t debug_canary_status(uint8_t watchpt_id, uint16_t* p_lo, uint16_t* p_hi);
#endif	/* AVR8_CANARY_WATCH_IS_AVAIL */

#if AVR8_STANDALONE_WATCH
/**
 * Type for code (flash) addresses in the backtrace. These are BYTE addresses
 * as used by avr-objdump, avr-addr2line and the .map file.
 */
#if (FLASHEND > 0xFFFF)
	typedef uint32_t debug_code_addr_t;
#else
	typedef uint16_t debug_code_addr_t;
#endif


/**
 * Information about the latest watchpoint hit in stand-alone mode.
 * Filled by debug_watch_get_hit().
 * You can use AVR8_GET_WATCHPT_TYPE(hit_info) to retrieve the watchpoint's type from here.
 * AVR8_WATCHPT_HIT_W_ADDR(watchpoint_type) tells you, if hit.watch_addr contains a valid
 *   address (true) or should be ignored (false).
 */
typedef struct
{
	uint16_t watch_addr;                  // RAM address of the watchpoint which triggered
	                                      //   (as passed to debug_watch()).
	                                      //   Canary watchpoint: address of the damaged byte.
	                                      //   Special purpose wp: Meaningless, ignore it.
	                                      //   Check AVR8_WATCHPT_HIT_W_ADDR.
	uint8_t watchpt_id;                   // ID of the watchpoint which triggered
	                                      //   (as returned by debug_watch(), debug_watch_canary(), ...).
	uint8_t len;                          // Number of watched bytes.
	uint8_t old_value[AVR8_WATCH_MAXLEN]; // Value of the watched memory before the change
	                                      //   (first len bytes valid).
	uint8_t new_value[AVR8_WATCH_MAXLEN]; // Value of the watched memory after  the change
	                                      //   (first len bytes valid).
	debug_code_addr_t pc;                 // Byte address of the instruction FOLLOWING the one
	                                      //   which changed the value. The writing instruction
	                                      //   is the one just before it.
	uint16_t sp;                          // Stack pointer of the program when change was detected.
	uint8_t in_isr;                       // 1 if the value was changed by an interrupt handler of
	                                      //   the program. pc and backtrace then show the main
	                                      //   program code which was interrupted, not the ISR itself.
	                                      // 0 if changed by the code at pc. */
	uint8_t depth;                        // Number of valid entries in backtrace[].
	debug_code_addr_t backtrace[AVR8_BACKTRACE_DEPTH]; // Return addresses found on the stack
	                     // (byte addresses), innermost caller first. Each address points just after
	                     // a call instruction; resolve it with: avr-addr2line -f -e <program.elf> <address>
	                     // The backtrace is found by a heuristic stack scan, see avr8-stub.c.
} debug_watch_hit_t;

/**
 * Stand-alone mode: query whether a watchpoint has triggered and get the
 * information about the last hit. Calling this function resets the hit counter.
 * Only the last hit is stored; earlier hits are overwritten.
 *
 * @param hit   Pointer to a structure which receives the data of the last hit.
 *              It is written only if the return value is not 0. May be NULL
 *              if only the hit counter is of interest.
 * @return      Number of watchpoint hits since the previous call
 *              (saturates at 255); 0 if no watchpoint has triggered.
 */
uint8_t debug_watch_get_hit(debug_watch_hit_t* hit);
#endif	/* AVR8_STANDALONE_WATCH */


#if (AVR8_STUB_SANITY_CHECK > 0)
/* Helper for tests... Returns how many bytes are NOT used from given stack buffer. */
uint8_t debug_test_check_stack_usage(void);
#endif


#ifdef __cplusplus
}
#endif


#endif /* DRV_DEBUG_H_ */
