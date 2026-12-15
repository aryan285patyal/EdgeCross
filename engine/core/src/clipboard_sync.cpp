#include "edgecross/core/clipboard_sync.hpp"

#include <algorithm>
#include <utility>

namespace edgecross::core {

namespace {

bool is_shared(std::string_view mime_type) { return mime_type == text_mime_type || mime_type == png_mime_type; }

}  // namespace

void ClipboardSync::on_connected() {
    handled_count_.reset();
    exchanged_.reset();
}

void ClipboardSync::send_if_changed(DeviceLink& link) {
    if (!enabled_ || clipboard_ == nullptr || !link.ready()) return;
    const std::uint64_t count = clipboard_->change_count();
    if (count == handled_count_) return;
    handled_count_ = count;

    ClipboardSnapshot snapshot = clipboard_->read();
    if (snapshot.too_big) {
        // Once for each copy: the same copy is not read again.
        notice_({"Clipboard not shared",
                 "What was copied is larger than 10 MB, so the other device keeps its own clipboard."});
        return;
    }
    if (snapshot.sensitive || snapshot.content.empty() || snapshot.content == exchanged_) return;
    if (link.send_clipboard(snapshot.content)) exchanged_ = std::move(snapshot.content);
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
    clipboard_->write(content);
    handled_count_ = clipboard_->change_count();
    exchanged_ = std::move(content);
}

}  // namespace edgecross::core
