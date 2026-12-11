// Linux transport: a Unix domain stream socket.
//
// Security:
//  - Unix sockets are local only; nothing is reachable from the network.
//  - The socket lives in a directory that must be owned by the current user
//    with mode 0700 ($XDG_RUNTIME_DIR/edgecross, or /tmp/edgecross-<uid>), and
//    the socket itself is chmod 0600.
//  - An flock()ed "engine.lock" next to the socket makes sure only one engine
//    owns the endpoint, so a stale socket can be replaced safely.
#include "edgecross/ipc/server.hpp"

#include <fcntl.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstring>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>

#include "edgecross/core/ipc_session.hpp"

namespace edgecross::ipc {

namespace {

[[noreturn]] void throw_errno(const std::string& what) {
    throw std::system_error(errno, std::generic_category(), what);
}

// Owns a file descriptor.
class Fd {
public:
    Fd() = default;
    explicit Fd(int fd) : fd_(fd) {}
    ~Fd() { reset(); }
    Fd(Fd&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    Fd& operator=(Fd&& other) noexcept {
        if (this != &other) {
            reset();
            fd_ = std::exchange(other.fd_, -1);
        }
        return *this;
    }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;

    [[nodiscard]] int get() const noexcept { return fd_; }
    [[nodiscard]] bool valid() const noexcept { return fd_ >= 0; }
    void reset() noexcept {
        if (fd_ >= 0) ::close(fd_);
        fd_ = -1;
    }

private:
    int fd_ = -1;
};

std::string parent_directory(const std::string& path) {
    const auto slash = path.rfind('/');
    if (slash == std::string::npos || slash == 0) {
        throw std::runtime_error("endpoint must be an absolute path inside a directory: " + path);
    }
    return path.substr(0, slash);
}

// Creates the endpoint directory (0700) and refuses to use one that another
// user could have planted, for example in /tmp.
void prepare_private_directory(const std::string& directory) {
    if (::mkdir(directory.c_str(), 0700) != 0 && errno != EEXIST) {
        throw_errno("mkdir " + directory);
    }
    struct stat info {};
    if (::lstat(directory.c_str(), &info) != 0) throw_errno("lstat " + directory);
    if (!S_ISDIR(info.st_mode)) {
        throw std::runtime_error(directory + " is not a directory");
    }
    if (info.st_uid != ::getuid()) {
        throw std::runtime_error(directory + " is owned by another user");
    }
    if ((info.st_mode & 0077) != 0) {
        throw std::runtime_error(directory + " must not be accessible by other users (chmod 700)");
    }
}

bool write_all(int fd, const std::string& data) {
    std::size_t offset = 0;
    while (offset < data.size()) {
        const ssize_t sent = ::send(fd, data.data() + offset, data.size() - offset, MSG_NOSIGNAL);
        if (sent < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        offset += static_cast<std::size_t>(sent);
    }
    return true;
}

}  // namespace

struct Server::Impl {
    struct Client {
        Fd socket;
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done = std::make_shared<std::atomic<bool>>(false);
    };

    Impl(std::string endpoint_in, const core::JsonRpcDispatcher& dispatcher_in)
        : endpoint(std::move(endpoint_in)), dispatcher(dispatcher_in) {
        int fds[2];
        if (::pipe2(fds, O_CLOEXEC | O_NONBLOCK) != 0) throw_errno("pipe2");
        stop_read = Fd(fds[0]);
        stop_write = Fd(fds[1]);
    }

    void serve(int socket) {
        core::IpcSession session(dispatcher);
        char buffer[4096];
        for (;;) {
            const ssize_t received = ::read(socket, buffer, sizeof(buffer));
            if (received < 0 && errno == EINTR) continue;
            if (received <= 0) return;

            const std::string reply =
                session.on_bytes(std::string_view(buffer, static_cast<std::size_t>(received)));
            if (!reply.empty() && !write_all(socket, reply)) return;
            if (session.should_close()) return;
        }
    }

    void start_client(Fd socket) {
        std::lock_guard lock(clients_mutex);
        auto& client = clients.emplace_back();
        client.socket = std::move(socket);
        client.thread = std::thread([this, raw = client.socket.get(), done = client.done] {
            serve(raw);
            done->store(true);
        });
    }

    void reap_finished_clients() {
        std::lock_guard lock(clients_mutex);
        clients.remove_if([](Client& client) {
            if (!client.done->load()) return false;
            client.thread.join();
            return true;  // ~Client closes the socket
        });
    }

    void close_all_clients() {
        std::lock_guard lock(clients_mutex);
        // shutdown() wakes a blocked read() without freeing the descriptor.
        for (auto& client : clients) ::shutdown(client.socket.get(), SHUT_RDWR);
        for (auto& client : clients) client.thread.join();
        clients.clear();
    }

    void release_endpoint() {
        if (listen_socket.valid()) {
            listen_socket.reset();
            ::unlink(endpoint.c_str());
        }
        lock_file.reset();  // releases the flock
    }

    std::string endpoint;
    const core::JsonRpcDispatcher& dispatcher;
    Fd lock_file;
    Fd listen_socket;
    Fd stop_read;
    Fd stop_write;

    std::mutex clients_mutex;
    std::list<Client> clients;
};

Server::Server(std::string endpoint, const core::JsonRpcDispatcher& dispatcher)
    : impl_(std::make_unique<Impl>(std::move(endpoint), dispatcher)) {}

Server::~Server() {
    stop();
    impl_->close_all_clients();
    impl_->release_endpoint();
}

const std::string& Server::endpoint() const noexcept { return impl_->endpoint; }

void Server::listen() {
    auto& impl = *impl_;
    const std::string& path = impl.endpoint;

    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path.size() >= sizeof(address.sun_path)) {
        throw std::runtime_error("endpoint path is too long for a Unix socket: " + path);
    }
    std::memcpy(address.sun_path, path.c_str(), path.size() + 1);

    const std::string directory = parent_directory(path);
    prepare_private_directory(directory);

    const std::string lock_path = directory + "/engine.lock";
    Fd lock(::open(lock_path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600));
    if (!lock.valid()) throw_errno("open " + lock_path);
    if (::flock(lock.get(), LOCK_EX | LOCK_NB) != 0) {
        if (errno == EWOULDBLOCK) {
            throw AlreadyRunning("another EdgeCross engine is already listening on " + path);
        }
        throw_errno("flock " + lock_path);
    }

    // We hold the lock, so any socket file left here is stale.
    struct stat info {};
    if (::lstat(path.c_str(), &info) == 0) {
        if (!S_ISSOCK(info.st_mode)) {
            throw std::runtime_error(path + " exists and is not a socket");
        }
        if (::unlink(path.c_str()) != 0) throw_errno("unlink stale socket " + path);
    }

    Fd socket(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (!socket.valid()) throw_errno("socket");
    if (::bind(socket.get(), reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
        throw_errno("bind " + path);
    }
    if (::chmod(path.c_str(), 0600) != 0 || ::listen(socket.get(), 16) != 0) {
        const int error = errno;
        ::unlink(path.c_str());
        throw std::system_error(error, std::generic_category(), "listen " + path);
    }

    impl.lock_file = std::move(lock);
    impl.listen_socket = std::move(socket);
}

void Server::stop() noexcept {
    // write() is async-signal-safe; the pipe is non-blocking so this never hangs.
    const char byte = 1;
    [[maybe_unused]] const ssize_t ignored = ::write(impl_->stop_write.get(), &byte, 1);
}

void Server::run() {
    auto& impl = *impl_;
    if (!impl.listen_socket.valid()) throw std::logic_error("Server::run() called before listen()");

    for (;;) {
        pollfd fds[] = {{impl.listen_socket.get(), POLLIN, 0}, {impl.stop_read.get(), POLLIN, 0}};
        if (::poll(fds, 2, -1) < 0) {
            if (errno == EINTR) continue;
            throw_errno("poll");
        }
        if (fds[1].revents != 0) break;
        if (fds[0].revents & POLLIN) {
            Fd client(::accept4(impl.listen_socket.get(), nullptr, nullptr, SOCK_CLOEXEC));
            if (client.valid()) impl.start_client(std::move(client));
        }
        impl.reap_finished_clients();
    }

    impl.close_all_clients();
}

}  // namespace edgecross::ipc
