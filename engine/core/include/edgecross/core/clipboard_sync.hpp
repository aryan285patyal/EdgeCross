#pragma once

#include <cstdint>
#include <optional>
#include <utility>

#include "edgecross/core/clipboard.hpp"
#include "edgecross/core/monitor_watch.hpp"
#include "edgecross/core/peer_link.hpp"

namespace edgecross::core {

// Moves the clipboard with the cursor (D10): when the cursor leaves this
// device, the other one gets what was copied here, if it changed since the
// devices last exchanged it. Never logs what is on the clipboard (D26).
//
// Call everything from the thread that runs the link.
class ClipboardSync {
public:
    explicit ClipboardSync(NoticeReport notice = [](const Notice&) {}) : notice_(std::move(notice)) {}

    // The clipboard of this device; null shares nothing.
    void set_clipboard(Clipboard* clipboard) { clipboard_ = clipboard; }
    // Off: nothing is sent, and what arrives is ignored.
    void set_enabled(bool enabled) { enabled_ = enabled; }

    // A new connection: the other device may hold anything now.
    void on_connected();
    // The cursor leaves this device for the other one.
    void send_if_changed(DeviceLink& link);
    // The other device's clipboard arrived.
    void receive(const v1::Clipboard& message);

private:
    Clipboard* clipboard_ = nullptr;
    bool enabled_ = true;
    NoticeReport notice_;
    // The change count when the clipboard was last read or written here.
    std::optional<std::uint64_t> handled_count_;
    // What the devices last exchanged, so that it is not sent straight back.
    std::optional<ClipboardContent> exchanged_;
};

}  // namespace edgecross::core
