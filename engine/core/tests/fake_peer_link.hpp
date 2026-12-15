#pragma once

#include <functional>
#include <string>
#include <vector>

#include "edgecross/core/peer_link.hpp"

namespace edgecross::core::testing {

// One end of a connection inside the test: what is sent here arrives as a
// LinkEvent at the other end.
class FakePeerLink final : public PeerLink {
public:
    void connect_to(FakePeerLink& other, std::uint64_t number) {
        other_ = &other;
        other.other_ = this;
        connection_ = other.connection_ = number;
        emit({number, LinkOpened{}});
        other.emit({number, LinkOpened{}});
    }

    // The network is gone: both ends notice on their own.
    void cut() {
        FakePeerLink* other = other_;
        lose("the other device stopped answering", std::nullopt);
        if (other) other->lose("the other device stopped answering", std::nullopt);
    }

    bool send_stream(std::string bytes) override {
        if (other_ == nullptr) return false;
        other_->emit({connection_, LinkStreamBytes{std::move(bytes)}});
        return true;
    }
    bool send_datagram(std::string bytes) override {
        if (other_ == nullptr) return false;
        other_->emit({connection_, LinkDatagram{std::move(bytes)}});
        return true;
    }
    bool send_bulk(std::string bytes) override {
        if (other_ == nullptr || refuse_bulk) return false;
        other_->emit({connection_, LinkBulkBytes{std::move(bytes)}});
        return true;
    }
    void close(CloseReason reason) override {
        closed_with.push_back(reason);
        if (other_ == nullptr) return;
        FakePeerLink* other = other_;
        lose("closed", std::nullopt);
        other->lose("", static_cast<std::uint64_t>(reason));
    }

    std::function<void(LinkEvent)> emit;
    bool refuse_bulk = false;  // as if the bulk stream could not be opened
    std::vector<CloseReason> closed_with;

private:
    void lose(std::string error, std::optional<std::uint64_t> code) {
        other_ = nullptr;
        emit({connection_, LinkClosed{code, std::move(error)}});
    }

    FakePeerLink* other_ = nullptr;
    std::uint64_t connection_ = 0;
};

}  // namespace edgecross::core::testing
