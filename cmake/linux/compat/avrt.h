/* Linux: no multimedia class scheduler; these do nothing. */
#pragma once
#include "Windows.h"
typedef enum { AVRT_PRIORITY_LOW = -1, AVRT_PRIORITY_NORMAL, AVRT_PRIORITY_HIGH, AVRT_PRIORITY_CRITICAL } AVRT_PRIORITY;
static inline HANDLE AvSetMmThreadCharacteristics(const char* task, DWORD* index) { (void)task; (void)index; return NULL; }
static inline BOOL AvSetMmThreadPriority(HANDLE h, AVRT_PRIORITY p) { (void)h; (void)p; return TRUE; }
static inline BOOL AvRevertMmThreadCharacteristics(HANDLE h) { (void)h; return TRUE; }
