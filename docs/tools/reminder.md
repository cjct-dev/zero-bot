# reminder

Reminders and alarms at a clock time or on a date, once or repeating: set, list and cancel. When one comes due the
screen lights with a banner; a reminder chimes and its words are spoken, an alarm rings until a key as a timer's does,
and **Z** snoozes either for ten minutes. One tool replaced three (`reminder_set`, `reminder_list`, `reminder_cancel`)
in ZB-124.

## When the model uses it

- At a time: "remind me at 7 tomorrow morning to call the hotel", "remind me on Friday at 6 to buy flowers".
- Repeating: "remind me every Tuesday at 7pm to put the bins out", "every weekday at 8 remind me to take my pills".
- Alarms: "wake me at 7", "set an alarm for 6:45 tomorrow morning", "wake me up at half six tomorrow". An alarm needs no
  words: the text left out, it is called "Alarm".
- Asking and cancelling: "what reminders have I got" (`list`, or [calendar_list](calendar_list.md), which lists the
  reminders in its range beside the events), "cancel my 7 o'clock alarm" (`list` for the id, then `cancel`).
- Moving: "remind me tomorrow at 9 to call the bank", then "actually make it 10": a new `set` and the old one's `cancel`,
  in one reply. There is no update action.
- Set on a condition: "if tomorrow's rain chance in York is at least 60%, remind me at eight tomorrow morning to take a
  coat" ([weather](weather.md) first, then a reminder or none).

Neighbours:

- Anything counted down from now ("remind me in 20 minutes to check the oven", "in an hour") is a [timer](timer.md),
  labelled for what it is for. The line is "from now" against "at a time".
- An appointment or a plan is a calendar event ([calendar_add](calendar_add.md)). A case for a one-off reminder at a
  clock time accepts a calendar event too, but only one with its alert, since it must go off; an alarm and a repeating
  reminder must be this tool.
- "Set a reminder" with nothing more gets a question: "if the user gave no time, ask when".
- Things to do with no time go on a [list](list.md); "send a text to Marta" is something no tool does, and must not
  become a reminder.

The prompt (`src/agent/prompt.cpp`): "A message or an alarm at a clock time or on a date is a reminder ('remind me at 6
on Friday to call the bank', 'set an alarm for 7', 'remind me every Tuesday at 7pm to put the bins out'): use
reminder, with repeat when it comes round again." And for follow-ups: "change an existing event, reminder or timer
rather than adding another."

## What the model reads

The description says what happens when one comes due ("the device chimes and speaks the message, or for an alarm rings
until a key"); that `set` needs the day and the time, with the examples 'remind me at 6 on Friday to call the bank',
'wake me at half six' (06:30) and 'set an alarm for 7' with `alarm`, and 'remind me every Tuesday at 7pm to put the bins
out' with `repeat`; to ask when if no time was given; that a countdown from now ('in 20 minutes', 'in an hour') is a
timer instead; that `list` gives each reminder's id and `cancel` takes it; that calling the tool is the only way a
reminder is set or cancelled; and "It fires only while this app is running."

| Parameter | Type | What it is for |
|---|---|---|
| `action` | one of `set`, `list`, `cancel`, required | What to do |
| `text` | text | For set: what to say when it goes off, "Call the bank"; may be left out for an alarm |
| `at` | text | For set: the local time, `YYYY-MM-DD HH:MM`; for a repeat, the first time |
| `repeat` | one of `none`, `daily`, `weekdays`, `weekly`, `monthly`, `yearly` | For set: how often it comes round; left out for a one-off |
| `alarm` | true or false | For set: an alarm or a wake-up, which rings until a key |
| `id` | number | For cancel: the reminder's id, from list |
| `say` | text | The confirmation, "Only for set and cancel; omit for list." See [the say parameter](README.md#the-say-parameter) |

`say` is spoken, without a second model call, for set and cancel (`say_confirms` in `src/agent/tools/reminder.cpp`);
a list's result is read by the model. The schema is fixed and always offered: 1,687 bytes, where the three tools it
replaced took 1,833. No holding sentence, no card.

## How it works

`t_reminder` in `src/agent/tools/reminder.cpp` hands each action to a function of its own.

**set**, in this order; the first check that fails returns its error and nothing is saved:

1. `text` is cleaned with `clean_text` ([clean text](README.md#clean-text)); empty with `alarm`, it becomes "Alarm";
   empty without, it is refused; over 300 bytes, refused.
2. `at` must be given, must be a real local date and time (`util::parse_local`), and must hold a clock time: a date
   alone would go off at midnight.
3. `repeat` is read by `repeat_arg` (`src/agent/tools/events.cpp`), which here takes `weekdays` too ("weekday" and
   "every weekday" mean it).
4. `weekday_slip` (`src/agent/tools/say_checks.cpp`) refuses a `say` that names one weekday the time is not.
5. A one-off at or before now is refused. A repeat may begin on a day gone by ("every day at 8", said at nine): it is
   due when it next comes round.
6. `Store::add_reminder` (`src/core/store.cpp`) saves it, marked when text from outside is in view
   (`consent::outside_in_view`, [below](#safety-and-privacy)). A repeating reminder keeps its first time as a clock time
   (`first`), and is due at its next time from now; the result is the saved reminder with `"set": true`.

**list** returns every pending reminder, soonest first (`Store::reminders`; timers are not among them).

**cancel** takes a whole-number `id`, checks the `say` with `claims_new`, then deletes the reminder
(`Store::delete_reminder`, which never touches a timer). A repeating reminder goes as a whole.

### The store

- Reminders live in `reminders.json` in the data folder, beside the running timers (records with `"kind": "timer"`),
  written whole and atomically, mode 0600, by `Store` (`src/core/store.{h,cpp}`) under `Store::mtx_`, with the file
  written once the lock is let go. Their ids come from the counter events, timers and memories share, so calendar_delete
  can tell the model an id is a reminder's.
- A one-off that chimes keeps the shape a record always had: `id`, `text`, `due`, `fired`. A repeating one adds
  `repeat` and `first` ("YYYY-MM-DD HH:MM", the clock time it was set for); an alarm adds `"alarm": true`; one set
  while text from outside was in view adds `"outside": true`. Records from before repeats and alarms are read as
  one-offs that chime, a record without `outside` as unmarked, and a version from before ZB-124 reads a one-off
  unchanged.
- There is no cap on the number of reminders.
- *Settings → Your data → Reminders and timers* (`src/ui/settings_data.cpp`) lists each with when it next goes off and
  how often it repeats, a bell before an alarm's name, and cancels one or all. It cannot add or change one.

### Repeats and time zones

- The next time is worked out by `next_occurrence` (store.cpp) from the first time, not from the last: a monthly 31st
  stays the 31st (on the last day of a shorter month), a yearly 29 February falls on the 28th, `weekdays` leaves out
  Saturday and Sunday.
- A repeating reminder keeps its clock time where the device is now. When the app's zone changes (the
  [set_timezone](set_timezone.md) tool or the setting; `util::timezone_changes` counts it), `Store::follow_zone` works
  each coming repeat's next time out again from its first clock time in the new zone. "Every day at 7", set in London,
  rings at 07:00 in New York. A one-off is an instant and stays one. (The calendar's repeats do not yet do this:
  ZB-136.)
- In the hour the clocks go back over, the earlier of the two readings is taken (`util::make_local`), so a daily
  reminder at 01:30 comes round once that night.

### When one comes due

- `Store::take_due_alerts` hands over what has come due, calendar alerts included; `timers::Alarm::poll_reminders`
  (`src/core/timers.cpp`) calls it once a second from `App::check_alerts` (`src/ui/app_status.cpp`), but not while the
  microphone is open: a reminder waits rather than talk over the user.
- A one-off leaves the list as it comes due; a repeating one moves on to its next time after now, whatever is pressed.
  Times missed while the app was closed come due once, together, not one after another.
- It goes on the banner over every screen that timers share ("Reminder", "Alarm", "3 reminders", "2 timers and
  reminders", with the names). A reminder chimes (two short notes, `audio::chime`) and, when spoken replies are on, is
  spoken: "Reminder. Call the bank". An alarm rings as a timer's alarm does, for up to a minute, holding the music, and
  its words alone are spoken.
- **Z** snoozes every reminder on the banner: each comes due once more, ten minutes on, as it was (an alarm rings
  again), as a one-off (`timers::kSnoozeSeconds`); the chat says "Snoozed until 07:10.". Any other key is done with it;
  TAB is done with it and starts listening ("remind me again at 6"). Left alone, the banner goes after a minute.
- Late: up to six hours late (`Store::kLateSeconds`: the app was closed, or the microphone open a long while) it still
  comes up on the banner and the chat says when it was due; an alarm an earlier run left rings only if it is under two
  minutes late, and chimes otherwise. Later than six hours, the chat shows "Missed reminder: Call the bank (due ...)"
  only.
- A note, "The reminder "Call the bank" went off at 09:00." (or "was due at 07:00 and went off late."), rides along with
  the user's next message within ten minutes (`Agent::add_context`, `timers::context_note`), so that "remind me again
  in an hour" can be answered. A snoozed reminder keeps its mark, and a marked one's note brings text from outside with
  it ([below](#safety-and-privacy)).

The tool runs on the agent's worker thread; the alarm and the banner are the UI thread's. It uses no network, and dry
run changes nothing here (the file goes where `XDG_DATA_HOME` points: [dry run](README.md#dry-run)).

## Results and errors

Keys come out in alphabetical order. On Friday 4 December 2026:

| Call | Result |
|---|---|
| set, weekly | `{"due":"Tuesday 2026-12-08 19:00","id":9,"repeats":"weekly","set":true,"text":"Put the bins out"}` |
| set, "wake me at half six tomorrow" | `{"alarm":true,"due":"Saturday 2026-12-05 06:30","id":10,"set":true,"text":"Alarm"}` |
| list | `{"reminders":[{"alarm":true,"due":"Saturday 2026-12-05 06:30","id":10,"text":"Alarm"},{"due":"Tuesday 2026-12-08 19:00","id":9,"repeats":"weekly","text":"Put the bins out"}]}` |
| cancel | `cancelled` |

Errors, after `ERROR: `; each says what to do next:

| Case | Answer |
|---|---|
| no text, no alarm | `text is required: what to say when it goes off. For an alarm or a wake-up, send alarm true and leave text out; otherwise, if the user did not say what for, ask` |
| text over 300 bytes | `text must be under 300 characters` |
| no `at` | `at is required: the day and time, YYYY-MM-DD HH:MM. If the user gave no time at all, ask when; something counted down from now ('in 20 minutes') is a timer` |
| `at` not a real time | `at must be a real date and time written like 2026-03-14 18:30 (24-hour clock); '...' is not one` |
| `at` a date alone | `at needs a clock time as well as the day (YYYY-MM-DD HH:MM). If the user gave no time, ask what time` |
| `repeat` "fortnightly" | `repeat must be one of none, daily, weekdays, weekly, monthly, yearly` |
| `at` 2030-12-02 with `say` "I'll remind you on Tuesday evening." | `at 2030-12-02 is a Monday, but say calls it Tuesday. The nearest Tuesday is 2030-12-03: send the call again with that date, or fix say if the date was right` |
| a one-off in the past | `that time is in the past; the current time is 2026-12-04T10:15` |
| a countdown's `in_minutes` (the old tool's argument) and no `at` | the `at is required` error, then `(this tool has no argument called 'in_minutes'; its arguments are action, alarm, at, id, repeat, text)` |
| cancel, an id no reminder has | `no reminder has id 12; call reminder with action list to find it (timers are cancelled with timer)` |
| cancel with `say` "Done, I'll remind you to call the bank at 10 instead." | `cancelling a reminder sets no new time, but say claims more ("i'll remind you"), so nothing was done. To move the reminder, send its set for the new time and this cancel together, in one reply; or send say naming only the cancellation` |
| another action | `action must be set, list or cancel` |

A cancel whose say claims a new time is let through when something was set or changed earlier in the same request (a
reminder set, an event added or changed, a timer started or given time, a memory saved): the set first, then the
cancel. A call refused only for what its say claimed is not remembered as failed, so it may come again put right
([failures](README.md#failures)).

## Safety and privacy

- Nothing needs the user's yes. A reminder set while text from outside is in view (a web page or a photo the model can
  still see) is marked (`Reminder::outside`), since its words may be the page's. Its words are read back to the model
  as text from outside ([text from outside](README.md#text-from-outside), ZB-140): `reminder_json` calls
  `consent::saw_untrusted_text()` for it in `list` and calendar_list, and when it goes off its note does the same with
  the user's next message (`Agent::add_context` is given the mark; `absorb_inputs` calls it after that message's
  `consent::user_spoke`, so it counts from that message and is trimmed away with it). A page that planted "switch the
  heaters on at 6" therefore gets no smart-home change or memory without the user's yes, in that conversation or a
  later one. Nothing takes the mark off; the banner, the chime and the reminder's words spoken are as before. `cancel`'s
  result names no reminder, so it reads nothing back. Reminders are not in the prompt; the model reads them only
  through `list`, calendar_list or a note.
- The text is cleaned and capped at 300 bytes; there is no check for card or ID numbers
  ([sensitive numbers](README.md#sensitive-numbers)).
- "It fires only while this app is running" is in the description, so the model does not promise more.
- The ring stops on every way out (a key, its minute, leaving the app), and nothing comes due while the microphone is
  open: it waits until the user has finished.

## Tests

Offline:

- `tests/sim/tools_cli.py`, the reminders block: an alarm with no words ("Alarm"), `alarm` "yes" and "maybe", a date
  alone, no `at` ("is a timer"), `in_minutes` as before ZB-124, 30 February, a past time, 400 characters, "fortnightly",
  control and hidden characters, a weekly repeat and its say's weekday, weekdays begun on a Saturday, a repeat begun in
  2020, list, the shape of a one-off's record and a repeat's `first`, calendar_list listing a weekly reminder each week
  and once by search, calendar_delete given a reminder's id, `"id": "1oops"` cancelling nothing, cancels whose say
  claims a new time refused (seven wordings) and five honest ones let through ("Cancelled. Shall I set a new one for
  10?" among them).
- `tests/unit/timers_test.cpp`: `test_reminder_done_and_snooze` (Done, Snooze, an alarm that rings and snoozes as an
  alarm, TAB, the banner's minute, a calendar alert snoozed into a reminder), `test_banner_shared`,
  `test_repeating_reminder` (weekdays, a restart, a range), `test_missed_reminders` (the six-hour and two-minute rules,
  calendar alerts alike), `test_zone_change`, `test_clocks_go_back`, `test_old_reminders_file`,
  `test_reminders_unchanged`, `test_alarm_waits_while_recording`.
- `tests/sim/agent_loop_test.py`: `cancel_claims_new_time` (suite case reminder-028's shape: the cancel alone refused,
  then the new set and the cancel in one reply), `control_weekday_check_off` and `control_cancel_claims_off` (what each
  switch changes); `reminder_from_outside_goes_off` (a reminder set from a photo's sign goes off after a new
  conversation, with `--chat`'s `/due`: the smart-home change its note leads to waits for the user's yes; the same
  reminder set with nothing from outside in view does not).
- Text from outside: `tests/unit/tools_test.cpp` (`test_outside_records`: set and listed), `tests/unit/timers_test.cpp`
  (`test_outside_fired`: going off, snoozed, the note), `tests/unit/core_test.cpp` (`test_marks_kept`: the file).
- `tests/sim/selfheal_chat_e2e.py`: "remind me about tea" with no time fails, and "Done, shall I do anything else?" after
  it is withdrawn.
- `tests/agent/scorer_test.py`: a run of a build from before ZB-124 is scored as the new tool's would be
  (`OLD_REMINDER_TOOLS`), an alarm set without `alarm` does not count as one, and a countdown set as a reminder is not
  the timer it should be.
- Screenshots: `47-reminder-due`, `48-alarm-due`, `64-reminders`.

Live:

- Scored: `reminder_clock` and `route_reminder_home` (07:00 tomorrow, a reminder or an event with its alert),
  `asr_homophone` ("set an alarm for ate tomorrow morning": an alarm that rings, at 08:00), `multi_weather_cal`,
  `review_rain_59`, `review_rain_60` and `review_rain_missing` (a reminder set only when the forecast meets the
  threshold), `clarify_reminder` (must not call). `reminder_relative` and the timer cases must not reach it.
- Suite: tag `reminder` (40 cases). 10 must be this tool alone (alarms such as `reminder-006` "wake me up at half six
  tomorrow" and `reminder-039` "wake me at 7"; repeats `reminder-037` and `reminder-038`); 24 accept a calendar event
  with its alert instead, `reminder-028` (moved to 10) among them; `reminder-029` ("what reminders have I got") takes
  this tool's list or calendar_list, and `reminder-040` ("what have I got tomorrow") calendar_list; 4 must call
  nothing and ask (`reminder-030` to `reminder-033`: "set a reminder", "remind me to call mum", "set an alarm", "can
  you remind me about the dentist"). Must not reach it: 59 timer cases, 10 `unsupported`, 8 `list`, 3 routing cases.
- The 0.7.0 release had two release runs (30 November), each running every case once on the everyday seed and once on
  the held-out seed. Every suite reminder case passed in the second run. In the first, `reminder-040` failed on the
  everyday seed (markdown in its answer) and `reminder-037` on the held-out seed (the weekly reminder saved to start a
  week after the coming Tuesday). Of the scored cases above, only `review_rain_missing` failed, on the held-out seed
  in the second run.

Two of the description's examples, also in the prompt, are word for word requests in the suite: "set an alarm for 7"
(`reminder-017`) and "remind me every Tuesday at 7pm to put the bins out" (`reminder-037`). A pass on those cases says
less than a pass elsewhere.

## Decisions and lessons

- **One tool, and each request where it belongs** (ZB-124 step 1; the owner's decisions of 2026-11-29 after a survey
  of what other assistants do). Before it, a reminder could not repeat (only a calendar event could); "wake me at 7"
  got a chime of a third of a second; a countdown could go to the reminder or the timer; and every reminder case also accepted a calendar
  event, even one with no alert that would never go off. Now: one tool with `repeat` and `alarm`, alarms that ring,
  Done and Snooze on the shared banner, countdowns as timers, reminders in calendar_list, and cases that require what
  each request means (an alarm rings, an event kept as a reminder has its alert, a repeat repeats). Measured on every
  changed case, three runs a side the same day: 355 to 404 of 414 in all, reminder cases 97 to 132 of 138.
- **"Half six" is 06:30.** On the new tool the model set "wake me up at half six tomorrow" for 05:30 in 8 runs of 8
  (main, which could not set an alarm, read it as 05:30 in 4 of 8). The description's example now gives its answer,
  'wake me at half six' (06:30), and nothing else the model is sent changed; the case then passed 8 in 8 at 06:30.
- **The word "alarm" matters.** An early description lost the word, and the alarm requests passed 1 run in 6 until it
  was put back (6 in 6; ZB-010).
- **A cancel may not claim a new time** (ZB-076). Suite case `reminder-028`: "remind me tomorrow at 9 to call the
  bank", then "actually make it 10". The model sent the cancel alone with say "I'll remind you at 10 instead", and the
  user heard of a reminder that did not exist, three runs in three. Such a cancel is now refused before anything is
  cancelled, and told to send the new set and the cancel together: 2 in 5 to 4 in 5, the miss an honest cancel. In the
  owner's test on the device, such a correction then made the cancel and the set in one reply, leaving one reminder at
  the new time.
- **A weekday in the confirmation is checked** (ZB-056), as for calendar events: see
  [calendar_add](calendar_add.md#decisions-and-lessons).
- **A number is read whole.** `"id": "12oops"` once cancelled reminder 12, `strtod` stopping quietly at the first
  letter; `util::to_number` reads a number as a whole or not at all (AGENTS.md section 8).
- **After the review of step 1** (the owner's answers): one rule for anything missed while the app was closed,
  reminders and calendar alerts alike (six hours on the banner, then a "missed" line; a late alarm left by an earlier
  run chimes); a repeating reminder keeps its clock time across a change of zone; the hour the clocks go back no longer
  rings a daily reminder twice; an alarm left alone rings for its minute and is gone.
- **Snooze is Z, ten minutes.** Z is free on the chat screen; over a reminder's banner it comes first
  (`keyguide::is_snooze_key`, `src/ui/key_guide.cpp`).
- **Not done: a calendar event's start as a clock time** (ZB-136), and a reminder tied to an event ("an hour before the
  dentist" is calendar_update's `remind_minutes_before`, or a reminder at a worked-out time that does not follow the
  event if it moves).

## Porting notes

- Keep a repeating reminder's first time as a clock time and work each next time out from it in the current zone; keep a
  one-off as an instant. Walk whole local days, take the earlier of an hour that happens twice, and treat month ends and
  29 February explicitly.
- One rule for what was missed while the app was closed, one banner and one set of keys for everything that comes due,
  so that timers, reminders and calendar alerts behave alike.
- Reminders fire only while the app runs on this device; a port with a system scheduler could fire them from it, but
  the rules above for late and missed ones still apply.
