// Example for the stand-alone watchpoint mode of avr8-stub (no GDB needed).
//
// The sketch contains a deliberate memory corruption bug: setName() copies a
// name into a char[8] with strcpy(). The name "Kimberly" has 8 characters, so
// the terminating zero is written one byte past the array - into the field
// "mode" which follows it in the struct.
// A watchpoint on settings.mode catches the write; the sketch prints the old
// and new value, the PC and the backtrace over Serial.
//
// Optional further demos, if AVR8_LOCAL_WATCH_SUPPORT >= 3:
// A canary watchpoint fills the free RAM between heap and stack and watches
// it. wildWrite() writes through a "wild" pointer into this area every
// 10th call. The hit shows the address of the damaged byte.
//
// Setup (see doc/watchpoints.md for details):
// 1. Use the avr-debugger library with the watchpoint extension
//    (avr8-stub.c, avr8-stub.h, avr_debugger.h).
// 2. In the library's avr8-stub.h or in your makefile set
//        #define AVR8_LOCAL_WATCH_SUPPORT (2)   // Enable local watches, etc.
//        #define AVR8_STANDALONE_WATCH    (1)   // Enable stand-alone mode.
//    and for the canary demo in addition
//        #define AVR8_LOCAL_WATCH_SUPPORT (3)   // Enable also canary watches
//        #define AVR8_STANDALONE_WATCH    (1)   // Stand-alone, like before
//        #define AVR8_MAX_WATCHES         (5)   // demo_vari, mode, canary, ...
//    and for stack and heap growth watchpoint demo in addition
//        #define AVR8_HEAP_STACK_DEMO     (1)
//    In case you do not want this demo program to set watchpoints by itself,
//    e.g. because you want to do that via GDB, you can
//        #define AVR8_DEMO_NO_SELF_WATCH
//    Defining them in this sketch would NOT be enough, because the library's
//    avr8-stub.c is compiled separately and never sees the sketch's defines.
//    Keep the defaults AVR8_BREAKPOINT_MODE 1 and AVR8_LOAD_SUPPORT 0.
// 3. Do not use pin D2 (Uno/Nano, AVR8_SWINT_SOURCE 0): the stub uses its
//    external interrupt INT0 to check the watchpoints after every instruction.
//    It will set this pin as output and switch it to LOW. Check your circuit
//    and make sure, that this pin is either not connected at all or
//    permanent LOW is ok. See doc/watchpoints.md for details.
// 4. Upload and open the Serial Monitor at 115200 baud.
//
// To translate the printed addresses into function names and source lines,
// run the below command on the .elf file of this sketch.
// (Arduino IDE: Sketch > Export Compiled Binary, or enable verbose compile
//               output to see the build folder):
//     avr-addr2line -f -C -e standalone_watch.ino.elf 0x<pc> 0x<bt0> 0x<bt1> ...
// Tip: the backtrace is most readable with compiler optimization turned off
// (-O0, see platform.local.txt in the library); with -Os small functions
// are inlined and do not show up as separate entries.
// Note: This demo will probably only work on real hardware,
//       not on a simulator (it would not report the data modification there).
//
#include <string.h>
#include <Arduino.h>
#include <avr_debugger.h>  // For convenience functions. Will also #include <avr8-stub.h>

#if !defined(AVR8_STANDALONE_WATCH) || (! AVR8_STANDALONE_WATCH)
  #warning Info: Please set AVR8_STANDALONE_WATCH to 1 in your makefile or in the library file avr8-stub.h, if you want the *stand-alone* demonstration.
#endif
#if AVR8_STANDALONE_WATCH  &&  (! (AVR8_LOCAL_WATCH_SUPPORT >= 2))
  #error Please set AVR8_LOCAL_WATCH_SUPPORT to 2 in your makefile or in the library file avr8-stub.h. Required to run this demo in stand-alone debug mode.
#endif

#if AVR8_STANDALONE_WATCH
   // The UART is not occupied by GDB. We can use it.
#  define    INFO_MSG(txt)   Serial.print (txt)
#else
#  ifdef __DEBUG__
      // GDB connection expected. Send the text there.
#     define INFO_MSG(txt)   debug_message2(txt,0)
#  else
#     define INFO_MSG(txt)   Serial.print (txt)
#  endif
#endif


struct Settings {
  char    name[8];   // room for 7 characters + terminating zero
  uint8_t mode;      // gets overwritten by the bug
};

Settings settings;

const char* const names[] = { "Anna", "Bob", "Kimberly", "Max" };
const uint8_t NAME_COUNT = sizeof(names) / sizeof(names[0]);

static uint32_t demo_vari = 567;

#if AVR8_CANARY_WATCH_IS_AVAIL
volatile uint8_t* wildPtr  = NULL;    // Simulated wild pointer into the free RAM
#endif


// The buggy function: no length check.
// noinline keeps it as a separate function so it shows up in the backtrace.
__attribute__((noinline)) void setName (const char* newName)
{
  INFO_MSG ("setName (");
  INFO_MSG (newName);
  INFO_MSG (")\n");
  strcpy (settings.name, newName);   // BUG: "Kimberly" needs 9 bytes
} // setName



__attribute__((noinline)) void nextUser (uint8_t index)
{
  char buf[50];
  snprintf (buf, sizeof(buf), "demo %d, uptime: %ld s: ", (int)index, (long)(millis()/1000));
  INFO_MSG (buf);
  setName (names[index % NAME_COUNT]);
} // nextUser



#if AVR8_CANARY_WATCH_IS_AVAIL   // This is true, if AVR8_LOCAL_WATCH_SUPPORT is >= 3.
// Second bug: a write through a wild pointer into the free RAM.
// Real life: uninitialized pointer, pointer to a freed or out-of-scope object,
//            array index far out of range, ...
__attribute__((noinline)) void wildWrite (uint8_t count)
{
  if (wildPtr && (count % 10) == 9)
  {
    char buf[50];
    INFO_MSG ("Performing 'stray' write of ");
    snprintf (buf, sizeof(buf), "0x%.2x into 0x%.4x now ...\n", (int)count, wildPtr);
    INFO_MSG (buf);
    *wildPtr = count;           // BUG: writes into the free RAM
  }
} // wildWrite
#endif



// Print the data of a watchpoint hit
#if AVR8_STANDALONE_WATCH
void printHit (uint8_t count, const debug_watch_hit_t& hit)
{
  debug_watchpt_type_t wp_type = AVR8_GET_WATCHPT_TYPE (hit);
  switch (wp_type)
  {
    case dbg_wpty_standard:     Serial.print (F("Standard"));     break;
    case dbg_wpty_heap_growth:  Serial.print (F("Heap growth"));  break;
    case dbg_wpty_stack_growth: Serial.print (F("Stack growth")); break;
    case dbg_wpty_canary_auto:  Serial.print (F("Canary auto"));  break;
    case dbg_wpty_canary_fixed: Serial.print (F("Canary fixed")); break;
    default:                    Serial.print (F("???"));          break;
  }
  Serial.print (F(" watchpoint #")); Serial.print (hit.watchpt_id);
  Serial.print (F(" hit.  ("));     Serial.print (count);
  Serial.println (F(" Wp hit since last query)"));

  #if AVR8_CANARY_WATCH_IS_AVAIL
  if (wp_type == dbg_wpty_canary_auto  ||  wp_type == dbg_wpty_canary_fixed)
  {
    Serial.println (F("  Canary watchpoint hit: stray write into the free RAM"));
    #if AVR8_CANARY_CHUNK > 0
    Serial.println (F("  Note: AVR8_CANARY_CHUNK is > 0. So, PC and backtrace below were recorded several cycles AFTER that write."));
    Serial.println (F("        Address and values are correct, but the PC is probably not accurate!"));
    Serial.println (F("        You may now want to set a standard watchpoint to that address to find the exact PC and backtrace."));
    Serial.println (F("        Alternatively, you could set AVR8_CANARY_CHUNK=0. That would make your program run VERY slow."));
    #endif
  }
  #endif
  if (AVR8_WATCHPT_HIT_W_ADDR (wp_type))
  {
    Serial.print (F("  address 0x")); Serial.print (hit.watch_addr, HEX); Serial.print (F(", "));
  }
  else
    Serial.print (F("  "));
  Serial.print (hit.len); Serial.println (F(" byte(s)"));

  // Old --> new value:
  Serial.print (F("  value  "));
  for (uint8_t i = 0; i < hit.len; i++) {
    Serial.print (F(" 0x")); Serial.print (hit.old_value[i], HEX);
  }
  Serial.print (F(" ->"));
  for (uint8_t i = 0; i < hit.len; i++) {
    Serial.print (F(" 0x")); Serial.print (hit.new_value[i], HEX);
  }
  Serial.println ();
  // PC, SP
  Serial.print (F("  PC 0x"));  Serial.print (hit.pc, HEX);
  Serial.print (F("  SP 0x"));  Serial.print (hit.sp, HEX);
  if (hit.in_isr)
    Serial.print (F("  (changed by an interrupt handler)"));
  Serial.println ();

  Serial.print (F("  backtrace:"));
  for (uint8_t i = 0; i < hit.depth; i++) {
    Serial.print (F(" 0x")); Serial.print (hit.backtrace[i], HEX);
  }
  Serial.println ();
} // printHit
#endif


#if AVR8_STUB_SANITY_CHECK
// Run a quick sanity check, inform about the result.
// @param inf_always 0 ... Output only in case of problems or warnings
//                   >0 .. Always report the current status.
void check_avr8_stub_sanity (uint8_t inf_always)
{
  uint8_t n_bytes_left = dbg_test_check_stack_usage ();
  char    buf[80];
  if (! n_bytes_left)
    INFO_MSG ("avr8-stub's internal stack is FULL. Expect strange behavior! Please increase GDB_STACKSIZE.");
  else
  {
    if (n_bytes_left <= 4)
    {
      snprintf (buf, sizeof(buf), "Info: avr8-stub's internal stack is almost full: %d byte(s) left.\n", (int)n_bytes_left);
      INFO_MSG (buf);
      INFO_MSG ("You may want to increase GDB_STACKSIZE.");
    }
    else
    {
      if (inf_always)
      {
        snprintf (buf, sizeof(buf), "Info: %d byte(s) left in avr8-stub's internal stack. Good.\n", (int)n_bytes_left);
        INFO_MSG (buf);
      }
    }
  }
}  // check_avr8_stub_sanity
#endif  // AVR8_STUB_SANITY_CHECK


void setup (void)
{
  dbg_start ();  // Initialize the stub if __DEBUG__ is defined. Does not touch the UART, if AVR8_STANDALONE_WATCH is enabled.
# if AVR8_STANDALONE_WATCH
  Serial.begin (115200);
  Serial.println (F("avr8-stub stand-alone watchpoint example"));
  Serial.println (F("========================================"));
  Serial.println (F("Running in stand-alone debug mode."));
# else
#   ifdef __DEBUG__
      debug_message ("avr8-stub watchpoint example");
      debug_message ("============================");
#     if AVR8_LOCAL_WATCH_SUPPORT >= 3
         debug_message ("Local (simulated) hardware watchpoints and canary watchpoints are available.");
#     else
#        if AVR8_LOCAL_WATCH_SUPPORT >= 1
            debug_message ("Local (simulated) hardware watchpoints are available.");
#        else
            debug_message ("avr8-stub does not provide hardware watchpoints.");
#        endif
#     endif
#   else
      Serial.println (F("Running in normal (non-debug) mode."));
#   endif
# endif

  pinMode (LED_BUILTIN, OUTPUT);

  settings.mode = 3;            // Legitimate write - before the watchpoint is set
  setName ("Init");

# if (AVR8_LOCAL_WATCH_SUPPORT >= 2)  &&  (!defined (AVR8_DEMO_NO_SELF_WATCH))
  // Add a watchpoint for demo_vari, just to have more than one watchpoint and to
  // show the convenience function dbg_watch.
  uint8_t watchpt_id_demo1;
  if (watchpt_id_demo1 = dbg_watch (demo_vari))
  {
    char buf[100];
    snprintf (buf, sizeof(buf), "Local watchpoint for 'demo_vari' with ID %d added successfully.\n", (int)watchpt_id_demo1);
    INFO_MSG (buf);
  }
  else
    INFO_MSG ("dbg_watch(demo_vari) FAILED - check configuration, e.g.: AVR8_WATCH_MAXLEN < sizeof(long)?\n");

  // Add a watchpoint for the variable, that will be overwritten by the demo bug.
  uint8_t watchpt_id_mode;
  if (watchpt_id_mode = dbg_watch   ( settings.mode                      ))
  {   // expands to     debug_watch (&settings.mode, sizeof(settings.mode)
    char buf[100];
    snprintf (buf, sizeof(buf), "Local watchpoint for 'mode' with ID %d added successfully.\n", (int)watchpt_id_mode);
    INFO_MSG (buf);
  }
  else
    INFO_MSG ("dbg_watch(mode) FAILED - check configuration\n");
# endif

# if (AVR8_CANARY_WATCH_IS_AVAIL)
#   if (!defined (AVR8_DEMO_NO_SELF_WATCH))  ||  (! AVR8_STANDALONE_WATCH)
                                                 // GDB mode: We need a canary for the limit calculation.
      // Fill the free RAM between heap end and stack with canary values and watch it.
      uint16_t lo, hi;
      uint8_t  watchpt_id_canary = 0;       // Watchpoint ID of the canary watchpoint
      watchpt_id_canary = dbg_watch_canary (NULL, NULL);
      if (watchpt_id_canary && dbg_canary_status (0, &lo, &hi))
      {
        wildPtr = (volatile uint8_t*)(lo + (hi - lo) / 2);   // Somewhere in the middle
        char buf[50];
        INFO_MSG ("Canary watchpoint(area) with ID ");
        snprintf (buf, sizeof(buf), "%d, range: 0x%.4x .. 0x%.4x, ", watchpt_id_canary, lo, hi-1);
        INFO_MSG (buf);
        INFO_MSG ("added successfully.\n");
#       ifdef AVR8_DEMO_NO_SELF_WATCH
        // No self-watching requested, but we needed the canary watchpoint for the wild pointer / area calculation.
        // Remove it again now.
        if (dbg_unwatch_id (watchpt_id_canary))
          INFO_MSG ("(Temporary) Canary watchpoint removed successfully.\n");
        else
          INFO_MSG ("FAILED to remove temporary Canary watchpoint!\n");
#       endif
      }
      else
        INFO_MSG ("debug_watch_canary() FAILED - check configuration, e.g.: AVR8_MAX_WATCHES\n");
#   endif   // (!defined (AVR8_DEMO_NO_SELF_WATCH))  ||  (! AVR8_STANDALONE_WATCH)
#   if AVR8_HEAP_STACK_DEMO
#     ifdef AVR8_DEMO_NO_SELF_WATCH
#       warning Info: Not setting heap/stack growth watchpoints for AVR8_HEAP_STACK_DEMO, because you defined AVR8_DEMO_NO_SELF_WATCH. You may want to do that yourself, in GDB.
#     else
        // Report heap growth:
        uint8_t  watchpt_id_heap = 0;       // Watchpoint ID of the heap growth watchpoint.
        if (watchpt_id_heap = dbg_watch_heap_growth ())
        {
          char buf[100];
          snprintf (buf, sizeof(buf), "Heap growth watchpoint with ID %d added successfully.\n", watchpt_id_heap);
          INFO_MSG (buf);
        }
        else
          INFO_MSG ("dbg_watch_heap_growth() FAILED - check configuration, e.g.: AVR8_MAX_WATCHES\n");

        // Report stack growth:
        uint8_t  watchpt_id_stack = 0;       // Watchpoint ID of the stack growth watchpoint.
        if (watchpt_id_stack = dbg_watch_stack_growth ())
        {
          char buf[100];
          snprintf (buf, sizeof(buf), "Stack growth watchpoint with ID %d added successfully.\n", watchpt_id_stack);
          INFO_MSG (buf);
        }
        else
          INFO_MSG ("dbg_watch_stack_growth() FAILED - check configuration, e.g.: AVR8_MAX_WATCHES\n");
#     endif
#   endif  // AVR8_HEAP_STACK_DEMO
# endif  // AVR8_CANARY_WATCH_IS_AVAIL
} // setup



void loop (void)
{
  static uint8_t    user = 0;

# if AVR8_STUB_SANITY_CHECK
  check_avr8_stub_sanity (!(user % 12));// Stub sanity info every 12th loop or earlier if necessary.
# endif

  nextUser (user++);                    // Every 4th call corrupts settings.mode.
# if AVR8_CANARY_WATCH_IS_AVAIL
  wildWrite (user);                     // Every 10th call writes into the free RAM.
# endif
  if (user > 25  &&  (user & 0x0001))   // After the 25th, every other loop updates demo_vari.
    demo_vari++;
# if AVR8_HEAP_STACK_DEMO
  if (user % 7 == 6)                    // Every 7th call allocates 50 additional bytes of RAM.
  {
    INFO_MSG ("malloc (50) ... ");
    if (malloc (50))
      INFO_MSG ("ok\n");
    else
      INFO_MSG ("failed\n");
  }
# endif

# if AVR8_STANDALONE_WATCH
  debug_watch_hit_t hit;
  uint8_t           count = dbg_watch_get_hit (&hit);
  if (count) {                // Data modification detected!
    printHit (count, hit);    // Print details.
    settings.mode = 3;                 // Repair. Note: this write triggers the watchpoint ...
    (void)dbg_watch_get_hit (NULL);  // ... so, discard that (expected) hit.
  }
# endif

/*# ifdef AVR8_STUB_DEBUG   // Extra output for advanced users who need to debug the debugger (gdb stub) itself.
  extern uint8_t  G_Debug_INTxCount;  // How many times external INTx ISR was called
  extern uint16_t G_LastPC;           // Value of PC register in INTx ISR
  Serial.print (F("G_Debug_INTxCount=")); Serial.print (G_Debug_INTxCount); Serial.print (F("   G_LastPC=")); Serial.println (G_LastPC);
# endif */

  // Interrupts (millis, delay, Serial) keep working while a watchpoint is active,
  // but the program runs much slower than normal.
  digitalWrite (LED_BUILTIN, !digitalRead(LED_BUILTIN));
  delay (500);
} // loop
