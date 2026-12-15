#include "edgecross/core/clipboard_sync.hpp"

#include <algorithm>
#include <chrono>
#include <string>
#include <utility>

namespace edgecross::core {

namespace {

bool is_shared(std::string_view mime_type) { return mime_type == text_mime_type || mime_type == png_mime_type; }

}  // namespace

void ClipboardSync::set_clipboard(Clipboard* clipboard) {
    reading_ = {};  // waits for a read of the old one
    clipboard_ = clipboard;
}

void ClipboardSync::on_connected() {
    reading_outdated_ = true;
    handled_count_.reset();
    exchanged_.reset();
}

void ClipboardSync::send_if_changed(DeviceLink& link) {
    if (!enabled_ || clipboard_ == nullptr || !link.ready() || reading_.valid()) return;
    const std::uint64_t count = clipboard_->change_count();
    if (count == handled_count_) return;
    if (clipboard_->reads_on_any_thread()) {
        reading_count_ = count;
        reading_outdated_ = false;
        reading_ = std::async(std::launch::async, [clipboard = clipboard_] { return clipboard->read(); });
        return;
    }
    send(link, count, clipboard_->read());
}

void ClipboardSync::poll(DeviceLink& link) {
    if (!reading_.valid() || reading_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    ClipboardSnapshot snapshot = reading_.get();
    if (!reading_outdated_ && enabled_ && link.ready()) send(link, reading_count_, std::move(snapshot));
}

void ClipboardSync::send(DeviceLink& link, std::uint64_t count, ClipboardSnapshot snapshot) {
    if (snapshot.too_big) {
        if (count != too_big_count_) {
            notice_({"Clipboard not shared", "What was copied is larger than " +
                                                 std::to_string(max_clipboard_bytes / (1024 * 1024)) +
                                                 " MB, so the other device keeps its own clipboard."});
        }
        too_big_count_ = count;
    } else if (!snapshot.sensitive && !snapshot.content.empty() && snapshot.content != exchanged_) {
        // Not sent: try again at the next switch.
        if (!link.send_clipboard(snapshot.content)) return;
        exchanged_ = std::move(snapshot.content);
    }
    handled_count_ = count;
}

void ClipboardSync::receive(const v1::Clipboard& message) {
    if (!enabled_ || clipboard_ == nullptr) return;
    ClipboardContent content;
    for (const v1::ClipboardItem& item : message.items()) {
        if (!is_shared(item.mime_type())) continue;  // from a newer version
        const bool seen = std::any_of(content.items.begin(), content.items.end(),
                                      [&](const ClipboardItem& other) { return other.mime_type == item.mime_type(); });
        if (!seen) content.items.push_back({item.mime_type(), item.data()});
    }
    if (content.empty() || content.size() > max_clipboard_bytes) return;
    // An older copy from here, still being read, must not overwrite this on the other device.
    reading_outdated_ = true;
    clipboard_->write(content);
    handled_count_ = clipboard_->change_count();
    exchanged_ = std::move(content);
}

}  // namespace edgecross::core
