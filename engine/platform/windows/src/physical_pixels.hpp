#pragma once

#include <windows.h>

namespace edgecross::platform {

// Low-level hooks report physical pixels, but the engine is not DPI-aware, so
// on a scaled display its cursor and monitor functions use scaled coordinates.
// This switches the thread to per-monitor awareness while it exists, so that
// all of them agree.
class PhysicalPixels {
public:
    PhysicalPixels() : previous_(SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) {}
    ~PhysicalPixels() {
        if (previous_ != nullptr) SetThreadDpiAwarenessContext(previous_);
    }
    PhysicalPixels(const PhysicalPixels&) = delete;
    PhysicalPixels& operator=(const PhysicalPixels&) = delete;

private:
    DPI_AWARENESS_CONTEXT previous_;
};

}  // namespace edgecross::platform
