/* Linux: no multimedia class scheduler; these do nothing. */
#pragma once
#include "Windows.h"
typedef enum { AVRT_PRIORITY_LOW = -1, AVRT_PRIORITY_NORMAL, AVRT_PRIORITY_HIGH, AVRT_PRIORITY_CRITICAL } AVRT_PRIORITY;
/* WDSP's processing threads: the higher priority is asked for here; still NULL, as there is nothing to hand back. */
#include "../../../include/hl2/audio/thread_priority.hpp"
static inline HANDLE AvSetMmThreadCharacteristics(const char* task, DWORD* index) { (void)task; (void)index; t1_raise_thread_priority(-11); return NULL; }
static inline BOOL AvSetMmThreadPriority(HANDLE h, AVRT_PRIORITY p) { (void)h; (void)p; return TRUE; }
static inline BOOL AvRevertMmThreadCharacteristics(HANDLE h) { (void)h; return TRUE; }
