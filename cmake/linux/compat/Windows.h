/* Linux stand-in for the few Windows calls WDSP and radae_micdsp make, built on POSIX threads.
 * Only what those sources use is here; it is not a general Windows layer. */
#pragma once
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "t1_msvc_words.h"
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#define _stricmp strcasecmp
#if defined(__SSE2__)
#include <pmmintrin.h>
#include <xmmintrin.h>
#endif
#include <stdlib.h>
#include <time.h>

typedef void* HANDLE;
typedef uint32_t DWORD;
typedef int32_t LONG;        /* 32 bits, as on Windows */
typedef int BOOL;
typedef unsigned int UINT;
typedef void* LPVOID;
typedef union { long long QuadPart; } LARGE_INTEGER;

#define TRUE 1
#define FALSE 0
#define WINAPI
#define TEXT(s) s
#define INFINITE 0xFFFFFFFFu
#define WAIT_OBJECT_0 0u
#define WAIT_TIMEOUT 258u
#define WAIT_FAILED 0xFFFFFFFFu

#ifndef __cplusplus
typedef unsigned char byte;
#define dprintf wdsp_dprintf   /* WDSP has its own, and the C library has another of that name */
#ifndef min
#define min(a, b) (((a) < (b)) ? (a) : (b))
#endif
#ifndef max
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ---- critical sections (recursive, as on Windows) ---- */
typedef struct { pthread_mutex_t mutex; } CRITICAL_SECTION, *LPCRITICAL_SECTION;

static inline void InitializeCriticalSection(CRITICAL_SECTION* cs)
{
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&cs->mutex, &a);
    pthread_mutexattr_destroy(&a);
}
static inline BOOL InitializeCriticalSectionAndSpinCount(CRITICAL_SECTION* cs, DWORD spin)
{
    (void)spin;
    InitializeCriticalSection(cs);
    return TRUE;
}
static inline void EnterCriticalSection(CRITICAL_SECTION* cs) { pthread_mutex_lock(&cs->mutex); }
static inline void LeaveCriticalSection(CRITICAL_SECTION* cs) { pthread_mutex_unlock(&cs->mutex); }
static inline void DeleteCriticalSection(CRITICAL_SECTION* cs) { pthread_mutex_destroy(&cs->mutex); }

/* ---- interlocked operations (all return what Windows returns; any integer width) ---- */
#define InterlockedIncrement(p) __atomic_add_fetch((p), 1, __ATOMIC_SEQ_CST)
#define InterlockedDecrement(p) __atomic_sub_fetch((p), 1, __ATOMIC_SEQ_CST)
#define InterlockedExchange(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedAnd(p, v) __atomic_fetch_and((p), (v), __ATOMIC_SEQ_CST)
#define _InterlockedExchange InterlockedExchange
#define _InterlockedAnd InterlockedAnd
#define InterlockedBitTestAndSet(p, bit) ((unsigned char)((__atomic_fetch_or((p), 1 << (bit), __ATOMIC_SEQ_CST) >> (bit)) & 1))
#define InterlockedBitTestAndReset(p, bit) ((unsigned char)((__atomic_fetch_and((p), ~(1 << (bit)), __ATOMIC_SEQ_CST) >> (bit)) & 1))

/* ---- events and semaphores ----
 * One process-wide mutex covers every object, so waiting for any of several is straightforward. It is defined weak so
 * that all translation units share a single copy. */
typedef struct {
    pthread_cond_t cond;
    long count, maximum;     /* a semaphore's count; an event is 0 or 1 */
    int is_event, manual_reset;
} t1_object;

__attribute__((weak)) pthread_mutex_t t1_object_mutex = PTHREAD_MUTEX_INITIALIZER;
__attribute__((weak)) pthread_cond_t t1_any_cond = PTHREAD_COND_INITIALIZER;

static inline t1_object* t1_new_object(long count, long maximum, int is_event, int manual_reset)
{
    t1_object* o = (t1_object*)calloc(1, sizeof(t1_object));
    pthread_condattr_t a;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(&o->cond, &a);
    pthread_condattr_destroy(&a);
    o->count = count;
    o->maximum = maximum;
    o->is_event = is_event;
    o->manual_reset = manual_reset;
    return o;
}
#define CreateSemaphore(attr, initial, maximum, name) ((HANDLE)t1_new_object((initial), (maximum), 0, 0))
#define CreateSemaphoreW CreateSemaphore
#define CreateEvent(attr, manual, initial, name) ((HANDLE)t1_new_object((initial) ? 1 : 0, 1, 1, (manual)))

static inline void t1_signal(t1_object* o)
{
    pthread_cond_broadcast(&o->cond);
    pthread_cond_broadcast(&t1_any_cond);
}
static inline BOOL ReleaseSemaphore(HANDLE h, LONG n, LONG* previous)
{
    t1_object* o = (t1_object*)h;
    BOOL ok = FALSE;
    pthread_mutex_lock(&t1_object_mutex);
    if (previous) *previous = o->count;
    if (o->count + n <= o->maximum) {
        o->count += n;
        t1_signal(o);
        ok = TRUE;
    }
    pthread_mutex_unlock(&t1_object_mutex);
    return ok;
}
static inline BOOL SetEvent(HANDLE h)
{
    t1_object* o = (t1_object*)h;
    pthread_mutex_lock(&t1_object_mutex);
    o->count = 1;
    t1_signal(o);
    pthread_mutex_unlock(&t1_object_mutex);
    return TRUE;
}
static inline BOOL ResetEvent(HANDLE h)
{
    pthread_mutex_lock(&t1_object_mutex);
    ((t1_object*)h)->count = 0;
    pthread_mutex_unlock(&t1_object_mutex);
    return TRUE;
}
static inline void t1_consume(t1_object* o)
{
    if (!o->is_event || !o->manual_reset) o->count--;
}
static inline struct timespec t1_deadline(DWORD ms)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    t.tv_sec += ms / 1000;
    t.tv_nsec += (long)(ms % 1000) * 1000000L;
    if (t.tv_nsec >= 1000000000L) {
        t.tv_sec++;
        t.tv_nsec -= 1000000000L;
    }
    return t;
}
static inline DWORD WaitForSingleObject(HANDLE h, DWORD ms)
{
    t1_object* o = (t1_object*)h;
    struct timespec until = t1_deadline(ms == INFINITE ? 0 : ms);
    DWORD result = WAIT_OBJECT_0;
    pthread_mutex_lock(&t1_object_mutex);
    while (o->count <= 0) {
        if (ms == INFINITE) pthread_cond_wait(&o->cond, &t1_object_mutex);
        else if (ms == 0 || pthread_cond_timedwait(&o->cond, &t1_object_mutex, &until) != 0) break;
    }
    if (o->count > 0) t1_consume(o);
    else result = WAIT_TIMEOUT;
    pthread_mutex_unlock(&t1_object_mutex);
    return result;
}
/* wait-for-any only, without a time limit: the one way WDSP calls it */
static inline DWORD WaitForMultipleObjects(DWORD n, const HANDLE* handles, BOOL wait_all, DWORD ms)
{
    DWORD i;
    if (wait_all || ms != INFINITE) return WAIT_FAILED;
    pthread_mutex_lock(&t1_object_mutex);
    for (;;) {
        for (i = 0; i < n; i++) {
            t1_object* o = (t1_object*)handles[i];
            if (o->count > 0) {
                t1_consume(o);
                pthread_mutex_unlock(&t1_object_mutex);
                return WAIT_OBJECT_0 + i;
            }
        }
        pthread_cond_wait(&t1_any_cond, &t1_object_mutex);
    }
}
static inline BOOL CloseHandle(HANDLE h)
{
    t1_object* o = (t1_object*)h;
    if (!o) return FALSE;
    pthread_cond_destroy(&o->cond);
    free(o);
    return TRUE;
}

/* ---- threads ---- */
typedef struct {
    void (*plain)(void*);
    DWORD (*pool)(LPVOID);
    void* arg;
} t1_start;

static inline void* t1_thread_main(void* p)
{
    t1_start s = *(t1_start*)p;
    free(p);
    if (s.plain) s.plain(s.arg);
    else s.pool(s.arg);
    return NULL;
}
static inline uintptr_t t1_spawn(void (*plain)(void*), DWORD (*pool)(LPVOID), void* arg)
{
    pthread_t thread;
    pthread_attr_t a;
    t1_start* s = (t1_start*)malloc(sizeof(t1_start));
    int failed;
    s->plain = plain;
    s->pool = pool;
    s->arg = arg;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    failed = pthread_create(&thread, &a, t1_thread_main, s);
    pthread_attr_destroy(&a);
    if (failed) {
        free(s);
        return (uintptr_t)-1;
    }
    return (uintptr_t)thread;
}
#define _beginthread(fn, stack, arg) t1_spawn((void (*)(void*))(fn), NULL, (arg))
#define _endthread() pthread_exit(NULL)
/* a new thread for each item (Windows would use its pool) */
#define QueueUserWorkItem(fn, ctx, flags) (t1_spawn(NULL, (DWORD (*)(LPVOID))(fn), (ctx)) != (uintptr_t)-1)

/* thread priorities are not set on Linux yet */
#define THREAD_PRIORITY_HIGHEST 2
#define THREAD_PRIORITY_TIME_CRITICAL 15
static inline HANDLE GetCurrentThread(void) { return NULL; }
static inline BOOL SetThreadPriority(HANDLE thread, int priority) { (void)thread; (void)priority; return TRUE; }

static inline void Sleep(DWORD ms)
{
    struct timespec t = { (time_t)(ms / 1000), (long)(ms % 1000) * 1000000L };
    if (ms == 0) sched_yield();
    else nanosleep(&t, NULL);
}

/* ---- console (WDSP shows its FFT planning in one on Windows; on Linux it goes to the normal output) ---- */
static inline BOOL AllocConsole(void) { return TRUE; }
static inline BOOL FreeConsole(void) { return TRUE; }
#define freopen_s(stream, path, mode, old) ((void)(stream), 0)

/* ---- timing and memory ---- */
static inline void OutputDebugStringA(const char* text) { fputs(text, stderr); }
static inline BOOL QueryPerformanceFrequency(LARGE_INTEGER* f) { f->QuadPart = 1000000000LL; return TRUE; }
static inline BOOL QueryPerformanceCounter(LARGE_INTEGER* c)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    c->QuadPart = (long long)t.tv_sec * 1000000000LL + t.tv_nsec;
    return TRUE;
}
static inline void* _aligned_malloc(size_t size, size_t alignment)
{
    void* p = NULL;
    if (alignment < sizeof(void*)) alignment = sizeof(void*);
    return posix_memalign(&p, alignment, size) == 0 ? p : NULL;
}
static inline void _aligned_free(void* p) { free(p); }

#ifdef __cplusplus
}
#endif
