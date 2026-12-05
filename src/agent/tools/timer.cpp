// The timer tool: countdown timers.
#include "agent/tools/common.h"

#include "agent/consent.h"
#include "agent/tools/say_checks.h"
#include "core/timers.h"

namespace tools {

namespace {

// The actions live in core/timers.cpp, where the unit tests reach them; what they need of text from outside is passed
// in (timers::ToolEnv). A label is kept and shown again, as an event's title is, so it is cleaned as one is.
std::string t_timer(const json &a, Context &ctx) {
    if (util::lower(str_arg(a, "action")) == "cancel")
        if (const std::string more = claims_new(a, ctx, "cancelling a timer starts no new one",
                                                "To change a running timer, use add_time, or send the new timer's start and "
                                                "this cancel together, in one reply; or send say naming only the cancellation");
            !more.empty())
            return fail(more);
    json args = a;
    if (args.contains("label") && args["label"].is_string())
        args["label"] = clean_text(args["label"].get<std::string>());
    timers::ToolEnv env;
    env.outside_in_view = consent::outside_in_view();
    env.read_outside = consent::saw_untrusted_text;
    return timers::run_tool(args, env);
}

// list: the time left is in the result, not known up front.
bool say_confirms(const json &args, const std::string &) {
    const std::string action = util::lower(str_arg(args, "action"));
    return action == "start" || action == "cancel" || action == "add_time";
}

}  // namespace

Tool make_timer() {
    return {"timer", "Timers",
            "Countdown timers: the time left shows on the screen and an alarm rings when one ends. Use it for "
            "anything counted down from now: 'set a timer for 10 minutes', 'the eggs need six minutes', 'give me "
            "half an hour to read', 'remind me in 20 minutes to check the oven' (label \"Check the oven\"). Several "
            "can run at once, each with a short label. start needs the length; if the "
            "user gave none, ask how long. cancel and add_time pick a timer by words from its label, or with only one "
            "running need none. list gives each timer's time left. Calling this is the only way a timer is started, "
            "changed or cancelled.",
            obj({{"action", E("What to do", {"start", "cancel", "list", "add_time"})},
                 {"minutes", N("For start and add_time: minutes (fractions allowed; an hour is 60)")},
                 {"seconds", N("For start and add_time: seconds, alone or on top of minutes")},
                 {"label", S("For start: a short name taken from the user's words, e.g. \"Study\" or \"Food out of the "
                             "oven\"; leave out if they gave none. For cancel and add_time: words from the label of the "
                             "timer meant")},
                 {"all", B("For cancel: true to cancel every timer")}},
                {"action"}), t_timer,
            takes_say("Only for start, cancel and add_time; omit for list.", say_confirms)};
}

}  // namespace tools
