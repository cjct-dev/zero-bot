// Countdown timers ("set a timer for ten minutes"): the countdown text, which timer a few spoken
// words mean, the timer tool's actions, and the alarm: what the banner shows and what rings when a
// timer ends or a reminder comes due. Timers and reminders themselves are kept by Store. Nothing here
// draws or plays anything (the app passes the sound in), so all of it can be tested without a screen
// or a speaker.
#pragma once
#include <ctime>
#include <functional>
#include <string>
#include <vector>

#include "core/store.h"
#include "core/util.h"

namespace timers {

constexpr long kMaxSeconds = 24 * 3600;       // the longest timer
constexpr long kMissedAfter = 120;             // a carried-over timer or alarm noticed this many seconds late does not ring
constexpr unsigned long kRingMs = 60000;       // the longest the alarm rings and its banner shows
constexpr long kSnoozeSeconds = 10 * 60;       // how long Snooze puts a reminder off
constexpr int kClockWaitMs = 1000;             // the longest the tool waits for the main loop to follow a clock step

// Time left the way a clock shows it: "0:00", "4:59", "59:59", "1:00:00", "1:02:03".
std::string clock_text(long seconds);
// The status bar's countdown: the soonest end, then "+N" for the other timers; "" when none.
std::string badge(const std::vector<time_t> &ends, time_t now);
// A length in words, for the model: "45 seconds", "4 minutes 59 seconds", "1 hour 2 minutes".
std::string length_words(long seconds);
// What a timer is called: the label the user gave, tidied ("Food out of the oven"), or, without
// one, its length ("5 minute timer").
std::string make_label(const std::string &raw, long seconds);
// The timers among `running` that a few words from a label mean ("study", "the oven one"). Words
// that name no timer in particular ("the timer", "") mean all of them. When several fit equally
// well all are returned, and the caller asks which.
std::vector<Reminder> match(const std::vector<Reminder> &running, const std::string &words);

// What the timer tool is told of text from outside (a web page, a photo; agent/consent.h, which this file does not
// reach): whether it is in what the model sees now, so that a timer started or changed then is marked
// (Reminder::outside), and what to call when a result reads a marked timer's label back to the model, since the
// label may be a page's words.
struct ToolEnv {
    bool outside_in_view = false;
    std::function<void()> read_outside;
};
// The timer tool: actions start, cancel, list and add_time. Returns text for the model, starting
// "ERROR: " when nothing was done. `now` is the current time, passed in so tests can fix it, with
// how far the wall clock then stood from the steady one (`offset_ms`, see Store::reckon): the tool
// works with the time as the timers reckon it, should the clock have been set just then.
std::string run_tool(const json &args, time_t now, long long offset_ms = Store::kNoClock, const ToolEnv &env = {});
// The same at this moment, from both clocks: what the assistant's calls use. Just after the wall
// clock has been set it first waits, kClockWaitMs at most, for the main loop to move the timers.
std::string run_tool(const json &args, const ToolEnv &env = {});

// The clock that screens showing a timer's time left read. Screenshots fix it so that their
// images do not depend on when they were taken; 0 returns to the real clock.
time_t now();
void fix_clock(time_t t);
// Keeps the timers set in this run counting real time when the wall clock is set (a time sync
// after start-up): reads the clocks and passes them to Store::follow_clock. Call on every tick.
// Returns the time it read, for the rest of the tick: a second reading of the clock could fall on
// the other side of a step from the timers.
time_t follow_clock();
// Milliseconds until the wall clock's next whole second, when a countdown on screen next changes
// and an alarm can next ring: what the main loop sleeps for while a timer runs and nothing else moves.
unsigned long ms_to_next_second();

// A timer the app has just noticed is over, or a reminder (or a calendar event's alert) that has come due.
struct Fired {
    enum class Kind { Timer, Reminder, Alarm };   // an alarm: a reminder that rings, as a timer does
    Kind kind = Kind::Timer;
    int id = 0;
    std::string label;
    time_t at = 0;            // when it ended, or was due
    // Missed while the app was closed, so shown in the chat only, not rung, said or put on the banner: a timer
    // carried over from an earlier run that ended kMissedAfter or more before it was noticed; a reminder or an
    // alert more than Store::kLateSeconds late.
    bool missed = false;
    bool late = false;        // a reminder or an alert noticed kMissedAfter or more late: the chat says when it was due
    bool rings = false;       // a timer, an alarm (but not one an earlier run left that is late: it chimes)
    bool outside = false;     // its words may be a web page's (Reminder::outside, CalEvent::outside); snoozed, it stays so
};

// When it ended or was due, as the chat says it: "14:05" on the day of `now`, else a short date.
std::string when(const Fired &f, time_t now);
// What the model is told of it with the user's next message (Agent::add_context, given `f.outside` with it), so that
// "give it five more minutes" means something: "The timer "Tea" ended at 14:05 and its alarm rang.", "The reminder
// "Call the bank" went off at 09:00." (or "was due at 09:00 and went off late."); "" for one missed while the app
// was closed, which is only shown.
std::string context_note(const Fired &f, time_t now);

// The banner over every screen while timers have ended and reminders have come due, and the ring: a
// timer and an alarm ring until a key (kRingMs at most) and keep the music quiet meanwhile; any other
// reminder is on the banner only (the app chimes and speaks it). It lets go on every way out: a key,
// the time limit, stop() (leaving the app) and its destruction.
class Alarm {
public:
    struct Sound {                       // starts and stops the ringing; left empty in tests
        std::function<void()> start, stop;
    };
    explicit Alarm(Sound sound = {});
    ~Alarm();
    Alarm(const Alarm &) = delete;
    Alarm &operator=(const Alarm &) = delete;

    // Call often from the main loop. Takes the timers that have ended from the store, oldest
    // first; all but the missed ones go on the banner and ring (with `quiet`, as when the user has
    // muted the device, without sound). Each that rings starts the sound again, so one that joins a
    // ring under way gets a whole one of its own. While the microphone is open nothing is taken: an
    // end waits until it has closed.
    std::vector<Fired> poll(time_t now, unsigned long now_ms, bool recording, bool quiet);
    // The same for the reminders and calendar alerts that have come due (Store::take_due_alerts):
    // call once a second. Up to Store::kLateSeconds late they join the banner, an alarm ringing (unless an
    // earlier run left it and it is late) and the others without a sound of their own; later than that they
    // are missed.
    std::vector<Fired> poll_reminders(time_t now, unsigned long now_ms, bool recording, bool quiet);
    // Ends the banner and its ring kRingMs after the last that joined it. True when it did so now.
    bool tick(unsigned long now_ms);
    // A key was pressed while the banner shows: it takes the key, and the banner goes. Listen for TAB
    // (the app then starts listening); Snooze for the snooze key with a reminder on the banner (each
    // reminder on it comes due once more, as it was, kSnoozeSeconds after `now`: an alarm rings again);
    // Done for any other key (a reminder is done, a timer silenced). None when nothing showed.
    enum class Key { None, Done, Listen, Snooze };
    Key key(bool tab, bool snooze, time_t now);
    void stop();
    bool showing() const { return showing_; }
    bool sounding() const { return sounding_; }
    const std::vector<Fired> &shown() const { return shown_; }   // on the banner, in the order they came
    // The banner's words: its title ("Time's up", "Reminder", "Alarm", "2 timers are up", "3 reminders"),
    // the names on it, and whether Snooze would do anything (a reminder is on it).
    std::string title() const;
    std::string names() const;
    bool snoozes() const;

private:
    void show(const Fired &f, unsigned long now_ms);
    void ring(bool quiet);
    Sound sound_;
    bool showing_ = false, sounding_ = false, holding_ = false;
    unsigned long until_ = 0;
    std::vector<Fired> shown_;
};

}  // namespace timers
