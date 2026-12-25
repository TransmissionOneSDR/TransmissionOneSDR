#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

// The app's side of a receiver helper program (sdrplay_helper/, usb_helpers/): starts it, sends it text commands on its standard
// input and reads binary messages from its standard output (sdrplay_helper/protocol.hpp).
namespace hl2::helper {

/// `<folder>\<exe>` under the running program's own folder.
[[nodiscard]] std::wstring PathBesideProgram(const wchar_t* folder, const wchar_t* exe);

class Client {
public:
    struct Options {
        std::wstring helperPath;
        std::wstring arguments;    // each one preceded by a space
        std::string name;          // as the user knows the receiver, for messages
        std::string advice;        // added to "did not answer"
    };
    /// Called from the reading thread with the payload of one sample message. `floats`: 32-bit values, otherwise 16-bit.
    using Block = std::function<void(bool floats, const std::vector<char>& payload)>;

    explicit Client(Options options);
    ~Client();
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    [[nodiscard]] bool IsOpen() const;
    /// Starts the helper and waits until it has the receiver open. `details`: anything it said after the protocol version.
    [[nodiscard]] bool Open(std::string* error, std::string* details = nullptr);
    [[nodiscard]] bool Start(const std::string& command, Block block, std::string* error);
    void Stop();   // no more blocks once this returns
    void Send(const std::string& command);
    /// The wide view frames (protocol Type::Wide), from the reading thread. Set before Start.
    void OnWide(std::function<void(const std::vector<char>&)> callback);
    /// Set before Start; called from the reading thread.
    void OnOverloadChanged(std::function<void(bool)> callback);
    void Close();

private:
    struct Impl;
    std::unique_ptr<Impl> _impl;
};

} // namespace hl2::helper
