# timer

Countdown timers: several at once, each with a short label, the soonest counting down in the status bar, and an alarm
that rings when one ends. The tool starts, cancels, lists and adds time to them; the alarm itself is the app's, shared
with [reminders](reminder.md) and calendar alerts.

## When the model uses it

Anything counted down from now:

- "Set a timer for 12 minutes", "set a timer for 90 seconds", "the food needs to come out of the oven in 5 mins".
- With what it is for: "I want to study for an hour, can you set a timer" (label "Study"), "set a tea timer for twelve
  minutes and a toast timer for twenty".
- Countdowns said as reminders (since ZB-124): "remind me in 20 minutes to check the oven" (label "Check the oven"),
  "remind me in an hour and a half to take my tablets", "ping me in 30 minutes", "let me know when 10 minutes are up".
- Asking and changing: "how long is left on my timer", "add ten minutes to the pasta", "cancel the study timer", and,
  just after an alarm, "give it five more minutes".

Neighbours:

- A clock time or a date ("remind me at 7 tomorrow", "wake me at half six", "set an alarm for 7") is a
  [reminder](reminder.md). The line is "from now" against "at a time".
- "Help me focus", "play some study music" is the radio; "set a focus timer for 25 minutes" is a timer (scored
  `radio_focus_vs_timer`).
- "What would you say if I asked you to start a timer" starts nothing (scored `review_hypothetical_timer`).
- "Set a timer" with no length gets a question: "if the user gave none, ask how long".

The prompt (`src/agent/prompt.cpp`) says it once: "Anything counted down from now is a timer ('set a timer', 'in 5
minutes', 'for an hour', 'the eggs need six minutes', 'remind me in 20 minutes to check the oven'): use timer, with a
short label from the user's words ('Study', 'Eggs', 'Check the oven'). Several can run at once; how long one has left
comes from timer list."

## What the model reads

The description says the time left shows on the screen and an alarm rings when one ends; gives the examples above;
says several can run at once, each with a short label; that `start` needs the length and to ask if none was given; that
`cancel` and `add_time` pick a timer by words from its label, or need none with only one running; that `list` gives each
timer's time left; and that calling the tool is the only way a timer is started, changed or cancelled.

| Parameter | Type | What it is for |
|---|---|---|
| `action` | one of `start`, `cancel`, `list`, `add_time`, required | What to do |
| `minutes` | number | For start and add_time: minutes, fractions allowed ("an hour is 60") |
| `seconds` | number | For start and add_time: seconds, alone or on top of minutes |
| `label` | text | For start: a short name from the user's words ("Study", "Food out of the oven"), left out if they gave none. For cancel and add_time: words from the label of the timer meant |
| `all` | true or false | For cancel: every timer |
| `say` | text | The confirmation, "Only for start, cancel and add_time; omit for list." See [the say parameter](README.md#the-say-parameter) |

Two arguments the schema does not offer are read all the same: `id` (a timer's id from an earlier result) and `hours`
(should a model send it). The runner passes unknown arguments through ([argument checks](README.md#argument-checks)),
so the tool checks them itself: a value that is not a number is refused before any timer is chosen.

`say` is spoken, without a second model call, for start, cancel and add_time (`say_confirms` in
`src/agent/tools/timer.cpp`); a list's result is read by the model. The schema is fixed and always offered (1,610
bytes). No holding sentence, no card.

## How it works

The tool's file is a thin wrapper: `t_timer` in `src/agent/tools/timer.cpp` checks a cancel's `say`
(`claims_new`), cleans the label with `clean_text` ([clean text](README.md#clean-text)), and hands the call to
`timers::run_tool` in `src/core/timers.cpp`, where the unit tests reach it without the agent. What the actions need of
text from outside, which core code does not reach, goes with it (`timers::ToolEnv`, [below](#safety-and-privacy)).

### The actions

- **start**: the length is minutes and seconds (and hours) added up, rounded to whole seconds: at least 1 second, at
  most 24 hours (`timers::kMaxSeconds`), at most 10 timers at once (`Store::kMaxTimers`). The label is the user's words,
  cleaned (characters that show as nothing gone) and tidied by `make_label` (control characters out, spaces collapsed,
  quotes and a final full stop dropped, at most 48 bytes, the first letter a capital), or without one the length ("12
  minute timer", "90 second timer"). A label a
  running timer already has, or one that differs from it only in filler words ("Pasta", "pasta timer"), gets a number:
  "Pasta 2" (`unique_label`).
- **cancel**: by `id`, by words from the label, or the only one running; `all` cancels every timer. With several
  running and no words that pick one, the model is told to ask which, or whether to cancel all.
- **add_time**: adds to the running timer picked. Said just after an alarm ("give it five more minutes"), it restarts
  instead: with no words, the timer that ended in the last three minutes (`kJustEnded`, 180 s); with words, a timer that
  ended in the last 15 minutes, when no running timer fits the words, or when it fits them exactly and no running one
  does ("Pasta" has ended, "Pasta 2" runs: "pasta" means the first). A restarted timer runs for the time given, from
  now. The total stays within 24 hours.
- **list**: each running timer's time left and end, and those that ended in the last 15 minutes.

### Which timer a few words mean

`timers::match` compares the words that tell timers apart (`significant`): filler words go ("the", "my", "timer",
"one" and the like), numbers spelt out become digits ("twenty five" is 25, not 20 and 5; "one" before a unit is 1, "the
oven one" is filler), and a word matches when it equals or begins the other, from three letters ("stud" finds
"Studying"). A timer's whole name, as it appears in a result ("Pasta timer"), means that timer alone. The best score
wins; between equals, the one whose words are exactly those asked for ("Study", not "Study break"); otherwise every
equal is returned and the model is told to ask the user which.

### Storage, threads and the clock

- Timers are kept with the reminders in `reminders.json` in the data folder, as records with `"kind": "timer"`,
  `started`, `length` and `due`, and `"outside": true` on one started or given more time while text from outside was
  in view (`Store` in `src/core/store.{h,cpp}`; mode 0600, written atomically). They survive
  leaving the app. A record without a usable end is mended from its start and length, or left out.
- The tool runs on the agent's worker thread; the store's lock, `Store::mtx_`, is also taken by the main loop. The main
  loop reads the soonest end without the lock (`Store::next_timer_end`, an atomic), so a quiet tick costs one read.
- The device has no battery-backed clock; a time sync can set the wall clock some while after start-up. Timers set in
  this run count real time: on every tick `timers::follow_clock` compares the wall clock with the time since boot
  (`CLOCK_BOOTTIME`), and a step of 2 s or more (`Store::kClockStepMs`) moves those timers with it
  (`Store::follow_clock`). Timers carried over from an earlier run keep their ends. The tool reads both clocks too; just
  after a step it waits up to a second for the main loop to follow it (`kClockWaitMs`), so the clock times it names
  ("ends at 14:05") are the clock's, and otherwise moves its own reading across the step (`Store::reckon`), so a timer
  started at that moment is moved once, not twice and not never.
- Ended timers are kept in memory for 15 minutes (`Store::kRecentSeconds`), not on disk, for `ended_recently`, the
  errors and restarts.
- Dry run changes nothing here: the file goes where `XDG_DATA_HOME` points ([dry run](README.md#dry-run)).

### When a timer ends

The app's side. The banner, the keys and the rule that nothing is taken while the microphone is open are shared with
[reminders](reminder.md#when-one-comes-due) and calendar alerts; ringing is for timers and alarms.

- `App::update_timers` (`src/ui/app_status.cpp`) calls `timers::Alarm::poll` on every tick. A timer that has ended goes
  on the banner over every screen (`AlarmView`, `src/ui/alarm_view.cpp`) and the alarm rings, for up to a minute
  (`timers::kRingMs`); the music is held meanwhile (`audio::Music::kAlarm`), the screen lights, and "Time's up: Pasta."
  is spoken once if spoken replies are on and the device is not muted. Muted, the banner is all there is.
- The sound is `audio::AlarmSound` (`src/platform/audio.h`): each ring has a player process and a thread of its own, so
  starting and stopping it never waits on the UI thread, not even for a player that has hung. While the assistant's
  voice is audible it holds back, for 5 s at most per ring (`kGiveWayMs`). A timer that ends while another rings joins
  the banner and starts the sound afresh.
- Any key silences it; TAB silences it and starts listening, so "give it five more minutes" is one press away. Over
  timers alone, **Z** is just another key.
- While the microphone is open nothing is taken: the end waits until the user has finished speaking.
- The alarm starts before the file is written: ended timers leave the list at once, and the file follows
  (`take_ended_timers`, then `save_timers`), since a write to the card can be slow.
- A note, "The timer "Pasta" ended at 14:05 and its alarm rang.", rides along with the user's next message within ten
  minutes (`Agent::add_context`, `timers::context_note`), so that "give it five more minutes" means something to the
  model; a marked timer's note brings text from outside with it ([below](#safety-and-privacy)).
- A timer carried over from an earlier run that ended two minutes or more before the app noticed is shown in the chat
  as "Missed timer: Pasta (ended 14:05)" and does not ring. One set in this run rings however late its end is noticed.
- The status bar shows the time left to the soonest end as a clock ("4:59"), then "+2" for the others
  (`timers::badge`); while a timer runs the main loop wakes once a second (`timers::ms_to_next_second`). Beside a
  countdown the now-playing title is cut short with dots rather than scrolled (see Decisions).

## Results and errors

Keys come out in alphabetical order.

| Call | Result |
|---|---|
| start, 12 minutes | `{"started":{"ends_at":"12:12","id":1,"label":"12 minute timer","length":"12 minutes"}}` (with `"other_timers_running": 1` when others run) |
| list | `{"ended_recently":[{"ended_at":"13:58","label":"Pasta"}],"timers":[{"ends_at":"14:40","id":3,"label":"Study","time_left":"40 minutes"}]}`; with none running, `"note":"no timer is running"` |
| cancel "study" | `{"cancelled":["Study"],"still_running":["Pasta 2"]}` |
| add_time 3 minutes to "tea" | `{"extended":{"added":"3 minutes","ends_at":"14:15","id":5,"label":"Tea","time_left":"15 minutes"}}` |
| add_time 5 minutes just after the alarm | `{"note":"it had already ended, so it now runs again for 5 minutes from now","restarted":{"ends_at":"14:10","id":3,"label":"Pasta","time_left":"5 minutes"}}` |

`ends_at` is a clock time today, "tomorrow 01:15", or a date further off.

Errors, after `ERROR: `; each says what to do next:

| Case | Answer |
|---|---|
| start with no length | `give the length in minutes and/or seconds. If the user did not say how long, ask them` |
| start under a second | `a timer needs a length of at least one second` |
| start over a day | `a timer runs for at most 24 hours. For something further off, use reminder with the day and time` |
| an eleventh timer | `10 timers are already running, which is the most at once. Tell the user and offer to cancel one` |
| cancel, two running, no words | `2 timers are running: Tea (id 4, 9 minutes left), Toast (id 5, 17 minutes left). Ask the user which one to cancel, or whether to cancel all of them (all: true)` |
| words that fit two | `more than one timer could be meant: ... Ask the user which one, then call again with its label` |
| words that fit none | `no running timer is called 'rice'. Running: ... Ask the user which one they mean` |
| words naming one that has ended | `the Pasta timer already ended at 13:58. Still running: ...` |
| nothing running | `no timer is running; the last one, Pasta, ended at 13:58` |
| `id` "1oops" | `id must be a whole number such as 3, from a running timer; "1oops" is not one` |
| `hours` "1 hour" | `hours must be a number, such as 5; "1 hour" is not one` |
| add_time with no length | `say how much time to add, in minutes and/or seconds` |
| cancel with `say` "Cancelled; your new timer is for 15 minutes." | `cancelling a timer starts no new one, but say claims more ("new timer is"), so nothing was done. To change a running timer, use add_time, or send the new timer's start and this cancel together, in one reply; or send say naming only the cancellation` |

## Safety and privacy

- Nothing needs the user's yes. A label is the user's words cleaned (`clean_text`) and tidied for the banner (48 bytes).
- A timer started, or given more time (extended or started again), while text from outside is in view (a web page or
  a photo the model can still see) is marked (`Reminder::outside`), since its label may be the page's words; nothing
  takes the mark off. The tool learns both through `timers::ToolEnv`: `outside_in_view` from `consent::outside_in_view`,
  and `read_outside`, `consent::saw_untrusted_text`, which `label_of` calls whenever a result reads a marked timer's
  label back (start, list, cancel, add_time, and the errors that name running or recently ended timers). Its alarm's
  note carries the mark to the user's next message too ([text from outside](README.md#text-from-outside), ZB-140).
- The alarm stops on every way out: a key, its minute, leaving the app (`AlarmSound::stop_and_wait`), so no player
  process is left ringing after the app.
- At most 10 timers, each at most 24 hours.

## Tests

Offline:

- `tests/unit/timers_test.cpp`: the countdown text and the badge, start, list, cancel and add time, errors, label
  matching (`test_label_matching`, `test_ambiguity_reported`, `test_spelt_out_numbers`), a restart and an old file, the
  cap, missed and late timers, the clock set while timers run and as one starts (`test_clock_set_while_running`,
  `test_clock_set_as_a_timer_starts`, `test_tool_waits_for_the_loop`), the alarm (rings, any key, TAB, a minute at
  most, before the file is written, waits while recording, quiet when muted, holds the music), damaged records, a full
  disk, more time after the alarm, and the alarm's player against a stand-in `pw-cat`. It keeps everything in a
  temporary folder of its own.
- `tests/sim/tools_cli.py`: the timers block (`"id": "1oops"`, `true`, `1e300`, `" 1 "`, `""`, `"hours": "1 hour"`: a
  number that is not one cancels nothing), "START" in capitals, "minutes": "five" and "20 minutes" refused, a cancel
  whose say claims a new timer, a label with characters that show as nothing and a control character in it.
- Text from outside: `tests/unit/timers_test.cpp` (`test_outside_timers`: marked when started, extended or restarted
  with a page in view, read back from every result and error that names it, and carried by its alarm; `test_outside_fired`:
  the note), `tests/unit/tools_test.cpp` (`test_outside_records`: through the tool, with consent).
- `tests/sim/agent_loop_test.py`: a timer's say spoken with no second model call; two timers in one reply, both
  sentences, one call; a failed start's say not spoken; "I've set a timer" without a call withdrawn.
- `tests/sim/selfheal_chat_e2e.py`: "minutes": "five" refused, then the corrected call starts one timer.
- Screenshots: `43-timer-one`, `44-timer-two`, `45-timer-alarm`, `46-timer-silenced`; `--shots` also checks that the
  main loop sleeps while a timer counts.

Live:

- Scored: `timer`, `timer_seconds`, `timer_study`, `timer_oven`, `timer_left`, `timer_cancel_named`, `timer_no_length`
  (must not start one), `reminder_relative` (a countdown: must be the timer, labelled for the tablets), `followup_cancel`,
  `german_timer`, `review_two_timers` (two timers, "add three minutes to one of them" must get a question, then "the
  shorter one"), `review_self_correction` ("fifteen, sorry, fifty minutes"), `review_hypothetical_timer`, and the
  neighbour cases `route_heater_and_timer`, `route_eggs_home`, `route_cancel_timer_home`, `home_neighbour_timer`,
  `radio_focus_vs_timer`, `radio_focus_vs_study_timer`.
- Suite: tag `timer` (76 cases, `countdown` 9 of them; 4 of them must ask or start nothing). Must not reach it: 34
  reminder cases (clock times, alarms, repeats), 7 radio cases and 2 routing cases.
- The 0.7.0 release had two release runs (30 November), each running every case once on the everyday seed and once on
  the held-out seed. The scored cases above passed in both runs on both seeds. Of the suite's timer cases,
  `timer-038` ("set a timer for too minutes": no timer started) failed on both seeds in the first run and on the
  held-out seed in the second, and `timer-042` ("set the timer for 1 5 minutes", started for 1 minute 30 seconds) on
  the held-out seed in the first; every other one passed in both.

Two of the examples the model reads here and in the prompt are, word for word, requests in the live sets: "the eggs
need six minutes" (`route_eggs_home`, suite `timer-032`) and "remind me in 20 minutes to check the oven" (`timer-045`);
the reminder's description has two more. A pass on those cases says less than a pass elsewhere.

## Decisions and lessons

- **A countdown is a timer, named for what it is for** (ZB-124). The reminder tool's schema used to take `in_minutes`
  while its description sent countdowns to the timer: "in 15 minutes remind me to take the washing out" went to the
  reminder 9 runs in 15 (one chime) and to the timer the rest (an alarm that rings until a key), and every case accepted
  either, so the split was invisible. The reminder now takes clock times only, and the cases require a labelled timer.
  Measured on every changed case, three runs a side the same day: countdown cases 17 to 30 of 30, timer cases 197 to
  210 of 213.
- **`say` makes a timer fast.** Its confirmation is spoken as soon as the call works, with no second model call; across
  the sets that saves about 0.3 s per answer at the median (ZB-034). With all the small-model controls switched off at
  once, timer cases fell by 46 points per 100; the controls overlap, so none is judged by switching it off alone.
- **A cancel may not claim a new timer** (ZB-076): `claims_new`, as for reminders; the fix it suggests is add_time.
- **A number that is not one is refused before a timer is chosen.** `"id": "1oops"` once fell through to "the only
  timer running" and cancelled it (AGENTS.md section 8); `not_a_number` now runs first.
- **Two independent review rounds** (ZB-004) both found clock-step problems. The first: timers did not follow a
  wall-clock step, and a timer noticed late in this run (the microphone open) was treated as missed. The second: a
  timer started on the assistant's thread just as the clock was set could be moved twice (ringing a whole step late)
  or not at all (ringing at once); the offset now changes under the store's lock together with the timers, and the tool
  reads both clocks.
- **The alarm gives way to the voice, briefly.** It first went quiet while a reply was still being synthesised; it now
  holds back only while the voice is audible (`SpeechQueue::playing`), 5 s at most per ring, then rings on.
- **Ring first, write after.** The alarm starts before `reminders.json` is written, and a full disk no longer leaves a
  truncated file: the atomic writer checks the flush, the sync and the close before the new file takes the old one's
  place (`test_full_disk`).
- **An end of 0 hid every timer.** The main loop reads 0 as "no timer", so a damaged record with no end hid the others
  from the alarm; such a record is mended or dropped, and an end at or before 0 counts as the earliest moment.
- **Labels said aloud.** "Twenty five minutes" picked the 5-minute timer until a tens word and a ones word were read as
  one number; "the one minute timer" is 1, "the oven one" is filler; names that differ only in filler words are
  numbered.
- **The status bar is not redrawn for nothing.** Beside a running countdown, a scrolling now-playing title redrew the
  bar about 40 times a second for the whole countdown, under menus too; it is now cut short with dots there (AGENTS.md
  section 9, The status bar).
- **Tests never touch the user's data.** Run by hand, the unit test binary once deleted the real calendar, memories and
  reminders; it now keeps everything in a temporary folder of its own, and the runner checks with canary files.
- **An alarm left alone rings for its minute and is gone**: it does not ring again later. Timers have rung so since
  they were built (ZB-004); asked in ZB-124's review whether a reminder's alarm should do more, the owner kept it so.

## Porting notes

- On a device without a battery-backed clock, a countdown kept as a wall-clock end must be watched against a clock that
  is never set (time since boot): move the timers set in this run when the wall clock steps, under the same lock as the
  timers, so that a timer being started at that moment is moved exactly once. A timer from an earlier run cannot be
  moved this way, since its run's clock is gone.
- Keep the matching of spoken labels (filler words, numbers in words, prefixes) in plain code with unit tests: it is
  where spoken requests differ most from typed ones.
- Ring first and write after; give each ring its own player so that stopping never waits on a hung one.
- The alarm sound, the banner and the keys are this device's; the tool's contract (start, cancel, list, add_time, a
  label, results with the time left and the end) carries over unchanged.
