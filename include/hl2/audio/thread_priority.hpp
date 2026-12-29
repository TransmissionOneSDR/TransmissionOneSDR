#pragma once

// Linux: asks for a higher scheduling priority for the calling thread (what the multimedia scheduler does on Windows). A negative
// "nice" figure; granted directly if the system allows it, otherwise through RealtimeKit. False when neither would.
#ifdef __cplusplus
extern "C" {
#endif
int t1_raise_thread_priority(int nice);
#ifdef __cplusplus
}
#endif
