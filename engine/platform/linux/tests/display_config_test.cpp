#include "display_config.hpp"

#include <gtest/gtest.h>

#include <string>

using namespace edgecross;

namespace {

GVariant* parse(const char* type, const std::string& text) {
    GError* error = nullptr;
    GVariant* value = g_variant_parse(G_VARIANT_TYPE(type), text.c_str(), nullptr, nullptr, &error);
    if (value == nullptr) {
        ADD_FAILURE() << error->message;
        g_error_free(error);
    }
    return value;
}

std::vector<core::Monitor> monitors_from(const std::string& screens, const std::string& logical,
                                         const std::string& outputs, const std::string& properties = "") {
    GVariant* state = parse(platform::display_state_type,
                            "(1, [" + screens + "], [" + logical + "], {" + properties + "})");
    GVariant* resources = parse(platform::display_resources_type, "(1, [], [" + outputs + "], [], 8192, 8192)");
    if (state == nullptr || resources == nullptr) return {};
    auto monitors = platform::monitors_from_display_config(state, resources);
    g_variant_unref(resources);
    g_variant_unref(state);
    return monitors;
}

// A connected screen with the mode it shows and one it does not.
std::string screen(const std::string& name, const std::string& size) {
    return "(('" + name + "', 'V', 'P', 'S'), [('other', 640, 480, 60.0, 1.0, [1.0], {}), ('now', " + size +
           ", 60.0, 1.0, [1.0], {'is-current': <true>})], {})";
}

std::string shown_on(const std::string& name) { return "('" + name + "', 'V', 'P', 'S')"; }

std::string output(const std::string& name, int width_mm, int height_mm) {
    return "(0, 70, 0, [0], '" + name + "', [0], [], {'width-mm': <" + std::to_string(width_mm) +
           ">, 'height-mm': <" + std::to_string(height_mm) + ">})";
}

}  // namespace

TEST(DisplayConfig, ReadsPlacesNamesAndSizes) {
    const auto monitors = monitors_from(
        screen("DP-1", "2560, 1440") + ", " + screen("HDMI-1", "1920, 1080"),
        "(0, 0, 1.0, 0, true, [" + shown_on("DP-1") + "], {}), (2560, 100, 1.0, 1, false, [" + shown_on("HDMI-1") +
            "], {})",
        output("HDMI-1", 531, 299) + ", " + output("DP-1", 597, 336));
    ASSERT_EQ(monitors.size(), 2u);
    EXPECT_EQ(monitors[0], (core::Monitor{"DP-1", {0, 0}, {2560, 1440}, {597, 336}}));
    EXPECT_EQ(monitors[1], (core::Monitor{"HDMI-1", {2560, 100}, {1080, 1920}, {299, 531}}));  // rotated
}

TEST(DisplayConfig, SizesAreInScaledPixels) {
    const std::string logical = "(0, 0, 1.5, 0, true, [" + shown_on("DP-1") + "], {})";
    const auto scaled = monitors_from(screen("DP-1", "3840, 2160"), logical, output("DP-1", 597, 336));
    ASSERT_EQ(scaled.size(), 1u);
    EXPECT_EQ(scaled[0].pixels, (core::Size{2560, 1440}));
    const auto unscaled = monitors_from(screen("DP-1", "3840, 2160"), logical, output("DP-1", 597, 336),
                                        "'layout-mode': <uint32 2>");
    ASSERT_EQ(unscaled.size(), 1u);
    EXPECT_EQ(unscaled[0].pixels, (core::Size{3840, 2160}));
}

TEST(DisplayConfig, MirroredScreensAreOneMonitorAndSwitchedOffOnesNone) {
    const auto monitors = monitors_from(
        screen("DP-1", "1920, 1080") + ", " + screen("DP-2", "1920, 1080") + ", " + screen("DP-3", "1920, 1080"),
        "(0, 0, 1.0, 0, true, [" + shown_on("DP-1") + ", " + shown_on("DP-2") + "], {})", "");
    ASSERT_EQ(monitors.size(), 1u);
    EXPECT_EQ(monitors[0].name, "DP-1");
    EXPECT_EQ(monitors[0].millimetres, (core::Size{508, 286}));  // not reported, so worked out
}
