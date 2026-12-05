# calendar_delete

Deletes an event from the calendar by its id. A repeating event goes as a whole. What the four calendar tools share is
in [calendar_add](calendar_add.md#what-the-four-calendar-tools-share).

## When the model uses it

- "Add yoga on Wednesday at 6pm", then "delete that".
- "Cancel my dentist appointment", after [calendar_list](calendar_list.md) has found its id.

Neighbours: moving an event is [calendar_update](calendar_update.md) (the event is kept), not a delete and a new event;
a reminder is cancelled with the [reminder](reminder.md) tool and a timer with the [timer](timer.md). Reminders appear
in calendar_list's results beside the events, so the model may send a reminder's id here; it is told which tool to use
(below).

## What the model reads

The description is one sentence and a half: "Delete a calendar event by id (from calendar_list). A repeating event goes
as a whole."

| Parameter | Type | What it is for |
|---|---|---|
| `id` | number, required | The event's id |
| `say` | text | The confirmation, see [the say parameter](README.md#the-say-parameter) |

It takes `say` for every call that works, spoken without a second model call. The schema is fixed and always offered
(470 bytes). No holding sentence, no card.

## How it works

`t_calendar_delete` in `src/agent/tools/calendar_delete.cpp`:

1. `id` must be a whole number (`id_arg`).
2. `claims_new` (`src/agent/tools/say_checks.cpp`) refuses the call, before anything is deleted, when its `say` claims
   something new was set or moved ("instead", "moved", "now at", "I'll remind you" and the like), unless something was
   set or changed earlier in the same request.
3. `Store::delete_event` removes the record and saves `calendar.json`.
4. No event with that id: if a reminder has it, the model is told to cancel it with the reminder tool. Ids are drawn
   from one counter for events, reminders, timers and memories (`Store::next_id_`), so an id belongs to one store only
   and this answer is never a guess.

Result: the word `deleted`.

## Results and errors

Errors, after `ERROR: `:

| Sent | Answer |
|---|---|
| no `id`, or one that is no whole number | `id is required; use calendar_list to find it`, or `id must be a whole number such as 12; ...` |
| a reminder's id | `id 12 is a reminder, not an event: cancel it with reminder` |
| an id nothing has | `no event has id 12; use calendar_list to find it` |
| `say` "Moved the dentist to Friday." | `calendar_delete only deletes; it puts nothing at a new time, but say claims more ("moved"), so nothing was done. To move the event, change it with calendar_update (the event is kept); or send say naming only the deletion` |

A call refused only for what its `say` claimed is not remembered as failed: the model may send it again with a say
that names only the deletion, or after the step it lacked ([failures](README.md#failures)).

## Safety and privacy

Nothing beyond the shared rules. A delete needs no yes; a repeating event goes whole, as the description tells the
model. Its result ("deleted") and its errors name no event's words, so a marked event (made while text from outside was
in view, [calendar_add](calendar_add.md#text-from-outside)) is not read back by it. The settings page (*Your data → Calendar*) can delete one event or all of them, behind its own question.

## Tests

Offline:

- `tests/sim/tools_cli.py`: an id given as "one", a delete that works, the same id again ("no event has id 1"), a
  reminder's id ("is a reminder, not an event: cancel it with reminder"); `say` "Moved the dentist to Friday." refused,
  "Deleted the dentist on Tuesday." and "Corrected, I've deleted the duplicate dentist appointment." let through.
- `tests/sim/agent_loop_test.py`, `control_cancel_claims_off`: what the switch for `claims_new` changes (shown with the
  reminder's cancel, which shares the check).

Live: the suite's `calendar-042` ("add yoga on wednesday at 6pm", then "delete that"). The scored set has no case of its
own.

## Decisions and lessons

- **A delete may not claim a move** (ZB-076). In suite case `reminder-028` the model cancelled a reminder alone with the
  say "I'll remind you to call the bank at 10 instead", and the user heard of a reminder that did not exist, three runs
  in three. The check went into every cancel and delete, this one included: a calendar delete whose say claims a new
  time is refused and told to use calendar_update, which keeps the event. "Corrected" is not a claim here: it is one
  only for the list tool's remove ([list](list.md)).
- **Say which tool owns an id** (ZB-124 step 1). Once calendar_list listed reminders beside events, a reminder's id
  could come here; the error names the tool that cancels it rather than saying no such event exists.
- **Whole series only.** There is no way to delete one occurrence of a repeating event; the description says so, so the
  model does not promise it.
