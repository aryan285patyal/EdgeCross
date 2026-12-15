#include "edgecross/core/pairing_api.hpp"

#include <gtest/gtest.h>

#include "edgecross/core/link_session.hpp"

#include <string>
#include <vector>

using namespace edgecross::core;
using nlohmann::json;

namespace {

class PairingApiTest : public ::testing::Test {
protected:
    PairingApiTest() {
        PairingApi api;
        api.show_code = [this] { ++shown; };
        api.enter_code = [this](const ConnectTo& address, std::uint32_t code) {
            entered.push_back({address, code});
        };
        api.cancel = [this] { ++cancelled; };
        api.devices = [this] { return devices; };
        api.remove_device = [this](const std::string& id) { return remove_paired_device(devices, id).has_value(); };
        api.connected_device = [this] { return connected; };
        api.round_trip = [this] { return round_trip; };
        api.nearby = [this] { return nearby; };
        register_pairing_methods(dispatcher, std::move(api));
    }

    json call(const std::string& method, const json& params = json::object()) {
        const json request{{"jsonrpc", "2.0"}, {"id", 1}, {"method", method}, {"params", params}};
        return json::parse(dispatcher.handle(request.dump()).value());
    }

    JsonRpcDispatcher dispatcher;
    int shown = 0;
    int cancelled = 0;
    std::vector<std::pair<ConnectTo, std::uint32_t>> entered;
    std::optional<std::string> connected;
    std::optional<std::chrono::microseconds> round_trip;
    NearbyList nearby;
    std::vector<PairedDevice> devices{{"Ubuntu", {1, 2}, ConnectTo{"10.0.0.2", 24850}}, {"Laptop", {3}, std::nullopt}};
};

}  // namespace

TEST_F(PairingApiTest, ShowsAndCancels) {
    EXPECT_EQ(call("pairing.showCode")["result"], json::object());
    EXPECT_EQ(call("pairing.cancel")["result"], json::object());
    EXPECT_EQ(shown, 1);
    EXPECT_EQ(cancelled, 1);
}

TEST_F(PairingApiTest, EntersTheCodeForAnAddress) {
    EXPECT_EQ(call("pairing.enterCode", {{"address", "ubuntu.local"}, {"code", "123 456"}})["result"], json::object());
    ASSERT_EQ(entered.size(), 1u);
    EXPECT_EQ(entered[0].first, (ConnectTo{"ubuntu.local", default_link_port}));
    EXPECT_EQ(entered[0].second, 123456u);
}

TEST_F(PairingApiTest, SaysWhatIsWrongWithTheInput) {
    const json bad_code = call("pairing.enterCode", {{"address", "pc"}, {"code", "12"}});
    EXPECT_EQ(bad_code["error"]["code"], rpc_error::invalid_params);
    EXPECT_EQ(bad_code["error"]["message"], "The code has 6 digits.");
    const json bad_address = call("pairing.enterCode", {{"address", "pc:x"}, {"code", "123456"}});
    EXPECT_EQ(bad_address["error"]["message"], "The port in the address is not a number.");
    EXPECT_EQ(call("pairing.enterCode")["error"]["code"], rpc_error::invalid_params);
    EXPECT_TRUE(entered.empty());
}

TEST_F(PairingApiTest, ListsAndRemovesPairedDevices) {
    const json list = call("devices.list")["result"]["devices"];
    ASSERT_EQ(list.size(), 2u);
    EXPECT_EQ(list[0], (json{{"id", device_id({1, 2})},
                             {"name", "Ubuntu"},
                             {"address", "10.0.0.2:24850"},
                             {"connected", false},
                             {"latencyMs", nullptr}}));
    EXPECT_EQ(list[1], (json{{"id", device_id({3})}, {"name", "Laptop"}, {"connected", false}, {"latencyMs", nullptr}}));

    EXPECT_EQ(call("devices.remove", {{"id", device_id({3})}})["result"], json::object());
    EXPECT_EQ(call("devices.list")["result"]["devices"].size(), 1u);
    EXPECT_EQ(call("devices.remove", {{"id", device_id({3})}})["error"]["message"], "No paired device has this id.");
}

TEST_F(PairingApiTest, TheConnectedDeviceShowsItsLatency) {
    connected = device_id({1, 2});
    round_trip = std::chrono::microseconds(2345);
    const json list = call("devices.list")["result"]["devices"];
    EXPECT_EQ(list[0]["connected"], true);
    EXPECT_EQ(list[0]["latencyMs"], 2.3);
    EXPECT_EQ(list[1]["connected"], false);
    EXPECT_EQ(list[1]["latencyMs"], nullptr);

    round_trip.reset();  // the other device does not answer Pings
    EXPECT_EQ(call("devices.list")["result"]["devices"][0]["latencyMs"], nullptr);
}

TEST_F(PairingApiTest, ListsNearbyDevicesAndSaysWhichArePaired) {
    nearby.devices = {
        {{device_id({1, 2}), "Ubuntu", 24850, link_protocol_version, "0.3.0"}, "192.168.1.5"},
        {{"0123456789abcdef", "Old PC", 24850, 1, "0.1.0"}, "192.168.1.7"},
        {{"fedcba9876543210", "Windows", 0, link_protocol_version, "0.3.0"}, "192.168.1.8"},
    };
    const json result = call("devices.nearby")["result"];
    EXPECT_EQ(result["error"], nullptr);
    const json list = result["devices"];
    ASSERT_EQ(list.size(), 3u);
    EXPECT_EQ(list[0], (json{{"id", device_id({1, 2})},
                             {"name", "Ubuntu"},
                             {"ip", "192.168.1.5"},
                             {"address", "192.168.1.5:24850"},
                             {"paired", true},
                             {"appVersion", "0.3.0"},
                             {"compatible", true}}));
    EXPECT_EQ(list[1]["paired"], false);
    EXPECT_EQ(list[1]["compatible"], false);
    EXPECT_FALSE(list[2].contains("address"));  // it does not accept pairing
}

TEST_F(PairingApiTest, SaysWhyNoDevicesCanBeFound) {
    nearby.error = "Cannot look for other devices: cannot use UDP port 5353.";
    const json result = call("devices.nearby")["result"];
    EXPECT_EQ(result["devices"], json::array());
    EXPECT_EQ(result["error"], nearby.error);
}
