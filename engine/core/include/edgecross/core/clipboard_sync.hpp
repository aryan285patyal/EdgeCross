#pragma once

#include <cstdint>
#include <future>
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
    void set_clipboard(Clipboard* clipboard);
    // Off: nothing is sent, and what arrives is ignored.
    void set_enabled(bool enabled) { enabled_ = enabled; }

    // A new connection: the other device may hold anything now.
    void on_connected();
    // The cursor leaves this device for the other one. A clipboard that can be
    // read on any thread is read on another one, and poll() sends it.
    void send_if_changed(DeviceLink& link);
    // Sends what the other thread read, once it is done. Call often.
    void poll(DeviceLink& link);
    // The other device's clipboard arrived.
    void receive(const v1::Clipboard& message);

private:
    void send(DeviceLink& link, std::uint64_t count, ClipboardSnapshot snapshot);

    Clipboard* clipboard_ = nullptr;
    bool enabled_ = true;
    NoticeReport notice_;
    // The change count when the clipboard was last sent, written or found not
    // worth sending.
    std::optional<std::uint64_t> handled_count_;
    // The copy that was too large, so that it is told about only once.
    std::optional<std::uint64_t> too_big_count_;
    // What the devices last exchanged, so that it is not sent straight back.
    std::optional<ClipboardContent> exchanged_;
    // A read on another thread, the change count when it started, and whether
    // its result is out of date already. Waiting for it would hold up the input.
    std::future<ClipboardSnapshot> reading_;
    std::uint64_t reading_count_ = 0;
    bool reading_outdated_ = false;
};

}  // namespace edgecross::core
