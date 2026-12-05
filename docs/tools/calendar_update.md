# calendar_update

Changes an event already in the calendar: moves it, renames it, makes it repeat or stop repeating, changes its notes or
its alert. Only the fields given change. What the four calendar tools share is in
[calendar_add](calendar_add.md#what-the-four-calendar-tools-share).

## When the model uses it

- A follow-up to an event just made: "put dinner with Marta in my calendar for Friday at 8pm", then "actually make it
  half past eight"; "add lunch with Sam on Thursday at 1pm", then "move it to 2"; "can you move it to the 4th".
- A change to an event found with [calendar_list](calendar_list.md): "move my dentist appointment to Friday", "remind
  me an hour before the dentist" (`remind_minutes_before` 60).

What it must not be: a second [calendar_add](calendar_add.md) beside the old event. The description says "do not add a
second event to move one", and the prompt says a follow-up such as "make it half past eight" continues the previous
request: "change an existing event, reminder or timer rather than adding another." Deleting is
[calendar_delete](calendar_delete.md); a reminder is moved with the [reminder](reminder.md) tool (a new set and the old
one's cancel).

## What the model reads

The description: "Change an existing calendar event (move it, rename it, make it repeat). Only the fields given are
changed, and a repeating event changes as a whole. The id is in the result of the earlier calendar_add or calendar_list;
do not add a second event to move one."

| Parameter | Type | What it is for |
|---|---|---|
| `id` | number, required | The event's id, from calendar_add's or calendar_list's result |
| `title` | text | New title |
| `start` | text | New start, `YYYY-MM-DD HH:MM` |
| `end` | text | New end, `YYYY-MM-DD HH:MM` |
| `notes` | text | New notes |
| `all_day` | true or false | Whether it is a whole-day event |
| `repeat` | one of `none`, `daily`, `weekly`, `monthly`, `yearly` | `none` stops it repeating |
| `remind_minutes_before` | number | New alert lead time; -1 removes the alert |
| `say` | text | The confirmation, see [the say parameter](README.md#the-say-parameter) |

It takes `say` for every call that works, spoken without a second model call. The schema is fixed and always offered
(1,210 bytes). No holding sentence, no card.

## How it works

`t_calendar_update` in `src/agent/tools/calendar_update.cpp`:

1. `id` must be a whole number (`id_arg` in `src/agent/tools/common.cpp`), and an event must have it.
2. Title, notes and lead time as calendar_add reads them (`event_text_args`); an empty title leaves the old one, and
   `notes` given empty clears them.
3. A new `start` moves the event; if it had an end and no new end is given, the end moves with it, so the length is
   kept.
4. `end`, `repeat` and `all_day` as given. Made all-day, the start goes to midnight and the end is dropped.
5. An end before the start is refused.
6. `weekday_slip` checks the `say` against the start, but only when a new start was given.
7. The past-date check applies only when the start has moved, and only to a one-off: renaming an event that is under
   way, or one whose first time is a birth year, is not refused.
8. `Store::update_event` replaces the record, keeps when it was first entered (so a birthday's age still counts), and
   sets the alert again if the start, lead time, repeat or all-day mark changed. If the event was deleted meanwhile (on
   the settings page), nothing is changed and the model is told.

Result: `{"updated": <event>}`, in the form of
[An event as the model reads it](calendar_add.md#an-event-as-the-model-reads-it).

## Results and errors

```json
{"updated":{"id":7,"remind_minutes_before":30,"start":"Friday 2026-12-11 20:30","title":"Dinner with Marta"}}
```

Errors, after `ERROR: ` (besides those calendar_add shares for dates, lengths, repeats, weekdays and the past):

| Sent | Answer |
|---|---|
| no `id` | `id is required; use calendar_list to find it` |
| `id` "abc" | `id must be a whole number such as 12, taken from an earlier result; 'abc' is not one` (the runner's check, before the tool runs: [argument checks](README.md#argument-checks)) |
| `id` `1e300` or 2.5 | `id must be a whole number such as 12; use calendar_list to find it` |
| an id no event has | `no event has id 99; use calendar_list to find it` |
| the event deleted while the call ran | `that event has just been deleted; nothing was changed` |

## Safety and privacy

As calendar_add, no yes is asked. An event changed while text from outside is in view (a web page, a photo) is marked,
whoever made it, since the new title or notes may be the page's words; a marked event stays marked whatever is changed
later, here or in Settings, and its result reads it back as text from outside
([text from outside](calendar_add.md#text-from-outside), ZB-140; `tests/unit/tools_test.cpp`,
`test_outside_records`). There is no way to change a single occurrence of a repeating event: a change applies to the
whole series, which the description says.

## Tests

Offline: `tests/sim/tools_cli.py`, the calendar block: an end before the start, a move into the past, an id that is no
number ("abc", `1e300`), no id, an id no event has, and a move given as `"id": "1"` with a new title and start.

Live:

- Scored: `followup_move` (dinner at 8pm, then "actually make it half past eight": accepts calendar_update or a new
  event, but at the end exactly one event must be saved, at 20:30; `chk_moved_item` in `tests/agent/agent_eval.py`).
- Suite: `calendar-039`, `calendar-040` and `calendar-041` (the same shape: move by time, "move it to 2", "move it to
  the 4th"), each accepting `calendar_update|calendar_add` with the one-event check.

## Decisions and lessons

- **Move, don't add.** A follow-up that moves an event must not leave the old one beside the new: the description and
  the prompt both say to change the existing one, and the live checks count a move only when exactly one event is left,
  at the new time (`chk_moved_item`: "moved, not added beside the old one"). A new event plus a delete of the old one
  passes too.
- **Keep the length.** A meeting moved by an hour keeps its end an hour later, unless a new end is given.
- **Check only what changed.** The weekday and past-date checks run only for a new start: a rename of a birthday
  entered with its birth year, whose first time is decades back, must not be refused as "in the past".
- **calendar_update is a maker for `claims_new`.** A delete after an update in the same request may say "moved"
  (`claims_new`'s list in `src/agent/tools/say_checks.cpp`; see [calendar_delete](calendar_delete.md)).
- In ZB-033's experiments a variant with leaner tool descriptions lost `calendar-040` ("move it to 2"), with three
  cases of other tools; the variant was not adopted.
