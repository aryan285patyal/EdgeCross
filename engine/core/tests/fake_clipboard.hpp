#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "edgecross/core/clipboard.hpp"

namespace edgecross::core::testing {

// A clipboard that a test copies to as the user would.
class FakeClipboard final : public Clipboard {
public:
    // Another program put this on the clipboard.
    void copy(ClipboardSnapshot snapshot) {
        const std::lock_guard lock(mutex_);
        now = std::move(snapshot);
        ++count;
    }
    void copy_text(const std::string& text) { copy({{{{std::string(text_mime_type), text}}}}); }

    std::uint64_t change_count() override {
        const std::lock_guard lock(mutex_);
        return count;
    }
    ClipboardSnapshot read() override {
        before_read();
        const std::lock_guard lock(mutex_);
        ++reads;
        return now;
    }
    bool reads_on_any_thread() const override { return any_thread; }
    void write(const ClipboardContent& content) override {
        const std::lock_guard lock(mutex_);
        writes.push_back(content);
        now = {content};
    }

    // Set before use; the test reads the rest once nothing runs any more.
    bool any_thread = false;
    std::function<void()> before_read = [] {};
    ClipboardSnapshot now;
    std::uint64_t count = 0;
    int reads = 0;
    std::vector<ClipboardContent> writes;

private:
    std::mutex mutex_;
};

}  // namespace edgecross::core::testing
