#pragma once

// SPDX-License-Identifier: MIT
// Needs SDRplay's headers (from their installed API).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <sdrplay_api.h>

#include <string>

namespace t1sdrplay {

struct Api {
    sdrplay_api_Open_t open = nullptr;
    sdrplay_api_Close_t close = nullptr;
    sdrplay_api_ApiVersion_t apiVersion = nullptr;
    sdrplay_api_LockDeviceApi_t lock = nullptr;
    sdrplay_api_UnlockDeviceApi_t unlock = nullptr;
    sdrplay_api_GetDevices_t getDevices = nullptr;
    sdrplay_api_SelectDevice_t selectDevice = nullptr;
    sdrplay_api_ReleaseDevice_t releaseDevice = nullptr;
    sdrplay_api_GetErrorString_t errorString = nullptr;
    sdrplay_api_GetDeviceParams_t getDeviceParams = nullptr;
    sdrplay_api_Init_t init = nullptr;
    sdrplay_api_Uninit_t uninit = nullptr;
    sdrplay_api_Update_t update = nullptr;

    /// Loads SDRplay's library from where their installer puts it.
    [[nodiscard]] static bool Load(Api* api, std::string* error);
};

} // namespace t1sdrplay
