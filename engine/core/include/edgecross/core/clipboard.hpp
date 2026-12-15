#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// The shared clipboard (issue #37, design decision D10): what was copied on one
// device is pasted on the other, once the cursor has moved there.
namespace edgecross::core {

// The formats that are shared. Everything else on a clipboard is ignored.
inline constexpr std::string_view text_mime_type = "text/plain;charset=utf-8";
inline constexpr std::string_view png_mime_type = "image/png";

// Content over this size is not shared.
inline constexpr std::size_t max_clipboard_bytes = 10 * 1024 * 1024;

struct ClipboardItem {
    std::string mime_type;  // text_mime_type or png_mime_type
    std::string data;       // UTF-8 text without a final zero, or a PNG file

    friend bool operator==(const ClipboardItem&, const ClipboardItem&) = default;
};

// What was copied, in each shared format the clipboard had, at most one item
// per format. Empty if it had none of them.
struct ClipboardContent {
    std::vector<ClipboardItem> items;

    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] bool empty() const noexcept { return items.empty(); }

    friend bool operator==(const ClipboardContent&, const ClipboardContent&) = default;
};

// What the clipboard of this device holds now.
struct ClipboardSnapshot {
    ClipboardContent content;
    // A password manager asked not to share it: on Windows the formats
    // ExcludeClipboardContentFromMonitorProcessing or CanIncludeInClipboardHistory
    // (with 0), on Linux x-kde-passwordManagerHint (with "secret"). Then
    // `content` is empty.
    bool sensitive = false;
    // The shared formats together exceed max_clipboard_bytes. Then `content` is
    // empty; implementations may stop reading as soon as they know.
    bool too_big = false;

    friend bool operator==(const ClipboardSnapshot&, const ClipboardSnapshot&) = default;
};

// The operating system's clipboard on this device. Called from one thread, the
// one that runs the link, unless reads_on_any_thread() says otherwise.
class Clipboard {
public:
    virtual ~Clipboard() = default;

    // Changes whenever another program puts something on the clipboard, and
    // stays the same after write(). Cheap: it is asked at every switch.
    [[nodiscard]] virtual std::uint64_t change_count() = 0;

    // What the clipboard holds now. May take a moment for large images; must
    // not wait longer than about a second for another program.
    [[nodiscard]] virtual ClipboardSnapshot read() = 0;
    // Whether read() may run on any thread, at the same time as the other
    // calls. Then it does not hold up the input on the thread of the link.
    [[nodiscard]] virtual bool reads_on_any_thread() const { return false; }

    // Replaces the clipboard with `content`, in every shared format it has
    // (and those the OS needs to paste it, such as CF_DIB for a PNG on Windows).
    // Does nothing for empty content. Must not throw: a clipboard that is busy
    // is no reason to stop sharing the keyboard and mouse.
    virtual void write(const ClipboardContent& content) = 0;
};

}  // namespace edgecross::core
