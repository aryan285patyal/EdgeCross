#pragma once

#include <atomic>
#include <functional>
#include <list>
#include <mutex>
#include <thread>
#include <utility>

namespace edgecross::ipc::detail {

// Runs one thread per connected client, for both transports.
//
// `Connection` is a movable RAII handle (a pipe or socket). It stays open
// while its thread runs and is closed on the server thread by reap() or
// close_all(), so no thread ever uses a handle that another thread closed.
template <class Connection>
class ClientThreads {
public:
    using Serve = std::function<void(const Connection&)>;

    // `on_finished` runs on a client's thread right after it stops serving.
    // Use it to wake the accept loop so reap() closes the connection promptly.
    // It must not call back into this object.
    explicit ClientThreads(std::function<void()> on_finished) : on_finished_(std::move(on_finished)) {}

    ClientThreads(const ClientThreads&) = delete;
    ClientThreads& operator=(const ClientThreads&) = delete;

    void start(Connection connection, Serve serve) {
        std::lock_guard lock(mutex_);
        Client& client = clients_.emplace_back(std::move(connection));  // list nodes never move
        client.thread = std::thread([this, &client, serve = std::move(serve)] {
            serve(client.connection);
            client.done.store(true);
            on_finished_();
        });
    }

    // Joins every client that stopped serving and closes its connection.
    void reap() {
        std::lock_guard lock(mutex_);
        clients_.remove_if([](Client& client) {
            if (!client.done.load()) return false;
            client.thread.join();
            return true;
        });
    }

    // Wakes every client with `wake(connection)`, then joins all of them and
    // closes their connections.
    template <class Wake>
    void close_all(Wake wake) {
        std::lock_guard lock(mutex_);
        for (Client& client : clients_) wake(client.connection);
        for (Client& client : clients_) client.thread.join();
        clients_.clear();
    }

private:
    struct Client {
        explicit Client(Connection c) : connection(std::move(c)) {}
        Connection connection;
        std::thread thread;
        std::atomic<bool> done{false};
    };

    std::function<void()> on_finished_;
    std::mutex mutex_;
    std::list<Client> clients_;
};

}  // namespace edgecross::ipc::detail
