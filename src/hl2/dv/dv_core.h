/* The C side of the DMR / D-STAR decoder. dsd keeps its state in globals, so only one dv_run can be active at a time. */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
typedef enum { DV_DMR = 0, DV_DSTAR = 1 } dv_mode;
typedef struct {
    void* context;
    int (*next_sample)(void* context, short* sample);                 /* one 48 kHz discriminator sample; 0 ends dv_run */
    void (*audio)(void* context, const short* data, int count); /* decoded voice, 48 kHz */
    void (*sync)(void* context, int syncType);                 /* dsd's sync number, or -1 while searching */
} dv_callbacks;
void dv_run(dv_mode mode, int inverted, const dv_callbacks* callbacks);
#ifdef __cplusplus
}
#endif
