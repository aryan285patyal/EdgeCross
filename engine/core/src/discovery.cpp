#include "edgecross/core/discovery.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <optional>
#include <utility>

namespace edgecross::core {

namespace {

// DNS record types and classes (RFC 1035, 2782, 6762).
constexpr std::uint16_t type_ptr = 12;
constexpr std::uint16_t type_txt = 16;
constexpr std::uint16_t type_srv = 33;
constexpr std::uint16_t type_any = 255;
constexpr std::uint16_t class_in = 1;
constexpr std::uint16_t cache_flush = 0x8000;  // this record replaces older ones with its name
constexpr std::uint16_t flag_response = 0x8000;
constexpr std::uint16_t flag_authoritative = 0x0400;

constexpr std::size_t max_label = 63;
constexpr std::size_t max_name_length = 255;

// ---------- Writing ----------

class Writer {
public:
    void u16(std::uint16_t value) {
        bytes_.push_back(static_cast<char>(value >> 8));
        bytes_.push_back(static_cast<char>(value & 0xff));
    }
    void u32(std::uint32_t value) {
        u16(static_cast<std::uint16_t>(value >> 16));
        u16(static_cast<std::uint16_t>(value & 0xffff));
    }
    // Names are written whole, without compression, which RFC 1035 allows.
    void name(const std::vector<std::string>& labels) {
        for (const std::string& label : labels) {
            bytes_.push_back(static_cast<char>(label.size()));
            bytes_ += label;
        }
        bytes_.push_back('\0');
    }
    // A record whose data `data` writes; fills in the data length.
    template <typename Data>
    void record(const std::vector<std::string>& owner, std::uint16_t type, std::uint16_t klass, std::uint32_t ttl,
                Data&& data) {
        name(owner);
        u16(type);
        u16(klass);
        u32(ttl);
        const std::size_t length_at = bytes_.size();
        u16(0);
        const std::size_t start = bytes_.size();
        data(*this);
        const std::size_t length = bytes_.size() - start;
        bytes_[length_at] = static_cast<char>(length >> 8);
        bytes_[length_at + 1] = static_cast<char>(length & 0xff);
    }
    void raw(std::string_view text) { bytes_ += text; }
    void byte(std::uint8_t value) { bytes_.push_back(static_cast<char>(value)); }

    std::string take() { return std::move(bytes_); }

private:
    std::string bytes_;
};

std::vector<std::string> split_name(std::string_view name) {
    std::vector<std::string> labels;
    while (!name.empty()) {
        const std::size_t dot = name.find('.');
        labels.emplace_back(name.substr(0, dot));
        if (dot == std::string_view::npos) break;
        name.remove_prefix(dot + 1);
    }
    return labels;
}

// Cuts UTF-8 text to at most `limit` bytes without splitting a character.
std::string cut_utf8(std::string_view text, std::size_t limit) {
    if (text.size() <= limit) return std::string(text);
    std::size_t end = limit;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xc0) == 0x80) --end;
    return std::string(text.substr(0, end));
}

// "Name (id)": unique, and readable in tools such as avahi-browse.
std::string instance_label(const Announcement& device) {
    const std::string suffix = " (" + device.id + ")";
    const std::size_t room = max_label > suffix.size() ? max_label - suffix.size() : 0;
    std::string label = cut_utf8(device.name.empty() ? std::string("EdgeCross") : device.name, room) + suffix;
    return cut_utf8(label, max_label);
}

std::vector<std::string> instance_name(const Announcement& device) {
    std::vector<std::string> name{instance_label(device)};
    for (std::string& label : split_name(discovery_service)) name.push_back(std::move(label));
    return name;
}

void txt_entry(Writer& out, std::string_view key, std::string_view value) {
    const std::string entry = std::string(key) + "=" + cut_utf8(value, 255 - key.size() - 1);
    out.byte(static_cast<std::uint8_t>(entry.size()));
    out.raw(entry);
}

// ---------- Reading ----------

class Reader {
public:
    explicit Reader(std::string_view packet) : packet_(packet) {}

    bool u16(std::uint16_t& value) {
        if (at_ > packet_.size() || packet_.size() - at_ < 2) return false;
        value = static_cast<std::uint16_t>((byte_at(at_) << 8) | byte_at(at_ + 1));
        at_ += 2;
        return true;
    }
    bool u32(std::uint32_t& value) {
        std::uint16_t high = 0;
        std::uint16_t low = 0;
        if (!u16(high) || !u16(low)) return false;
        value = (static_cast<std::uint32_t>(high) << 16) | low;
        return true;
    }
    bool skip(std::size_t count) {
        if (packet_.size() - at_ < count) return false;
        at_ += count;
        return true;
    }
    // Reads a name, following compression pointers (RFC 1035 section 4.1.4).
    // Labels are joined with dots; they never contain one in EdgeCross's names
    // that matter, and a name read wrongly is just not ours.
    bool name(std::string& out) { return name_at(at_, out, true); }
    bool name_at(std::size_t& position, std::string& out, bool advance) {
        out.clear();
        std::size_t at = position;
        bool jumped = false;
        int jumps = 0;
        while (true) {
            if (at >= packet_.size()) return false;
            const std::uint8_t length = byte_at(at);
            if (length == 0) {
                ++at;
                break;
            }
            if ((length & 0xc0) == 0xc0) {
                if (at + 1 >= packet_.size() || ++jumps > 16) return false;
                const std::size_t target = (static_cast<std::size_t>(length & 0x3f) << 8) | byte_at(at + 1);
                if (!jumped && advance) position = at + 2;
                jumped = true;
                at = target;
                continue;
            }
            if ((length & 0xc0) != 0 || at + 1 + length > packet_.size()) return false;
            if (!out.empty()) out += '.';
            out.append(packet_.substr(at + 1, length));
            if (out.size() > max_name_length) return false;
            at += 1 + length;
        }
        if (!jumped && advance) position = at;
        return true;
    }
    [[nodiscard]] std::size_t position() const { return at_; }
    [[nodiscard]] std::string_view slice(std::size_t from, std::size_t length) const {
        return packet_.substr(from, length);
    }

private:
    [[nodiscard]] std::uint8_t byte_at(std::size_t at) const { return static_cast<std::uint8_t>(packet_[at]); }

    std::string_view packet_;
    std::size_t at_ = 0;
};

bool same_name(std::string_view a, std::string_view b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
    });
}

struct Header {
    std::uint16_t flags = 0;
    std::uint16_t questions = 0;
    std::uint16_t records = 0;  // answers, authority and additional together
};

bool read_header(Reader& in, Header& header) {
    std::uint16_t id = 0;
    std::uint16_t answers = 0;
    std::uint16_t authority = 0;
    std::uint16_t additional = 0;
    if (!in.u16(id) || !in.u16(header.flags) || !in.u16(header.questions) || !in.u16(answers) ||
        !in.u16(authority) || !in.u16(additional)) {
        return false;
    }
    header.records = static_cast<std::uint16_t>(std::min(0xffff, answers + authority + additional));
    return true;
}

struct Service {
    std::optional<std::uint16_t> port;
    std::map<std::string, std::string> txt;
    bool has_txt = false;
};

std::map<std::string, std::string> read_txt(std::string_view data) {
    std::map<std::string, std::string> entries;
    std::size_t at = 0;
    while (at < data.size()) {
        const std::size_t length = static_cast<std::uint8_t>(data[at]);
        if (at + 1 + length > data.size()) break;
        const std::string_view entry = data.substr(at + 1, length);
        const std::size_t equals = entry.find('=');
        if (equals != std::string_view::npos && equals > 0) {
            std::string key(entry.substr(0, equals));
            std::transform(key.begin(), key.end(), key.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            entries.emplace(std::move(key), std::string(entry.substr(equals + 1)));  // the first one counts
        }
        at += 1 + length;
    }
    return entries;
}

std::uint32_t read_number(const std::string& text) {
    std::uint32_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc() && end == text.data() + text.size() ? value : 0;
}

bool is_device_id(const std::string& text) {
    return text.size() == 16 && std::all_of(text.begin(), text.end(), [](char c) {
               return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
           });
}

}  // namespace

std::string discovery_query() {
    Writer out;
    out.u16(0);  // id
    out.u16(0);  // flags: a standard query
    out.u16(1);  // one question
    out.u16(0);
    out.u16(0);
    out.u16(0);
    out.name(split_name(discovery_service));
    out.u16(type_ptr);
    out.u16(class_in);
    return out.take();
}

std::string announcement_packet(const Announcement& device, std::uint32_t ttl_seconds) {
    const std::vector<std::string> service = split_name(discovery_service);
    const std::vector<std::string> instance = instance_name(device);
    const std::vector<std::string> host{device.id, "local"};

    Writer out;
    out.u16(0);
    out.u16(flag_response | flag_authoritative);
    out.u16(0);  // no questions
    out.u16(3);  // answers: PTR, SRV, TXT
    out.u16(0);
    out.u16(0);
    // Many devices answer for the same service name, so the PTR record is shared.
    out.record(service, type_ptr, class_in, ttl_seconds, [&](Writer& data) { data.name(instance); });
    out.record(instance, type_srv, class_in | cache_flush, ttl_seconds, [&](Writer& data) {
        data.u16(0);  // priority
        data.u16(0);  // weight
        data.u16(device.port);
        data.name(host);
    });
    out.record(instance, type_txt, class_in | cache_flush, ttl_seconds, [&](Writer& data) {
        txt_entry(data, "id", device.id);
        txt_entry(data, "name", device.name);
        txt_entry(data, "v", std::to_string(device.protocol_version));
        txt_entry(data, "app", device.app_version);
    });
    return out.take();
}

bool asks_for_devices(std::string_view packet) {
    Reader in(packet);
    Header header;
    if (!read_header(in, header) || (header.flags & flag_response) != 0) return false;
    for (std::uint16_t i = 0; i < header.questions; ++i) {
        std::string name;
        std::uint16_t type = 0;
        std::uint16_t klass = 0;
        if (!in.name(name) || !in.u16(type) || !in.u16(klass)) return false;
        if ((type == type_ptr || type == type_any) && same_name(name, discovery_service)) return true;
    }
    return false;
}

std::vector<HeardAnnouncement> read_announcements(std::string_view packet) {
    Reader in(packet);
    Header header;
    if (!read_header(in, header) || (header.flags & flag_response) == 0) return {};
    for (std::uint16_t i = 0; i < header.questions; ++i) {
        std::string name;
        if (!in.name(name) || !in.skip(4)) return {};
    }

    std::vector<std::pair<std::string, std::uint32_t>> instances;  // from PTR records
    std::map<std::string, Service> services;                       // by lowercase instance name
    const auto key = [](std::string name) {
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return name;
    };
    for (std::uint16_t i = 0; i < header.records; ++i) {
        std::string owner;
        std::uint16_t type = 0;
        std::uint16_t klass = 0;
        std::uint32_t ttl = 0;
        std::uint16_t length = 0;
        if (!in.name(owner) || !in.u16(type) || !in.u16(klass) || !in.u32(ttl) || !in.u16(length)) return {};
        const std::size_t start = in.position();
        if (!in.skip(length)) return {};
        if ((klass & ~cache_flush) != class_in) continue;

        if (type == type_ptr && same_name(owner, discovery_service)) {
            std::size_t at = start;
            std::string target;
            if (in.name_at(at, target, true) && at <= start + length) instances.emplace_back(target, ttl);
        } else if (type == type_srv && length >= 7) {
            const std::string_view data = in.slice(start, length);
            services[key(owner)].port =
                static_cast<std::uint16_t>((static_cast<std::uint8_t>(data[4]) << 8) | static_cast<std::uint8_t>(data[5]));
        } else if (type == type_txt) {
            Service& service = services[key(owner)];
            service.txt = read_txt(in.slice(start, length));
            service.has_txt = true;
        }
    }

    std::vector<HeardAnnouncement> heard;
    for (const auto& [instance, ttl] : instances) {
        const auto found = services.find(key(instance));
        if (found == services.end() || !found->second.port || !found->second.has_txt) continue;
        auto& txt = found->second.txt;
        Announcement device{txt["id"], txt["name"], *found->second.port, read_number(txt["v"]), txt["app"]};
        if (!is_device_id(device.id)) continue;
        heard.push_back({std::move(device), ttl});
    }
    return heard;
}

bool NearbyDevices::heard(const HeardAnnouncement& announcement, const std::string& address, Clock::time_point now) {
    const std::string& id = announcement.device.id;
    if (id == own_id_) return false;
    if (announcement.ttl_seconds == 0) return entries_.erase(id) > 0;
    NearbyDevice device{announcement.device, address};
    const auto expires = now + std::chrono::seconds(announcement.ttl_seconds);
    const auto found = entries_.find(id);
    if (found != entries_.end()) {
        const bool changed = found->second.device.device != device.device || found->second.device.address != address;
        found->second = {std::move(device), expires};
        return changed;
    }
    entries_.emplace(id, Entry{std::move(device), expires});
    return true;
}

bool NearbyDevices::expire(Clock::time_point now) {
    return std::erase_if(entries_, [now](const auto& entry) { return entry.second.expires <= now; }) > 0;
}

std::vector<NearbyDevice> NearbyDevices::devices() const {
    std::vector<NearbyDevice> list;
    for (const auto& [id, entry] : entries_) list.push_back(entry.device);
    std::stable_sort(list.begin(), list.end(), [](const NearbyDevice& a, const NearbyDevice& b) {
        return a.device.name < b.device.name;
    });
    return list;
}

bool QuerySchedule::due(Clock::time_point now) {
    if (now < next_) return false;
    next_ = now + interval_;
    interval_ = std::min(interval_ * 2, longest_);
    return true;
}

void QuerySchedule::hurry(Clock::time_point now) {
    interval_ = std::chrono::seconds(1);
    next_ = std::min(next_, now);
}

}  // namespace edgecross::core
