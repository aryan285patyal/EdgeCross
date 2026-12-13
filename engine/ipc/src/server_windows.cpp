// Windows transport: a byte-mode named pipe.
//
// Security:
//  - PIPE_REJECT_REMOTE_CLIENTS: clients on other machines (over SMB) are refused.
//  - The DACL grants access only to the current user and SYSTEM.
//  - FILE_FLAG_FIRST_PIPE_INSTANCE: a second engine cannot take over the name.
#include "edgecross/ipc/server.hpp"

#include <windows.h>
#include <sddl.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "client_threads.hpp"
#include "edgecross/core/ipc_session.hpp"

namespace edgecross::ipc {

namespace {

constexpr DWORD buffer_size = 64 * 1024;

[[noreturn]] void throw_last_error(const char* what) {
    throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), what);
}

std::wstring to_wide(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(),
                                         static_cast<int>(utf8.size()), nullptr, 0);
    if (size <= 0) throw_last_error("MultiByteToWideChar");
    std::wstring wide(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(),
                        static_cast<int>(utf8.size()), wide.data(), size);
    return wide;
}

// Owns a Win32 HANDLE.
class Handle {
public:
    Handle() = default;
    explicit Handle(HANDLE h) : h_(h) {}
    ~Handle() { reset(); }
    Handle(Handle&& other) noexcept : h_(std::exchange(other.h_, nullptr)) {}
    Handle& operator=(Handle&& other) noexcept {
        if (this != &other) {
            reset();
            h_ = std::exchange(other.h_, nullptr);
        }
        return *this;
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;

    [[nodiscard]] HANDLE get() const noexcept { return h_; }
    [[nodiscard]] bool valid() const noexcept { return h_ != nullptr && h_ != INVALID_HANDLE_VALUE; }
    void reset() noexcept {
        if (valid()) CloseHandle(h_);
        h_ = nullptr;
    }

private:
    HANDLE h_ = nullptr;
};

Handle make_event(bool manual_reset) {
    Handle event(CreateEventW(nullptr, manual_reset ? TRUE : FALSE, FALSE, nullptr));
    if (!event.valid()) throw_last_error("CreateEventW");
    return event;
}

// Security descriptor that grants access only to the current user and SYSTEM.
class CurrentUserPipeSecurity {
public:
    CurrentUserPipeSecurity() {
        HANDLE raw_token = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw_token)) {
            throw_last_error("OpenProcessToken");
        }
        Handle token(raw_token);

        DWORD size = 0;
        GetTokenInformation(token.get(), TokenUser, nullptr, 0, &size);
        std::vector<BYTE> buffer(size);
        if (!GetTokenInformation(token.get(), TokenUser, buffer.data(), size, &size)) {
            throw_last_error("GetTokenInformation");
        }

        LPWSTR sid = nullptr;
        if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid, &sid)) {
            throw_last_error("ConvertSidToStringSidW");
        }
        const std::wstring sddl = L"D:P(A;;GA;;;" + std::wstring(sid) + L")(A;;GA;;;SY)";
        LocalFree(sid);

        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1,
                                                                  &descriptor_, nullptr)) {
            throw_last_error("ConvertStringSecurityDescriptorToSecurityDescriptorW");
        }
        attributes_.nLength = sizeof(attributes_);
        attributes_.lpSecurityDescriptor = descriptor_;
        attributes_.bInheritHandle = FALSE;
    }
    ~CurrentUserPipeSecurity() { LocalFree(descriptor_); }
    CurrentUserPipeSecurity(const CurrentUserPipeSecurity&) = delete;
    CurrentUserPipeSecurity& operator=(const CurrentUserPipeSecurity&) = delete;

    SECURITY_ATTRIBUTES* attributes() noexcept { return &attributes_; }

private:
    PSECURITY_DESCRIPTOR descriptor_ = nullptr;
    SECURITY_ATTRIBUTES attributes_{};
};

// Cancels an overlapped operation and waits until Windows no longer uses `overlapped`.
void cancel_io(HANDLE pipe, OVERLAPPED& overlapped) {
    CancelIoEx(pipe, &overlapped);
    DWORD ignored = 0;
    GetOverlappedResult(pipe, &overlapped, &ignored, /*wait=*/TRUE);
}

// Waits for an overlapped read or write, giving up if `stop_event` is set.
// Returns the bytes transferred, or nullopt if the operation failed or was stopped.
std::optional<DWORD> await_io(HANDLE pipe, OVERLAPPED& overlapped, HANDLE stop_event) {
    HANDLE waits[] = {overlapped.hEvent, stop_event};
    if (WaitForMultipleObjects(2, waits, FALSE, INFINITE) != WAIT_OBJECT_0) {
        cancel_io(pipe, overlapped);
        return std::nullopt;
    }
    DWORD transferred = 0;
    if (!GetOverlappedResult(pipe, &overlapped, &transferred, FALSE)) return std::nullopt;
    return transferred;
}

bool write_all(HANDLE pipe, HANDLE io_event, HANDLE stop_event, const std::string& data) {
    std::size_t offset = 0;
    while (offset < data.size()) {
        OVERLAPPED overlapped{};
        overlapped.hEvent = io_event;
        ResetEvent(io_event);
        const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(data.size() - offset, buffer_size));
        if (!WriteFile(pipe, data.data() + offset, chunk, nullptr, &overlapped) &&
            GetLastError() != ERROR_IO_PENDING) {
            return false;
        }
        const auto written = await_io(pipe, overlapped, stop_event);
        if (!written) return false;
        offset += *written;
    }
    return true;
}

}  // namespace

struct Server::Impl {
    Impl(std::string endpoint_in, const core::JsonRpcDispatcher& dispatcher_in)
        : endpoint(std::move(endpoint_in)),
          pipe_name(to_wide(endpoint)),
          dispatcher(dispatcher_in),
          stop_event(make_event(/*manual_reset=*/true)),
          client_finished(make_event(/*manual_reset=*/false)),
          clients([event = client_finished.get()] { SetEvent(event); }) {}

    Handle create_instance(bool first) {
        const DWORD open_mode =
            PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0);
        const DWORD pipe_mode = PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS;
        Handle pipe(CreateNamedPipeW(pipe_name.c_str(), open_mode, pipe_mode, PIPE_UNLIMITED_INSTANCES,
                                     buffer_size, buffer_size, 0, security.attributes()));
        if (!pipe.valid()) {
            const DWORD error = GetLastError();
            if (first && (error == ERROR_ACCESS_DENIED || error == ERROR_PIPE_BUSY)) {
                throw AlreadyRunning("another EdgeCross engine is already listening on " + endpoint);
            }
            throw std::system_error(static_cast<int>(error), std::system_category(), "CreateNamedPipeW");
        }
        return pipe;
    }

    // Serves one client until it disconnects, misbehaves or the server stops.
    void serve(HANDLE pipe) {
        core::IpcSession session(dispatcher);
        Handle io_event = make_event(/*manual_reset=*/true);
        char buffer[4096];
        for (;;) {
            OVERLAPPED overlapped{};
            overlapped.hEvent = io_event.get();
            ResetEvent(io_event.get());
            if (!ReadFile(pipe, buffer, sizeof(buffer), nullptr, &overlapped) &&
                GetLastError() != ERROR_IO_PENDING) {
                return;
            }
            const auto read = await_io(pipe, overlapped, stop_event.get());
            if (!read) return;
            if (*read == 0) continue;

            const std::string reply = session.on_bytes(std::string_view(buffer, *read));
            if (!reply.empty() && !write_all(pipe, io_event.get(), stop_event.get(), reply)) return;
            if (session.should_close()) return;
        }
    }

    // Waits until a client connects to `pipe`. Returns false when the server stops.
    bool wait_for_client(HANDLE pipe) {
        Handle connect_event = make_event(/*manual_reset=*/true);
        OVERLAPPED overlapped{};
        overlapped.hEvent = connect_event.get();
        if (ConnectNamedPipe(pipe, &overlapped)) return true;
        switch (GetLastError()) {
            case ERROR_PIPE_CONNECTED:
                return true;
            case ERROR_IO_PENDING:
                break;
            default:
                return false;  // the client vanished between creating and connecting; try again
        }

        HANDLE waits[] = {connect_event.get(), stop_event.get(), client_finished.get()};
        for (;;) {
            switch (WaitForMultipleObjects(3, waits, FALSE, INFINITE)) {
                case WAIT_OBJECT_0: {
                    DWORD ignored = 0;
                    return GetOverlappedResult(pipe, &overlapped, &ignored, FALSE) != FALSE;
                }
                case WAIT_OBJECT_0 + 1:
                    cancel_io(pipe, overlapped);
                    return false;
                case WAIT_OBJECT_0 + 2:
                    clients.reap();  // close finished connections promptly
                    continue;
                default: {
                    const DWORD error = GetLastError();
                    cancel_io(pipe, overlapped);
                    throw std::system_error(static_cast<int>(error), std::system_category(),
                                            "WaitForMultipleObjects");
                }
            }
        }
    }

    [[nodiscard]] bool stopping() const {
        return WaitForSingleObject(stop_event.get(), 0) == WAIT_OBJECT_0;
    }

    std::string endpoint;
    std::wstring pipe_name;
    const core::JsonRpcDispatcher& dispatcher;
    CurrentUserPipeSecurity security;
    Handle stop_event;       // set by stop(); every wait in this file also watches it
    Handle client_finished;  // set when a client thread ends, so its pipe gets closed
    Handle next_instance;    // created by listen(), then after each accepted client
    detail::ClientThreads<Handle> clients;
};

Server::Server(std::string endpoint, const core::JsonRpcDispatcher& dispatcher)
    : impl_(std::make_unique<Impl>(std::move(endpoint), dispatcher)) {}

Server::~Server() {
    stop();
    impl_->clients.close_all([](const Handle&) {});  // stop_event wakes every client
}

const std::string& Server::endpoint() const noexcept { return impl_->endpoint; }

void Server::listen() { impl_->next_instance = impl_->create_instance(/*first=*/true); }

void Server::stop() noexcept { SetEvent(impl_->stop_event.get()); }

void Server::run() {
    auto& impl = *impl_;
    if (!impl.next_instance.valid()) throw std::logic_error("Server::run() called before listen()");

    while (!impl.stopping()) {
        Handle pipe = std::move(impl.next_instance);
        const bool connected = impl.wait_for_client(pipe.get());
        if (impl.stopping()) break;
        // Create the next instance while this one is still open, so the pipe
        // name is never free for another process to claim.
        impl.next_instance = impl.create_instance(/*first=*/false);
        if (connected) {
            impl.clients.start(std::move(pipe), [&impl](const Handle& client) { impl.serve(client.get()); });
        }
        impl.clients.reap();
    }

    impl.clients.close_all([](const Handle&) {});
}

}  // namespace edgecross::ipc
