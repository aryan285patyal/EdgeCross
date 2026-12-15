#pragma once

#include <cstdint>
#include <memory>

#include "edgecross/core/clipboard.hpp"

namespace edgecross::platform {

// The Windows clipboard, for the shared clipboard (D10).
//
// Text is read from and written as CF_UNICODETEXT; it is shared with "\n" line
// ends. Images are read from the registered "PNG" format, or else converted
// from CF_DIBV5 or CF_DIB, and written as both "PNG" and CF_DIBV5 so that every
// program can paste them.
//
// The clipboard is opened on a thread of its own, whose hidden window owns
// what write() puts there. read() and write() wait for that thread for at most
// about a second, so a program that holds the clipboard open, or never hands
// over its data, cannot stall the caller for long.
class WindowsClipboard final : public core::Clipboard {
public:
    // Throws std::system_error if the window cannot be created.
    WindowsClipboard();
    ~WindowsClipboard() override;

    WindowsClipboard(const WindowsClipboard&) = delete;
    WindowsClipboard& operator=(const WindowsClipboard&) = delete;

    [[nodiscard]] std::uint64_t change_count() override;
    [[nodiscard]] core::ClipboardSnapshot read() override;
    // Every call hands its clipboard work to the thread of the window.
    [[nodiscard]] bool reads_on_any_thread() const override { return true; }
    void write(const core::ClipboardContent& content) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace edgecross::platform
