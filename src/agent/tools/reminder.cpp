// The reminder tool: reminders and alarms at a clock time or on a date, once or repeating (set, list,
// cancel). What comes due goes on the alarm's banner (timers::Alarm): an alarm rings, a reminder chimes.
#include "agent/tools/common.h"

#include "agent/consent.h"
#include "agent/tools/events.h"
#include "agent/tools/say_checks.h"
#include "core/store.h"

namespace tools {

namespace {

constexpr size_t kMaxText = 300;
const char *const kFindIt = "call reminder with action list to find it";

std::string reply(const json &j) { return j.dump(-1, ' ', false, json::error_handler_t::replace); }

std::string set(const json &a, Context &ctx) {
    const bool alarm = bool_arg(a, "alarm", false);
    std::string text = clean_text(str_arg(a, "text"));
    if (text.empty() && alarm) text = "Alarm";
    if (text.empty())
        return fail("text is required: what to say when it goes off. For an alarm or a wake-up, send alarm true and leave text "
                    "out; otherwise, if the user did not say what for, ask");
    if (text.size() > kMaxText) return fail("text must be under 300 characters");
    const std::string at = str_arg(a, "at");
    if (at.empty())
        return fail("at is required: the day and time, YYYY-MM-DD HH:MM. If the user gave no time at all, ask when; something "
                    "counted down from now ('in 20 minutes') is a timer");
    time_t due = 0;
    if (!util::parse_local(at, due)) return fail(bad_time("at", at));
    // A date alone would go off at midnight, when nobody wants to be reminded of anything.
    if (at.find(':') == std::string::npos)
        return fail("at needs a clock time as well as the day (YYYY-MM-DD HH:MM). If the user gave no time, ask what time");
    std::string repeat, err;
    if (!repeat_arg(a, repeat, err, true)) return fail(err);
    if (const std::string slip = weekday_slip(a, ctx, due, "at"); !slip.empty()) return fail(slip);
    // A repeat may begin on a day gone by ("every day at 8", said at nine): it is due when it next comes round.
    if (repeat.empty() && due <= time(nullptr))
        return fail("that time is in the past; the current time is " + util::iso_local(time(nullptr)));
    // Its text may be a page's words while one is in view: marked (Reminder::outside), it comes back as text from
    // outside, in a list or when it goes off.
    const int id = Store::get().add_reminder(text, due, repeat, alarm, 0, consent::outside_in_view());
    for (const Reminder &r : Store::get().reminders())
        if (r.id == id) {
            json out = reminder_json(r);
            out["set"] = true;
            return reply(out);
        }
    return fail("the reminder was not kept; tell the user it could not be set");
}

std::string list() {
    json arr = json::array();
    for (const Reminder &r : Store::get().reminders()) arr.push_back(reminder_json(r));
    return reply(json{{"reminders", arr}});
}

std::string cancel(const json &a, Context &ctx) {
    int id = 0;
    std::string err;
    if (!id_arg(a, "id", id, err, kFindIt)) return fail(err);
    if (const std::string more = claims_new(a, ctx, "cancelling a reminder sets no new time",
                                            "To move the reminder, send its set for the new time and this cancel together, "
                                            "in one reply; or send say naming only the cancellation");
        !more.empty())
        return fail(more);
    return Store::get().delete_reminder(id)
               ? "cancelled"
               : fail("no reminder has id " + std::to_string(id) + "; " + kFindIt + " (timers are cancelled with timer)");
}

std::string t_reminder(const json &a, Context &ctx) {
    const std::string action = util::lower(str_arg(a, "action"));
    if (action == "set") return set(a, ctx);
    if (action == "list") return list();
    if (action == "cancel") return cancel(a, ctx);
    return fail("action must be set, list or cancel");
}

// list: what is set is in the result, not known up front.
bool say_confirms(const json &args, const std::string &) {
    const std::string action = util::lower(str_arg(args, "action"));
    return action == "set" || action == "cancel";
}

}  // namespace

Tool make_reminder() {
    return {"reminder", "Reminders",
            "Reminders and alarms at a clock time or on a date: then the device chimes and speaks the message, or for "
            "an alarm rings until a key. set needs the day and the time ('remind me at 6 on Friday to call the bank'; "
            "'wake me at half six' (06:30) and 'set an alarm for 7', with alarm; 'remind me every Tuesday at 7pm to "
            "put the bins out', with repeat); if the user gave no time, ask when. Anything counted down from now ('in 20 "
            "minutes', 'in an hour') is a timer instead. list gives each reminder with its id; cancel takes that id. "
            "Calling this is the only way a reminder is set or cancelled. It fires only while this app is running.",
            obj({{"action", E("What to do", {"set", "list", "cancel"})},
                 {"text", S("For set: what to say when it goes off, e.g. \"Call the bank\"; may be left out for an alarm")},
                 {"at", S("For set: the local time, YYYY-MM-DD HH:MM; for a repeat, the first time")},
                 {"repeat", E("For set: how often it comes round again. Leave out for a one-off",
                              {"none", "daily", "weekdays", "weekly", "monthly", "yearly"})},
                 {"alarm", B("For set: true for an alarm or a wake-up, which rings until a key")},
                 {"id", N("For cancel: the reminder's id, from list")}},
                {"action"}), t_reminder,
            takes_say("Only for set and cancel; omit for list.", say_confirms)};
}

}  // namespace tools
