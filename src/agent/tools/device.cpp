// The device tool: this device's own settings: volume, brightness, spoken replies, and its status.
#include "agent/tools/common.h"

#include <algorithm>

#include "core/settings.h"
#include "platform/audio.h"
#include "platform/display.h"
#include "platform/net_status.h"
#include "platform/power.h"

namespace tools {

namespace {

// The network the device is on. On a hotel's or a café's network its name is someone else's words: cleaned as kept text
// is (clean_text), no longer than a Wi-Fi name can be (32 bytes), and given on its own, as data. It is not counted as
// text from outside: the smart_home tool exists only on networks the user has set up, whose names are the user's own,
// and marking every status read would make every change after it ask (docs/tools/device.md).
json wifi_json(const net_status::WiFi &wifi) {
    json out = {{"network", util::truncate_utf8(clean_text(wifi.ssid), 32, "")}};
    double signal = 0;
    if (util::to_number(wifi.signal, signal)) out["signal_percent"] = clamp_int(signal, 0, 100);
    return out;
}

std::string t_device(const json &a, Context &) {
    const std::string setting = util::lower(str_arg(a, "setting"));
    const Settings s = Settings::get();
    if (setting.empty() || setting == "status") {
        json out = {{"volume_percent", s.volume}, {"brightness_percent", s.brightness},
                    {"spoken_replies", s.speak_replies}, {"timezone", s.timezone.empty() ? util::system_timezone() : s.timezone}};
        const int batt = power::battery().percent;
        if (batt >= 0) out["battery_percent"] = batt;
        // The list Network Manager already has: asking it to scan again takes seconds, and on this
        // radio a scan also interrupts Bluetooth audio.
        const net_status::WiFi wifi = net_status::wifi(4000);
        if (wifi.connected) out["wifi"] = wifi_json(wifi);
        return out.dump(-1, ' ', false, json::error_handler_t::replace);
    }
    double value = 0;
    const bool has_value = num_arg(a, "value", value);
    if (setting == "volume" || setting == "brightness") {
        if (!has_value) return fail("value is required: a number from 0 to 100");
        const int v = clamp_int(value, 0, 100);
        const Settings now = Settings::update([&](Settings &st) {
            if (setting == "volume") st.volume = v;
            else st.brightness = std::max(5, v);
        });
        if (setting == "volume") { if (!dry_run()) audio::set_volume(v); }
        else if (!dry_run()) display::set_brightness(now.brightness);
        return setting + " set to " + std::to_string(setting == "volume" ? now.volume : now.brightness) + "%";
    }
    if (setting == "spoken_replies") {
        // Said up front in "say", the outcome has to be what was asked for, never a toggle.
        bool on;
        if (a.contains("on") && (a["on"].is_boolean() || a["on"].is_string())) on = bool_arg(a, "on", true);
        else if (has_value) on = value != 0;
        else return fail("on is required for spoken_replies: true to speak answers aloud, false for text only");
        Settings::update([on](Settings &st) { st.speak_replies = on; });
        return std::string("spoken replies ") + (on ? "on" : "off");
    }
    return fail("setting must be status, volume, brightness or spoken_replies");
}

// The status returns something the model has not seen yet (the battery level), so the answer has to be
// written after the result.
bool say_confirms(const json &args, const std::string &) {
    const std::string setting = util::lower(str_arg(args, "setting"));
    return !setting.empty() && setting != "status";
}

}  // namespace

Tool make_device() {
    return {"device", "Adjusting the device",
            "Read or change the settings of this device, the one you run on: its volume is how loud you speak and play, its "
            "screen is yours. setting=status reports battery, Wi-Fi, volume and brightness.",
            obj({{"setting", E("Which setting", {"status", "volume", "brightness", "spoken_replies"})},
                 {"value", N("For volume or brightness: 0 to 100")},
                 {"on", B("For spoken_replies: true to speak answers aloud, false for text only")}}, {"setting"}),
            t_device, takes_say("Omit for status.", say_confirms)};
}

}  // namespace tools
