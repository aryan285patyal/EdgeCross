#include "stop_request.hpp"

#include <atomic>

#ifdef _WIN32
#include <windows.h>
#else
#include <signal.h>

#include <initializer_list>
#endif

namespace edgecross::app {

namespace {

std::atomic<bool> stop_requested{false};
static_assert(std::atomic<bool>::is_always_lock_free);  // safe in a signal handler

#ifdef _WIN32

std::atomic<bool> cleaned_up{false};

BOOL WINAPI on_console_event(DWORD event) {
    stop_requested.store(true);
    // On close, logoff or shutdown Windows ends the process as soon as this
    // returns, so wait (Windows allows about 5 s) for the cleanup: the cursor
    // is hidden session-wide while in remote mode.
    if (event == CTRL_CLOSE_EVENT || event == CTRL_LOGOFF_EVENT || event == CTRL_SHUTDOWN_EVENT) {
        for (int waited = 0; !cleaned_up.load() && waited < 4000; waited += 10) Sleep(10);
    }
    return TRUE;
}

void install() { SetConsoleCtrlHandler(&on_console_event, TRUE); }
void uninstall() {
    cleaned_up.store(true);
    SetConsoleCtrlHandler(&on_console_event, FALSE);
}

#else

void on_signal(int) { stop_requested.store(true); }

void set_handler(void (*handler)(int)) {
    for (const int signal : {SIGINT, SIGTERM, SIGHUP}) {
        struct sigaction current {};
        sigaction(signal, nullptr, &current);
        if (current.sa_handler == SIG_IGN) continue;  // started with nohup, for example
        struct sigaction action {};
        action.sa_handler = handler;
        sigemptyset(&action.sa_mask);
        sigaction(signal, &action, nullptr);
    }
}

void install() { set_handler(&on_signal); }
void uninstall() { set_handler(SIG_DFL); }

#endif

}  // namespace

StopRequest::StopRequest() { install(); }
StopRequest::~StopRequest() { uninstall(); }
bool StopRequest::requested() const noexcept { return stop_requested.load(); }
void StopRequest::request() noexcept { stop_requested.store(true); }

}  // namespace edgecross::app
