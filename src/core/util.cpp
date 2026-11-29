#include "core/util.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <mutex>
#include <regex>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

namespace util {

std::string home_dir() {
    const char *h = getenv("HOME");
    return h && *h ? h : "/tmp";
}

static std::string xdg(const char *var, const char *fallback) {
    const char *v = getenv(var);
    std::string base = v && *v ? v : home_dir() + fallback;
    return base + "/zero-bot";
}

std::string config_dir() { return xdg("XDG_CONFIG_HOME", "/.config"); }
std::string data_dir() { return xdg("XDG_DATA_HOME", "/.local/share"); }
std::string cache_dir() { return xdg("XDG_CACHE_HOME", "/.cache"); }

void make_dirs(const std::string &path) {
    std::string cur;
    for (size_t i = 0; i <= path.size(); ++i) {
        if (i == path.size() || path[i] == '/') {
            if (!cur.empty()) mkdir(cur.c_str(), 0700);
        }
        if (i < path.size()) cur += path[i];
    }
}

bool read_file(const std::string &path, std::string &out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

bool write_file_atomic(const std::string &path, const std::string &data, int mode) {
    const size_t slash = path.rfind('/');
    if (slash != std::string::npos) make_dirs(path.substr(0, slash));
    // A temporary file of its own beside the file (NAME.tmp.XXXXXX): two threads saving one file at
    // once each write a whole copy, and the last to finish is the one kept. With one shared
    // NAME.tmp, one could rename the other's half-written copy into place.
    std::string tmp = path + ".tmp.XXXXXX";
    const int fd = mkostemp(&tmp[0], O_CLOEXEC);
    if (fd < 0) return false;
    fchmod(fd, static_cast<mode_t>(mode));
    FILE *fp = fdopen(fd, "wb");
    if (!fp) { close(fd); unlink(tmp.c_str()); return false; }
    // Every step has to work before the new file takes the old one's place: on a full disk a
    // small file's data only fails to go in at the flush, and a short file would replace a whole one.
    bool ok = fwrite(data.data(), 1, data.size(), fp) == data.size();
    ok = fflush(fp) == 0 && ok;
    if (ok && fsync(fileno(fp)) != 0 && errno != EINVAL) ok = false;   // EINVAL: a file system that cannot sync
    ok = fclose(fp) == 0 && ok;
    if (!ok || rename(tmp.c_str(), path.c_str()) != 0) { unlink(tmp.c_str()); return false; }
    return true;
}

json load_json(const std::string &path, const json &fallback) {
    std::string text;
    if (!read_file(path, text)) return fallback;
    json j = json::parse(text, nullptr, false);
    return j.is_discarded() ? fallback : j;
}

bool save_json(const std::string &path, const json &value) {
    return write_file_atomic(path, value.dump(2, ' ', false, json::error_handler_t::replace));
}

bool json_too_deep(const std::string &text, int max) {
    int depth = 0;
    bool in_string = false, escaped = false;
    for (const char c : text) {
        if (in_string) {
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == '"') in_string = false;
        } else if (c == '"') {
            in_string = true;
        } else if (c == '[' || c == '{') {
            if (++depth > max) return true;
        } else if (c == ']' || c == '}') {
            --depth;
        }
    }
    return false;
}

json parse_untrusted_json(const std::string &text, int max_depth) {
    if (json_too_deep(text, max_depth)) return json(json::value_t::discarded);
    return json::parse(text, nullptr, false);
}

std::string trim(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

bool to_number(const std::string &text, double &out) {
    const std::string s = trim(text);
    // Only what a decimal number is written with: strtod alone would also read hexadecimal, "inf" and
    // "nan", and stop happily at the first character that is not part of a number.
    if (s.empty() || s.find_first_not_of("+-.0123456789eE") != std::string::npos) return false;
    char *end = nullptr;
    const double v = strtod(s.c_str(), &end);
    if (end != s.c_str() + s.size() || !std::isfinite(v)) return false;
    out = v;
    return true;
}

std::string lower(const std::string &s) {
    std::string out = s;
    for (char &c : out) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return out;
}

std::vector<std::string> split(const std::string &s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) { out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    out.push_back(cur);
    return out;
}

std::string plain(const std::string &text) {
    std::string out;
    for (const char c : lower(text))
        if (isalnum(static_cast<unsigned char>(c)) || (c & 0x80)) out += c;
        else if (!out.empty() && out.back() != ' ') out += ' ';
    return trim(out);
}

bool contains_ci(const std::string &haystack, const std::string &needle) {
    return lower(haystack).find(lower(needle)) != std::string::npos;
}

std::string truncate_utf8(const std::string &s, size_t max_bytes, const char *ellipsis) {
    if (s.size() <= max_bytes) return s;
    size_t cut = max_bytes;
    while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) --cut;
    return s.substr(0, cut) + ellipsis;
}

std::string blank_out(const std::string &text, const std::vector<std::string> &secrets) {
    std::vector<std::string> found;
    for (const std::string &s : secrets)
        if (const std::string t = trim(s); t.size() >= 6 && text.find(t) != std::string::npos) found.push_back(t);
    if (found.empty()) return text;
    std::string out;
    for (size_t i = 0; i < text.size();) {
        size_t hit = 0;
        for (const std::string &secret : found)
            if (secret.size() > hit && text.compare(i, secret.size(), secret) == 0) hit = secret.size();
        if (hit) { out += "[removed]"; i += hit; }
        else out += text[i++];
    }
    return out;
}

void append_utf8(std::string &out, uint32_t cp) {
    if (cp < 0x80) out += static_cast<char>(cp);
    else if (cp < 0x800) { out += static_cast<char>(0xC0 | (cp >> 6)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12)); out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18)); out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

size_t utf8_at(const unsigned char *p, size_t n, size_t i, uint32_t &cp) {
    const unsigned char c = p[i];
    if (c < 0x80) {
        cp = c;
        return 1;
    }
    size_t len;
    uint32_t min;
    if ((c & 0xE0) == 0xC0) len = 2, cp = c & 0x1F, min = 0x80;
    else if ((c & 0xF0) == 0xE0) len = 3, cp = c & 0x0F, min = 0x800;
    else if ((c & 0xF8) == 0xF0) len = 4, cp = c & 0x07, min = 0x10000;
    else return 0;
    if (n - i < len) return 0;
    for (size_t k = 1; k < len; k++) {
        if ((p[i + k] & 0xC0) != 0x80) return 0;
        cp = cp << 6 | (p[i + k] & 0x3F);
    }
    if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return 0;
    return len;
}

std::string sanitize_utf8(const std::string &s) {
    std::string out;
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        size_t len = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 0;
        bool good = len > 0 && i + len <= s.size();
        for (size_t k = 1; good && k < len; ++k)
            good = (static_cast<unsigned char>(s[i + k]) & 0xC0) == 0x80;
        if (good) { out.append(s, i, len); i += len; }
        else { out += '?'; ++i; }
    }
    return out;
}

std::string base64(const std::string &data) {
    static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((data.size() + 2) / 3 * 4);
    size_t i = 0;
    while (i + 2 < data.size()) {
        const uint32_t v = (static_cast<unsigned char>(data[i]) << 16) | (static_cast<unsigned char>(data[i + 1]) << 8) |
                           static_cast<unsigned char>(data[i + 2]);
        out += tbl[(v >> 18) & 63]; out += tbl[(v >> 12) & 63]; out += tbl[(v >> 6) & 63]; out += tbl[v & 63];
        i += 3;
    }
    if (i + 1 == data.size()) {
        const uint32_t v = static_cast<unsigned char>(data[i]) << 16;
        out += tbl[(v >> 18) & 63]; out += tbl[(v >> 12) & 63]; out += "==";
    } else if (i + 2 == data.size()) {
        const uint32_t v = (static_cast<unsigned char>(data[i]) << 16) | (static_cast<unsigned char>(data[i + 1]) << 8);
        out += tbl[(v >> 18) & 63]; out += tbl[(v >> 12) & 63]; out += tbl[(v >> 6) & 63]; out += '=';
    }
    return out;
}

// ---------------------------------------------------------------- time
namespace {
std::mutex g_tz_mtx;
std::string g_app_tz;  // "" = system
std::atomic<int> g_tz_changes{0};

struct TzScope {  // temporarily switch TZ; callers hold g_tz_mtx
    explicit TzScope(const std::string &iana) {
        if (iana.empty()) unsetenv("TZ"); else setenv("TZ", (":" + iana).c_str(), 1);
        tzset();
    }
    ~TzScope() {
        if (g_app_tz.empty()) unsetenv("TZ"); else setenv("TZ", (":" + g_app_tz).c_str(), 1);
        tzset();
    }
};
}  // namespace

void apply_timezone(const std::string &iana) {
    std::lock_guard<std::mutex> lk(g_tz_mtx);
    const std::string was = g_app_tz;
    g_app_tz = timezone_exists(iana) ? iana : "";
    if (g_app_tz.empty()) unsetenv("TZ"); else setenv("TZ", (":" + g_app_tz).c_str(), 1);
    tzset();
    if (g_app_tz != was) ++g_tz_changes;
}

int timezone_changes() { return g_tz_changes; }

std::string system_timezone() {
    char buf[256];
    const ssize_t n = readlink("/etc/localtime", buf, sizeof(buf) - 1);
    if (n > 0) {
        buf[n] = 0;
        const char *p = strstr(buf, "zoneinfo/");
        if (p) return p + 9;
    }
    std::string text;
    if (read_file("/etc/timezone", text)) return trim(text);
    return "UTC";
}

bool timezone_exists(const std::string &iana) {
    if (iana.empty() || iana.find("..") != std::string::npos || iana[0] == '/') return false;
    // A zone is a compiled zone file. The folder also holds directories named like countries
    // ("Australia", "Brazil", "Canada") and tables ("zone.tab"), which the C library cannot load:
    // TZ set to one of them silently means UTC.
    const std::string path = "/usr/share/zoneinfo/" + iana;
    struct stat st;
    if (stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) return false;
    FILE *f = fopen(path.c_str(), "rbe");
    if (!f) return false;
    char magic[4] = {};
    const bool tzif = fread(magic, 1, 4, f) == 4 && memcmp(magic, "TZif", 4) == 0;
    fclose(f);
    return tzif;
}

std::string format_time(time_t t, const char *fmt) {
    std::lock_guard<std::mutex> lk(g_tz_mtx);
    struct tm tmv;
    localtime_r(&t, &tmv);
    char buf[96];
    strftime(buf, sizeof(buf), fmt, &tmv);
    return buf;
}

std::string format_time_in(time_t t, const char *fmt, const std::string &iana) {
    std::lock_guard<std::mutex> lk(g_tz_mtx);
    TzScope scope(iana);
    struct tm tmv;
    localtime_r(&t, &tmv);
    char buf[96];
    strftime(buf, sizeof(buf), fmt, &tmv);
    return buf;
}

std::string iso_local(time_t t) { return format_time(t, "%Y-%m-%dT%H:%M"); }

bool parse_local(const std::string &text, time_t &out) {
    int y = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0;
    std::string t = trim(text);
    for (char &c : t)
        if (c == 'T') c = ' ';
    const int n = sscanf(t.c_str(), "%d-%d-%d %d:%d:%d", &y, &mo, &d, &h, &mi, &s);
    if (n < 3 || y < 1900 || mo < 1 || mo > 12 || d < 1 || d > 31) return false;
    if (n < 5) { h = n == 4 ? h : 0; mi = 0; }
    if (n < 6) s = 0;
    // Only real dates and clock times: mktime would quietly make 31 February into 3 March and
    // 25:00 into one o'clock the next day.
    if (d > days_in_month(y, mo) || h < 0 || h > 23 || mi < 0 || mi > 59 || s < 0 || s > 59) return false;
    std::lock_guard<std::mutex> lk(g_tz_mtx);
    struct tm tmv;
    memset(&tmv, 0, sizeof(tmv));
    tmv.tm_year = y - 1900; tmv.tm_mon = mo - 1; tmv.tm_mday = d;
    tmv.tm_hour = h; tmv.tm_min = mi; tmv.tm_sec = s; tmv.tm_isdst = -1;
    out = mktime(&tmv);
    return out != static_cast<time_t>(-1);
}

LocalTime local_fields(time_t t) {
    LocalTime f;
    sscanf(format_time(t, "%Y %m %d %H %M %w").c_str(), "%d %d %d %d %d %d", &f.year, &f.month, &f.day, &f.hour, &f.minute, &f.weekday);
    return f;
}

// An hour the clocks go back over happens twice. mktime, left to choose (tm_isdst -1), takes the one its
// previous call's season suggests, so the same clock time came out an hour apart from one call to the
// next, and a daily reminder at 01:30 rang twice that night. The earlier of the two is always taken.
time_t make_local(int year, int month, int day, int hour, int minute) {
    std::lock_guard<std::mutex> lk(g_tz_mtx);
    auto make = [&](int isdst, struct tm &out) {
        memset(&out, 0, sizeof(out));
        out.tm_year = year - 1900; out.tm_mon = month - 1; out.tm_mday = day;
        out.tm_hour = hour; out.tm_min = minute; out.tm_isdst = isdst;
        return mktime(&out);
    };
    struct tm chosen, other;
    time_t t = make(-1, chosen);
    for (const int isdst : {0, 1}) {   // the other reading of the same clock time, if there is one
        const time_t u = make(isdst, other);
        if (u != -1 && u < t && other.tm_mday == chosen.tm_mday && other.tm_hour == chosen.tm_hour && other.tm_min == chosen.tm_min)
            t = u;
    }
    return t;
}

time_t start_of_day(time_t t) {
    const LocalTime f = local_fields(t);
    return make_local(f.year, f.month, f.day, 0, 0);
}

time_t add_local_days(time_t t, int days) {
    const LocalTime f = local_fields(t);
    return make_local(f.year, f.month, f.day + days, f.hour, f.minute) + t % 60;
}

int days_in_month(int year, int month) {
    static const int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month == 2 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0)) return 29;
    return kDays[(month - 1) % 12];
}

// A two-digit year more than twenty years ahead is far likelier a birth year than a plan.
int pivot_year(int two_digits) {
    const int this_year = atoi(format_time(time(nullptr), "%Y").c_str());
    const int y = 2000 + two_digits;
    return y > this_year + 20 ? y - 100 : y;
}

static std::atomic<bool> g_month_first{false};
void set_month_first(bool month_first) { g_month_first = month_first; }
bool month_first() { return g_month_first; }

std::string short_date(time_t t) { return format_time(t, month_first() ? "%a %b %-d %H:%M" : "%a %-d %b %H:%M"); }
std::string short_day(time_t t) { return format_time(t, month_first() ? "%a %b %-d %Y" : "%a %-d %b %Y"); }
std::string typed_day(time_t t) { return format_time(t, month_first() ? "%m/%d/%Y" : "%d/%m/%Y"); }
std::string typed_date(time_t t) { return format_time(t, month_first() ? "%m/%d/%Y %H:%M" : "%d/%m/%Y %H:%M"); }
const char *typed_date_hint() {
    return month_first() ? "Month/day/year hour:minute, 24-hour clock" : "Day/month/year hour:minute, 24-hour clock";
}

// The year a typed or spoken date means: a two-digit year in full (pivot_year), and with none given,
// the next time that day and month come round (this year, or next year once the day has gone by).
static int year_meant(bool has_year, int y, int mo, int d) {
    if (has_year) return y < 100 ? pivot_year(y) : y;
    char month_day[24];
    snprintf(month_day, sizeof(month_day), "%02d-%02d", mo, d);
    const int this_year = atoi(format_time(time(nullptr), "%Y").c_str());
    return month_day < format_time(time(nullptr), "%m-%d") ? this_year + 1 : this_year;
}

bool parse_typed(const std::string &text, time_t &out) {
    std::string t = trim(text);
    for (char &c : t)
        if (c == 'T' || c == ',') c = ' ';
    int a = 0, b = 0, y = 0, h = 0, mi = 0, used = 0;
    char s1 = 0, s2 = 0;
    // A leading four-digit year is the unambiguous form whatever the setting.
    if (sscanf(t.c_str(), "%d%c", &a, &s1) == 2 && a >= 1900 && s1 == '-') return parse_local(t, out);
    auto is_sep = [](char c) { return c == '/' || c == '.' || c == '-'; };
    bool has_year = false;
    if (sscanf(t.c_str(), "%d%c%d%c%d%n", &a, &s1, &b, &s2, &y, &used) == 5 && is_sep(s1) && s2 == s1) {
        has_year = true;
    } else if (sscanf(t.c_str(), "%d%c%d%n", &a, &s1, &b, &used) == 3 && is_sep(s1)) {
        y = 0;
    } else {
        return false;
    }
    const std::string rest = trim(t.substr(static_cast<size_t>(used)));
    if (!rest.empty()) {
        char colon = 0;
        const int n = sscanf(rest.c_str(), "%d%c%d", &h, &colon, &mi);
        if (n == 1) mi = 0;
        else if (n != 3 || (colon != ':' && colon != '.')) return false;
        if (h < 0 || h > 23 || mi < 0 || mi > 59) return false;
    }
    const int d = month_first() ? b : a, mo = month_first() ? a : b;
    if (mo < 1 || mo > 12 || d < 1 || d > 31) return false;
    y = year_meant(has_year, y, mo, d);
    if (y < 1900) return false;
    char iso[40];
    snprintf(iso, sizeof(iso), "%04d-%02d-%02d %02d:%02d", y, mo, d, h, mi);
    if (!parse_local(iso, out)) return false;
    return format_time(out, "%d") == (d < 10 ? "0" : "") + std::to_string(d);   // rejects 31/02
}

std::string spell_numeric_dates(const std::string &text) {
    // day/month or month/day, optionally with a year; "." and "-" only count in the three-part form,
    // where they cannot be a decimal or a range.
    static const std::regex pattern(R"((\d{1,2})([/.\-])(\d{1,2})(?:\2(\d{4}|\d{2}))?(?![0-9])(?![/.\-][0-9]))");
    static const char *const kCues[] = {"on", "for", "from", "until", "till", "by", "since", "before", "after", "date",
                                        "dated", "starting", "ending", "through", "to", "el", "le", "am", "il", "em"};
    // A message that is plainly about a date makes any day/month pair in it one.
    bool about_dates = false;
    {
        const std::string low = lower(text);
        for (const char *word : {"birthday", "anniversary", "born", "calendar", "appointment", "remind", "meeting", "flight"})
            about_dates = about_dates || low.find(word) != std::string::npos;
    }
    std::string out;
    size_t copied = 0;
    for (std::sregex_iterator it(text.begin(), text.end(), pattern), end; it != end; ++it) {
        const std::smatch &m = *it;
        const size_t at = static_cast<size_t>(m.position(0)), after = at + static_cast<size_t>(m.length(0));
        if (at > 0 && (isalnum(static_cast<unsigned char>(text[at - 1])) || strchr("/.-", text[at - 1]))) continue;
        const bool has_year = m[4].matched;
        if (!has_year) {
            if (m[2].str() != "/") continue;
            // Two numbers and a slash is as likely a fraction; take it as a date only where one is expected.
            size_t w_end = at;
            while (w_end > 0 && text[w_end - 1] == ' ') --w_end;
            size_t w_start = w_end;
            while (w_start > 0 && isalpha(static_cast<unsigned char>(text[w_start - 1]))) --w_start;
            const std::string before = lower(text.substr(w_start, w_end - w_start));
            bool cued = about_dates;
            for (const char *cue : kCues) cued = cued || before == cue;
            const std::string rest = lower(text.substr(after, 4));
            cued = cued || rest == " at " || rest == " at";
            cued = cued || (copied > 0 && (before == "and" || before == "or"));   // "on 3/4 and 5/4"
            if (!cued) continue;
        }
        const int a = atoi(m[1].str().c_str()), b = atoi(m[3].str().c_str());
        int d = month_first() ? b : a, mo = month_first() ? a : b;
        if (mo > 12 && d <= 12) std::swap(d, mo);   // only one reading is a real date
        if (mo < 1 || mo > 12 || d < 1 || d > 31) continue;
        const int y = year_meant(has_year, has_year ? atoi(m[4].str().c_str()) : 0, mo, d);
        time_t when = 0;
        char iso[40];
        snprintf(iso, sizeof(iso), "%04d-%02d-%02d 12:00", y, mo, d);
        if (y < 1900 || !parse_local(iso, when) || atoi(format_time(when, "%d").c_str()) != d) continue;
        out += text.substr(copied, after - copied);
        out += " (" + format_time(when, month_first() ? "%A, %B %-d, %Y" : "%A %-d %B %Y") + ")";
        copied = after;
    }
    return copied == 0 ? text : out + text.substr(copied);
}

std::string friendly_day(time_t t) {
    const time_t now = time(nullptr);
    const std::string day = format_time(t, "%Y-%m-%d");
    if (day == format_time(now, "%Y-%m-%d")) return "Today";
    if (day == format_time(add_local_days(now, 1), "%Y-%m-%d")) return "Tomorrow";
    return format_time(t, month_first() ? "%a %b %-d" : "%a %-d %b");
}

std::string friendly_when(time_t t) { return friendly_day(t) + " " + format_time(t, "%H:%M"); }

}  // namespace util
