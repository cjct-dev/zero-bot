// What the calendar tools (calendar_add, calendar_list, calendar_update) and the reminder tool share:
// an event and a reminder as the model sees them, and the arguments they read alike. Definitions in
// events.cpp.
#pragma once
#include <string>

#include "agent/tools.h"

struct CalEvent;
struct Reminder;

namespace tools {

// "repeat" into out; "weekdays" only where it is offered (a reminder's, not an event's)
bool repeat_arg(const json &a, std::string &out, std::string &err, bool weekdays = false);
// An event or one occurrence, and a reminder or one time it comes round, for the model. One made or changed while text
// from outside was in view (CalEvent::outside, Reminder::outside) makes what the model sees hold text from outside
// again (agent/consent.h): its words may be a web page's.
json event_json(const CalEvent &e);
json reminder_json(const Reminder &r);
bool event_text_args(const json &a, CalEvent &e, std::string &err);   // title, notes and alert lead time
bool in_the_past(const CalEvent &e);                                  // a one-off event that has gone by
std::string past_error();                                             // the error that says so

}  // namespace tools
