/* The C side of the 433 MHz sensor decoder: rtl_433's detectors and device decoders, fed with samples from this program. */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct sensors_core sensors_core;
typedef void (*sensors_reading)(void* context, const char* model, const char* id, const char* values);
sensors_core* sensors_create(sensors_reading reading, void* context);
/* Interleaved I/Q, at most 65536 pairs at a time, 250 kS/s. */
void sensors_feed(sensors_core* core, const int16_t* iq, unsigned pairs);
void sensors_destroy(sensors_core* core);
#ifdef __cplusplus
}
#endif
