// A pretend RSP1A behind the SDRplay API's functions, for the tests and the pretend helper.
#pragma once

#include "api.hpp"

struct Fake {
    static inline sdrplay_api_DevParamsT dev{};
    static inline sdrplay_api_RxChannelParamsT channel{};
    static inline sdrplay_api_DeviceParamsT params{};
    static inline sdrplay_api_CallbackFnsT callbacks{};
    static inline void* context = nullptr;

    static t1sdrplay::Api Make() {
        t1sdrplay::Api api;
        api.open = [] { return sdrplay_api_Success; };
        api.close = [] { return sdrplay_api_Success; };
        api.apiVersion = [](float* v) { *v = 3.15f; return sdrplay_api_Success; };
        api.lock = [] { return sdrplay_api_Success; };
        api.unlock = [] { return sdrplay_api_Success; };
        api.getDevices = [](sdrplay_api_DeviceT* d, unsigned int* n, unsigned int) {
            d[0].hwVer = SDRPLAY_RSP1A_ID;
            *n = 1;
            return sdrplay_api_Success;
        };
        api.selectDevice = [](sdrplay_api_DeviceT*) { return sdrplay_api_Success; };
        api.releaseDevice = [](sdrplay_api_DeviceT*) { return sdrplay_api_Success; };
        api.errorString = [](sdrplay_api_ErrT) { return "error"; };
        api.getDeviceParams = [](HANDLE, sdrplay_api_DeviceParamsT** p) {
            params.devParams = &dev;
            params.rxChannelA = &channel;
            *p = &params;
            return sdrplay_api_Success;
        };
        api.init = [](HANDLE, sdrplay_api_CallbackFnsT* fns, void* c) {
            callbacks = *fns;
            context = c;
            return sdrplay_api_Success;
        };
        api.uninit = [](HANDLE) { return sdrplay_api_Success; };
        api.update = [](HANDLE, sdrplay_api_TunerSelectT, sdrplay_api_ReasonForUpdateT, sdrplay_api_ReasonForUpdateExtension1T) { return sdrplay_api_Success; };
        return api;
    }
};
