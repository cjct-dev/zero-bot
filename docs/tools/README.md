# The tools

Zero Bot's assistant acts through 25 tools. Each is one file, `src/agent/tools/<name>.cpp`, and one line in the list in
`src/agent/tools/registry.cpp`, whose order is the order the model reads them in. This page lists them and explains the
rules they all share; each tool's own page says what is particular to it: when the model uses it, what it reads, how it
works, its errors, its safety rules, its tests, and the decisions and lessons behind it.

How the request loop around the tools works, and why it is built that way, is in the [playbook](../playbook.md).
AGENTS.md (section 4, "How a request flows", and section 9, "A tool") is the reference for changing them.

## The list

In the order the model reads them. **say**: the tool takes the `say` parameter ([below](#the-say-parameter)).
**Offered**: always, unless the column says when.

| Tool | What it does | say | Offered |
|---|---|---|---|
| [calculator](calculator.md) | Exact arithmetic: tips, splits, percentages, unit conversions | | |
| [run_python](run_python.md) | Runs Python 3 in a sandbox for what the calculator and date_info cannot do | | |
| [date_info](date_info.md) | Calendar facts about a date: its weekday and how many days it is from today | | |
| [look](look.md) | Takes a photo with the camera and answers a question about it | | |
| [calendar_add](calendar_add.md) | Adds an event to the calendar, one-off or repeating | yes | |
| [calendar_list](calendar_list.md) | Lists the calendar for a range of days, or finds an event's next date | | |
| [calendar_update](calendar_update.md) | Changes an event: moves, renames, makes it repeat | yes | |
| [calendar_delete](calendar_delete.md) | Deletes an event | yes | |
| [timer](timer.md) | Countdown timers that ring when they end | yes | |
| [reminder](reminder.md) | Reminders and alarms at a clock time, once or repeating | yes | |
| [memory_save](memory_save.md) | Saves a lasting fact about the user, sent with every request | yes | |
| [memory_delete](memory_delete.md) | Forgets a memory | yes | |
| [list](list.md) | Shopping, to-do, notes and any other list the user names | yes | |
| [web_search](web_search.md) | Searches the web through the user's search services | | when a search service is set up |
| [weather](weather.md) | Current weather and a daily forecast for a place | | |
| [convert_currency](convert_currency.md) | Converts an amount between currencies at a current rate | | |
| [stock_price](stock_price.md) | A share's, index's, fund's or cryptocurrency's latest price | | |
| [world_time](world_time.md) | The time in another place, or a local time converted there | | |
| [set_timezone](set_timezone.md) | Changes the device's time zone | | |
| [music](music.md) | Plays the user's own music library on the device | yes | |
| [radio](radio.md) | Plays the user's own list of radio stations | yes | when the user has listed stations |
| [tv_remote](tv_remote.md) | Presses a TV's buttons through the infrared transmitter | yes | |
| [breathe](breathe.md) | A guided breathing exercise on the screen | yes | |
| [smart_home](smart_home.md) | Switches and checks the user's smart-home devices on this network | yes | when the network has devices the assistant may use |
| [device](device.md) | Reads or changes this device's settings: volume, brightness, battery, Wi-Fi | yes | |

`build/cli/zero_bot --schema` prints the tools a request would be offered now, exactly as the model reads them.

## Adding a tool

A new file `src/agent/tools/<name>.cpp` (including `agent/tools/common.h`) holds two functions:

- `t_<name>(const json &args, Context &ctx)`, which does the work and returns text or JSON for the model;
- `Tool make_<name>()`, its spec (`tools::Tool` in `src/agent/tools.h`): the name, a short label for the screen ("Checking
  the weather"), a description written for the model, and a compact schema built with `obj`, `S`, `N`, `B`, `E` and
  `A` from `common.h`.

Then one line, `X(<name>)`, in `ZB_TOOLS` in `registry.cpp`, where it reads best. Nothing else changes: CMake builds
every file in the folder, and the schema, the `say` parameter and the argument checks all follow from the spec. Three
fields are optional:

- `offered`, whether the tool is offered at all in this request (`web_search` needs a search service);
- `spec`, a description and parameters made from the user's data for each request, or nothing to offer (`smart_home`
  from the devices on this network, `radio` from the station file). Such a tool checks its own arguments and brings its
  own `say`;
- `holding`, the words said as a slow tool starts ([below](#holding-sentence)).

A tool that creates or moves records goes in `claims_new`'s list in `say_checks.cpp` ([below](#the-say-parameter)). A
tool that needs the screen or the hardware gets a callback in `tools::Context` (`on_image`, `on_breathe`). Each tool is
tested with good, wrong and hostile arguments in `tests/sim/tools_cli.py`, and gets live cases in
`tests/agent/agent_eval.py` and the suite, with a neighbour that must not reach it. AGENTS.md section 9 has the full
checklist; this folder gets a page for it.

### A page for a new tool

Each page in this folder has the same headings, so a reader finds the same thing in the same place:

1. **When the model uses it**: requests that should reach it, and its neighbours, with why they go elsewhere.
2. **What the model reads**: its description and parameters, whether it takes `say`, whether it is offered only
   sometimes, its holding sentence.
3. **How it works**: the path through the code, what it reads and writes, the network, threads, cancellation, dry run,
   cards.
4. **Results and errors**: what the model reads back, and what each error tells it to do.
5. **Safety and privacy**: what it may never do, what needs a yes, how it treats text from outside, its caps.
6. **Tests**: the offline tests, the live cases and tags, and the neighbours that must not reach it.
7. **Decisions and lessons**: what was decided or learnt, why, and the evidence, including what did not work.
8. **Porting notes**, where there is something to say.

What the shared rules below already say is linked, not repeated. The code wins: a page that disagrees with it is
wrong.

## Argument checks

`tools::run` (`run.cpp`) checks every argument against the tool's own schema before the tool runs, so every tool
answers a wrong argument the same way: which argument, what it must be, what was sent. It takes what was plainly
meant: "yes", "true" or 1 for a boolean, an enum value in other capitals, empty text for a number as not given, a list
of text sent as one text or as its JSON. Other text for a number must be a number as a whole (`util::to_number`: "20
minutes" is not 20, and "12oops" is not reminder 12). An unknown tool name gets the nearest real one, when one is
within three edits, or else the list of tools; arguments cut short or broken say where, with an example. Ranges, dates
and which names exist stay with each tool. JSON from another machine, the model's arguments included, is checked for
depth before it is parsed (`util::json_too_deep`, as `util::parse_untrusted_json` does): anything nested deeper than
32 levels is refused unread.

## Failures

Every failure has one shape: `ERROR: what was wrong. What to do`, an instruction the model can act on ("ERROR: at
needs a clock time as well as the day (YYYY-MM-DD HH:MM). If the user gave no time, ask what time"). A tool returns it with `fail(...)`; a tool's JSON
`{"error": ...}` is turned into it. `result::failed` (`src/core/result.h`) recognises it, so the loop, the `say` and the
screen agree on what failed. A result that waits for the user's yes starts `CONFIRM:` instead and is not a failure.

A call that failed is not made again unchanged in the same request (the tool and its arguments, `say` aside): the model
is told it already failed, because a model whose call failed tends to send the identical call again, and a change that
timed out may have happened. What the user says next clears that, so "try again" works. A call refused only for what
its `say` claimed, before anything was done, is not remembered: it may come again with the `say` put right.

## The say parameter

A tool whose effect is fully known from its arguments (a timer set, a button pressed) takes `say`: the one short
sentence to speak once the call has worked, which the model writes up front. When every call of a round worked and
has its `say`, those sentences are the answer, and no second model call is made just to say "done". In the 0.7.0
release's gate the first words of a request answered with one model call came at 1.9 s at the median, against 2.7 s
with two. The registry adds the parameter in the same words for every such tool, with the tool's own note after them
("Only for start, cancel and add_time; omit for list."); `takes_say(note, when)` in `common.h` sets it. `when` says
which calls that worked are confirmed by their `say`: it is false where the result holds what the model must read
first (the track that started, the battery level). A call that failed or waits for a yes is never confirmed by its
`say`.

What a `say` claims is checked against what the call does, before anything is done:

- `weekday_slip`: a calendar or reminder call whose `say` names a weekday the date is not is refused, naming the
  nearest date that is (the model's own weekday arithmetic slips).
- `claims_new`: a cancel or delete whose `say` claims something new ("I'll remind you at 10 instead") is refused,
  unless something was set or changed earlier in the same request (`Context::worked`).
- `claims_start`: a music stop's `say` that announces what starts next does not end the request; a radio stop's never
  does. The model is asked again for the step it stopped the music for.

They live in `src/agent/tools/say_checks.cpp`.

## The user's yes

Some actions wait for the user's yes: a smart-home change that switches on a thing marked *Ask before switching on*,
sets heating outside 10 to 25 degrees or moves it by more than 5 degrees at once, changes more than eight things (all
the lights off excepted), moves more than one blind or sets a volume above 70; and any smart-home change or memory
while text from outside is in view ([below](#text-from-outside)). `needs_yes` in `src/smarthome/control.cpp` is the
list. The tool answers `CONFIRM: ...` and the change is remembered through
`consent::ask_first` (`src/agent/consent.cpp`). The app, not the model, then puts the question, word for word, in
English ("Shall I turn on Bed heater?"), after the model's reply, or straight after the round's confirmations, with
no second model call, when every call of the round has its `say` or waits for a yes. The same change goes ahead only when the app put its
question and the user's very next message is a short, plain yes, within three minutes. "Yes, and..." is not one, nor is
anything with a question mark. Plain yes and no words in Chinese, Japanese and Korean count. One question is put at a
time, so one yes never approves something the user did not hear asked. There is no parameter the model could set to skip
this, and nothing the model words counts as asking. AGENTS.md section 4 has the whole rule.

## Text from outside

A web page, a photo, and whatever was kept while such text was in view can carry words that read like instructions.
`web_search` and `look` call `consent::saw_untrusted_text()` as they hand such text to the model. From then on every
smart-home change and every memory needs the user's yes, for as long as the model can still see that text: until the
conversation is cleared, or trimmed past it.

What the model keeps while such text is in view (`consent::outside_in_view`) is marked `"outside": true` in its file: a
list item or a list made ([list](list.md)), a calendar event made or changed ([calendar_add](calendar_add.md),
[calendar_update](calendar_update.md)), a reminder set ([reminder](reminder.md)), a timer started or given more time
([timer](timer.md)). Nothing takes a mark off: not a later change by the model, nor an edit in Settings, since the user
may not have read the notes the page put there. Every result that reads a marked record's words back calls
`consent::saw_untrusted_text()` again: a list or an item named, an event in any calendar result (`event_json`), a
reminder in a list (`reminder_json`), a timer's label in any timer result, an error included (`label_of` in
`src/core/timers.cpp`, through `timers::ToolEnv`). So does a marked reminder, timer or event alert going off: its note
rides with the user's next message (`Agent::add_context`, given the mark), and from that message on what the model sees
holds text from outside. A reminder a page set therefore steers nothing after the conversation that read the page
without the user's yes. The mark is never shown to the model: results read the same, marked or not. The device's
status reads the Wi-Fi network's name back the same way when the device is not on a network the user has set up for
the smart home ([device](device.md#safety-and-privacy)): a hotel's name is someone else's words.

## Sensitive numbers

`tools::sensitive_number` (`src/agent/tools/sensitive.h`) finds a payment card number (an issuer's prefix and length,
and the Luhn check), an IBAN (the mod-97 check), a UK National Insurance number or a US Social Security number, in any
script's digits, run together or grouped as such numbers are written. A memory (sent with every request), a search query (sent to a search service),
a list item and a new list's name holding one is refused, naming the kind of number and never the number. Only the real
formats count, so phone, order and IMEI numbers, years, dates, ISBNs, prices and postcodes do not.

## Clean text

What the model has kept goes through `tools::clean_text` (`common.h`), as do short names read from web services: control characters become spaces, and
characters that show as nothing (zero-width spaces, bidirectional marks, Unicode's tag characters) go, since they could
carry words the user never sees. What ordinary text needs stays: a zero-width joiner between two characters that show,
as emoji and Persian need, one text or emoji style after a character, the flags made of tags. Memories, list items and
list names, calendar titles and notes, reminder texts and timer labels as the model saves them, the names of places and
shares, a search result's title and source, and the name of the Wi-Fi network in the device's status all pass through
it. A memory or event typed in Settings is only trimmed (ZB-144). A search result's own text and the `look` tool's
answer reach the model as they came, cut to length.

## Cards

A tool whose result is worth seeing at a glance adds a card (`card::add` in `src/agent/card.h`): a title and a few rows,
with an icon. The weather does, and so does a share's price. The card is filled from the very values the result's text is
made of, so the card and the words cannot disagree. Nothing the model reads changes. The cards of a request are joined
by group and shown once, after the answer. A call that fails leaves no card, and a request cancelled or cut short shows
none. `tests/sim/tools_cli.py` checks that each card's figures match the result (`--tool` prints the cards).

## Holding sentence

A tool slow enough to leave a user who is not looking at the screen in silence for seconds has fixed words, said as the
call starts: `web_search` "Let me look that up." and `look` "Taking a look.". Every other tool has none. They are said
only in a request that is heard, only while nothing of it has been said, never with the microphone open, and never after
a cancel. They are the app's words: never shown, never sent to the model.

## Dry run

With `ZB_DRY_RUN=1` in the environment (`tools::dry_run`), tools do not play music, send infrared, switch devices or
set the hardware's volume and brightness; they answer as if they had. The tests run with it, and so do checks on the device that must not touch the
owner's home.

## Web reads

A tool that reads from the network (the weather, exchange rates, share prices, places, the search services) goes
through `fetch_json` (`src/agent/tools/web.h`), with its address passed through `experiment::web()` first. By default a
read is a GET, sent at most twice, within 20 seconds; it is sent again only after a failure on the way (no connection, a
dropped one, 408, 429, or a 5xx other than 501 and 505), never after a refusal, and never after a timeout once the
request had gone out (it may have arrived). A status stands whatever then happens to
its body. On the device `experiment::web()` leaves the address as it is; in the tests it points every read at the
stand-in web, `tests/mocks/fake_web.py`, and the test runners refuse to start when a case could still reach a real
web service.
