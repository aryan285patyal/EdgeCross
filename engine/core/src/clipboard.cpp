#include "edgecross/core/clipboard.hpp"

namespace edgecross::core {

std::size_t ClipboardContent::size() const noexcept {
    std::size_t total = 0;
    for (const ClipboardItem& item : items) total += item.data.size();
    return total;
}

}  // namespace edgecross::core
