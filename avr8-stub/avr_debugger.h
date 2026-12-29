#include "avr8-stub.h"
#include <avr/interrupt.h>

#ifndef AVR_DEBUGGER_H_
#define AVR_DEBUGGER_H_


#ifdef __cplusplus
extern "C" {
#endif

#if defined(PLATFORMIO) && defined(__PLATFORMIO_BUILD_DEBUG__)
    #ifndef __DEBUG__
        #define __DEBUG__
    #endif
#endif

#if defined(__DEBUG__)
    #define DBG_EXEC(x) x
#else
    #define DBG_EXEC(x)
#endif

#define dbg_breakpoint() { \
    DBG_EXEC(breakpoint()); \
    }

#define dbg_init()       { \
    DBG_EXEC(debug_init()); \
    }

#define dbg_message(x) { \
    DBG_EXEC(debug_message(x)); \
    }

#define dbg_start()      { \
    DBG_EXEC(debug_init()); \
    DBG_EXEC(sei()); \
    DBG_EXEC(breakpoint()); \
    }


/* Convenience function: Set a write watchpoint on a variable, same as "watch var" in GDB.
 * var - the variable (lvalue) to watch; its address and size are passed
 *       to debug_watch().
 * Returns: Watchpoint ID > 0 if the watchpoint was set (or an existing watchpoint
 *            on the same address was updated);
 *          0 if no free watchpoint slot is available, the parameters are invalid,
 *            debug_init() was not called or watchpoints are not supported
 *            in the current mode.
 */
#if defined(__DEBUG__)  &&  AVR8_LOCAL_WATCH_SUPPORT >= 2
#   define dbg_watch(var)       debug_watch(&(var), sizeof(var))
#else
#   define dbg_watch(var)       0
#endif

/* Convenience function: Remove the watchpoint set by dbg_watch(var).
 * var - the variable whose watchpoint should be removed.
 * Returns: 1 if a watchpoint on this address was found and removed
 *          0 if no such watchpoint existed, debug_init() was not called
 *            or watchpoints are not supported in the current mode.
 */
#if defined(__DEBUG__)  &&  AVR8_LOCAL_WATCH_SUPPORT >= 2
#  define dbg_unwatch(var)      debug_unwatch(&(var))
#else
#  define dbg_unwatch(var)      0
#endif


/* More convenience functions.
 * See avr8-stub.h for details:
 * Each dbg_xxx function here has its debug_xxx counterpart there.
 */
#define dbg_message2(a,b)              DBG_EXEC(debug_message2(a,b))
#define dbg_message_len(a,b,c)         DBG_EXEC(debug_message_len(a,b,c))

#if defined(__DEBUG__)
#  define dbg_unwatch_id(a)            debug_unwatch_id(a)
#  define dbg_watch_canary(a,b)        debug_watch_canary(a,b)
#  define dbg_watch_canary_fixed(a,b)  debug_watch_canary_fixed(a,b)
#  define dbg_watch_heap_growth()      debug_watch_heap_growth()
#  define dbg_watch_stack_growth()     debug_watch_stack_growth()
#  define dbg_unwatch_canary()         debug_unwatch_canary()
#  define dbg_canary_status(a,b,c)     debug_canary_status(a,b,c)
#  define dbg_watch_get_hit(a)         debug_watch_get_hit(a)
#  define dbg_test_check_stack_usage() debug_test_check_stack_usage()
#else
#  define dbg_unwatch_id(a)            0
#  define dbg_watch_canary(a,b)        0
#  define dbg_watch_canary_fixed(a,b)  0
#  define dbg_watch_heap_growth()      0
#  define dbg_watch_stack_growth()     0
#  define dbg_unwatch_canary()         0
#  define dbg_canary_status(a,b,c)     0
#  define dbg_watch_get_hit(a)         0
#  define dbg_test_check_stack_usage() 255
#endif


#ifdef __cplusplus
}
#endif


#endif /* AVR_DEBUGGER_H_ */
