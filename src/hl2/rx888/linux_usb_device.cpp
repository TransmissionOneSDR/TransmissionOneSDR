#include "hl2/rx888/usb_device.hpp"

// The Linux side of usb_device.hpp, through libusb (2026-12-29). Not yet tried against a real unit.
#include <libusb.h>

#include <algorithm>
#include <chrono>

namespace hl2::rx888 {

namespace {

constexpr int kReadsInFlight = 16;
constexpr int kReadBytes = 65536;   // a multiple of the 1024-byte bulk packet
constexpr unsigned kControlTimeoutMs = 2000;

libusb_context* Context(void* p) { return static_cast<libusb_context*>(p); }
libusb_device_handle* Handle(void* p) { return static_cast<libusb_device_handle*>(p); }

void SetError(std::string* error, const std::string& what, int code) {
    if (!error) return;
    *error = what + " (" + libusb_strerror(code) + ")";
    if (code == LIBUSB_ERROR_ACCESS) *error += ". Unplug it and plug it in again, so that the permission rule installed with the program applies";
}

// "bus-address", which names a plugged-in device until it is unplugged or restarts.
std::wstring PathOf(libusb_device* device) {
    return std::to_wstring(libusb_get_bus_number(device)) + L"-" + std::to_wstring(libusb_get_device_address(device));
}

struct Stream {
    UsbDevice::SampleCallback deliver;
    std::atomic<bool>* stop = nullptr;
    std::atomic<std::uint64_t>* errors = nullptr;
    // Atomic: a control transfer made on another thread may be the one that runs the callback.
    std::atomic<int> inFlight{0};
    std::atomic<bool> healthy{true};
};

void LIBUSB_CALL OnRead(libusb_transfer* transfer) {
    auto& stream = *static_cast<Stream*>(transfer->user_data);
    if (transfer->status == LIBUSB_TRANSFER_COMPLETED) {
        if (transfer->actual_length >= 2 && !stream.stop->load())
            stream.deliver(std::span<const std::int16_t>(reinterpret_cast<const std::int16_t*>(transfer->buffer), static_cast<std::size_t>(transfer->actual_length / 2)));
    } else if (!stream.stop->load() && transfer->status != LIBUSB_TRANSFER_CANCELLED) {
        ++*stream.errors;
        stream.healthy = false;   // a failed read means the stream is broken (device gone); end it rather than spin
    }
    if (stream.healthy && !stream.stop->load()) {
        if (libusb_submit_transfer(transfer) == 0) return;   // still in flight
        ++*stream.errors;
        stream.healthy = false;
    }
    --stream.inFlight;   // last: once none is left, the stream may be gone
}

} // namespace

UsbDevice::~UsbDevice() {
    Close();
}

bool UsbDevice::IsOpen() const { return _winusb != nullptr; }

std::vector<UsbDeviceInfo> UsbDevice::Enumerate() {
    std::vector<UsbDeviceInfo> found;
    libusb_context* context = nullptr;
    if (libusb_init(&context) != 0) return found;
    libusb_device** list = nullptr;
    const auto count = libusb_get_device_list(context, &list);
    for (long i = 0; i < static_cast<long>(count); ++i) {
        libusb_device_descriptor descriptor{};
        if (libusb_get_device_descriptor(list[i], &descriptor) != 0 || descriptor.idVendor != kVendorId) continue;
        if (descriptor.idProduct == kRunningProductId) found.push_back({PathOf(list[i]), kRunningProductId});
        else if (descriptor.idProduct == kBootloaderProductId) found.push_back({PathOf(list[i]), kBootloaderProductId});
    }
    if (list) libusb_free_device_list(list, 1);
    libusb_exit(context);
    // A running unit first, as on Windows: it needs no firmware sent to it.
    std::stable_sort(found.begin(), found.end(), [](const UsbDeviceInfo& a, const UsbDeviceInfo& b) {
        return a.productId == kRunningProductId && b.productId != kRunningProductId;
    });
    return found;
}

bool UsbDevice::Open(const UsbDeviceInfo& device, std::string* error) {
    Close();
    libusb_context* context = nullptr;
    if (const int code = libusb_init(&context); code != 0) {
        SetError(error, "USB could not be started", code);
        return false;
    }
    libusb_device** list = nullptr;
    const auto count = libusb_get_device_list(context, &list);
    libusb_device_handle* handle = nullptr;
    int code = LIBUSB_ERROR_NO_DEVICE;
    for (long i = 0; i < static_cast<long>(count); ++i) {
        if (PathOf(list[i]) != device.path) continue;
        code = libusb_open(list[i], &handle);
        break;
    }
    if (list) libusb_free_device_list(list, 1);
    if (code == 0) {
        libusb_set_auto_detach_kernel_driver(handle, 1);
        code = libusb_claim_interface(handle, 0);
    }
    if (code != 0) {
        SetError(error, "Could not open the RX-888 (is another program using it?)", code);
        if (handle) libusb_close(handle);
        libusb_exit(context);
        return false;
    }
    _file = context;
    _winusb = handle;
    return true;
}

void UsbDevice::Close() {
    StopStreaming();
    if (_winusb) {
        libusb_release_interface(Handle(_winusb), 0);
        libusb_close(Handle(_winusb));
    }
    if (_file) libusb_exit(Context(_file));
    _winusb = nullptr;
    _file = nullptr;
}

bool UsbDevice::Control(const ControlRequest& request, std::vector<std::uint8_t>* reply, std::string* error) {
    if (!_winusb) {
        if (error) *error = "The RX-888 is not open";
        return false;
    }
    const auto type = static_cast<std::uint8_t>(LIBUSB_REQUEST_TYPE_VENDOR | (request.deviceToHost ? LIBUSB_ENDPOINT_IN : LIBUSB_ENDPOINT_OUT));
    std::vector<std::uint8_t> buffer = request.deviceToHost ? std::vector<std::uint8_t>(request.inLength) : request.data;
    const int moved = libusb_control_transfer(Handle(_winusb), type, static_cast<std::uint8_t>(request.request), request.value, request.index, buffer.data(),
                                              static_cast<std::uint16_t>(buffer.size()), kControlTimeoutMs);
    if (moved < 0) {
        SetError(error, "A control transfer to the RX-888 failed", moved);
        return false;
    }
    if (request.deviceToHost && reply) reply->assign(buffer.begin(), buffer.begin() + moved);
    return true;
}

bool UsbDevice::UploadFirmware(const Fx3Image& image, std::string* error) {
    if (!_winusb) {
        if (error) *error = "The RX-888 is not open";
        return false;
    }
    for (const BootTransfer& t : BuildBootTransfers(image)) {
        std::vector<std::uint8_t> payload = t.data;
        const int moved = libusb_control_transfer(Handle(_winusb), LIBUSB_REQUEST_TYPE_VENDOR | LIBUSB_ENDPOINT_OUT, kBootloaderRequest, t.value, t.index,
                                                  payload.data(), static_cast<std::uint16_t>(payload.size()), kControlTimeoutMs);
        // The final transfer starts the program, so the chip may drop off the bus before answering: only earlier failures are errors.
        if (moved < 0 && !payload.empty()) {
            SetError(error, "The firmware upload to the RX-888 failed", moved);
            return false;
        }
    }
    return true;
}

bool UsbDevice::StartStreaming(SampleCallback onSamples, std::string* error) {
    if (!_winusb) {
        if (error) *error = "The RX-888 is not open";
        return false;
    }
    StopStreaming();
    _stop = false;
    _readErrors = 0;
    _thread = std::thread([this, cb = std::move(onSamples)]() mutable { StreamLoop(std::move(cb)); });
    return true;
}

void UsbDevice::StopStreaming() {
    _stop = true;
    if (_thread.joinable()) _thread.join();
}

void UsbDevice::StreamLoop(SampleCallback onSamples) {
    Stream stream{std::move(onSamples), &_stop, &_readErrors};
    std::vector<std::vector<std::uint8_t>> buffers(kReadsInFlight, std::vector<std::uint8_t>(kReadBytes));
    std::vector<libusb_transfer*> transfers;
    for (int i = 0; i < kReadsInFlight && stream.healthy; ++i) {
        libusb_transfer* transfer = libusb_alloc_transfer(0);
        if (!transfer) break;
        transfers.push_back(transfer);
        libusb_fill_bulk_transfer(transfer, Handle(_winusb), static_cast<unsigned char>(kStreamEndpoint), buffers[static_cast<std::size_t>(i)].data(), kReadBytes,
                                  OnRead, &stream, 0);
        ++stream.inFlight;
        if (libusb_submit_transfer(transfer) != 0) {
            --stream.inFlight;
            ++_readErrors;
            stream.healthy = false;
        }
    }
    const auto step = [this] {
        timeval wait{0, 200000};   // short, so that a stop request is noticed
        libusb_handle_events_timeout_completed(Context(_file), &wait, nullptr);
    };
    while (stream.healthy && stream.inFlight > 0 && !_stop.load()) step();
    for (libusb_transfer* transfer : transfers) libusb_cancel_transfer(transfer);
    // The buffers may only go once every read has come back. A device that never answers the cancel is given up on, and its
    // transfers are left allocated rather than freed under it.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (stream.inFlight > 0 && std::chrono::steady_clock::now() < deadline) step();
    if (stream.inFlight == 0)
        for (libusb_transfer* transfer : transfers) libusb_free_transfer(transfer);
    else
        (void)new std::vector<std::vector<std::uint8_t>>(std::move(buffers));   // kept for as long as the process
}

} // namespace hl2::rx888
