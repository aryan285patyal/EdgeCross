#include "edgecross/net/quic_link.hpp"

#include <msquic.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <stdexcept>
#include <utility>
#include <vector>

#include "edgecross/core/pem.hpp"

namespace edgecross::net {

namespace {

using core::LinkClosed;

constexpr char link_alpn[] = "edgecross";
constexpr char pairing_alpn[] = "edgecross-pair";

// The connection counts as lost after this long without a sign of life, and
// control returns to the device with the keyboard and mouse.
constexpr std::uint32_t lost_after_ms = 1000;
// Several signs of life fit into that time, so one lost packet does not matter.
constexpr std::uint32_t keep_alive_ms = 250;
constexpr std::uint64_t connect_timeout_ms = 3000;

// TLS alerts arrive as QUIC error codes in this range (RFC 9001, section 4.8).
constexpr std::uint64_t first_tls_alert = 0x100;
constexpr std::uint64_t last_tls_alert = 0x1FF;

std::string hex(std::uint64_t value) {
    char text[24];
    std::snprintf(text, sizeof text, "0x%llx", static_cast<unsigned long long>(value));
    return text;
}

// msquic and OpenSSL take file names as UTF-8 on every OS.
std::string utf8(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot read " + utf8(path));
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

std::vector<std::uint8_t> load_peer_certificate(const std::filesystem::path& path) {
    try {
        return core::certificate_from_pem(read_file(path));
    } catch (const std::invalid_argument& error) {
        throw std::runtime_error("cannot use " + utf8(path) + ": " + error.what());
    }
}

// The paired devices' certificates, or the one a link file names.
std::vector<std::vector<std::uint8_t>> accepted_certificates(const core::LinkConfig& config) {
    std::vector<std::vector<std::uint8_t>> certificates = config.peer_certificates;
    if (!config.peer_certificate.empty()) certificates.push_back(load_peer_certificate(config.peer_certificate));
    return certificates;
}

// The IP address, without the port.
std::string ip_text(QUIC_ADDR address) {
    QuicAddrSetPort(&address, 0);
    QUIC_ADDR_STR text{};
    if (!QuicAddrToString(&address, &text)) return {};
    return text.Address;
}

// Bytes msquic is sending; they must stay alive until it says it is done.
struct SendBuffer {
    explicit SendBuffer(std::string data) : bytes(std::move(data)) {
        buffer.Length = static_cast<std::uint32_t>(bytes.size());
        buffer.Buffer = reinterpret_cast<std::uint8_t*>(bytes.data());
    }
    SendBuffer(const SendBuffer&) = delete;
    SendBuffer& operator=(const SendBuffer&) = delete;

    std::string bytes;
    QUIC_BUFFER buffer{};
};

// Messages go before bulk data when both wait to be sent.
constexpr std::uint16_t message_priority = 0xFFFF;
constexpr std::uint16_t bulk_priority = 0x1000;
constexpr std::uint32_t bulk_receive_window = 4 * 1024 * 1024;

}  // namespace

struct QuicLink::Impl {
    // One QUIC connection. Keeps itself alive (`self`) until msquic reports
    // that it is completely shut down, so callbacks never outlive it, and the
    // handles stay valid for any thread that holds a shared_ptr.
    struct Connection {
        explicit Connection(Impl& owner) : impl(owner) {}
        ~Connection() {
            if (stream != nullptr) impl.quic->StreamClose(stream);
            if (bulk_out != nullptr) impl.quic->StreamClose(bulk_out);
            if (bulk_in != nullptr) impl.quic->StreamClose(bulk_in);
            if (handle != nullptr) impl.quic->ConnectionClose(handle);
        }
        Connection(const Connection&) = delete;
        Connection& operator=(const Connection&) = delete;

        Impl& impl;
        std::uint64_t number = 0;
        HQUIC handle = nullptr;
        HQUIC stream = nullptr;  // set once, under impl.mutex
        // This device's bulk stream, opened on first use. Under bulk_mutex.
        HQUIC bulk_out = nullptr;
        std::mutex bulk_mutex;
        HQUIC bulk_in = nullptr;  // the other device's; only used by the callbacks
        std::shared_ptr<Connection> self;

        // Only used by the connection's callbacks, which msquic runs one at a time.
        bool verified = false;
        std::vector<std::uint8_t> peer_certificate;  // DER, once verified
        bool rejected = false;          // its certificate is not a pinned one
        bool rejected_by_peer = false;  // it refused ours
        bool connected = false;
        bool finished = false;
    };

    Impl(const core::LinkConfig& link_config, EventHandler handler, Purpose link_purpose)
        : config(link_config), on_event(std::move(handler)), purpose(link_purpose),
          peer_certificates(accepted_certificates(config)) {
        // The destructor does not run if this constructor throws.
        try {
            open();
        } catch (...) {
            shut_down();
            throw;
        }
    }
    ~Impl() { shut_down(); }

    void open() {
        check(MsQuicOpen2(&quic), "start the QUIC library");
        const QUIC_REGISTRATION_CONFIG registration_config{"edgecross", QUIC_EXECUTION_PROFILE_LOW_LATENCY};
        check(quic->RegistrationOpen(&registration_config, &registration), "start the QUIC library");
        open_configuration();
        if (const auto* listen = std::get_if<core::ListenOn>(&config.role)) start_listening(listen->port);
    }

    void open_configuration() {
        const bool listens = std::holds_alternative<core::ListenOn>(config.role);

        QUIC_SETTINGS settings{};
        settings.IdleTimeoutMs = lost_after_ms;
        settings.IsSet.IdleTimeoutMs = TRUE;
        settings.DisconnectTimeoutMs = lost_after_ms;
        settings.IsSet.DisconnectTimeoutMs = TRUE;
        settings.KeepAliveIntervalMs = keep_alive_ms;
        settings.IsSet.KeepAliveIntervalMs = TRUE;
        settings.HandshakeIdleTimeoutMs = connect_timeout_ms;
        settings.IsSet.HandshakeIdleTimeoutMs = TRUE;
        settings.DatagramReceiveEnabled = TRUE;
        settings.IsSet.DatagramReceiveEnabled = TRUE;
        settings.PeerBidiStreamCount = listens ? 1 : 0;
        settings.IsSet.PeerBidiStreamCount = TRUE;
        settings.PeerUnidiStreamCount = 1;  // the other device's bulk stream
        settings.IsSet.PeerUnidiStreamCount = TRUE;
        // Lets a clipboard image through quickly also over the internet.
        settings.StreamRecvWindowUnidiDefault = bulk_receive_window;
        settings.IsSet.StreamRecvWindowUnidiDefault = TRUE;

        const QUIC_BUFFER protocol = alpn_buffer();
        check(quic->ConfigurationOpen(registration, &protocol, 1, &settings, sizeof settings, nullptr,
                                      &configuration),
              "set up QUIC");

        (void)read_file(config.certificate);  // for a better message than msquic's
        (void)read_file(config.private_key);
        const std::string certificate_path = utf8(config.certificate);
        const std::string key_path = utf8(config.private_key);
        QUIC_CERTIFICATE_FILE files{};
        files.CertificateFile = certificate_path.c_str();
        files.PrivateKeyFile = key_path.c_str();

        // Self-signed certificates have no authority to check them against, so
        // msquic's own validation is off and on_peer_certificate() decides.
        QUIC_CREDENTIAL_CONFIG credentials{};
        credentials.Type = QUIC_CREDENTIAL_TYPE_CERTIFICATE_FILE;
        credentials.CertificateFile = &files;
        credentials.Flags = QUIC_CREDENTIAL_FLAG_NO_CERTIFICATE_VALIDATION |
                            QUIC_CREDENTIAL_FLAG_INDICATE_CERTIFICATE_RECEIVED |
                            QUIC_CREDENTIAL_FLAG_USE_PORTABLE_CERTIFICATES |
                            (listens ? QUIC_CREDENTIAL_FLAG_REQUIRE_CLIENT_AUTHENTICATION
                                     : QUIC_CREDENTIAL_FLAG_CLIENT);
        check(quic->ConfigurationLoadCredential(configuration, &credentials),
              "use the certificate " + certificate_path + " with the key " + key_path);
    }

    void start_listening(std::uint16_t port) {
        check(quic->ListenerOpen(registration, &listener_callback, this, &listener), "set up QUIC");
        QUIC_ADDR address{};
        QuicAddrSetFamily(&address, QUIC_ADDRESS_FAMILY_UNSPEC);  // IPv4 and IPv6
        QuicAddrSetPort(&address, port);
        const QUIC_BUFFER protocol = alpn_buffer();
        const QUIC_STATUS status = quic->ListenerStart(listener, &protocol, 1, &address);
        if (status == QUIC_STATUS_ADDRESS_IN_USE || status == QUIC_STATUS_ALPN_IN_USE) {
            throw std::runtime_error("UDP port " + std::to_string(port) + " is already in use");
        }
        check(status, "listen on UDP port " + std::to_string(port));
    }

    void shut_down() {
        if (listener != nullptr) quic->ListenerClose(listener);
        if (registration != nullptr) {
            quic->RegistrationShutdown(registration, QUIC_CONNECTION_SHUTDOWN_FLAG_NONE,
                                       static_cast<QUIC_UINT62>(core::CloseReason::normal));
        }
        if (configuration != nullptr) quic->ConfigurationClose(configuration);
        // Waits until every connection is gone, so no callback can run afterwards.
        if (registration != nullptr) quic->RegistrationClose(registration);
        if (quic != nullptr) MsQuicClose(quic);
    }

    QUIC_BUFFER alpn_buffer() const {
        const char* alpn = purpose == Purpose::pairing ? pairing_alpn : link_alpn;
        return {static_cast<std::uint32_t>(std::strlen(alpn)), reinterpret_cast<std::uint8_t*>(const_cast<char*>(alpn))};
    }

    static void check(QUIC_STATUS status, const std::string& action) {
        if (QUIC_FAILED(status)) {
            throw std::runtime_error("cannot " + action + " (error " + hex(static_cast<std::uint32_t>(status)) + ")");
        }
    }

    // ---------- Events ----------

    void emit(Connection& connection, decltype(core::LinkEvent::what) what) {
        const std::lock_guard lock(mutex);
        if (current.get() == &connection) on_event({connection.number, std::move(what)});
    }

    // Reports the end of a connection, once, as soon as it is known.
    void finish(Connection& connection, LinkClosed closed) {
        if (std::exchange(connection.finished, true)) return;
        std::shared_ptr<Connection> last;  // released after the lock
        const std::lock_guard lock(mutex);
        if (current.get() == &connection) {
            last = std::exchange(current, nullptr);
        } else if (current != nullptr || !(connection.rejected || connection.rejected_by_peer)) {
            return;  // a stranger; only a certificate problem is worth a message, if nobody is connected
        }
        on_event({connection.number, std::move(closed)});
    }

    // Makes a connection the one this link uses. False if there is one already.
    bool claim(const std::shared_ptr<Connection>& connection) {
        const std::lock_guard lock(mutex);
        if (current != nullptr) return false;
        current = connection;
        return true;
    }

    std::shared_ptr<Connection> new_connection() {
        auto connection = std::make_shared<Connection>(*this);
        const std::lock_guard lock(mutex);
        connection->number = ++last_number;
        return connection;
    }

    // ---------- Callbacks (msquic's threads) ----------

    static QUIC_STATUS QUIC_API listener_callback(HQUIC, void* context, QUIC_LISTENER_EVENT* event) {
        auto& impl = *static_cast<Impl*>(context);
        if (event->Type != QUIC_LISTENER_EVENT_NEW_CONNECTION) return QUIC_STATUS_SUCCESS;
        auto connection = impl.new_connection();
        const HQUIC handle = event->NEW_CONNECTION.Connection;
        connection->handle = handle;
        connection->self = connection;
        impl.quic->SetCallbackHandler(handle, reinterpret_cast<void*>(&connection_callback), connection.get());
        const QUIC_STATUS status = impl.quic->ConnectionSetConfiguration(handle, impl.configuration);
        if (QUIC_FAILED(status)) {
            connection->handle = nullptr;  // msquic closes it
            connection->self.reset();
        }
        return status;
    }

    static QUIC_STATUS QUIC_API connection_callback(HQUIC, void* context, QUIC_CONNECTION_EVENT* event) {
        auto& connection = *static_cast<Connection*>(context);
        return connection.impl.on_connection_event(connection, *event);
    }

    QUIC_STATUS on_connection_event(Connection& connection, QUIC_CONNECTION_EVENT& event) {
        switch (event.Type) {
            case QUIC_CONNECTION_EVENT_PEER_CERTIFICATE_RECEIVED:
                return on_peer_certificate(connection, event.PEER_CERTIFICATE_RECEIVED.Certificate);
            case QUIC_CONNECTION_EVENT_CONNECTED: on_connected(connection); break;
            case QUIC_CONNECTION_EVENT_PEER_STREAM_STARTED:
                if ((event.PEER_STREAM_STARTED.Flags & QUIC_STREAM_OPEN_FLAG_UNIDIRECTIONAL) != 0) {
                    on_peer_bulk_stream(connection, event.PEER_STREAM_STARTED.Stream);
                } else {
                    on_peer_stream(connection, event.PEER_STREAM_STARTED.Stream);
                }
                break;
            case QUIC_CONNECTION_EVENT_DATAGRAM_RECEIVED: {
                const QUIC_BUFFER& data = *event.DATAGRAM_RECEIVED.Buffer;
                emit(connection, core::LinkDatagram{{reinterpret_cast<const char*>(data.Buffer), data.Length}});
                break;
            }
            case QUIC_CONNECTION_EVENT_DATAGRAM_SEND_STATE_CHANGED:
                if (QUIC_DATAGRAM_SEND_STATE_IS_FINAL(event.DATAGRAM_SEND_STATE_CHANGED.State)) {
                    delete static_cast<SendBuffer*>(event.DATAGRAM_SEND_STATE_CHANGED.ClientContext);
                }
                break;
            case QUIC_CONNECTION_EVENT_SHUTDOWN_INITIATED_BY_PEER:
                finish(connection, {event.SHUTDOWN_INITIATED_BY_PEER.ErrorCode, {}});
                break;
            case QUIC_CONNECTION_EVENT_SHUTDOWN_INITIATED_BY_TRANSPORT:
                connection.rejected_by_peer =
                    !connection.rejected &&
                    event.SHUTDOWN_INITIATED_BY_TRANSPORT.ErrorCode >= first_tls_alert &&
                    event.SHUTDOWN_INITIATED_BY_TRANSPORT.ErrorCode <= last_tls_alert;
                finish(connection, {std::nullopt,
                                    describe(connection, event.SHUTDOWN_INITIATED_BY_TRANSPORT.Status),
                                    connection.rejected_by_peer});
                break;
            case QUIC_CONNECTION_EVENT_SHUTDOWN_COMPLETE:
                finish(connection, {std::nullopt, "this device closed the connection"});
                // The last reference: closes the handles and destroys `connection`,
                // unless another thread is still using it.
                if (!event.SHUTDOWN_COMPLETE.AppCloseInProgress) {
                    const auto last = std::exchange(connection.self, nullptr);
                }
                break;
            default: break;
        }
        return QUIC_STATUS_SUCCESS;
    }

    // Accepts only a pinned certificate, or any for pairing, which then checks
    // it. TLS checks that the other device has its private key. `certificate`
    // is null if it sent none.
    QUIC_STATUS on_peer_certificate(Connection& connection, QUIC_CERTIFICATE* certificate) {
        const auto* der = reinterpret_cast<const QUIC_BUFFER*>(certificate);  // USE_PORTABLE_CERTIFICATES
        if (der != nullptr && der->Buffer != nullptr && der->Length > 0) {
            std::vector<std::uint8_t> received(der->Buffer, der->Buffer + der->Length);
            connection.verified = purpose == Purpose::pairing ||
                                  std::find(peer_certificates.begin(), peer_certificates.end(), received) !=
                                      peer_certificates.end();
            if (connection.verified) connection.peer_certificate = std::move(received);
        }
        connection.rejected = !connection.verified;
        return connection.verified ? QUIC_STATUS_SUCCESS : QUIC_STATUS_BAD_CERTIFICATE;
    }

    core::LinkOpened opened(const Connection& connection) const {
        QUIC_ADDR address{};
        std::uint32_t size = sizeof address;
        std::string ip;
        if (QUIC_SUCCEEDED(quic->GetParam(connection.handle, QUIC_PARAM_CONN_REMOTE_ADDRESS, &size, &address))) {
            ip = ip_text(address);
        }
        return {connection.peer_certificate, std::move(ip)};
    }

    void on_connected(Connection& connection) {
        connection.connected = true;
        if (!connection.verified) {  // cannot happen while msquic reports every certificate
            connection.rejected = true;
            abort(connection, core::CloseReason::protocol_error);
            return;
        }
        if (std::holds_alternative<core::ListenOn>(config.role)) {
            if (!claim(connection.self)) abort(connection, core::CloseReason::busy);
            return;  // LinkOpened follows when the other device opens the stream
        }
        HQUIC stream = nullptr;
        if (QUIC_FAILED(quic->StreamOpen(connection.handle, QUIC_STREAM_OPEN_FLAG_NONE, &stream_callback,
                                         &connection, &stream))) {
            abort(connection, core::CloseReason::protocol_error);
            return;
        }
        set_stream(connection, stream);
        set_priority(stream, message_priority);
        if (QUIC_FAILED(quic->StreamStart(stream, QUIC_STREAM_START_FLAG_NONE))) {
            abort(connection, core::CloseReason::protocol_error);
            return;
        }
        emit(connection, opened(connection));
    }

    void on_peer_stream(Connection& connection, HQUIC stream) {
        if (connection.stream != nullptr) {
            quic->StreamClose(stream);
            abort(connection, core::CloseReason::protocol_error);
            return;
        }
        quic->SetCallbackHandler(stream, reinterpret_cast<void*>(&stream_callback), &connection);
        set_stream(connection, stream);
        set_priority(stream, message_priority);
        emit(connection, opened(connection));
    }

    void on_peer_bulk_stream(Connection& connection, HQUIC stream) {
        if (connection.bulk_in != nullptr || connection.stream == nullptr) {  // only one, and after the other
            quic->StreamClose(stream);
            abort(connection, core::CloseReason::protocol_error);
            return;
        }
        connection.bulk_in = stream;
        quic->SetCallbackHandler(stream, reinterpret_cast<void*>(&bulk_stream_callback), &connection);
    }

    void set_priority(HQUIC stream, std::uint16_t priority) {
        (void)quic->SetParam(stream, QUIC_PARAM_STREAM_PRIORITY, sizeof priority, &priority);
    }

    // This device's bulk stream, opened if there is none yet.
    HQUIC bulk_stream(Connection& connection) {
        const std::lock_guard lock(connection.bulk_mutex);
        if (connection.bulk_out != nullptr) return connection.bulk_out;
        HQUIC stream = nullptr;
        if (QUIC_FAILED(quic->StreamOpen(connection.handle, QUIC_STREAM_OPEN_FLAG_UNIDIRECTIONAL,
                                         &bulk_stream_callback, &connection, &stream))) {
            return nullptr;
        }
        set_priority(stream, bulk_priority);
        if (QUIC_FAILED(quic->StreamStart(stream, QUIC_STREAM_START_FLAG_NONE))) {
            quic->StreamClose(stream);
            return nullptr;
        }
        connection.bulk_out = stream;
        return stream;
    }

    void set_stream(Connection& connection, HQUIC stream) {
        const std::lock_guard lock(mutex);
        connection.stream = stream;
    }

    void abort(Connection& connection, core::CloseReason reason) {
        quic->ConnectionShutdown(connection.handle, QUIC_CONNECTION_SHUTDOWN_FLAG_NONE,
                                 static_cast<QUIC_UINT62>(reason));
    }

    static QUIC_STATUS QUIC_API stream_callback(HQUIC, void* context, QUIC_STREAM_EVENT* event) {
        auto& connection = *static_cast<Connection*>(context);
        switch (event->Type) {
            case QUIC_STREAM_EVENT_RECEIVE: {
                std::string bytes;
                bytes.reserve(static_cast<std::size_t>(event->RECEIVE.TotalBufferLength));
                for (std::uint32_t i = 0; i < event->RECEIVE.BufferCount; ++i) {
                    const QUIC_BUFFER& part = event->RECEIVE.Buffers[i];
                    bytes.append(reinterpret_cast<const char*>(part.Buffer), part.Length);
                }
                if (!bytes.empty()) connection.impl.emit(connection, core::LinkStreamBytes{std::move(bytes)});
                break;
            }
            case QUIC_STREAM_EVENT_SEND_COMPLETE:
                delete static_cast<SendBuffer*>(event->SEND_COMPLETE.ClientContext);
                break;
            case QUIC_STREAM_EVENT_PEER_SEND_SHUTDOWN:
            case QUIC_STREAM_EVENT_PEER_SEND_ABORTED:
            case QUIC_STREAM_EVENT_PEER_RECEIVE_ABORTED:
                // The stream lives as long as the connection.
                connection.impl.abort(connection, core::CloseReason::protocol_error);
                break;
            default: break;
        }
        return QUIC_STATUS_SUCCESS;
    }

    static QUIC_STATUS QUIC_API bulk_stream_callback(HQUIC, void* context, QUIC_STREAM_EVENT* event) {
        auto& connection = *static_cast<Connection*>(context);
        switch (event->Type) {
            case QUIC_STREAM_EVENT_RECEIVE: {
                std::string bytes;
                bytes.reserve(static_cast<std::size_t>(event->RECEIVE.TotalBufferLength));
                for (std::uint32_t i = 0; i < event->RECEIVE.BufferCount; ++i) {
                    const QUIC_BUFFER& part = event->RECEIVE.Buffers[i];
                    bytes.append(reinterpret_cast<const char*>(part.Buffer), part.Length);
                }
                if (!bytes.empty()) connection.impl.emit(connection, core::LinkBulkBytes{std::move(bytes)});
                break;
            }
            case QUIC_STREAM_EVENT_SEND_COMPLETE:
                delete static_cast<SendBuffer*>(event->SEND_COMPLETE.ClientContext);
                break;
            default: break;  // it ends with the connection
        }
        return QUIC_STATUS_SUCCESS;
    }

    // What went wrong, in words for the user.
    std::string describe(const Connection& connection, QUIC_STATUS status) const {
        if (connection.rejected) {
            if (std::holds_alternative<core::ListenOn>(config.role)) {
                return "a device that is not paired with this one tried to connect";
            }
            return "the device that answers is not paired with this one";
        }
        if (connection.rejected_by_peer) return "the other device is not paired with this one";
        if (status == QUIC_STATUS_CONNECTION_IDLE || status == QUIC_STATUS_CONNECTION_TIMEOUT ||
            status == QUIC_STATUS_UNREACHABLE || status == QUIC_STATUS_CONNECTION_REFUSED) {
            const auto* peer = std::get_if<core::ConnectTo>(&config.role);
            if (connection.connected || peer == nullptr) return "the other device stopped answering";
            return "EdgeCross does not answer at " + peer->host + ", UDP port " + std::to_string(peer->port);
        }
        return "the connection failed (error " + hex(static_cast<std::uint32_t>(status)) + ")";
    }

    // ---------- Calls from the engine ----------

    void connect(const core::ConnectTo& peer) {
        auto connection = new_connection();
        if (!claim(connection)) return;
        QUIC_STATUS status =
            quic->ConnectionOpen(registration, &connection_callback, connection.get(), &connection->handle);
        if (QUIC_SUCCEEDED(status)) {
            connection->self = connection;
            status = quic->ConnectionStart(connection->handle, configuration, QUIC_ADDRESS_FAMILY_UNSPEC,
                                           peer.host.c_str(), peer.port);
        }
        if (QUIC_FAILED(status)) {
            finish(*connection, {std::nullopt, describe(*connection, status)});
            connection->self.reset();
        }
    }

    // The open connection, kept alive by the returned pointer.
    std::shared_ptr<Connection> current_connection() const {
        const std::lock_guard lock(mutex);
        return current;
    }

    const core::LinkConfig config;
    const EventHandler on_event;
    const Purpose purpose;
    const std::vector<std::vector<std::uint8_t>> peer_certificates;

    const QUIC_API_TABLE* quic = nullptr;
    HQUIC registration = nullptr;
    HQUIC configuration = nullptr;
    HQUIC listener = nullptr;

    mutable std::mutex mutex;  // never held while calling msquic
    std::shared_ptr<Connection> current;
    std::uint64_t last_number = 0;
};

QuicLink::QuicLink(const core::LinkConfig& config, EventHandler on_event, Purpose purpose)
    : impl_(std::make_unique<Impl>(config, std::move(on_event), purpose)) {}

QuicLink::~QuicLink() = default;

void QuicLink::connect() {
    const auto* peer = std::get_if<core::ConnectTo>(&impl_->config.role);
    if (peer == nullptr) throw std::logic_error("this link listens and cannot connect");
    impl_->connect(*peer);
}

bool QuicLink::active() const { return impl_->current_connection() != nullptr; }

bool QuicLink::send_stream(std::string bytes) {
    const auto connection = impl_->current_connection();
    if (!connection) return false;
    HQUIC stream = nullptr;
    {
        const std::lock_guard lock(impl_->mutex);
        stream = connection->stream;
    }
    if (stream == nullptr) return false;
    auto buffer = std::make_unique<SendBuffer>(std::move(bytes));
    if (QUIC_FAILED(impl_->quic->StreamSend(stream, &buffer->buffer, 1, QUIC_SEND_FLAG_NONE, buffer.get()))) {
        return false;
    }
    (void)buffer.release();  // deleted on SEND_COMPLETE
    return true;
}

bool QuicLink::send_bulk(std::string bytes) {
    const auto connection = impl_->current_connection();
    if (!connection) return false;
    {
        const std::lock_guard lock(impl_->mutex);
        if (connection->stream == nullptr) return false;  // not open yet
    }
    HQUIC stream = impl_->bulk_stream(*connection);
    if (stream == nullptr) return false;
    auto buffer = std::make_unique<SendBuffer>(std::move(bytes));
    if (QUIC_FAILED(impl_->quic->StreamSend(stream, &buffer->buffer, 1, QUIC_SEND_FLAG_NONE, buffer.get()))) {
        return false;
    }
    (void)buffer.release();  // deleted on SEND_COMPLETE
    return true;
}

bool QuicLink::send_datagram(std::string bytes) {
    const auto connection = impl_->current_connection();
    if (!connection) return false;
    auto buffer = std::make_unique<SendBuffer>(std::move(bytes));
    if (QUIC_FAILED(impl_->quic->DatagramSend(connection->handle, &buffer->buffer, 1, QUIC_SEND_FLAG_NONE,
                                              buffer.get()))) {
        return false;
    }
    (void)buffer.release();  // deleted on DATAGRAM_SEND_STATE_CHANGED
    return true;
}

void QuicLink::close(core::CloseReason reason) {
    if (const auto connection = impl_->current_connection()) impl_->abort(*connection, reason);
}

}  // namespace edgecross::net
