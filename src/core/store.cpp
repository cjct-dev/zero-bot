#include "core/store.h"

#include <algorithm>

using util::jget;

Store &Store::get() {
    static Store s;
    return s;
}

static std::string path_of(const char *name) { return util::data_dir() + "/" + name; }

// A repeating reminder's first time in its file: the clock time it was set for, "YYYY-MM-DD HH:MM".
static std::string clock_text(const util::LocalTime &t) {
    char buf[40];
    snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d", t.year, t.month, t.day, t.hour, t.minute);
    return buf;
}

static bool read_clock(const std::string &text, util::LocalTime &t) {
    return sscanf(text.c_str(), "%d-%d-%d %d:%d", &t.year, &t.month, &t.day, &t.hour, &t.minute) == 5 && t.year > 0;
}

// The lists in their file. A list without a name, or an item without text (a file edited by hand), is left out.
static std::vector<UserList> read_lists(const std::string &path) {
    std::vector<UserList> out;
    for (auto &j : util::load_json(path, json::array())) {
        UserList l;
        l.name = jget(j, "name", std::string());
        l.outside = jget(j, "outside", false);
        for (auto &i : jget(j, "items", json::array())) {
            ListItem item;
            item.text = jget(i, "text", std::string());
            item.outside = jget(i, "outside", false);
            if (!item.text.empty()) l.items.push_back(item);
        }
        if (!l.name.empty() && !l.items.empty()) out.push_back(l);
    }
    return out;
}

void Store::load() {
    std::lock_guard<std::mutex> lk(mtx_);
    events_.clear(); reminders_.clear(); memories_.clear(); lists_.clear(); ended_.clear();
    timers_unsaved_ = false;
    zone_seen_ = util::timezone_changes();   // the file's next times were reckoned in the zone the app has
    clock_known_ = false;
    int max_id = 0;
    for (auto &j : util::load_json(path_of("calendar.json"), json::array())) {
        CalEvent e;
        e.id = jget(j, "id", 0); e.title = jget(j, "title", std::string());
        e.start = jget<long long>(j, "start", 0); e.end = jget<long long>(j, "end", 0);
        e.notes = jget(j, "notes", std::string()); e.remind_min = jget(j, "remind_min", -1);
        e.repeat = jget(j, "repeat", std::string()); e.all_day = jget(j, "all_day", false);
        e.alerted_for = jget<long long>(j, "alerted_for", 0);
        e.created = jget<long long>(j, "created", 0);
        e.outside = jget(j, "outside", false);
        if (jget(j, "alerted", false) && !e.alerted_for) e.alerted_for = e.start;   // files from before repeats
        if (e.id > 0 && !e.title.empty()) { events_.push_back(e); max_id = std::max(max_id, e.id); }
    }
    for (auto &j : util::load_json(path_of("reminders.json"), json::array())) {
        Reminder r;
        r.id = jget(j, "id", 0); r.text = jget(j, "text", std::string());
        r.due = jget<long long>(j, "due", 0); r.fired = jget(j, "fired", false);
        r.outside = jget(j, "outside", false);
        r.carried = true;
        if (jget(j, "kind", std::string()) == "timer") {   // records from before timers have no kind
            r.kind = "timer";
            r.started = jget<long long>(j, "started", 0);
            r.length = jget<long long>(j, "length", 0);
            // A record without a usable end (edited by hand, or damaged) gets it back from its start
            // and length, or is left out: the main loop would read an end of 0 as "no timer at all".
            if (r.due <= 0) {
                if (r.started <= 0 || r.length <= 0) continue;
                r.due = r.started + r.length;
            }
        } else {   // records from before repeats and alarms have neither: once, chimed
            r.repeat = jget(j, "repeat", std::string());
            r.alarm = jget(j, "alarm", false);
            if (!r.repeat.empty() && !read_clock(jget(j, "first", std::string()), r.first)) r.first = util::local_fields(r.due);
        }
        if (r.id > 0) { reminders_.push_back(r); max_id = std::max(max_id, r.id); }
    }
    for (auto &j : util::load_json(path_of("memory.json"), json::array())) {
        Memory m;
        m.id = jget(j, "id", 0); m.text = jget(j, "text", std::string());
        m.created = jget<long long>(j, "created", 0);
        if (m.id > 0 && !m.text.empty()) { memories_.push_back(m); max_id = std::max(max_id, m.id); }
    }
    lists_ = read_lists(path_of("lists.json"));
    next_id_ = max_id + 1;
    timers_changed();
}

void Store::save_calendar() {
    json arr = json::array();
    for (auto &e : events_) {
        json j = {{"id", e.id}, {"title", e.title}, {"start", static_cast<long long>(e.start)},
                  {"end", static_cast<long long>(e.end)}, {"notes", e.notes},
                  {"remind_min", e.remind_min}, {"repeat", e.repeat}, {"all_day", e.all_day},
                  {"alerted_for", static_cast<long long>(e.alerted_for)},
                  {"created", static_cast<long long>(e.created)}};
        if (e.outside) j["outside"] = true;   // an event without it keeps the shape it always had
        arr.push_back(j);
    }
    queue("calendar.json", std::move(arr));
}

void Store::save_reminders() {
    json arr = json::array();
    for (auto &r : reminders_) {
        json j = {{"id", r.id}, {"text", r.text}, {"due", static_cast<long long>(r.due)}, {"fired", r.fired}};
        if (r.timer()) {
            j["kind"] = r.kind;
            j["started"] = static_cast<long long>(r.started);
            j["length"] = static_cast<long long>(r.length);
        }
        // A one-off reminder that chimes keeps the shape it always had.
        if (!r.repeat.empty()) {
            j["repeat"] = r.repeat;
            j["first"] = clock_text(r.first);
        }
        if (r.alarm) j["alarm"] = true;
        if (r.outside) j["outside"] = true;
        arr.push_back(j);
    }
    queue("reminders.json", std::move(arr));
    timers_unsaved_ = false;
}

void Store::save_memory() {
    json arr = json::array();
    for (auto &m : memories_)
        arr.push_back({{"id", m.id}, {"text", m.text}, {"created", static_cast<long long>(m.created)}});
    queue("memory.json", std::move(arr));
}

void Store::save_lists() {
    json arr = json::array();
    for (auto &l : lists_) {
        json items = json::array();
        for (auto &i : l.items) {
            json j = {{"text", i.text}};
            if (i.outside) j["outside"] = true;
            items.push_back(j);
        }
        json list = {{"name", l.name}, {"items", items}};
        if (l.outside) list["outside"] = true;
        arr.push_back(list);
    }
    queue("lists.json", std::move(arr));
}

namespace {
thread_local unsigned long t_queued = 0;   // how many files this thread has queued (Store::queue), ever
}  // namespace

// Declared before a function's lock, so that it acts once the lock has been let go: writes the files
// the function queued. Only this thread's queuing counts: a read that waited for another thread's
// change to let go of the lock does not then wait for that change's file as well.
class Store::WriteAfter {
public:
    explicit WriteAfter(Store &store) : store_(store), queued_before_(t_queued) {}
    ~WriteAfter() {
        if (t_queued != queued_before_) store_.write_queued();
    }
    WriteAfter(const WriteAfter &) = delete;
    WriteAfter &operator=(const WriteAfter &) = delete;

private:
    Store &store_;
    const unsigned long queued_before_;
};

void Store::queue(const char *file, json contents) {
    queued_[file] = std::move(contents);
    ++t_queued;
}

// Writers take turns, and each takes what is queued only when its turn comes: a file is never written
// with older contents after newer ones, and a writer that finds its file already taken has waited
// for the one that took it to finish.
void Store::write_queued() {
    std::lock_guard<std::mutex> turn(write_mtx_);
    std::map<std::string, json> files;
    {
        std::lock_guard<std::mutex> lk(mtx_);
        files.swap(queued_);
    }
    for (const auto &f : files) util::save_json(path_of(f.first.c_str()), f.second);
}

// ---------------------------------------------------------------- calendar
std::vector<CalEvent> Store::events() {
    std::lock_guard<std::mutex> lk(mtx_);
    auto out = events_;
    std::sort(out.begin(), out.end(), [](const CalEvent &a, const CalEvent &b) { return a.start < b.start; });
    return out;
}

// The walk itself: `s` is `start`'s clock time.
static time_t next_time(time_t start, const util::LocalTime &s, const std::string &repeat, time_t from) {
    const bool weekdays = repeat == "weekdays";
    auto weekend = [](time_t t) { const int wd = util::local_fields(t).weekday; return wd == 0 || wd == 6; };
    if (start >= from && !(weekdays && weekend(start))) return start;
    if (repeat.empty()) return 0;
    const util::LocalTime f = util::local_fields(from);
    if (repeat == "daily" || repeat == "weekly" || weekdays) {
        const int step = repeat == "weekly" ? 7 : 1;
        // Start a little short of the target and walk up; whole days in local time, so a clock
        // change does not shift the hour. A weekend is two days more to walk.
        long k = static_cast<long>((from - start) / (86400L * step)) - 1;
        if (k < 0) k = 0;
        for (int guard = 0; guard < 9; ++guard, ++k) {
            const time_t t = util::make_local(s.year, s.month, s.day + static_cast<int>(k) * step, s.hour, s.minute);
            if (t >= from && !(weekdays && weekend(t))) return t;
        }
        return 0;
    }
    if (repeat == "monthly") {
        for (int m = std::max(s.year * 12 + s.month - 1, f.year * 12 + f.month - 2), guard = 0; guard < 4; ++m, ++guard) {
            const int year = m / 12, month = m % 12 + 1;
            const time_t t = util::make_local(year, month, std::min(s.day, util::days_in_month(year, month)), s.hour, s.minute);
            if (t >= from) return t;
        }
        return 0;
    }
    if (repeat == "yearly") {
        for (int year = std::max(s.year, f.year - 1), guard = 0; guard < 4; ++year, ++guard) {
            const time_t t = util::make_local(year, s.month, std::min(s.day, util::days_in_month(year, s.month)), s.hour, s.minute);
            if (t >= from) return t;
        }
    }
    return 0;
}

time_t next_occurrence(time_t start, const std::string &repeat, time_t from) {
    return next_time(start, util::local_fields(start), repeat, from);
}

time_t next_occurrence(const util::LocalTime &first, const std::string &repeat, time_t from) {
    return next_time(util::make_local(first.year, first.month, first.day, first.hour, first.minute), first, repeat, from);
}

int years_marked(const CalEvent &e, time_t occurrence) {
    const time_t first = e.first ? e.first : e.start;
    if (e.repeat != "yearly" || !e.created || first >= e.created - 86400) return 0;
    return std::max(0, util::local_fields(occurrence).year - util::local_fields(first).year);
}

time_t alert_base(const CalEvent &e, time_t occurrence) {
    if (!e.all_day) return occurrence;
    // 09:00 on the event's own date, built from the date rather than by adding nine hours to
    // midnight, which would give 08:00 or 10:00 on the days the clocks change.
    const util::LocalTime f = util::local_fields(occurrence);
    return util::make_local(f.year, f.month, f.day, 9, 0);
}

std::vector<CalEvent> Store::events_between(time_t from, time_t to) {
    std::vector<CalEvent> out;
    for (auto &e : events()) {
        // An all-day event is still "on" until its day is over.
        time_t at = next_occurrence(e.start, e.repeat, e.all_day ? util::start_of_day(from) : from);
        for (int n = 0; at && at < to && n < 60; ++n) {
            CalEvent one = e;
            one.first = e.start;
            one.start = at;
            if (e.end) one.end = at + (e.end - e.start);
            out.push_back(one);
            if (e.repeat.empty()) break;
            at = next_occurrence(e.start, e.repeat, at + 1);
        }
    }
    std::sort(out.begin(), out.end(), [](const CalEvent &a, const CalEvent &b) { return a.start < b.start; });
    return out;
}

int Store::add_event(CalEvent ev) {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    ev.id = next_id_++;
    ev.alerted_for = 0;
    ev.created = time(nullptr);
    events_.push_back(ev);
    save_calendar();
    return ev.id;
}

bool Store::update_event(const CalEvent &ev) {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    for (auto &e : events_)
        if (e.id == ev.id) {
            const bool moved = e.start != ev.start || e.remind_min != ev.remind_min || e.repeat != ev.repeat ||
                               e.all_day != ev.all_day;
            const time_t created = e.created ? e.created : ev.created;
            const bool outside = e.outside || ev.outside;   // an edit made from a copy read before the mark keeps it
            e = ev;
            e.created = created ? created : time(nullptr);
            e.outside = outside;
            if (moved) e.alerted_for = 0;
            save_calendar();
            return true;
        }
    return false;
}

bool Store::delete_event(int id) {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    const auto n = events_.size();
    events_.erase(std::remove_if(events_.begin(), events_.end(), [&](const CalEvent &e) { return e.id == id; }),
                  events_.end());
    if (events_.size() == n) return false;
    save_calendar();
    return true;
}

void Store::clear_events() {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    events_.clear();
    save_calendar();
}

// ---------------------------------------------------------------- reminders
std::vector<Reminder> Store::reminders() {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    follow_zone(time(nullptr));
    std::vector<Reminder> out;
    for (auto &r : reminders_)
        if (!r.fired && !r.timer()) out.push_back(r);
    std::sort(out.begin(), out.end(), [](const Reminder &a, const Reminder &b) { return a.due < b.due; });
    return out;
}

std::vector<Reminder> Store::reminders_between(time_t from, time_t to) {
    std::vector<Reminder> out;
    for (auto &r : reminders()) {
        time_t at = r.due >= from ? r.due : r.repeat.empty() ? 0 : next_occurrence(r.first, r.repeat, from);
        for (int n = 0; at && at < to && n < 60; ++n) {
            Reminder one = r;
            one.due = at;
            out.push_back(one);
            if (r.repeat.empty()) break;
            at = next_occurrence(r.first, r.repeat, at + 1);
        }
    }
    std::sort(out.begin(), out.end(), [](const Reminder &a, const Reminder &b) { return a.due < b.due; });
    return out;
}

int Store::add_reminder(const std::string &text, time_t at, const std::string &repeat, bool alarm, time_t now,
                        bool outside) {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    Reminder r;
    r.id = next_id_++; r.text = text; r.alarm = alarm; r.outside = outside;
    r.due = at;
    if (!repeat.empty()) {
        r.repeat = repeat;
        r.first = util::local_fields(at);
        r.due = next_occurrence(r.first, repeat, std::max(at, now ? now : time(nullptr)));
        if (!r.due) return 0;
    }
    reminders_.push_back(r);
    save_reminders();
    return r.id;
}

bool Store::delete_reminder(int id) {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    const auto n = reminders_.size();
    reminders_.erase(std::remove_if(reminders_.begin(), reminders_.end(), [&](const Reminder &r) { return r.id == id && !r.timer(); }),
                     reminders_.end());
    if (reminders_.size() == n) return false;
    save_reminders();
    return true;
}

void Store::clear_reminders() {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    reminders_.erase(std::remove_if(reminders_.begin(), reminders_.end(), [](const Reminder &r) { return !r.timer(); }),
                     reminders_.end());
    save_reminders();
}

// The zone has changed since the repeating reminders' next times were reckoned (set_timezone, a journey): each
// coming one is reckoned again from its first clock time in the new zone, from 14 hours before the old next
// time (the same day's clock time in the new zone lies within that, and the time before, a day or more earlier,
// has gone off already) but not before now. One already due stays due; one-off reminders are instants and stay.
void Store::follow_zone(time_t now) {
    const int zone = util::timezone_changes();
    if (zone == zone_seen_) return;
    zone_seen_ = zone;
    bool moved = false;
    for (auto &r : reminders_) {
        if (r.timer() || r.repeat.empty() || r.due <= now) continue;
        const time_t next = next_occurrence(r.first, r.repeat, std::max(r.due - 14 * 3600, now));
        if (next && next != r.due) { r.due = next; moved = true; }
    }
    if (moved) save_reminders();
}

// ---------------------------------------------------------------- timers
void Store::timers_changed() {
    bool any = false;
    time_t next = 0;
    for (auto &r : reminders_)
        if (r.timer() && (!any || r.due < next)) {
            next = r.due;
            any = true;
        }
    // 0 means "no timer" to the main loop, so an end at or before 0 (never written by the app)
    // stands as the earliest moment there is: such a timer is taken at once rather than hiding the rest.
    next_end_ = any ? std::max<time_t>(next, 1) : 0;
    ++revision_;
}

// Milliseconds as whole seconds, to the nearest, alike either way round (a step and its undoing).
static time_t whole_seconds(long long ms) { return static_cast<time_t>((ms + (ms > 0 ? 500 : -500)) / 1000); }

void Store::follow_clock(long long wall_ms, long long steady_ms) {
    const long long offset = wall_ms - steady_ms;
    // The usual case, on every tick: no step, and no lock (only this thread changes the offset).
    const long long drift = offset - clock_offset_;
    if (clock_known_ && drift > -kClockStepMs && drift < kClockStepMs) {
        clock_offset_ = offset;
        return;
    }
    // The wall clock has been set, or this is the first reading. The offset changes together with
    // the timers, under the lock: a timer being started on another thread meanwhile (see reckon) is
    // reckoned either by the old clock and moved with the rest, or by the new one and left alone.
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    const long long step = offset - clock_offset_.exchange(offset);
    if (!clock_known_.exchange(true) || (step > -kClockStepMs && step < kClockStepMs)) return;
    // A timer set in this run was reckoned by the clock as it was, so it moves with it and still
    // ends when its length has passed; so does what ended recently, so "ended at" and "give it five
    // more minutes" stay right.
    const time_t shift = whole_seconds(step);
    bool moved = false;
    for (auto &r : reminders_)
        if (r.timer() && !r.carried) {
            r.due += shift;
            r.started += shift;
            moved = true;
        }
    for (auto &r : ended_)
        if (!r.carried) r.due += shift;
    if (!moved) return;
    save_reminders();
    timers_changed();
}

time_t Store::reckon(time_t now, long long &offset_ms) {
    std::lock_guard<std::mutex> lk(mtx_);
    return reckon_locked(now, offset_ms);
}

bool Store::clock_stepped(long long offset_ms) const {
    if (offset_ms == kNoClock || !clock_known_) return false;
    const long long step = offset_ms - clock_offset_;
    return step <= -kClockStepMs || step >= kClockStepMs;
}

time_t Store::reckon_locked(time_t now, long long &offset_ms) const {
    if (offset_ms == kNoClock || !clock_known_) return now;
    const long long step = clock_offset_ - offset_ms;
    offset_ms = clock_offset_;
    if (step > -kClockStepMs && step < kClockStepMs) return now;
    return now + whole_seconds(step);
}

std::vector<Reminder> Store::timers() {
    std::lock_guard<std::mutex> lk(mtx_);
    std::vector<Reminder> out;
    for (auto &r : reminders_)
        if (r.timer()) out.push_back(r);
    std::stable_sort(out.begin(), out.end(), [](const Reminder &a, const Reminder &b) { return a.due < b.due; });
    return out;
}

int Store::add_timer(const std::string &label, long seconds, time_t now, long long offset_ms, bool outside) {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    if (std::count_if(reminders_.begin(), reminders_.end(), [](const Reminder &r) { return r.timer(); }) >= kMaxTimers)
        return 0;
    now = reckon_locked(now, offset_ms);   // by the clock the other timers go by, should it have been set meanwhile
    Reminder r;
    r.id = next_id_++;
    r.text = label;
    r.kind = "timer";
    r.started = now;
    r.length = seconds;
    r.due = now + seconds;
    r.outside = outside;
    reminders_.push_back(r);
    save_reminders();
    timers_changed();
    return r.id;
}

bool Store::extend_timer(int id, long seconds, bool outside) {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    for (auto &r : reminders_)
        if (r.id == id && r.timer()) {
            r.due += seconds;
            r.length += seconds;
            r.outside = r.outside || outside;
            save_reminders();
            timers_changed();
            return true;
        }
    return false;
}

bool Store::delete_timer(int id) {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    const auto n = reminders_.size();
    reminders_.erase(std::remove_if(reminders_.begin(), reminders_.end(), [&](const Reminder &r) { return r.id == id && r.timer(); }),
                     reminders_.end());
    if (reminders_.size() == n) return false;
    save_reminders();
    timers_changed();
    return true;
}

int Store::clear_timers() {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    const auto n = reminders_.size();
    reminders_.erase(std::remove_if(reminders_.begin(), reminders_.end(), [](const Reminder &r) { return r.timer(); }),
                     reminders_.end());
    const int gone = static_cast<int>(n - reminders_.size());
    if (gone) {
        save_reminders();
        timers_changed();
    }
    return gone;
}

std::vector<Reminder> Store::take_ended_timers(time_t now) {
    std::lock_guard<std::mutex> lk(mtx_);
    std::vector<Reminder> out;
    for (auto &r : reminders_)
        if (r.timer() && r.due <= now) out.push_back(r);
    if (out.empty()) return out;
    reminders_.erase(std::remove_if(reminders_.begin(), reminders_.end(), [now](const Reminder &r) { return r.timer() && r.due <= now; }),
                     reminders_.end());
    timers_unsaved_ = true;   // written by save_timers(), once the alarm is under way
    timers_changed();
    std::stable_sort(out.begin(), out.end(), [](const Reminder &a, const Reminder &b) { return a.due < b.due; });
    for (auto &r : out) ended_.insert(ended_.begin(), r);   // newest first
    ended_.erase(std::remove_if(ended_.begin(), ended_.end(), [now](const Reminder &r) { return now - r.due > kRecentSeconds; }),
                 ended_.end());
    if (ended_.size() > static_cast<size_t>(kMaxTimers)) ended_.resize(kMaxTimers);
    return out;
}

void Store::save_timers() {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    if (timers_unsaved_) save_reminders();
}

std::vector<Reminder> Store::recent_timers(time_t now) {
    std::lock_guard<std::mutex> lk(mtx_);
    std::vector<Reminder> out;
    for (auto &r : ended_)
        if (now - r.due <= kRecentSeconds) out.push_back(r);
    return out;
}

int Store::restart_timer(int id, long seconds, time_t now, long long offset_ms, bool outside) {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    auto it = std::find_if(ended_.begin(), ended_.end(), [id](const Reminder &r) { return r.id == id; });
    if (it == ended_.end() ||
        std::count_if(reminders_.begin(), reminders_.end(), [](const Reminder &r) { return r.timer(); }) >= kMaxTimers)
        return 0;
    now = reckon_locked(now, offset_ms);
    Reminder r = *it;
    ended_.erase(it);
    r.started = now;
    r.length = seconds;
    r.due = now + seconds;
    r.fired = false;
    r.carried = false;          // reckoned by this run's clock now
    r.outside = r.outside || outside;
    reminders_.push_back(r);
    save_reminders();
    timers_changed();
    return r.id;
}

// ---------------------------------------------------------------- memory
std::vector<Memory> Store::memories() {
    std::lock_guard<std::mutex> lk(mtx_);
    return memories_;
}

int Store::add_memory(const std::string &text) {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    Memory m;
    m.id = next_id_++; m.text = text; m.created = time(nullptr);
    memories_.push_back(m);
    save_memory();
    return m.id;
}

bool Store::update_memory(int id, const std::string &text) {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    for (auto &m : memories_)
        if (m.id == id) { m.text = text; save_memory(); return true; }
    return false;
}

bool Store::delete_memory(int id) {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    const auto n = memories_.size();
    memories_.erase(std::remove_if(memories_.begin(), memories_.end(), [&](const Memory &m) { return m.id == id; }),
                    memories_.end());
    if (memories_.size() == n) return false;
    save_memory();
    return true;
}

void Store::clear_memories() {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    memories_.clear();
    save_memory();
}

// ---------------------------------------------------------------- lists
std::vector<UserList> Store::lists() {
    std::lock_guard<std::mutex> lk(mtx_);
    return lists_;
}

void Store::add_to_list(const std::string &name, const std::vector<ListItem> &items, bool outside) {
    if (items.empty()) return;
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    auto it = std::find_if(lists_.begin(), lists_.end(), [&](const UserList &l) { return l.name == name; });
    if (it == lists_.end()) it = lists_.insert(lists_.end(), UserList{name, {}, outside});
    it->items.insert(it->items.end(), items.begin(), items.end());
    save_lists();
}

// Each text takes one item that reads exactly so; a list left without items goes.
int Store::remove_from_list(const std::string &name, const std::vector<std::string> &texts) {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    const auto it = std::find_if(lists_.begin(), lists_.end(), [&](const UserList &l) { return l.name == name; });
    if (it == lists_.end()) return 0;
    int removed = 0;
    for (const std::string &t : texts) {
        const auto item = std::find_if(it->items.begin(), it->items.end(), [&](const ListItem &i) { return i.text == t; });
        if (item != it->items.end()) { it->items.erase(item); ++removed; }
    }
    if (it->items.empty()) lists_.erase(it);
    if (removed) save_lists();
    return removed;
}

int Store::clear_list(const std::string &name) {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    const auto it = std::find_if(lists_.begin(), lists_.end(), [&](const UserList &l) { return l.name == name; });
    if (it == lists_.end()) return 0;
    const int n = static_cast<int>(it->items.size());
    lists_.erase(it);
    save_lists();
    return n;
}

// ---------------------------------------------------------------- alerts
// What an event's alert for occurrence `occ` says at `now`: "Dentist at 10:30", "Dentist now", "Dentist was at 09:00";
// an all-day event's "Mum's birthday (67 years) today", "tomorrow" or "on" a day.
static std::string alert_words(const CalEvent &e, time_t occ, time_t now) {
    std::string when;
    if (e.all_day) {
        const std::string day = util::format_time(occ, "%Y-%m-%d");
        when = day == util::format_time(now, "%Y-%m-%d") ? " today"
             : day == util::format_time(util::add_local_days(now, 1), "%Y-%m-%d") ? " tomorrow" : " on " + util::friendly_day(occ);
    } else {
        when = occ - now > 60 ? " at " + util::format_time(occ, "%H:%M")
             : now - occ < 300 ? " now" : " was at " + util::format_time(occ, "%H:%M");
    }
    std::string title = e.title;
    // "Mum's birthday (67 years)" when it was entered with the birth year.
    if (const int years = years_marked(e, occ)) title += " (" + std::to_string(years) + (years == 1 ? " year)" : " years)");
    return title + when;
}

std::vector<Due> Store::take_due_alerts(time_t now) {
    WriteAfter write(*this);
    std::lock_guard<std::mutex> lk(mtx_);
    follow_zone(now);
    std::vector<Due> out;
    bool cal_dirty = false, rem_dirty = false;
    for (auto &e : events_) {
        if (e.remind_min < 0) continue;
        // The occurrence in play: under way or coming, but not one that ended hours ago while the
        // device was off. An all-day event stays in play for its whole day.
        const time_t occ = next_occurrence(e.start, e.repeat, e.all_day ? util::start_of_day(now) : now - kLateSeconds);
        if (!occ || occ == e.alerted_for) continue;
        const time_t alert = alert_base(e, occ) - static_cast<time_t>(e.remind_min) * 60;
        if (now < alert) continue;
        e.alerted_for = occ;
        cal_dirty = true;
        Due d;
        d.text = alert_words(e, occ, now);
        d.outside = e.outside;
        d.at = alert;
        d.late = static_cast<long>(now - std::max(alert, e.created));   // an event entered late is not late itself
        out.push_back(d);
    }
    for (auto &r : reminders_) {
        if (r.timer() || r.fired || now < r.due) continue;   // timers ring through timers::Alarm
        Due d;
        d.id = r.id;
        d.text = r.text.empty() ? "Timer finished" : r.text;
        d.at = r.due;
        d.late = static_cast<long>(now - r.due);
        d.alarm = r.alarm;
        d.carried = r.carried;
        d.outside = r.outside;
        out.push_back(d);
        rem_dirty = true;
        // A repeating one moves on to its next time from now: the times it missed while the app was
        // closed come due once, together, not one after another.
        const time_t next = r.repeat.empty() ? 0 : next_occurrence(r.first, r.repeat, now + 1);
        if (next) r.due = next;
        else r.fired = true;
    }
    if (cal_dirty) save_calendar();
    if (rem_dirty) {
        reminders_.erase(std::remove_if(reminders_.begin(), reminders_.end(), [](const Reminder &r) { return r.fired; }),
                         reminders_.end());
        save_reminders();
    }
    return out;
}
