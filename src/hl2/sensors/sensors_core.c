/* SPDX-License-Identifier: GPL-2.0-or-later
   Runs rtl_433's signal detectors and device decoders on samples handed in by the application (the demodulator order follows
   rtl_433's r_flow.c / r_api.c, without its inputs, outputs or web server). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "baseband.h"
#include "compat_time.h"
#include "data.h"
#include "pulse_data.h"
#include "pulse_detect.h"
#include "pulse_detect_fsk.h"
#include "pulse_slicer.h"
#include "r_device.h"

#include "device_list.h"
#include "sensors_core.h"

#define SENSOR(name) extern r_device const name;
SENSOR_DEVICES
#undef SENSOR

#define SENSOR(name) &name,
static r_device const* const kDevices[] = {SENSOR_DEVICES};
#undef SENSOR

#define DEVICE_COUNT (sizeof kDevices / sizeof *kDevices)
#define BLOCK 65536
#define RATE 250000

struct sensors_core {
    sensors_reading reading;
    void* context;
    r_device* devices[DEVICE_COUNT];
    unsigned count;
    pulse_detect_t* detect;
    pulse_detect_fsk_t fsk;
    pulse_data_t pulses;
    pulse_data_t fskPulses;
    filter_state_t lowpass;
    demodfm_state_t fm;
    uint16_t magnitude[BLOCK];
    int16_t am[BLOCK];
    int16_t frequency[BLOCK];
    uint64_t position;
};

/* Two time helpers a couple of the decoders want (rtl_433 keeps them in a file of its own that states no licence). */
int gettimeofday(struct timeval *tv, void *unused)
{
    struct timespec now;
    (void)unused;
    timespec_get(&now, TIME_UTC);
    tv->tv_sec = (long)now.tv_sec;
    tv->tv_usec = (long)(now.tv_nsec / 1000);
    return 0;
}

int timeval_subtract(struct timeval *result, struct timeval const *x, struct timeval const *y)
{
    long long const difference = ((long long)x->tv_sec - y->tv_sec) * 1000000 + (x->tv_usec - y->tv_usec);
    result->tv_sec = (long)(difference / 1000000);
    result->tv_usec = (long)(difference % 1000000);
    return difference < 0;
}

static void Append(char* text, size_t size, char const* name, data_t const* d)
{
    size_t const used = strlen(text);
    char* at = text + used;
    size_t const room = size - used;
    char const* gap = used ? ", " : "";
    if (room < 2) return;
    if (d->type == DATA_INT) snprintf(at, room, "%s%s %d", gap, name, d->value.v_int);
    else if (d->type == DATA_DOUBLE) snprintf(at, room, "%s%s %g", gap, name, d->value.v_dbl);
    else if (d->type == DATA_STRING) snprintf(at, room, "%s%s %s", gap, name, (char const*)d->value.v_ptr);
}

static void Output(r_device* device, data_t* data)
{
    sensors_core* core = device->output_ctx;
    char model[96] = "", id[48] = "", values[512] = "";
    for (data_t* d = data; d; d = d->next) {
        if (!strcmp(d->key, "model")) Append(model, sizeof model, "", d);
        else if (!strcmp(d->key, "id")) Append(id, sizeof id, "", d);
        else if (strcmp(d->key, "mic") && strcmp(d->key, "time"))
            Append(values, sizeof values, d->pretty_key && *d->pretty_key ? d->pretty_key : d->key, d);
    }
    core->reading(core->context, model[0] ? model + 1 : device->name, id[0] ? id + 1 : "", values);
    data_free(data);
}

static void Quiet(r_device* device, int level, data_t* data)
{
    (void)device;
    (void)level;
    data_free(data);
}

sensors_core* sensors_create(sensors_reading reading, void* context)
{
    sensors_core* core = calloc(1, sizeof *core);
    if (!core) return NULL;
    core->reading = reading;
    core->context = context;
    baseband_init();
    baseband_low_pass_filter_reset(&core->lowpass);
    baseband_demod_FM_reset(&core->fm);
    pulse_detect_fsk_init(&core->fsk);
    core->detect = pulse_detect_create();
    pulse_detect_set_levels(core->detect, 1, 0.0f, -12.1442f, 9.0f, 0);
    for (size_t i = 0; i < DEVICE_COUNT; ++i) {
        r_device const* source = kDevices[i];
        r_device* device;
        if (source->disabled) continue;
        if (source->create_fn) {
            device = source->create_fn(NULL);
        }
        else {
            device = malloc(sizeof *device);
            if (device) *device = *source;
        }
        if (!device) continue;
        device->output_fn = Output;
        device->log_fn = Quiet;
        device->output_ctx = core;
        core->devices[core->count++] = device;
    }
    return core;
}

/* Lower priority numbers first; later ones only when nothing has matched. */
static void Decode(sensors_core* core, pulse_data_t const* pulses, int fsk)
{
    int events = 0;
    unsigned next = 0;
    for (unsigned priority = 0; !events && priority < 0xFFFFFFFFu; priority = next) {
        next = 0xFFFFFFFFu;
        for (unsigned i = 0; i < core->count; ++i) {
            r_device* d = core->devices[i];
            if (d->priority > priority && d->priority < next) next = d->priority;
            if (d->priority != priority) continue;
            if (fsk) {
                if (d->modulation == FSK_PULSE_PCM) events += pulse_slicer_pcm(pulses, d);
                else if (d->modulation == FSK_PULSE_PWM) events += pulse_slicer_pwm(pulses, d);
                else if (d->modulation == FSK_PULSE_MANCHESTER_ZEROBIT) events += pulse_slicer_manchester_zerobit(pulses, d);
                continue;
            }
            switch (d->modulation) {
            case OOK_PULSE_PCM: events += pulse_slicer_pcm(pulses, d); break;
            case OOK_PULSE_PPM: events += pulse_slicer_ppm(pulses, d); break;
            case OOK_PULSE_PWM: events += pulse_slicer_pwm(pulses, d); break;
            case OOK_PULSE_MANCHESTER_ZEROBIT: events += pulse_slicer_manchester_zerobit(pulses, d); break;
            case OOK_PULSE_PIWM_RAW: events += pulse_slicer_piwm_raw(pulses, d); break;
            case OOK_PULSE_PIWM_DC: events += pulse_slicer_piwm_dc(pulses, d); break;
            case OOK_PULSE_DMC: events += pulse_slicer_dmc(pulses, d); break;
            case OOK_PULSE_PWM_OSV1: events += pulse_slicer_osv1(pulses, d); break;
            case OOK_PULSE_NRZS: events += pulse_slicer_nrzs(pulses, d); break;
            case OOK_PULSE_RZI: events += pulse_slicer_rzi(pulses, d); break;
            default: break;
            }
        }
    }
}

void sensors_feed(sensors_core* core, int16_t const* iq, unsigned pairs)
{
    if (!pairs || pairs > BLOCK) return;
    magnitude_est_cs16(iq, core->magnitude, pairs);
    baseband_low_pass_filter(&core->lowpass, core->magnitude, core->am, pairs);
    baseband_demod_FM_cs16(&core->fm, iq, core->frequency, pairs, RATE, 0.1f);
    core->fskPulses.start_ago += pairs;
    for (;;) {
        pulse_detect_span_t span;
        int const event = pulse_detect_package(core->detect, core->am, core->frequency, (int)pairs, RATE, core->position, &core->pulses, &span);
        if (pulse_detect_fsk_package(&core->fsk, core->frequency, &span, event, &core->pulses, &core->fskPulses, FSK_PULSE_DETECTOR_MINMAX)) {
            pulse_detect_fsk_finalize(&core->fsk, &core->pulses, &core->fskPulses, FSK_PULSE_DETECTOR_MINMAX);
            pulse_detect_skip_package(core->detect);
            Decode(core, &core->fskPulses, 1);
            continue;
        }
        if (event == PULSE_DETECT_OOK) Decode(core, &core->pulses, 0);
        else if (event == PULSE_DETECT_END) break;
    }
    core->position += pairs;
}

void sensors_destroy(sensors_core* core)
{
    if (!core) return;
    for (unsigned i = 0; i < core->count; ++i) {
        free(core->devices[i]->decode_ctx);
        free(core->devices[i]);
    }
    pulse_detect_free(core->detect);
    free(core);
}
