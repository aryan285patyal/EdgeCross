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
#include <atomic>
#include <chrono>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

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

Handle make_event() {
    Handle event(CreateEventW(nullptr, /*manual reset=*/TRUE, /*initial=*/FALSE, nullptr));
    if (!event.valid()) throw_last_error("CreateEventW");
    return event;
}

// Security descriptor that allows only the current user and SYSTEM.
class CurrentUserOnly {
public:
    CurrentUserOnly() {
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
    ~CurrentUserOnly() { LocalFree(descriptor_); }
    CurrentUserOnly(const CurrentUserOnly&) = delete;
    CurrentUserOnly& operator=(const CurrentUserOnly&) = delete;

    SECURITY_ATTRIBUTES* attributes() noexcept { return &attributes_; }

private:
    PSECURITY_DESCRIPTOR descriptor_ = nullptr;
    SECURITY_ATTRIBUTES attributes_{};
};

// Waits for an overlapped operation on `pipe`. Returns false on failure,
// including cancellation by CancelIoEx.
bool finish_overlapped(HANDLE pipe, OVERLAPPED& overlapped, DWORD& transferred) {
    return GetOverlappedResult(pipe, &overlapped, &transferred, /*wait=*/TRUE) != FALSE;
}

bool write_all(HANDLE pipe, HANDLE event, const std::string& data) {
    std::size_t offset = 0;
    while (offset < data.size()) {
        OVERLAPPED overlapped{};
        overlapped.hEvent = event;
        ResetEvent(event);
        const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(data.size() - offset, buffer_size));
        if (!WriteFile(pipe, data.data() + offset, chunk, nullptr, &overlapped) &&
            GetLastError() != ERROR_IO_PENDING) {
            return false;
        }
        DWORD written = 0;
        if (!finish_overlapped(pipe, overlapped, written)) return false;
        offset += written;
    }
    return true;
}

}  // namespace

struct Server::Impl {
    struct Client {
        Handle pipe;
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done = std::make_shared<std::atomic<bool>>(false);
    };

    Impl(std::string endpoint_in, const core::JsonRpcDispatcher& dispatcher_in)
        : endpoint(std::move(endpoint_in)),
          pipe_name(to_wide(endpoint)),
          dispatcher(dispatcher_in),
          stop_event(make_event()) {}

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

    // Serves one connected client until it disconnects, misbehaves or the
    // server stops (CancelIoEx). The pipe handle is owned by the Client entry.
    void serve(HANDLE pipe) {
        core::IpcSession session(dispatcher);
        Handle event = make_event();
        char buffer[4096];
        for (;;) {
            OVERLAPPED overlapped{};
            overlapped.hEvent = event.get();
            ResetEvent(event.get());
            if (!ReadFile(pipe, buffer, sizeof(buffer), nullptr, &overlapped) &&
                GetLastError() != ERROR_IO_PENDING) {
                return;
            }
            DWORD read = 0;
            if (!finish_overlapped(pipe, overlapped, read)) return;
            if (read == 0) continue;

            const std::string reply = session.on_bytes(std::string_view(buffer, read));
            if (!reply.empty() && !write_all(pipe, event.get(), reply)) return;
            if (session.should_close()) return;
        }
    }

    void start_client(Handle pipe) {
        std::lock_guard lock(clients_mutex);
        auto& client = clients.emplace_back();
        client.pipe = std::move(pipe);
        client.thread = std::thread([this, raw = client.pipe.get(), done = client.done] {
            serve(raw);
            done->store(true);
        });
    }

    void reap_finished_clients() {
        std::lock_guard lock(clients_mutex);
        clients.remove_if([](Client& client) {
            if (!client.done->load()) return false;
            client.thread.join();
            return true;  // ~Client closes the pipe
        });
    }

    void close_all_clients() {
        std::lock_guard lock(clients_mutex);
        for (auto& client : clients) CancelIoEx(client.pipe.get(), nullptr);
        for (auto& client : clients) {
            // A read may have started after the CancelIoEx above; keep cancelling until it exits.
            while (!client.done->load()) {
                CancelIoEx(client.pipe.get(), nullptr);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            client.thread.join();
        }
        clients.clear();
    }

    std::string endpoint;
    std::wstring pipe_name;
    const core::JsonRpcDispatcher& dispatcher;
    CurrentUserOnly security;
    Handle stop_event;
    Handle next_instance;  // created by listen(), then by each accept

    std::mutex clients_mutex;
    std::list<Client> clients;
};

Server::Server(std::string endpoint, const core::JsonRpcDispatcher& dispatcher)
    : impl_(std::make_unique<Impl>(std::move(endpoint), dispatcher)) {}

Server::~Server() {
    stop();
    impl_->close_all_clients();
}

const std::string& Server::endpoint() const noexcept { return impl_->endpoint; }

void Server::listen() { impl_->next_instance = impl_->create_instance(/*first=*/true); }

void Server::stop() noexcept { SetEvent(impl_->stop_event.get()); }

void Server::run() {
    auto& impl = *impl_;
    if (!impl.next_instance.valid()) throw std::logic_error("Server::run() called before listen()");

    Handle event = make_event();
    for (;;) {
        if (WaitForSingleObject(impl.stop_event.get(), 0) == WAIT_OBJECT_0) break;

        Handle pipe = std::move(impl.next_instance);
        OVERLAPPED overlapped{};
        overlapped.hEvent = event.get();
        ResetEvent(event.get());

        bool connected = false;
        if (ConnectNamedPipe(pipe.get(), &overlapped)) {
            connected = true;
        } else if (const DWORD error = GetLastError(); error == ERROR_PIPE_CONNECTED) {
            connected = true;
        } else if (error == ERROR_IO_PENDING) {
            HANDLE waits[] = {event.get(), impl.stop_event.get()};
            const DWORD woke = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
            if (woke == WAIT_OBJECT_0 + 1) {
                CancelIoEx(pipe.get(), &overlapped);
                DWORD ignored = 0;
                GetOverlappedResult(pipe.get(), &overlapped, &ignored, TRUE);
                break;
            }
            DWORD ignored = 0;
            connected = GetOverlappedResult(pipe.get(), &overlapped, &ignored, FALSE) != FALSE;
        }

        if (connected) impl.start_client(std::move(pipe));
        impl.reap_finished_clients();
        impl.next_instance = impl.create_instance(/*first=*/false);
    }

    impl.close_all_clients();
}

}  // namespace edgecross::ipc
