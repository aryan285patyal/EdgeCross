#pragma once

namespace edgecross::app {

// While it exists, Ctrl+C and the OS's other ways to end the program only set
// requested(), so that a command can clean up. Create it before everything
// that needs cleaning up: when the console window is closed, Windows ends the
// process only after this object is destroyed. Only one can exist at a time.
class StopRequest {
public:
    StopRequest();
    ~StopRequest();
    StopRequest(const StopRequest&) = delete;
    StopRequest& operator=(const StopRequest&) = delete;

    [[nodiscard]] bool requested() const noexcept;
    void request() noexcept;  // thread-safe
};

}  // namespace edgecross::app
