// The weather tool: the weather now and a daily forecast for a place.
#include "agent/tools/common.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <optional>
#include <vector>

#include "agent/experiment.h"
#include "agent/tools/places.h"
#include "agent/tools/web.h"
#include "core/settings.h"

namespace tools {

namespace {

const char *weather_text(int code) {
    switch (code) {
        case 0: return "clear sky";
        case 1: return "mainly clear";
        case 2: return "partly cloudy";
        case 3: return "overcast";
        case 45: case 48: return "fog";
        case 51: case 53: case 55: return "drizzle";
        case 56: case 57: return "freezing drizzle";
        case 61: return "light rain";
        case 63: return "rain";
        case 65: return "heavy rain";
        case 66: case 67: return "freezing rain";
        case 71: return "light snow";
        case 73: return "snow";
        case 75: return "heavy snow";
        case 77: return "snow grains";
        case 80: case 81: return "rain showers";
        case 82: return "violent rain showers";
        case 85: case 86: return "snow showers";
        case 95: return "thunderstorm";
        case 96: case 99: return "thunderstorm with hail";
        default: return "unknown conditions";
    }
}

std::string fmt1(double v) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%.1f", v);
    return buf;
}

// The picture of a weather code on the card: the same codes as weather_text's words.
card::Icon weather_icon(int code) {
    if (code == 0 || code == 1) return card::Icon::Sun;
    if (code == 2 || code == 3) return card::Icon::Cloud;
    if (code == 45 || code == 48) return card::Icon::Fog;
    if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) return card::Icon::Rain;
    if ((code >= 71 && code <= 77) || code == 85 || code == 86) return card::Icon::Snow;
    if (code >= 95 && code <= 99) return card::Icon::Storm;
    return card::Icon::None;
}

// The weather now and each day's, read once: the words for the model and the card on the screen are both made from
// these figures, so that they cannot disagree.
struct Now {
    int code = -1;
    double temp = 0, feels = 0, wind = 0;
    int humidity = 0;
};
struct Day {
    std::string date;   // the place's own date, YYYY-MM-DD
    int code = -1;
    json hi, lo, rain;  // null where the forecast gives none
};

Now read_now(const json &c) {
    return {jget(c, "weather_code", -1), jget(c, "temperature_2m", 0.0), jget(c, "apparent_temperature", 0.0),
            jget(c, "wind_speed_10m", 0.0), jget(c, "relative_humidity_2m", 0)};
}

std::vector<Day> read_days(const json &d) {
    std::vector<Day> days;
    for (size_t i = 0; i < d["time"].size(); ++i) {
        auto at = [&](const char *k) -> json { return d.contains(k) && i < d[k].size() ? d[k][i] : json(); };
        days.push_back({d["time"][i].get<std::string>(), at("weather_code").is_number() ? at("weather_code").get<int>() : -1,
                        at("temperature_2m_max"), at("temperature_2m_min"), at("precipitation_probability_max")});
    }
    return days;
}

std::string now_text(const Now &n, const std::string &deg, const std::string &wind) {
    return std::string(weather_text(n.code)) + ", " + fmt1(n.temp) + deg + " (feels like " + fmt1(n.feels) + deg + "), wind " +
           fmt1(n.wind) + wind + ", humidity " + std::to_string(n.humidity) + "%";
}

// A day without a rain chance says so: left out, the model filled the gap with a figure of its own ("60% or more")
// and set a reminder that hung on it (scored case review_rain_missing, three runs in three).
std::string day_text(const Day &d, const std::string &deg) {
    return d.date + ": " + weather_text(d.code) + ", " + (d.lo.is_number() ? fmt1(d.lo.get<double>()) : "?") + " to " +
           (d.hi.is_number() ? fmt1(d.hi.get<double>()) : "?") + deg +
           (d.rain.is_number() ? ", rain chance " + std::to_string(d.rain.get<int>()) + "%" : ", rain chance not given");
}

// A temperature on the card: whole degrees, or a dash where the words say "?".
std::string degrees(double v) { return std::to_string(std::lround(v)) + "°"; }
std::string degrees(const json &v) { return v.is_number() ? degrees(v.get<double>()) : "–"; }

// A forecast's day on the card: "Today" only when it is the device's date too (the forecast's dates are the place's).
std::string day_label(const std::string &date) {
    time_t t = 0;
    if (date == util::format_time(time(nullptr), "%Y-%m-%d")) return "Today";
    return util::parse_local(date, t) ? util::format_time(t, "%a") : date;
}

// The card (agent/card.h): for one day, the weather now large with the day's range beside it; for more, the weather
// now on a line and a column per day. Without the weather now, a single day makes no card.
card::Card weather_card(const std::string &place, const Now *now, const std::vector<Day> &days, bool imperial) {
    card::Card c;
    c.title = place;
    const std::string unit = imperial ? "F" : "";
    if (days.size() >= 2) {
        c.columns = true;
        if (now) {
            c.now.icon = weather_icon(now->code);
            c.now.value = degrees(now->temp) + unit;
            c.now.detail = weather_text(now->code);
            c.now.extra = "feels " + degrees(now->feels);
        }
        for (const Day &d : days) {
            card::Row r;
            r.key = d.date;
            r.label = day_label(d.date);
            r.icon = weather_icon(d.code);
            r.value = degrees(d.hi);
            r.detail = degrees(d.lo);
            if (d.rain.is_number()) r.extra = std::to_string(d.rain.get<int>()) + "%";
            c.rows.push_back(r);
        }
        return c;
    }
    if (!now) return c;
    card::Row r;
    r.icon = weather_icon(now->code);
    r.value = degrees(now->temp) + unit;
    r.detail = weather_text(now->code);
    r.detail[0] = static_cast<char>(toupper(static_cast<unsigned char>(r.detail[0])));
    c.rows.push_back(r);
    if (!days.empty())
        c.lines.push_back("High " + degrees(days[0].hi) + ", low " + degrees(days[0].lo) +
                          (days[0].rain.is_number() ? ", rain " + std::to_string(days[0].rain.get<int>()) + "%" : ""));
    c.lines.push_back("Feels " + degrees(now->feels) + ", wind " + std::to_string(std::lround(now->wind)) +
                      (imperial ? " mph" : " km/h"));
    return c;
}

std::string t_weather(const json &a, Context &ctx) {
    std::string where = str_arg(a, "location");
    std::string country;
    if (where.empty()) { where = Settings::get().home_city; country = Settings::get().home_country; }
    if (where.empty()) return fail("no location given and no home city is set; ask the user where they are");
    double days_d = 3;
    num_arg(a, "days", days_d);
    const int days = clamp_int(days_d, 1, 7);
    Place p;
    std::string err;
    if (!geocode(where, p, err, ctx, country)) return fail(err);
    const bool imperial = Settings::get().units == "imperial";
    char url[512];
    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f&timezone=auto&forecast_days=%d"
             "&current=temperature_2m,apparent_temperature,weather_code,wind_speed_10m,relative_humidity_2m"
             "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,sunrise,sunset%s",
             p.lat, p.lon, days, imperial ? "&temperature_unit=fahrenheit&wind_speed_unit=mph" : "");
    const json j = fetch_json(experiment::web(url), err, ctx);
    if (!err.empty()) return fail(err);
    const std::string deg = imperial ? "F" : "C", wind = imperial ? " mph" : " km/h";
    const std::string place = p.name + (p.country.empty() ? "" : ", " + p.country);
    json out = {{"place", place}};
    std::optional<Now> now;
    if (j.contains("current")) {
        now = read_now(j["current"]);
        out["now"] = now_text(*now, deg, wind);
    }
    std::vector<Day> forecast;
    if (j.contains("daily") && j["daily"].contains("time")) {
        forecast = read_days(j["daily"]);
        json arr = json::array();
        for (const Day &d : forecast) arr.push_back(day_text(d, deg));
        out["forecast"] = arr;
    }
    card::add(ctx.cards, weather_card(place, now ? &*now : nullptr, forecast, imperial));
    return out.dump();
}

}  // namespace

Tool make_weather() {
    return {"weather", "Checking the weather",
            "Current weather and a daily forecast for a place.",
            obj({{"location", S("City or town, optionally with country. Omit to use the user's home city.")},
                 {"days", N("Forecast length in days, 1 to 7 (default 3)")}}), t_weather};
}

}  // namespace tools
