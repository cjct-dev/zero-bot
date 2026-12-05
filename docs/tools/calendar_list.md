# calendar_list

Reads the calendar: what is on over a range of days, or, given a few words, the next time an event of that name comes
up in the coming year. The reminders due in the range come with it. It is the only way the model sees the calendar,
which is never in the prompt. What the four calendar tools share is in
[calendar_add](calendar_add.md#what-the-four-calendar-tools-share).

## When the model uses it

- A range: "what's on my calendar this week", "what have I got tomorrow" (events and reminders together).
- A name: "when is Dad's birthday", "when is my dentist appointment", "how old will Dad be this year".
- Finding an id before [calendar_update](calendar_update.md) or [calendar_delete](calendar_delete.md), when the event
  was not made earlier in the conversation.

Neighbours: "what reminders have I got" may go here or to the [reminder](reminder.md) tool's `list` (the suite accepts
either); "how long is left on my timer" is the [timer](timer.md)'s `list`, since timers are not listed here.

Two rules send the model here rather than letting it answer from what it thinks it knows. The prompt: "Asked when one
is, or how old someone will be, look it up with calendar_list and its search before saying you do not know." And a
guard: a reply drafted without a tool that says something is not saved ("I don't have Dad's birthday saved", "nothing
in your calendar") is held back, and the model is told "Call calendar_list with search now (it lists reminders too)"
(`claims_not_saved` in `src/agent/guards.cpp`). The second look, too, catches a draft that "says what is or is not in
the user's calendar, reminders, timers, lists or music library ... without having checked".

## What the model reads

The description gives the two ways of using it, a range ("the next 14 days by default") or `search`, with "when is
dad's birthday" and "when is my dentist appointment" as examples; says that results carry ids, that a repeating event
appears once for each time it falls in a range, and that the reminders due in the range are listed too.

| Parameter | Type | What it is for |
|---|---|---|
| `search` | text | Words from the event's name: "dad", "dentist" |
| `from` | text | First day, `YYYY-MM-DD` |
| `to` | text | Last day, included, `YYYY-MM-DD` |

Nothing is required. It takes no `say`: what the user hears depends on what it finds, so the model always reads the
result and answers. The schema is fixed and always offered (768 bytes). No holding sentence, no card.

## How it works

`t_calendar_list` in `src/agent/tools/calendar_list.cpp`:

1. The range. Without `from` or `to`, it runs from an hour ago for 14 days; with `search` and no range, from an hour
   ago for 366 days, so a name is found anywhere in the coming year. A `from` alone gives 14 days from it. A bare date
   as `to` means through the end of that day.
2. Events from `Store::events_between` (one entry per occurrence, at most 60 per event; an all-day event counts for its
   whole day), then reminders from `Store::reminders_between` (a repeating one once for each time it comes round).
3. With `search`, every word asked for must appear in the event's title or notes (or the reminder's words), compared
   as lower-case letters and digits, so "dads" finds "Dad's" and "dent" finds "Dentist". A repeating event or reminder
   found by search is reported once, at its next time in the range.
4. At most 40 entries in all, events first. Every result stays in the conversation and is sent again with each later
   request, so a long range (or a daily event over a year) is cut short with a note rather than sent whole.

It reads copies of the lists taken under `Store::mtx_` and uses no network. The one write it can cause is not its own:
reading the reminders first works their next times out again if the time zone has changed since
(`Store::follow_zone`, see the [reminder](reminder.md#how-it-works) tool), and saves them if one moved.

## Results and errors

On 4 December 2026 with a dinner booked and a weekly reminder (keys in alphabetical order, as the JSON library writes
them):

```json
{"events":[{"id":7,"remind_minutes_before":30,"start":"Friday 2026-12-11 20:00","title":"Dinner with Marta"}],
 "from":"2026-12-04",
 "reminders":[{"due":"Tuesday 2026-12-08 19:00","id":9,"repeats":"weekly","text":"Put the bins out"},
              {"due":"Tuesday 2026-12-15 19:00","id":9,"repeats":"weekly","text":"Put the bins out"}],
 "to":"2026-12-18"}
```

Events are written as [An event as the model reads it](calendar_add.md#an-event-as-the-model-reads-it) says, one
occurrence each: `start` is that occurrence, and a birthday entered with its year carries `began` and
`age_on_that_day`, so "how old will Dad be" is answered from a figure, not a subtraction. Reminders are written as in
the [reminder](reminder.md#results-and-errors) tool's list. `reminders` is left out when there are none.

Notes the model may find in a result:

- `nothing on the calendar matches; try fewer or other words before saying it is not there` (a search found nothing);
- `12 more events in this range are not listed; ask about a shorter range to see them` (past the 40).

Errors, after `ERROR: `:

| Sent | Answer |
|---|---|
| `from` "next week" | `from must be a real date written like 2026-03-14; 'next week' is not one` |
| `to` before `from` | `to is before from; give the earlier day as from` |

## Safety and privacy

It reads only; the size of what it returns is capped (40 entries) because each result is sent again with every later
request in the conversation. An event or a reminder made while text from outside was in view (a web page, a photo) is
marked, and listing one (`event_json`, `reminder_json`) puts text from outside before the model again, so a smart-home
change or a memory then waits for the user's yes ([text from outside](README.md#text-from-outside), ZB-140). Only what
is listed counts: an entry a search leaves out, or one past the cap, is not read back.

## Tests

Offline:

- `tests/unit/tools_test.cpp`, `test_outside_records`: a search that finds only an unmarked event reads nothing from
  outside; one that finds a marked reminder, and the whole fortnight, do.

- `tests/sim/tools_cli.py`: a year's range with a daily event (cut at 40), `to` before `from`, `from` "next week"; in
  the reminders block, a weekly reminder listed each week of a range, and listed once when found by search.
- `tests/unit/core_test.cpp`, `test_next_occurrence`; `tests/unit/timers_test.cpp`, `test_repeating_reminder` (a
  repeating reminder listed once for each time it comes round in a range).
- `tests/sim/agent_loop_test.py`, `not_saved_guard`: "I don't have your dad's birthday saved." drafted without looking
  is withdrawn, the model is told to call calendar_list with search, and the answer comes after the search.

Live:

- Scored: `calendar_query` ("whats on my calendar this week"), `birthday_recall` (a birthday saved with its year, a new
  conversation, then "when is dads birthday and how old will he be": the age must be right).
- Suite: 9 cases need it: `calendar-033` to `calendar-038` and `calendar-044` (ranges and names), `reminder-029`
  ("what reminders have I got", either this or the reminder's list) and `reminder-040` (a reminder and an event set,
  then "what have I got tomorrow": the answer must name both).

## Decisions and lessons

- **Search covers a year; a range covers two weeks.** "When is Dad's birthday" names no range, and a birthday can be
  eleven months off; a plain "what's on" wants the days ahead. Both start an hour ago, so an event that began within the
  hour still shows.
- **A cap, because results stay.** Each result is sent again with every later request of the conversation; a daily
  event over a year would be 365 entries in every request after it. 40 entries and a note saying how many were left
  out, and to ask about a shorter range.
- **Reminders listed beside the events** (ZB-124 step 1). Before it, "what have I got tomorrow" needed calendar_list for
  the events and a separate reminder list for the reminders, and no single answer covered both. The guard's note now
  says "it lists reminders too". The suite case `reminder-040` was added for it.
- **Look before saying it is not there.** "I don't have Dad's birthday saved", said without looking, is caught by the
  `claims_not_saved` guard; with search finding nothing, the result itself says to try other words before saying it is
  not there.
- **The age as a figure.** A list's occurrence of a birthday carries `age_on_that_day`, for the reasons given in
  [calendar_add](calendar_add.md#decisions-and-lessons).
