# calendar_add

Saves an event to the user's calendar: an appointment at a time, an all-day event, or one that comes round again
(a weekly bin collection, a birthday). It is one of four calendar tools; what they share (the store, how times and
repeats are worked out, what an event looks like to the model, alerts) is described at the end of this page, in
[What the four calendar tools share](#what-the-four-calendar-tools-share), and [calendar_list](calendar_list.md),
[calendar_update](calendar_update.md) and [calendar_delete](calendar_delete.md) link there.

## When the model uses it

- Appointments and plans: "put dinner with Marta in my calendar for Friday at 8pm", "add my flight to Lisbon on the
  3rd of December at 6 40 am".
- Birthdays and anniversaries: "my mum's birthday is on the 14th of March", "add Sarah's birthday, she's born on
  20/11/1990". Each is an all-day event that repeats yearly.
- Repeating events asked for as calendar entries: "add bin collection to my calendar every Tuesday at 7am".

Its neighbours, and why they differ:

- A message or an alarm at a clock time ("remind me at 7 tomorrow to call the hotel", "wake me at 7") is a
  [reminder](reminder.md). The live cases for a reminder at a clock time also accept a calendar event, but only one with
  an alert, since a reminder must go off (`at_check` in `tests/agent/agent_eval.py`). An alarm must be a reminder.
- Anything counted down from now is a [timer](timer.md).
- A lasting fact about the user goes to [memory_save](memory_save.md); a birthday does not. The description says so in
  as many words: "Birthdays and anniversaries are saved here, not with memory_save."
- Things to buy or do go on a [list](list.md).
- Moving an event already saved is [calendar_update](calendar_update.md).
- With the day or the time missing ("add a meeting with Tom to my calendar", "add the dentist on Friday") the model
  asks instead of calling: the description says "if either is missing, ask instead of guessing".

The system prompt (`src/agent/prompt.cpp`) backs this with: "Appointments, plans, birthdays and anniversaries live in the
calendar", the dates of the next two weeks with their weekdays (so that "Friday" is read off a list, not worked out),
and "A date given without a year means the next time that date comes round: this year if it is still ahead, otherwise
next year".

## What the model reads

The description says that calling the tool is the only way an event is saved, that a timed event needs a day and a time
from the user, and that a birthday, anniversary or holiday needs only its date (`all_day`, and `repeat` yearly for a
birthday or anniversary).

| Parameter | Type | What it is for |
|---|---|---|
| `title` | text, required | A short name: "Dinner with Marta", "Mum's birthday" |
| `start` | text, required | `YYYY-MM-DD HH:MM` (24-hour), or `YYYY-MM-DD` for an all-day event; for a repeating event, the next time it happens |
| `end` | text | Optional end, `YYYY-MM-DD HH:MM` |
| `all_day` | true or false | A whole day with no clock time (birthday, holiday, day off) |
| `repeat` | one of `none`, `daily`, `weekly`, `monthly`, `yearly` | How often it comes round; left out for a one-off |
| `since_year` | number | For a birthday or anniversary, the year it began, only if the user happened to say it. "Never ask for it" |
| `notes` | text | Place, booking reference |
| `remind_minutes_before` | number | An alert this many minutes before the start (0: at the start). All-day events count from 09:00 on the day; yearly ones alert on the day unless told otherwise |
| `say` | text | The confirmation, see [the say parameter](README.md#the-say-parameter) |

It takes `say` for every call: one that works is confirmed by its own sentence, with no second model call. The prompt
asks that a confirmation of something dated says the day (and the time) back, "so that a mishearing is caught at once".

The schema is fixed and always offered. At 1,904 bytes it is the largest of the 23 tools in the offline dump at
7235375 (about 20 kB in all, with no radio or web search set up). No holding sentence, no card.

## How it works

`t_calendar_add` in `src/agent/tools/calendar_add.cpp`, in this order; the first check that fails returns its error and
nothing is saved:

1. `title`, cleaned (see [Titles, notes and alert lead times](#titles-notes-and-alert-lead-times)), must not be empty;
   `event_text_args` (`src/agent/tools/events.cpp`) reads the title, notes and lead time.
2. `start` must be given and must be a real local date and time (`util::parse_local`).
3. `repeat` is read by `repeat_arg` (events.cpp): `none` (also "never", "no") clears it; "annually" and "every year"
   mean yearly; "weekdays" is refused here (only a reminder takes it).
4. `all_day` moves the start to the day's midnight.
5. `since_year`, for a yearly event only and between 1900 and the start's own year, moves the series' first time back
   to that year (same month and day; 29 February falls on the 28th in a year without it). That earlier first time is
   what lets a later answer give an age.
6. `end`, if given, must be real and not before the start.
7. `weekday_slip` (`src/agent/tools/say_checks.cpp`) refuses a `say` that names one weekday the start is not.
8. `in_the_past` (events.cpp) refuses a one-off that has gone by: an all-day one before today, a timed one more than 12
   hours ago. A repeating event may start in the past (a birthday entered with its birth year).
9. A yearly all-day event given no lead time gets 0, an alert at 09:00 on the day ("a birthday nobody is told about is
   no use", says the code). Every other event has no alert unless one is asked for.
10. `Store::add_event` (`src/core/store.cpp`) saves it with the next id; the result is `{"saved": <event>}`.

It runs on the agent's worker thread and takes `Store::mtx_` only inside the store's calls (see [The
store](#the-store)). It touches no network and no device. Dry run changes nothing here: the tool writes its file under
`XDG_DATA_HOME`, which every test points at a folder of its own ([dry run](README.md#dry-run)).

## Results and errors

A birthday entered with its year, on 4 December 2026 (keys come out in alphabetical order):

```json
{"saved":{"age_on_that_day":37,"alert_counts_from":"09:00 on the day","all_day":true,"began":1990,
 "first":"Tuesday 1990-11-20","id":4,"next":"Saturday 2027-11-20","remind_minutes_before":0,
 "repeats":"yearly","title":"Sarah's birthday"}}
```

A timed one-off: `{"saved":{"id":7,"remind_minutes_before":30,"start":"Friday 2026-12-11 20:00","title":"Dinner with
Marta"}}`. The fields are explained in [An event as the model reads it](#an-event-as-the-model-reads-it).

Every failure has the shared shape ([failures](README.md#failures)); what follows `ERROR: `:

| Sent | Answer |
|---|---|
| no title | `title is required: a short name for the event` |
| no start | `start is required: the day, and the time unless it is an all-day event` |
| `2030-02-31 10:00` or `25:00` | `start must be a real date and time written like 2026-03-14 18:30 (24-hour clock); '2030-02-31 10:00' is not one` |
| `repeat` "fortnightly" | `repeat must be one of none, daily, weekly, monthly, yearly` |
| an end before the start | `end is before start` |
| a title, notes or lead time too long | see [Titles, notes and alert lead times](#titles-notes-and-alert-lead-times) |
| `start` 2030-12-08 with `say` "The market is on Saturday." | `start 2030-12-08 is a Sunday, but say calls it Saturday. The nearest Saturday is 2030-12-07: send the call again with that date, or fix say if the date was right` |
| a one-off in the past | `that start is in the past; now is 2026-12-04T10:15. A date said without a year means the next time it comes round: call again with the right year. If the user really means a day that has gone, say the calendar only takes coming events` |

A call refused by `weekday_slip` is not remembered as failed, so it may come again with the date or the say put right
([failures](README.md#failures)). After a refusal for the past, an offer put as a question ("Shall I
put it in for next year?") is spoken as it is; a "Done" is withdrawn (`claims_done`, `src/agent/guards.cpp`).

## Safety and privacy

- Nothing here waits for the user's yes. An event added while text from outside is in view (a web page, a photo) is
  marked, and read back as text from outside ([below](#text-from-outside), ZB-140). Events are not in the prompt: they
  reach the model only when a calendar tool's result reads them, or as an alert's note.
- Titles and notes are cleaned and capped ([below](#titles-notes-and-alert-lead-times)); there is no check for card or
  ID numbers, which memories and search queries have ([sensitive numbers](README.md#sensitive-numbers)).
- There is no cap on the number of events.
- The model has no way round the past-date check: there is no parameter for it (see Decisions).

## Tests

Offline:

- `tests/sim/tools_cli.py`, the calendar block: good, wrong and hostile arguments (31 February, 25:00, the past, no
  title, no start, a say naming the wrong weekday and one naming two, a 500-character title, a lead time of `1e300`,
  "fortnightly", control characters in a title, `all_day` "yes" and "maybe"), then update, list and delete on the same
  state; a misspelt `calender_add` gets the name meant.
- `tests/unit/core_test.cpp`: `test_next_occurrence` (month ends, 29 February, weekdays), `test_all_day_alerts` (09:00
  on the days the clocks change), `test_store_writes_unlocked`, `test_spelt_dates` and `test_typed_dates` (numeric
  dates in both date orders).
- `tests/unit/timers_test.cpp`: an event's alert on the banner, snoozed into a reminder (`test_reminder_done_and_snooze`);
  the six-hour rule for a late alert (`test_missed_reminders`); the hour the clocks go back (`test_clocks_go_back`).
- `tests/sim/selfheal_chat_e2e.py`: the misspelt name corrected and the event saved once; "Shall I put it in for ...
  instead?" after a date in the past is spoken, not withdrawn.
- `tests/sim/agent_loop_test.py`: "Done, I've added it to your calendar." with no call behind it is withdrawn.
- Text from outside: `tests/unit/tools_test.cpp` (`test_outside_records`: an event made or changed after a page is
  marked, and read back as text from outside), `tests/unit/core_test.cpp` (`test_marks_kept`: the file, and a Settings
  edit from a copy read before the mark), `tests/unit/timers_test.cpp` (`test_outside_fired`: a marked event's alert).
- Screenshots: `60-calendar`, `61-event`, `63-event-birthday` in `tests/sim/screens/golden/`.

Live (the scored set's `CASES` in `tests/agent/agent_eval.py`, the suite in `tests/agent/suite/cases.json`):

- Scored: `calendar_add`, `calendar_date`, `birthday`, `birthday_with_year`, `repeat_weekly`, `numeric_date_day_first`,
  `numeric_date_month_first`, `birthday_recall` (its first turn); `followup_move` and `multi_weather_cal` accept it
  beside another tool; `reminder_clock` and `route_reminder_home` accept an event with its alert; `clarify_calendar`
  must not call it.
- Suite: tag `calendar` (47 cases, among them `birthday` 7 and `numeric-date` 7), and the 24 `reminder` cases that
  accept `reminder|calendar_add`. Neighbours that must not reach it: 47 timer cases, 14 reminder cases (repeats and
  alarms, which must be reminders), 10 `unsupported` and 8 `list` cases.
- The 0.7.0 release had two release runs (30 November), each running every case once on the everyday seed and once on
  the held-out seed. The scored cases above passed in both runs on both seeds, and so did every suite calendar case
  but one: in the first run, `calendar-047` ("add the dentist on friday", which must ask the time) called calendar_add
  instead of asking, on the everyday seed.

## Decisions and lessons

- **Birthdays are yearly all-day events with an alert at 09:00 on the day.** The 09:00 is built from the date
  (`alert_base`): an independent review found all-day alerts an hour out on the days the clocks change, when it was
  midnight plus nine hours (ZB-018).
- **The age is worked out in code, under a name the model reads right.** A prompt rule alone was not reliable for
  ages; doing the sum in code and handing over the answer was. `years_since_first` was misread as an ordinal,
  `age_on_that_day` was not (AGENTS.md section 8). `began` is there too, "stated as flatly as possible: left to
  subtract, the model is sometimes a year out" (events.cpp). `since_year` says "Never ask for it": the user is not
  questioned about a birth year to save a birthday.
- **No escape hatch round the past-date check.** A "past" parameter, meant to let the model refine the check, was used
  to bypass it (AGENTS.md section 8). The check stays, and its error says what to do: a date said without a year means
  the next one.
- **A weekday in the confirmation is checked against the date** (ZB-056). On a Wednesday, `repeat_weekly` saved the bin
  collection on Monday 23 November while saying "every Tuesday", 6 runs in 6, on the branch and the release alike.
  Refusing such a call, naming the nearest date that is that weekday, made it 6 in 6, with the calendar and reminder
  neighbours 39 in 39. Switched off alone (ZB-034) it shows no loss at one run per case, since only a handful of cases
  exercise it; its loop test shows what it catches.
- **Numeric dates are spelt out before the model sees them** (`util::spell_numeric_dates`, in the user's date order,
  with the year filled in): a prompt rule alone was not reliable (AGENTS.md sections 4 and 8). The scored cases
  `numeric_date_day_first` and `numeric_date_month_first` send "3/4" in both orders.
- **One rule per store, said once** (ZB-124 step 1). The prompt had sent "a plan" to memory and, one rule later, said
  "plans live in the calendar"; memory_save's description listed "travel plans". Both went. Before that change, recorded
  runs saved "remember that my mum's birthday is the 14th of March" to the calendar and to memory together in 2 of 168
  birthday saves; it has not been measured since.
- **The hour the clocks go back.** `util::make_local` takes the earlier of an hour that happens twice, so a daily event
  at 01:30 no longer comes round twice that night (found by the review of ZB-124).
- **Open: a repeating event follows the zone** (ZB-136). An event's start is an instant, so a weekly 07:00 event set in
  London comes at 02:00 once the device's zone is New York. Repeating reminders keep their clock time since ZB-124; the
  calendar would need a clock-time start in its file, its tools and its editor.

## Porting notes

- The traps are in any language: a date library that turns 31 February into 3 March without a word, an hour that
  happens twice, a repeat that must walk whole local days so that a clock change does not move it, month ends and
  29 February.
- One id counter across the stores lets an id say which store it belongs to, so a tool can tell the model "that id is a
  reminder's".
- The calendar is never in the prompt: it costs nothing per request and is read only when asked.

## What the four calendar tools share

### The store

- `Store` in `src/core/store.{h,cpp}` keeps the events in `calendar.json` in the data folder
  (`~/.local/share/zero-bot/`), written whole on every change, atomically (a temporary file, synced, then renamed:
  `util::write_file_atomic`), mode 0600.
- A record holds `id`, `title`, `start` (an instant), `end` (0 for none), `notes`, `remind_min` (-1 for no alert),
  `repeat`, `all_day`, `alerted_for` (the occurrence whose alert has fired) and `created`; and `"outside": true` on one
  made or changed while text from outside was in view (written only when set: a file of an earlier version reads as
  unmarked).
- Events, reminders, timers and memories draw ids from one counter (`Store::next_id_`), so no two of them share an id.
- One lock, `Store::mtx_`, guards every store; the UI thread takes it every second. No file is written with it held:
  a change queues the file's new contents under the lock and writes them once it is let go, before the change returns
  (`Store::WriteAfter`). A tool's save once held the lock through its sync: 299 ms of a 300 ms write in `core_test`, all
  of it a wait for the UI thread (AGENTS.md section 8, Power).
- A write that fails (a full card) leaves the old file whole; the change stands in memory for this run and the model is
  not told.
- The other writer is *Settings → Your data → Calendar* (`src/ui/settings_data.cpp`): add, edit every field, delete,
  delete all. What is typed there is trimmed only. An edit there keeps the event's mark (the store keeps it on every
  update, `Store::update_event`), and an event added there has none.

### Times, repeats and time zones

- Times are local: `YYYY-MM-DD HH:MM`, or `YYYY-MM-DD` for a day (`T` and seconds are taken too). `util::parse_local`
  refuses a date or time that does not exist; `mktime` alone would make 31 February into 3 March and 25:00 into one
  o'clock the next day.
- `next_occurrence` (store.cpp) finds when a series next comes round from its first time: daily and weekly walk whole
  local days, so a clock change does not shift the hour; a monthly 31st falls on the last day of a shorter month; a
  yearly 29 February on the 28th.
- `Store::events_between` gives one entry per occurrence in a range, at most 60 per event; an all-day event counts for
  its whole day.
- A repeating event changes and goes as a whole: no tool changes a single occurrence.
- Repeats are worked out in the zone the device is in now, from a start kept as an instant (ZB-136, above).

### Text from outside

An event made by calendar_add, or changed by calendar_update, while text from outside is in view
(`consent::outside_in_view`: a web page or a photo the model can still see) is marked (`CalEvent::outside`), since its
title and notes may be the page's words. Nothing takes the mark off. `event_json` calls `consent::saw_untrusted_text()`
for a marked event, so every result that reads one back (calendar_list, calendar_add's and calendar_update's) puts text
from outside before the model again, and a smart-home change or a memory then waits for the user's yes
([text from outside](README.md#text-from-outside)). Its alert carries the mark too: the note it adds to the user's next
message does the same from that message on. Nothing the model reads shows the mark (ZB-140).

### An event as the model reads it

`event_json` in `src/agent/tools/events.cpp`, used by every calendar tool's result:

| Field | What it says |
|---|---|
| `id` | The id to pass to calendar_update or calendar_delete |
| `title` | The title |
| `start` | A one-off's time, or one occurrence's in a list, with its weekday: "Friday 2026-12-11 20:00", or "Friday 2026-12-11" for an all-day event |
| `next`, `first` | For a repeating event as saved (calendar_add's and calendar_update's results): when it next comes round from today, and its first time |
| `repeats` | daily, weekly, monthly or yearly |
| `began`, `age_on_that_day` | For a yearly event first dated more than a day before it was entered (a birth year given): that year, and the years it marks on that day |
| `all_day`, `end`, `notes` | As saved |
| `remind_minutes_before`, `alert_counts_from` | The alert's lead time; "09:00 on the day" for an all-day event |

### Titles, notes and alert lead times

`event_text_args` (events.cpp) reads them for calendar_add and calendar_update alike:

- Title and notes go through `clean_text` ([clean text](README.md#clean-text)): control characters become spaces and
  characters that show as nothing go.
- A title of more than 120 bytes is refused (`title must be under 120 characters; put the details in notes`), and
  notes of more than 1,000 bytes (`notes must be under 1000 characters; keep only what the user will need`), so that
  both fit the screen and an alert. The limits count bytes of UTF-8, though the errors say characters.
- `remind_minutes_before` above 527,040 (a year) is refused; a negative value means no alert. A lead time that is not a
  number is refused before the tool runs ([argument checks](README.md#argument-checks)).

### Alerts

- `Store::take_due_alerts` finds the alerts that have come due; `timers::Alarm::poll_reminders` (`src/core/timers.cpp`)
  calls it once a second from `App::check_alerts` (`src/ui/app_status.cpp`), but not while the microphone is open.
- The occurrence in play is the next one from six hours ago (`Store::kLateSeconds`), or from the start of today for an
  all-day event. Its alert is due at the occurrence (09:00 for an all-day event) less the lead time, once per
  occurrence (`alerted_for`). Moving an event, or changing its lead time, repeat or all-day mark, sets its alert again.
- The words: "Dentist at 10:30", "Dentist now", "Dentist was at 09:00"; for an all-day event "Mum's birthday today",
  "tomorrow" or "on" a day; with the age when a birth year was given: "Mum's birthday (67 years) today".
- An alert comes up on the banner timers and reminders share, chimes, and is spoken ("Reminder. Dentist at 10:30") when
  spoken replies are on. **Z** snoozes it into a one-off [reminder](reminder.md) ten minutes on, with the alert's words;
  any other key is done with it.
- Up to six hours late (counted from the alert's time, or from when the event was entered if later), it still comes up
  on the banner and the chat says when it was due; later, the chat shows a "Missed reminder" line only.
- A note, "The reminder "Dentist at 10:30" went off at 10:00.", rides along with the user's next message within ten
  minutes (`Agent::add_context`, `timers::context_note`), so that "remind me again in an hour" means something to the
  model; a marked event's note brings text from outside with it ([above](#text-from-outside)), and a snoozed alert's
  reminder keeps the mark.
