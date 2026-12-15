#pragma once

#include <cstdint>
#include <vector>

#include "edgecross/core/clipboard.hpp"

namespace edgecross::core::testing {

// A clipboard that a test copies to as the user would.
class FakeClipboard final : public Clipboard {
public:
    // Another program put this on the clipboard.
    void copy(ClipboardSnapshot snapshot) {
        now = std::move(snapshot);
        ++count;
    }
    void copy_text(const std::string& text) { copy({{{{std::string(text_mime_type), text}}}}); }

    std::uint64_t change_count() override { return count; }
    ClipboardSnapshot read() override {
        ++reads;
        return now;
    }
    void write(const ClipboardContent& content) override {
        writes.push_back(content);
        now = {content};
    }

    ClipboardSnapshot now;
    std::uint64_t count = 0;
    int reads = 0;
    std::vector<ClipboardContent> writes;
};

}  // namespace edgecross::core::testing
