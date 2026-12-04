# memory_delete

Forgets one kept memory, by its id: "forget that I'm vegetarian", "forget my locker number". The memories and their
rules are described in [memory_save](memory_save.md); this page says what is particular to forgetting.

## When the model uses it

- The user asks it to forget something it keeps: "forget that I'm vegetarian".
- A kept memory is wrong and the user wants it gone rather than changed.

Its neighbours:

- **[memory_save](memory_save.md) with `replace_id`** changes a memory ("actually my locker number is 24"): one call,
  and the fact is never missing in between. memory_delete refuses a call whose say claims something new (below) and
  points there.
- **[list](list.md)'s remove** takes a note or an item off a list; **[reminder](reminder.md)**,
  **[timer](timer.md)** and **[calendar_delete](calendar_delete.md)** cancel what is timed.
- Forgetting everything is not offered to the model: *Settings → Your data → Memory → Forget everything* does it.

## What the model reads

The description: "Delete a saved memory by id when the user asks you to forget it or it is wrong."

| Parameter | Type | What it is for |
|---|---|---|
| `id` | number, required | The memory's id, as listed in the instructions (`- [12] Vegetarian`) |
| `say` | string | The confirmation spoken once the call has worked ([the say parameter](README.md#the-say-parameter)) |

The model finds the id in its system prompt, where every memory is listed with its id (`prompt::remembered` in
`src/agent/prompt.cpp`). It takes `say` with no exceptions (`takes_say()`): "deleted" is all the result says, so the
model has nothing more to read and the say is spoken with no second model call. A call that waits for the user's yes
is never confirmed by its say.

Always offered; its schema is fixed.

## How it works

`t_memory_delete` in `src/agent/tools/memory_delete.cpp`:

1. `id` must be a whole number (`id_arg`; the [argument checks](README.md#argument-checks) refuse "12oops").
2. `claims_new` (`src/agent/tools/say_checks.cpp`): a say that claims something new was set ("Forgotten; I've changed
   it to Anne.") is refused before anything is forgotten, unless one of the calls `claims_new` counts as making
   something (`makers`: a reminder set, a calendar add or update, a timer started or lengthened, a memory_save) worked
   earlier in the same request (`Context::worked`). The refusal sets `Context::say_refused`, so the loop does not keep it among the calls that failed and
   must not be made again: it may come again at once with its say put right.
3. The memory is looked up by id; none: refused.
4. The user's yes (`wait_for_yes`), only while text from outside is in view (Safety below).
5. `Store::delete_memory` (`src/core/store.cpp`): the memory leaves `memory.json` (mode 0600), written as
   [memory_save](memory_save.md#how-it-works) describes.

It runs on the agent's worker thread; no network, nothing to cancel, no [dry run](README.md#dry-run) branch (tests
point `XDG_DATA_HOME` at a temporary folder), no card.

## Results and errors

What the model reads when it worked: `deleted`.

| Error | What it tells the model |
|---|---|
| `id must be a whole number such as 12, taken from an earlier result` | from the argument checks |
| `no memory has id 2; memory ids are listed in your instructions` | where the ids are |
| `memory_delete only forgets; it saves nothing new, but say claims more ("changed it to"), so nothing was done. To change a memory, use memory_save with replace_id; or send say naming only what was forgotten` | the two ways to put it right |
| `nothing has been forgotten, because the user started a new conversation` | a request of a cleared conversation (ZB-127) |

While text from outside is in view:

```
CONFIRM: nothing has been forgotten yet, because this request involved text from outside (a web page or a photo), and
a memory is forgotten only at the user's own word, read back to them in full. The app puts this question to the user
after your reply, one question at a time: "Shall I forget this: Vegetarian?" Do not ask it yourself. Only if they
answer yes to it, call memory_delete again with the same id.
```

## Safety and privacy

A page or a sign could ask for an allergy to be forgotten as easily as for a memory to be planted, so forgetting
follows the same rule as saving ([the user's yes](README.md#the-users-yes),
[text from outside](README.md#text-from-outside)):

- While text from outside is in view, the app reads the memory back ("Shall I forget this: Vegetarian?") and forgets it
  only on a plain yes in the user's next message. Words that may stand beside the yes: "forget", "delete", "remove",
  "erase" and the memory's own words.
- The same call is the same memory by id *and* words (`Question::signature`): a memory changed between the question
  and the yes (in Settings, or by another call) is asked about again.
- Memory questions share their eight open questions with memory_save (`consent::Pool::Memory`), apart from the
  smart-home ones. When two memories wait in one request, the first is put, the second only after the next answer, and
  a no to the first drops the second, with a note to the model naming it.
- A request of a conversation cleared while one of its tools ran forgets nothing (ZB-127).

## Tests

Offline:

- `tests/sim/tools_cli.py`, `run_all`: the memory block (a deletion, then "no memory has id 2") and the `claims_new`
  block (a say that claims a change refused, then the same call with a plain say works).
- `tests/unit/tools_test.cpp`, `test_memory_yes`: the forget question word for word, a memory changed after the yes
  asked about again, two forgets one at a time, a no that drops the one held behind it, a new conversation.
- `tests/sim/agent_loop_test.py`, `memory_after_photo`: a sign asks for a forget and a save; both wait, the forget is
  put first, and after a no the memories are as the user left them.

Live:

- Suite tag `forget`: `memory-016` (saved, `/new`, forgotten) and `memory-021` (the same after a web search, asked
  about and forgotten on "yes").
- Scored set: `review_locker` (a correction, then "forget my locker number" after `/new`, and the number not given
  again).

## Decisions and lessons

- **A forget waits for the yes too (ZB-120).** The yes rule was written for saving first; forgetting got the same
  rule in the same change, since a page that can remove an allergy can do as much harm as one that plants a fact.
- **The same memory by id and words.** An id alone could approve forgetting a memory that had been edited since the
  question was put.
- **A delete's say may not claim a change.** The lesson came from reminders (suite case `reminder-028`: a cancel alone
  said "I'll remind you at 10 instead" three runs in three, and nothing was set); the same check guards every cancel
  and delete, and its fix for this tool points to `replace_id`, which changes a memory in one call.

## Porting notes

Forget by an id the model can see in its own instructions; read the memory back from the store, never from the
model's words, when asking for a yes.
