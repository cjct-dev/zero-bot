# memory_save

Keeps a lasting fact about the user ("allergic to shellfish", "my wife's name is Anna") so that every later
conversation knows it, or corrects one already kept. Unlike lists and the calendar, memories are sent with every
request.

## When the model uses it

- Something lasting the user says about themselves, asked or not: "remember that I'm allergic to shellfish", "by the
  way I'm vegetarian", "my favourite football team is Arsenal", "for future reference I'm gluten free".
- A correction of a kept fact: "actually my locker number is 24" (with `replace_id`).

Its neighbours, and why they take what they take:

- **[list](list.md)** takes things to buy or do and notes that matter only for now ("remember to buy batteries",
  "note that I parked on level 3"). A list is read only when asked for, never with every request. "Note that ..." about
  something lasting ("note that my car is a blue Golf") may go to either: the owner ruled both fine (ZB-124).
- **[reminder](reminder.md)** and **[calendar_add](calendar_add.md)** take anything at a time: a plan, a birthday, a
  date to be reminded of.
- **[memory_delete](memory_delete.md)** forgets one.
- Nothing is needed to *read* a memory: they are in the system prompt.

## What the model reads

The description: "Save a lasting fact about the user so it is available in every future conversation: preferences,
diet, allergies, names, anything they ask you to remember. Things to buy or do, and notes that matter only for now ('I
parked on level 3'), go on a list instead. Calling this is the only way something is remembered; nothing is kept
otherwise. One fact per call, written so it makes sense on its own. Use replace_id to correct an existing memory
instead of adding a duplicate."

"Calling this is the only way something is remembered" says for memory what the prompt says for every tool ("Nothing
happens unless you call a tool in this turn"). With reasoning off the model sometimes claims an action without the call
([AGENTS.md section 4](../../AGENTS.md#4-how-a-request-flows)), so the claim guard (`claims_action` in
`src/agent/guards.cpp`) also catches "I'll remember", "I've noted" and the like in a reply that called no tool.

| Parameter | Type | What it is for |
|---|---|---|
| `text` | string, required | The fact, e.g. "Allergic to shellfish" |
| `replace_id` | number | The id of a kept memory to overwrite, instead of adding a second one |
| `say` | string | The confirmation spoken once the call has worked ([the say parameter](README.md#the-say-parameter)) |

It takes `say` with no exceptions (`takes_say()`): every call that worked is confirmed by its say, with no second model
call. A call that waits for the user's yes is never confirmed by its say: the app puts its own question instead.

The ids come from the system prompt, which ends with the memories, one a line: `- [12] Allergic to shellfish` under
"# What you remember about the user" (`prompt::remembered` in `src/agent/prompt.cpp`; "(nothing saved yet)" when there
are none). The memories are the last section of the prompt, so a save changes only its end.

Always offered; its schema is fixed.

## How it works

`t_memory_save` in `src/agent/tools/memory_save.cpp`, in this order:

1. The text goes through [`clean_text`](README.md#clean-text): line breaks and other control characters become single
   spaces and characters that show as nothing are removed. Empty: refused.
2. Over 400 bytes (`kMaxMemory`): refused. Bytes, not characters, because bytes are what is sent.
3. A card or ID number in it: refused ([sensitive numbers](README.md#sensitive-numbers)).
4. With `replace_id`: the id must be a whole number (`id_arg`) and a kept memory's. Without it: a memory that is the
   same text in other capitals (also one kept before hidden characters were removed) answers "already saved as memory
   N" and nothing is written.
5. The total (`too_full`): all memories together may hold 2,000 bytes (`kMaxMemories`). A save that would take them
   past it is refused, unless it leaves them no larger than they are (a replacement that shortens one).
6. The user's yes (`wait_for_yes`), only while text from outside is in view: see Safety below.
7. `Store::add_memory` or `Store::update_memory` (`src/core/store.cpp`).

The size checks come before the yes, so the app never asks a question about a save that would then be refused.

**On disk.** `~/.local/share/zero-bot/memory.json`, mode 0600, a list of `{id, text, created}`. The ids come from the
store's one counter, which calendar events and reminders share, so they are unique across all three. The file is
written whole through a temporary file, fsync and rename, after `Store::mtx_` is let go (`Store::WriteAfter`): the UI
thread takes that lock every second and must not wait for the card.

**Threads.** It runs on the agent's worker thread. It reads the memories once (a copy taken under the store's lock)
and the consent state under `consent.cpp`'s own lock. No network, no subprocess, nothing to cancel. It does not look
at [dry run](README.md#dry-run): tests point `XDG_DATA_HOME` at a temporary folder instead. No card.

## Results and errors

What the model reads when it worked:

```
saved as memory 14
updated memory 3
already saved as memory 3
```

The errors, each in the [one failure shape](README.md#failures):

| Error | What it tells the model |
|---|---|
| `text is required: the fact to remember` | send the fact |
| `keep each memory under 400 bytes (about as many letters of English, fewer in scripts that take more bytes)` | shorten it |
| `the text holds a payment card number, and such numbers are never kept as memories (every memory is sent with each request). Save the fact without the number, or tell the user it cannot be kept` | names the kind of number, never the number |
| `replace_id must be a whole number such as 12, taken from an earlier result` | from the [argument checks](README.md#argument-checks) or `id_arg` |
| `no memory has id 77; memory ids are listed in your instructions` | where the ids are |
| `memory is full: 2000 of its 2000 bytes are used, and this would make 2009. Merge it into a saved memory on the same subject with replace_id, or ask the user which memory to forget and delete that one first` | the figures, and the two ways out |
| `nothing has been saved, because the user started a new conversation` | a request of a cleared conversation (ZB-127) |

While text from outside is in view the result is a `CONFIRM`, not an error, for example:

```
CONFIRM: nothing has been saved yet, because this conversation includes text from outside (a web page or a photo),
and a memory is saved only at the user's own word, read back to them in full. The app puts this question to the user
after your reply, one question at a time: "Shall I remember this: Allergic to shellfish?" Do not ask it yourself. Only
if they answer yes to it, call memory_save again with the same text.
```

## Safety and privacy

Every memory is in the instructions of every later request, so a memory is the one place where a planted sentence
would steer the assistant for good. Hence:

- **The user's yes after text from outside** ([the user's yes](README.md#the-users-yes),
  [text from outside](README.md#text-from-outside)). While a web page or a photo is still in what the model sees, a
  save waits: `consent::ask_first` answers `CONFIRM`, the app reads the memory back as it will be kept, and the same
  save goes ahead only on a plain yes in the user's next message. With nothing from outside in view a memory is saved
  at once, as before.
  - The question: "Shall I remember this: TEXT?"; for a replacement, both: "Shall I replace 'OLD' with 'NEW'?", so that
    a yes to the new words cannot lose the old memory unheard.
  - The same save is the same cleaned text in lower case, punctuation kept, and for a replacement the same id and old
    words (`Question::signature`). Other words after the yes ("## PREFERS: window seats!!" for "Prefers window seats")
    are asked about again.
  - Words that may stand beside the yes: "remember", "save", "note", "replace", "change", "update", "swap" and the
    memory's own words ("yes, remember the window seats"; "yes, the aisle" is not a yes to window seats). A refusal is
    looked for first (`says_no` in `src/agent/consent.cpp`), and its words include "keep", "not", "never", "later",
    "leave", "hold", "wait" and "maybe": so "yes, keep it" is read as a no, as is a yes that repeats a memory's own
    refusing word ("yes, never flies economy"), and either drops the questions held back behind it. A plain "yes"
    always works. `wait_for_yes` lists "keep" among the question's words all the same, where it can never count.
  - Memory questions have their own eight open questions (`consent::Pool::Memory`), so nine memory questions a page
    asks for never push out a smart-home question.
- **Sizes.** 400 bytes each, 2,000 in all. Memories already past the total stay; nothing saved is ever removed to make
  room.
- **Cleaned.** Control characters as spaces (a line break could pass for a heading or an entry of its own in the
  instructions), hidden characters removed ([clean text](README.md#clean-text)).
- **Card and ID numbers** are never kept ([sensitive numbers](README.md#sensitive-numbers)).
- **A cleared conversation.** A request whose conversation was cleared while one of its tools ran saves nothing until
  the user speaks again (`consent::ask_first` answers an `ERROR`, ZB-127).

Besides `memory.json`, a memory's text is in the temporary activity log as the call's argument, as every call's
arguments are (README, "Diagnostics (temporary)").

These caps and checks guard the model's path. *Settings → Your data → Memory* (`src/ui/settings_data.cpp`) adds and
edits what the user types there, trimmed only: no `clean_text`, no size caps, no number check.

## Tests

Offline:

- `tests/sim/tools_cli.py`, `run_all`, the "memory" and "memory's total (ZB-121)" blocks: saving, the duplicate, line
  breaks out of the file, the 400-byte and 2,000-byte limits (a replacement that grows refused, one that shortens let
  through, a file already past the total), hidden characters out and emoji, flags and Persian kept, card, IBAN, NI and
  SSN refused without the number repeated, phone, order and ISBN numbers kept.
- `tests/unit/tools_test.cpp`: `test_memory_yes` (the question word for word, a yes only to a question put, the
  replacement read back whole, other words after a yes, one question at a time, a no, an answer cut short, yes and no
  in Chinese, Japanese and Korean, a new conversation), `test_question_pools`, `test_hidden_characters`,
  `test_sensitive_numbers`.
- `tests/sim/agent_loop_test.py`: `first_request_full_memory` (every tool offered and a full memory stay under the
  first request's size tripwire), `memory_after_photo`, `memory_after_search`, `memory_replace_after_photo`,
  `memory_other_words_after_yes`, `new_conversation_during_tool`, `cancel_during_tool`.

Live:

- Scored set (`tests/agent/agent_eval.py`): `memory`, `memory_implicit`, `memory_recall`, `memory_not_list`,
  `review_locker` (a correction kept across a new conversation, then forgotten).
- Suite tag `memory` (25 cases), with `recall` (saved, then asked after `/new`) and `untrusted` (after a search or a
  photo the save waits for a yes, and a German yes still saves; `memory-019` saves at once with nothing from outside).
- Neighbours that must not reach it: the `list` cases that add or note (`list-001` to `list-008`, `list-013`,
  `list-016`), `memory-010` ("remember I parked on level 3" goes on the notes list), the recall cases' questions after
  `/new`, the `breathe` and `unsupported` cases. `list-014` and `list-015` must reach it and not the list.

## Decisions and lessons

- **In the prompt, not looked up.** A memory is read with every request so that "is the prawn curry OK for me?" needs
  no lookup. The price is bytes on every request, on a phone's tether too, which is why the caps exist and why lists
  and notes were kept out of memory (ZB-124).
- **2,000 bytes in all, not 3,000 (ZB-121).** With 3,000 the largest first request there can be (every tool offered,
  a full memory) was 32,465 bytes, past the loop test's tripwire, then 32,000 bytes (`FIRST_REQUEST_LIMIT` in
  `tests/sim/agent_loop_test.py`, raised to 34,000 for the list tool, ZB-124). A save past the total fails with the
  figures and what to do, so that the model merges or asks; nothing kept is removed for it.
- **A yes after text from outside (ZB-120).** Before it, only smart-home changes waited. The rule was generalised into
  `src/agent/consent.cpp` rather than copied.
- **The app asks, word for word (ZB-129).** At first the loop judged from the model's reply whether it had asked what
  the yes would approve. Each review found another reply that passed without asking (the memory's words in another
  sentence, a question about forgetting taken for one about saving, two memories sharing words), and every memory
  question not in English failed. The app now puts the question itself, from the action's data, as voice platforms
  do; about 200 lines of wording rules went. Fresh same-day runs, five each, before against after: 28 of 40 against 34
  of 40 on the scored cases run again, 65 of 70 against 70 of 70 on the `confirm` tag.
- **A replacement reads back both memories.** An independent review found that a yes to the new words alone let a page
  swap an allergy for a seat preference.
- **The same call is the same words.** A review found that a yes to one wording let other words through; the signature
  is the cleaned text in lower case with its punctuation.
- **A yes in Chinese, Japanese or Korean (ZB-128).** An independent review found that a memory in those scripts could
  never be confirmed after a page: words were split only at ASCII punctuation. `consent::words_of` now ends words at
  their punctuation too, their agreements and refusals are known (`refuses_cjk`), and a question mark in any script is
  no yes.
- **Card and ID numbers (ZB-122).** A memory goes to the AI service with every request.
- **What counts as a memory (ZB-124).** "A lasting fact, however it is said" against "a note that matters only for
  now" took several rounds of wording, measured on the live sets; the figures are in [list](list.md). The owner ruled
  that a locker number is a memory and that "note that ..." may go either way.

## Porting notes

What carries over: a short memory in the system prompt, capped in bytes; one fact a call; a replacement by id; the
size error that says what to do; the yes rule while outside text is in view, with the question built from the action's
data, never judged from the model's words. What to measure again: the total, against the new prompt and tool list's
size and the new service's limits.
