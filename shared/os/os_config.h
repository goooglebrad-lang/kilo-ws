#ifndef OS_CONFIG_H
#define OS_CONFIG_H

/*
 * Host-side OS configuration. These mirror the tunables a target FreeRTOSConfig.h
 * would carry (stack sizes, max tasks, tick rate). On the host they bound the
 * pthread-backed implementation so accidental misuse is still caught early.
 */

#define OS_CONFIG_TICK_RATE_HZ   1000u
#define OS_CONFIG_MAX_TASKS      64u
#define OS_CONFIG_MIN_STACK_WORDS 256u

#endif /* OS_CONFIG_H */
