# Zero Bot's tests

What each test is and where it lives. How to run them (`tests/run.py`, its profiles and groups), the release
procedure and the rule that no test uses a live web service are in `AGENTS.md` section 6. Start with
`tests/run.py --list`: every group, what it needs and the profiles.

| Where | What |
|---|---|
| `run.py` | the runner: groups, profiles, the path map from changed files to groups, the release |
| `netguard.py` | the network boundary of every test process (below) |
| `art_check.py` | the art's pictures, `assets/art/` (below) |
| `lib/` | code the folders share: `records.py` reads the cli build's account of a run as turns (its records file, or its printed output), `music.py` makes the stand-in music library, `answered.py` reads a smart-home driver's error as the app does |
| `unit/` | offline unit tests in C++, built and run by `unit/run_unit.sh`, with the schema snapshots in `unit/snapshots/` |
| `sim/` | offline end-to-end tests against simulated devices and services, and the screenshot check (`sim/screens/`) |
| `agent/` | the live sets (a real AI service with simulated tools) and their tooling: the generated suite (`agent/suite/`), the scorer's own test, the gate and the reports |
| `tools/` | real services, no AI: `web_contract.py`; and each search service's documented contract, `search_contract.py` with `contracts/` |
| `mocks/` | simulated devices, chat services, the stand-in web and the fixtures, shared by all |

Python test scripts and mocks use the standard library only. A script finds `netguard.py`, `lib/` and `mocks/` in
`tests/`, one level up from its own folder, and the builds in `build/` at the repository's root. A new test goes in
the folder for its kind, with a line in the group table at the top of `run.py`, a rule in its path map for the files
it covers (AGENTS.md section 6), and a line here.

## netguard.py: the network boundary

Every test process that runs the app gets `child_env` (no key it does not need, the inherited proxy settings
dropped, every proxy variable at a local trap that records and refuses, only 127.0.0.1, localhost and a live run's
AI service exempt); mocks get `mock_env` (a PATH and nothing else; the standalone device tests call
`netguard.sanitize()` first); a live case whose app sends anything to the trap is unscorable; every entry point that
runs the cli refuses a build without the experiments and the network pin (`require_experiments`, caps `web_all` and
`net`); a case may set only `CASE_ENV`; every app run has `ZB_TEST_NETWORK=1`. Its own test is
`netguard.py --self-test` (the runner group).

**Inside the app** (experiment builds, `ZB_EXP_NET`, which `child_env` always sets): HTTP goes only to a numeric
loopback address (127.0.0.0/8 or ::1, checked as an address; no name, not even localhost), and in a live run to
exactly the AI service's scheme, host and port (read by libcurl's own URL parser), with no redirect followed
(`http::send`); network identification never looks at the real network, so no test sends a packet to the router
(`discovery::current_network`). The proxy exemption for the AI host is only a fallback: the pin is checked on every
request, so another port, a subdomain or a redirect is refused before it leaves. `sim/tools_cli.py` (`no_real_web`,
`web_wraps`) proves it: a case run by the live sets' runner itself against a scripted model that calls every web
tool makes no request outside 127.x, and every `fetch_json` address goes through `experiment::web()`.

## art_check.py: the art's pictures

`art_check.py` (group `art`) reads every picture under `assets/art/<folder>/` (a scene's, or a music family's),
standard library only: each an 8-bit indexed PNG holding only IHDR, PLTE, tRNS, IDAT and IEND (no text, time, colour
profile or other metadata), its checksums right, index 0 its one clear entry, at most 24 colours each exact in RGB565,
no pixel outside its palette; only PNGs, named in small letters, digits and dashes (`<part>[-<variant>]-<lighting>`:
the city's weather is a variant); each folder's layers 160x85, a sky and a land for dusk and for night (of each
variant), the land the same pixels in both (two palettes), and so every other part drawn in both but the sky and what
each lighting has of its own (`lights`, `twinkle`, the `roof` the rain splashes on). `--self-test` runs it against
pictures made wrong on purpose.

## lib/: shared code

- `records.py`: the cli build's records file (`ZB_EVAL_RECORDS`; `turns_from_records`, which checks the stream as it
  reads it) and, for older builds and saved runs, its printed output (`parse_turn`, `turns_from_output`), read as
  turns. The live sets' scorer (`agent/agent_eval.py`) and the loop's offline test (`sim/agent_loop_test.py`) use it.
- `music.py`: the stand-in music library (`MUSIC_LIBRARY`: tags, no sound) both live sets and
  `sim/agent_loop_test.py` play from.
- `search_services.py`: the web search services built into the app, read from its registry
  (`src/agent/search/providers/registry.cpp`) and each one's provider file, so `sim/tools_cli.py`'s search checks and
  `tools/search_contract.py` go through every service the app has.
- `answered.py`: who answered at a smart-home device's address, as the app reads a driver's error (`who_answered`,
  `looked_for`): the app looks for the device at a new address only when nobody, or another device, answered there
  (ZB-108). Its words are read from `home::who_answered` in `src/smarthome/control.cpp` itself, so they cannot drift.
  The drivers' end-to-end scripts (`sim/{wiz,kasa,shelly,homekit,firetv}_e2e.py`) check their errors with it, and
  `searches` counts the searches the app noted under `ZB_EXP_SCAN` (`sim/shelly_e2e.py`, `sim/tapo_e2e.py`).

## unit/: offline unit tests

`unit/run_unit.sh` (g++, nothing else) builds and runs:

- `smarthome_test.cpp`: store and migration, names and rooms, schema snapshots in `unit/snapshots/`, the safety
  questions (put by the app, one at a time, the rest held back and dropped by a no, not again after a no, not put
  once a spoken answer is cut short; a plain yes in its words, in Chinese, Japanese or Korean too, never one with a
  question mark), rate limits, locking, pairing, the Tapo driver's refusals, colours, discovery from sample packets through
  `discovery::devices_from`; devices are a fake driver.
- `firetv_test.cpp`, `homekit_test.cpp`, `kasa_test.cpp`, `wiz_test.cpp` and `shelly_test.cpp`: each driver's known
  and hostile answers; Fire TV's test certificates are in `mocks/firetv/`; WiZ's hostile answers come from a UDP peer
  on 127.0.0.1.
- `hue_test.cpp`: the Hue driver's known answers: certificate pins, colours, resource shapes, refusals kept in the
  secrets; its test certificates are in `mocks/hue/certs/`.
- `support_test.cpp`: the helpers the drivers share (`drivers/support`): the JSON depth check and guarded parse, UTF-8
  repair and decoding, MAC digits, hex, SHA-256/512 and HMAC against FIPS 180-2 and RFC 4231, the PEM certificate read
  and its SHA-256 pin, the RAII socket.
- `http_test.cpp`: the request options for devices, reply headers kept by name (a search service's allowance left),
  what `send_retrying` sends again (an answer cut short keeps its status: a 401 is not resent), and the connections
  each thread keeps (reused for its next request, never used by another thread; the peer numbers them), against a
  local peer, `http_peer.py`.
- `timers_test.cpp`: the timer tool, storage, the countdown, the alarm, its player against a stand-in `pw-cat`, and
  reminders coming due on the alarm's banner (Done, Snooze, an alarm that rings, a repeat moving on, one late and one
  missed, as calendar alerts are, a repeat keeping its clock time when the zone changes, the hour the clocks go back
  over); a timer started, extended or restarted while text from outside is in view marked, and read back from every
  result and error that names it (`timers::ToolEnv`); what goes off carrying its mark, a snoozed reminder keeping it, and
  the notes the model is told of it (`timers::context_note`); it
  keeps everything it writes in a temporary folder of its own, so running it by hand is safe too.
- `key_guide_test.cpp`: what each key does on the chat screen, and that the key guide says so.
- `screen_idle_test.cpp`: when the screen dims and goes off, what keeps it lit and what wakes it; when a scene of the
  art comes in front of the chat (5 s unused, never over the menu, a text field or the alarm banner), that it keeps
  the screen on, dimmed, and the Dynamic art setting's choices.
- `dusk_test.cpp`: the scenes' dusk and night (`core/dusk.h`): sunrise and sunset against an almanac's times
  (timeanddate.com: Southampton in winter, summer and either side of the clocks going forward, Sydney in summer and
  winter, Tromso in March) within 2.5 minutes, the midnight sun and the polar night, the night's edges and the blend,
  no jump anywhere minute by minute (the poles, the date line, the polar night beginning), fixed hours by the clock
  either side of the clocks changing, the zone tables' coordinates (a table's lines, the system's own, zones with
  none), where the sun is reckoned for from the settings, and the home city's place saved and forgotten when the city
  or country changes.
- `art_test.cpp`: the art engine without its view (`src/ui/art/`): the canvas (pictures in order, clear pixels, the
  edges, the areas it returns: every change in one, none bigger than its changes, at most 16), the 2x copy for the
  screen, PNG decoding (the repository's pictures; broken, cut-short and other kinds of PNG refused), every scene for
  80 s (every scene's loop; with a box breath, `core/breath`) through a model of the panel (an update every 50 ms at
  most, whole 4 KiB pages, only the rows the scene is shown in: the chat's stage, or the whole screen for those in
  `kFullScreen`, the breathing scene) against its budget in `kBudgetKBps` (a tripwire: raise it knowingly; a scene
  without one fails), the radio's 16 frames and the breathing scene's 64 (each at the size its animation took from the
  breath) at dusk and at night against the hashes of the finished animations' frames (pixel for pixel, the loop
  included; a breath past full is full, one that is not a number empty), every other scene's whole loop (the city's
  640 frames, clear and in the rain; each music scene's 64) against one hash of its animation's frames (pixel for
  pixel, the loop closing, the areas returned covering every change), dusk turning into night (the land's colours
  mixed part by part, pictures that differ never mixed, every scene starting anywhere on the way), the registry, and
  which scene plays for what (`pick.h`: all 148 ID3v1 genres in their families, the free text's rules in their order
  and the default, a station's calm tags in any case, and the city's weather: rain about one time in three, never
  changed while the city plays, kept from one time to the next until it has played 30 minutes in all).
- `radio_test.cpp`: the station file, names, nicknames and tags (a station by tag, focus mode as the tool describes
  it), the tool absent without stations, the check of a stream
  against `radio_peer.py`, the player's live mode against a stand-in `ffplay`.
- `tools_test.cpp`: the calculator, dates and zones that do not exist, helper programs: cancelling, time limits, no
  inherited descriptors; the card and ID numbers no search or memory carries (`tools::sensitive_number`: cards by an
  issuer's prefix and length and Luhn, IBANs by mod 97, UK National Insurance and US Social Security numbers, in any
  script's digits) beside the phone, order and IMEI numbers, years, dates, ISBNs, prices and postcodes that must pass;
  the hidden characters `tools::clean_text` takes out and what ordinary text needs, kept (emoji, flags, Persian); the
  user's yes to a memory saved, replaced or forgotten after text from outside, through the memory tools themselves
  (`agent/consent.h`: read back by the app, a replacement with what it replaces, a plain yes in the next message, in
  Chinese, Japanese or Korean too, two memories asked about one at a time, not asked again after a no), and memory
  questions kept apart from smart-home ones; the list tool (`tools/list.cpp`): which list what the user called it
  means (the shopping list when none is named, "groceries" and "to do list" as the lists there from the start, a list
  of their own by any of its words, two that fit refused), which item ("milk" before "Oat milk", singular or plural,
  never by first letters: "pea" is not "Peanut butter", two that fit neither; with no list named only the item itself,
  a note that only holds the word asked about), what is on a list already, a list made new and a clear by part of a
  name said in the result, the sizes (a call of more items than a list holds refused before matching) and what a result
  reads out, hidden characters and card numbers, and an item added, or a list made, after text from outside marked and,
  read back (shown, taken off, its name in an error), making that text from outside again, as a request of a cleared
  conversation counts; calendar events, reminders and timers through their tools (calendar_add, calendar_update,
  calendar_list, reminder, timer): made or changed after text from outside, marked, and read back (a whole range, a
  search that finds one, a reminder's or a timer's list) making it text from outside again, a search that finds only an
  unmarked event not, a timer's label cleaned; the result cards (`agent/card.h`): a request's cards
  joined by group, rows in order and one with the same key replaced where it stood, the arrangement by the number of
  rows (one, a table up to 4, two to a line from 5, columns for 2 to 7 days) and the cap of 8 with the rest counted,
  and that a call that fails, in words, as JSON or by throwing, leaves the cards as they were (`tools::run`, linked
  with a stand-in registry).
- `core_test.cpp`: what every thread shares: one file saved by two threads, the settings read and changed on several
  threads (and their list of web search services: an older file's key, a newer version's entry kept whole, one entry
  per kind, `ZB_SEARCH_KEY` the Tavily entry's key wherever it stands, every key a secret), all-day alerts when the clocks change, the store read at once while a slow
  write of its file is under way (fsync wrapped), the lists' store (items added, taken off by their text and cleared,
  `lists.json` read back at 0600, a hand-edited one, its write outside the lock), the mark of text from outside on
  events, reminders and timers (in their files only where set, through a restart and every change, a Settings edit from
  an older copy included), the main loop's sleep and what wakes it (`uiq::wait`); what an older version left behind; and the
  shared helpers: failure shape, battery, Wi-Fi list (nmcli's escaped colons and backslashes), default route, monotonic count, start of a day; numeric dates
  spelt out for the model (`util::spell_numeric_dates`) and dates typed in the calendar editor (`util::parse_typed`),
  in both date orders; when a calendar event comes round again (`next_occurrence`); the breathing exercise's timing
  (`core/breath.h`).
- `speaker_test.cpp`: the speaker written on one thread and stopped or killed on another: nothing reaches a file
  opened after `stop()`, a stuck write is freed, stops never wait for the writer, the next answer's player gets only
  its own sound.
- `mic_route_test.cpp`: the built-in microphone with a plug in the jack, against a stand-in `amixer`.
- `music_test.cpp`: the music queue under the holds, against a stand-in `ffplay` (a queue asked for during a request
  waits for the spoken reply; the microphone, a question and its answer and the user's pause suspend the player; "next"
  while paused waits; "previous"; stop); then the player's MP3 path against a stand-in `pacat` (without ffmpeg or
  libmpg123 that part says so and passes).
- `models_test.cpp`: the two model-choosing rules of `ui/models.h`.
- `llm_stream_test.cpp`: the event stream's lines, the thinking-marker filter and tool calls put together from their
  pieces.
- `search_test.cpp`: web search's layer (`src/agent/search/`) against stand-in services registered in place of those
  built in (`search::register_provider` after `search::testing::clear_providers`, as `smarthome_test.cpp` does with a
  fake driver; no service built in is ever asked, and every proxy variable points at a closed local port): the built-in
  registry, what each reply means (`outcome_of`), when search counts as set up, what the model reads of an answer
  (the summary, four results, each part capped, the title cleaned, only a web page's address as the source; a text
  past 500 bytes read from its start and the sentence holding most of the query's words and what follows it, when that
  lies past them and fits, words matched by their stems and parted by typographic punctuation, only the first 16 kB
  looked at, and as before on a tie or no match, cut between characters), and the
  failover, on a clock of the test's own: the user's order, 5 s for the first of several and 8 s in all, every failure
  moving on, a refused key never sent again (nor by a later run, until typed again), a spent allowance passed over
  until it comes back, a rest after two failures in a row, nothing found tried once elsewhere, ESC, and one ERROR
  sentence when none answered; the allowance file (`usage.cpp`, on a wall clock of the test's own too): searches
  counted per service and per day, a service's figure kept with its time, no key and no query in the file (mode 0600),
  read back by a later run, another key counted afresh, the month and day rolling over, nothing rolling while the
  clock reads 1970, a spent allowance passed over after a restart (and while the clock is not set), the daily cap; the
  cache (the same query in other capitals and spacing asks no service and counts nothing, ten minutes, 32 answers,
  failures and empty answers not kept, emptied when the services set up change); what the settings page says of each
  service (`describe`); and asking a service what is left (`ask_allowance`: once a minute, the figure kept, nothing left
  marking it spent, a 401 marking the key refused, an error in the app's own words). And the review's fixes: what is
  sent for real (`search::send`, through a stand-in that sends to a local `Peer` of the test's own: a redirect not
  followed, so the key goes nowhere else; a 401 whose body is cut short or stalls read as a refusal and not sent again;
  an answer of 32 MB cut off, one of 400 kB read whole), a key a service echoes taken out of what the model reads and
  the cache keeps, results that say nothing making an answer that found nothing, the settings changed while another
  service was asked (a key refused, switched off, changed or removed, an allowance found spent: not sent; one kind
  twice; a refusal of a key typed again meanwhile marking nothing), a lookup's late answer not undoing a newer spent
  mark, a spent allowance learnt before the clock was set kept by a later run, the time left read from one reading of
  the clock, the counts when the clock steps back (kept; followed when it is put right after running far ahead), a
  search cancelled before anything was sent not counted, and the cache emptied by any change to the services, even
  one taken back, and a refusal; and each service asked noted in the activity log (`test_measured`: its kind,
  outcome, status and time, the cache's answer too, neither the query nor the answer's words). `run_unit.sh` builds
  every service in `src/agent/search/providers/` by glob, as it does the drivers.
- `activity_test.cpp`: saved conversations: what a save holds, keys blanked out, size limits, modes, pruning, nothing
  written unless asked (diagnostic, temporary).
- `firetv_cli.cpp`, `homekit_cli.cpp`, `hue_cli.cpp`, `kasa_cli.cpp`, `wiz_cli.cpp`, `shelly_cli.cpp`: not tests, the
  small programs the drivers' end-to-end tests in `sim/` drive (`build/unit/<family>_cli`).

Then, if `build/cli/zero_bot` is built, it runs the timer and radio tools through it (`--tool`), checks
`--prompt`/`--schema` say nothing of radio without stations, and runs `sim/tools_cli.py` and `sim/agent_loop_test.py`.
`ZB_UPDATE_SNAPSHOTS=1` rewrites the snapshots: read the diff before committing it. `ZB_BUILD_WRAPPER=cmd` runs each
compile through `cmd`. `ZB_UNIT_BUILD_ONLY=1` builds the programs and stops; `ZB_UNIT_SKIP_SCRIPTS=1` leaves out
`tools_cli.py` and `agent_loop_test.py` (the runner's own groups).

## sim/: offline end to end, against simulated devices and services

**The device families.** Each runs against its simulated device in `mocks/`, on ports the system picks, and checks
from the device's side:

- `tapo_e2e.py` runs `build/cli/zero_bot` against two simulated plugs (`mocks/mock_tapo.py`, a TPAP P110 and a KLAP
  P304M), and a plain web server given their addresses.
- `firetv_e2e.py` runs `build/unit/firetv_cli` (built by `unit/run_unit.sh`) against `mocks/firetv/mock_firetv.py`:
  pairing, waking, refusals and hostile answers, checked from the simulated TV's side. It takes a few minutes (it waits
  out real wake-up times).
- `homekit_e2e.py` does the same for `build/unit/homekit_cli` against a simulated HomeKit bridge
  (`mocks/homekit/mock_homekit.py`): pairing, refused codes, bridged accessories switched off, changed databases,
  Unpair.
- `hue_e2e.py` runs `build/unit/hue_cli` against a simulated Hue Bridge (`mocks/hue/mock_hue.py`): link-button
  pairing, the pinned key, rooms as one call, refusals kept across runs, hostile answers; then the `cli` build against
  it on `ZB_TEST_NETWORK` (about two minutes; `HUE_E2E_ONLY=test_groups,...` runs some groups).
- `kasa_e2e.py` runs `build/unit/kasa_cli` against `mocks/kasa/mock_kasa.py` (plugs, a strip, a dimmer, bulbs, a
  camera and a plug moved to the newer login): discovery answers, every kind of change, meters, hostile answers; then,
  when it is built, `build/cli/zero_bot` on `ZB_TEST_NETWORK` against the same devices. Checked from the devices' side.
- `wiz_e2e.py` runs `build/unit/wiz_cli` (built by `unit/run_unit.sh`) and the `cli` build against
  `mocks/wiz/mock_wiz.py` (eleven models, lost datagrams, firmware that signs): exact setPilot params, resends,
  deadlines, and a refused signing key sent once only, all checked from the simulated device's side. About 15 s.
- `shelly_e2e.py` (about 15 s) drives `build/unit/shelly_cli` against `mocks/shelly/mock_shelly.py`, which plays Gen1
  and Gen2+ models with and without a password (its digest code reproduces RFC 7616's examples), then runs
  `build/cli/zero_bot --tool smart_home` against a saved home of simulated Shellies when that is built: passwords asked
  for, refused and never resent, covers, lights, refused models, another device at the saved address, hostile answers,
  and that no setup or calibration call is ever sent.

**The request loop, scripted.** `home_chat_e2e.py` runs `build/cli/zero_bot --chat` against `mocks/mock_chat.py` (a
chat-completions service that answers from a script, photo questions included) and simulated plugs and strips, with
`ZB_FAKE_CAMERA` for a photo of a sign that tries to switch them, and checks from the devices' side that a change
needing a yes waits for one, which the app asks for itself. `selfheal_chat_e2e.py` does the same for failures: a model that sends a call cut short, a
number as a word or a misspelt tool, repeats a failed change, says "done" after a failure or replies with nothing, and a
service that answers 503, is overloaded or is lost after tools ran (the script can answer with an HTTP status, an error
inside the stream, raw arguments or several calls; a pretend plug can refuse to switch, `{"refuse_set": true}`). Use the
scripted service for any change to the loop that a live model cannot be trusted to test.

**The loop without a live service.** `agent_loop_test.py` (run by `unit/run_unit.sh` when the `cli` build exists;
about 15 s; `--only NAME`, `-v` prints every run) drives `--ask`/`--chat` against `mocks/fake_model.py`, whose rules
match the newest user message, tool results, the results since the user spoke, whether tools are offered and the
reasoning field, and whose replies can be split, delayed, failed (any HTTP status, an error in the stream) or carry
several calls; its speech and transcription services can be made to fail too. It checks what the app printed and what
it sent: the held draft and second look, the claim guards (a table of phrasings that must and must not trip them),
`say` confirmations (a list's too, and not when something was on it already or the list is new), tool errors, steering, talk-over, the round budget and its apology, the result cards a request
shows once it is answered (`[card]` lines; the weather's against the stand-in web: one after the answer, none after
`--cancel-at-answer`'s ESC, one for each request of a follow-up, only those after a correction, none when it ran out
of rounds), retries and service errors
(and what a spoken request that comes to nothing hears), a slow tool's holding sentence (said once in a spoken request
with a web search or a photo, as the call starts (a slow search's too), on the answer's stream; never shown or sent to
the model; none for a typed one, a quick tool, after the model's own words, with the microphone open or after ESC),
think markers, spelt-out dates, history trimming, smart-home
questions (the app's own, with no second model call or after the model's reply and not twice, spoken in a spoken
request, kept after two empty replies, one at a time, those held back dropped by a no with a note to the model, not
again after a no), a byte-identical system prompt (also when web search's allowance runs out mid-conversation, against the
stand-in web's `tavily_spent`: the tools unchanged too), a memory saved, replaced or forgotten after a photo or a web
page (it waits for the user's plain yes to the app's question that reads it back, a replacement with the memory it
replaces, two of them one at a time; other words after the yes are asked about again; a "no" holds) and one with
nothing from outside
(saved at once), a reminder set from a photo's sign that goes off after a new conversation (`/due`: the smart-home change
its note leads to waits for the user's yes; set with nothing from outside, beside a timer whose alarm's note rides along
too, it goes ahead), the device's status with a stand-in `nmcli` (on a network the user has not set up for the smart
home the Wi-Fi name makes a memory asked for next wait for a yes; on the user's own, saved with a home, it does not), a
new conversation or ESC while a slow web search runs (nothing of the old request in the new
conversation, what was typed meanwhile answered on its own), and the first request's size (a tripwire at 34,000 bytes, raised from 32,000 for the list tool, for a plain
set-up, with every tool offered: web search, ten radio stations, a home, and with every tool and a full memory of 2,000 bytes; raise it knowingly). With no `ZB_EXP_*` variable
set nothing sent or done changes (checked here). Add a scenario here with any change to `agent.cpp` or `llm.cpp`.

**The tools.** `tools_cli.py` runs the offline tools through the `cli` build, with good, wrong and hostile arguments,
each in a fresh state folder (memory_save among them: its hidden characters taken out and emoji, flags and Persian kept,
one saved before the cleaning found again, card and ID numbers refused by kind, and the 2,000 bytes of all memories,
past which only a save that grows them waits; the list tool: lists by the names users give them, items taken off, a
list cleared, a list made new said so, the runner's checks of a list of text (one sent as its JSON text taken as that
list), hidden characters, card numbers (a new list's name too; a remove holding one not told to add anything) and
sizes refused with nothing kept, a delete's say with the list's own claim words left alone, and a damaged
`lists.json` mended by the next change; a timer's label with characters that show as nothing; the device's status with
a stand-in `nmcli` whose network name is hostile: cleaned, capped at 32 bytes, apart from the signal); it also checks
the radio stations' tags as the radio tool's schema gives them and a
station played by its tag (`station_tags`), the hardware guard (`ZB_EXP_NO_HARDWARE`), the stand-in web's proxy and
redirect rules, when web search is set up by the settings' list of services and searches with which key
(`search_services`: an older file's `search_key`, `ZB_SEARCH_KEY` as the Tavily entry's key, an entry switched off,
without a key or of a kind a newer version wrote), that every search service built in (`search_shapes`, which reads
`src/agent/search/providers/registry.cpp`) has its shape in the stand-in web, is asked there with the stand-in's key and
gives the model the same facts as the others, as plain text, and that a refused key and a hostile answer
(`search_hostile`) come back as an ERROR or capped and cleaned, that a long result's fact past its first 500 bytes
reaches the model in the result's text from every service (`search_stretch`, on `search_long`), the failover between
the services against the stand-in's fixtures (`search_failover`: the order asked, a second service only after the
first failed or found nothing, the
answer that worked or one ERROR, a refused key not sent again by a later run, a spent allowance or one that said
nothing is left passed over and two failures in a row resting a service within a run, 5 s for a slow first service
and 8 for one alone, and a query holding a card or ID number refused before any service is asked), each service asked
noted in the experiments' trace and the activity log (`search_measured`: kind, outcome, status, time and whether the
cache answered, in its own request in a conversation; no words of the query or the answer), the allowance file (`search_allowance`: searches and Brave's figure counted in
`search_usage.json` with no key or query in it, a spent allowance passed over by a later run, the daily cap stopping
a search before any service is asked, and `--search-status` asking Tavily's `GET /usage` at a stand-in of its own,
`Answering`, since `fake_web.py`'s bytes are hashed into every live case: once, with the key and nothing else, its
figure kept, a 401 marking the key refused and nothing sent after it), what the services built in make of answers no
fixture holds (`search_answers`, at `Answering` too: 32 MB cut off and no answer, 400 kB read whole, a description of
'&' read in time that does not grow as its square, results that say nothing passed over, a long hostile text read from
the stretch that answers and capped as any other, the wrong shape no answer, Brave's rate-limit figures taken only as
whole numbers in windows matching its limit header and only the month's at 0 a spent allowance, Brave's key refused
only by a 422 with its code or a 401, a 429 for a spent month sent once and one
for too many at once sent twice, and a `GET /usage` error shown in the app's words, none of the answer's), the home
city's place for the scenes' dusk and night (`home_place`, through `--dusk`: found at the stand-in's place service with
the country choosing among the places listed, kept with its zone and not asked for again, a zone set elsewhere taking
over; a city the service does not know, a service that cannot be reached and a place off the globe leaving it unknown;
at `Answering`, the request carrying the city's name and nothing else), that the cards the weather and share-price
tools add for the screen hold their result's own figures, rounded as the screen shows them (`cards_match`: the weather
now and each day of 1, 3 and 7 against the result's words, a gap in the forecast a dash, a share's price, change and
range in dollars, pence and whole points), with the result alone on standard output and a call that fails adding none,
and that a live case reaches no real web service (`no_real_web`, which imports the live sets' runner, `agent/agent_eval.py`, to
run one).

**The package.** `packaging_test.py` (group `packaging`) runs `scripts/package-deb.sh` with a stand-in binary in a
temporary copy of what it reads, reads the package back with its own ar and tar reader (files, owners, modes, control
fields, maintainer scripts), checks the wake picture (320x150, 8-bit RGB, no chunk but IHDR, IDAT and IEND) and runs
`packaging/preinst` and `postrm` for every action dpkg can pass them (an upgrade from 0.2.0 and 0.4.8, without the
picture, among them) against a stand-in `dpkg-divert` that keeps each diversion with its owner and renames the files
as dpkg 1.22's does (refusing another package's diversion, or a rename over a file already there), and a stand-in
`dpkg --compare-versions`; each case is checked by the calls made and the state left. What dpkg itself then does with
the diversion is not tested here (this PC has no dpkg).

**The screens** (`sim/screens/`). `build/sim/zero_bot --shots out/` renders every screen to PNG: look at them. Every
UI change should be checked this way before it goes to the device. The script (`src/ui/shots.cpp`:
`App::render_shots` calls one function per group of screens) walks the menus by row label (`Shots::menu_to`, which
presses Up or Down as a user would), so a new settings row changes only the screens that show its page; renaming a row
the script walks to fails the run until the script is given the new label. It also checks what needs the real screen
code (a key on a dark screen only wakes it, labels fit, the status bar redraws only what changed, the two
model-choosing rules of `ui/models.h`, where a lookup of the models sends its key, at a stand-in service on 127.0.0.1,
when the service is asked for its models, that a key a web search service refused shows on the AI service page and
that Left and Right move a service in the order, that the Web search pages follow a search made while they are open,
that every key, password and code is typed hidden (bullets, `--keydump` quiet meanwhile, the field emptied when it
closes) while an e-mail or user name is not, that input waiting for the phone goes with a cancelled request, the art's
rules end to end (every scene at dusk and at night with its title, the city in the rain and a quarter of the way to
night, a title with its artist only when both fit: `snap_scenes`; the radio's scene in front after 5 s unused, dissolving in and out in 50 ms steps, nothing composed
while it is away, the screen kept on dimmed, never over the menu, under the alarm banner, as Dynamic art is set:
`art_rules_ok`), the breathing screen's (its scene while Dynamic art allows it, a frame due within 250 ms, the counter
the moment the setting goes off and the scene when it comes back, under the alarm banner, nothing due once it ends:
`breathing_rules_ok`), the result cards (`shots_cards`: each arrangement after its answer, every word on a card whole,
inside it and clear of the others, only names and lines of words cut with dots, and the next request moving the card up:
`card_fits`), and how long the main loop sleeps: `shots_idle`). `sim/screens/shots_compare.py` renders them into a temporary folder and
compares each with `sim/screens/golden/` (small tolerance; differences drawn to `build/shots-diff/`), with the wall
clock pinned (`sim/screens/fixclock.c`, built with `cc` and preloaded) and stand-ins on `PATH` for the audio, volume
and network helpers, so it plays no sound and changes nothing on the PC (plain `--shots` plays a chime and sets the
system volume).
After an intended change, `ZB_UPDATE_SHOTS=1 tests/sim/screens/shots_compare.py` and look at every changed image before
committing. The images depend on the installed fonts: refresh them on a new machine first.
`sim/screens/golden/masks.json` hides the strip where the now-playing title scrolls with real time.

## agent/: the live sets, a real AI service with simulated tools

**The scored set.** `agent_eval.py` runs spoken-style requests through the `cli` build against a live service and
checks tool calls, arguments and answers. It needs `ZB_API_BASE`, `ZB_API_KEY` (no search key), and model names in
`ZB_EVAL_LLM_MODEL` etc. Use `--only`, `--repeat N` (models are not deterministic: repeat a changed case 5 to 8 times)
and `--fast 0|1`. Expect one or two flaky cases; compare against a run of the previous code before blaming a change.
Cases run with `ZB_DRY_RUN`, except those that must reach a device (`env=LIVE`: a paired Fire TV on 127.0.0.1 that does
not answer, `TV_SILENT_HOME` and `TV_CLOSED_HOME`, for what is said after a network error); those get stand-ins that do
nothing for the programs that would change the PC (volume, sound, camera, network). What earns a pass: a change counts
only when its call worked (no `ERROR`, not waiting for a yes) and the saved state shows it, and a compound request is
checked part by part (`must`: the change worked; `tried`: only attempted, for routing and failure cases).

The evidence is not read from what the answer prints: the `cli` build writes a records file named by
`ZB_EVAL_RECORDS` (one JSON object per line: turn start and end with times, the answer, every tool call whole, the
saved state after each turn, errors, `/new`, the end of the run), from the turn's own events, so a trimmed history
hides nothing and an answer that quotes a record changes nothing. The parser (`lib/records.py`) checks the records as it
reads; anything missing, out of order or unreadable makes the run **unscorable**, which is counted apart and never a
pass. Saved runs from before fall back on the readable lines. Every result carries `case_hash`, `scorer`, `trace`,
`set` and `outcome`, which the gate uses to compare like with like. `--validate` (here and in `agent_suite.py`)
compiles every case offline. Both sets run each case with the stand-in music library (`lib/music.py`), a fixture
camera photo (`mocks/camera/sign.jpg`) and a temporary home.

A check looks at the last turn, at the one `on_turn` names, at `every_turn` (a later turn cannot hide an earlier
mistake), or at the whole conversation (`chk_moved_item`: one saved, then exactly one at the new time). Numbers keep
their sign and times their am or pm. A run that times out counts once, in the turn it stopped in; later turns are "not
started", and the summary gives the completion rate and the time to the first sentence (with `--trace`) beside the
time to the first text.

**The stand-in web.** Every case's web reads (search, forecasts, place names, exchange rates, stock prices) go to the
stand-in web (`mocks/fake_web.py` and its data in `mocks/web/`, through the `cli` build's `ZB_EXP_WEB`, honoured only
for an `http://127.x` address and compiled out of the device build); `web(fixture)` in a case's env picks a fixture
other than `default`: forecasts (`rain59`, `rain60`, `rainmissing`), event times (`events`: one published, one not
announced) and the edges (`search_empty`, `search_error`, `search_irrelevant`, `search_conflict`, `search_stale`,
`search_long`, `weather_error`, `weather_partial`, `rates_missing`, each with a scored case of its own). Search is
answered in the shape of every search service the app knows (`SEARCH_SHAPES`: Tavily, then Brave, each at its own
address, taking only the stand-in's key in its own way, each with its own refusal, spent allowance, rate limit, outage
and hostile reply), all made from the same rules, so the same facts come back whichever service is asked; the fixtures
for the failover between them put one service on a bad day while the others answer as usual (`tavily_down`,
`tavily_spent`, `tavily_slow`, `tavily_empty`, `brave_key_refused`, `brave_left_0`, `brave_spent`, `brave_busy`;
`all_down` fails every one; `search_hostile` sends each one's hostile reply), and are used offline only
(`sim/tools_cli.py`): the live sets search with one service, Tavily, unless `--search-kind KIND` (both runners and
`run.py`) names another for a shape trial (ZB-102): that service alone is then set up, in the settings' list with the
stand-in's key (`ZB_SEARCH_KEY` is only ever Tavily's), and each result records which it was (`search`). The gate leaves
out a case whose runs on one side used two services, says when the sides used different ones, and measures a release
with Tavily alone (`run.py` refuses the option there, and on the held-out run). **Variety, not
volume:** every answer is drawn from a seed (values, wording, number of results, an unrelated result mixed in;
forecasts made up for the place and season; rates and prices moved a few per cent), the same for the same seed and
request, so checks work the right answer out from what was served, never from a number written into the case:
`chk_served(rule, slots, how)` (suite kind `served`) reads what each search of the conversation served
(`annotate_served`: the rule its query matched and that rule's facts for the run's seed and date) and requires that
evidence: no search, a failed one or one for another subject fails, one about the subject that the stand-in matched to
another rule is a fixture fault (unscorable). It scores meaning, not mention: the winner not as the side that lost, a
score with its result the right way round, a date for "when", and no other value the slot can take said beside the
served one (unless set aside in its own clause: "London, not New York"). Only what the model saw counts
(`annotate_served` keeps a fact when the response shows it: an empty result credits nothing, and "the search did not
say" is right then), and evidence ends at "/new". `chk_weather_served` (added to every case that must call the
weather) fails any temperature, both ends of a range, that the forecast did not serve for the day it is said of (the
day named in its clause, else the last one named, else the day asked about; a rain chance is no temperature; °F is
converted); the currency checks require the answer to give the converted amount (rounded as speech rounds it) or the
rate, in the right currency (its name, code or sign by the number). A web read that failed never counts as a `must`
call (an expected failure uses `tried`). Search answers live in `mocks/web/search.json` (a rule per question: `match`,
`slots` with `held_out` values, answer and result wordings); add a rule with any case that searches something new.

**Seeds.** Day-to-day runs use one fixed seed (`EVERYDAY_SEED`, or `ZB_EVAL_SEED`/`--web-seed`), so a variant and its
baseline see the same world; the seed is part of every case's `fixtures` and `case_hash` and is recorded in each result
(`web_seed`), so results of different seeds are never paired. Seeds from 1000 up are held out: they draw only held-out
values and wordings (every slot has its own, disjoint from the everyday ones; `fake_web.pool_problems` checks; nothing
falls back), and the search cases ask their held-out question forms (`held_out_turns`); the runners take one only with
`--held-out` in the release's held-out run (`HELD_OUT_SEED`). The stand-in's clock is frozen per run (`--date`,
recorded as `web_date` in each turn and result) and no served value depends on the date (forecasts for a fixed season,
by days from today), so runs on other days see the same answers with their dates moved and stay paired; the date is
therefore not hashed, except for the few cases whose answers do move with it (`date_workload`: a weather request for a
weekday or the weekend, by how many days ahead it is; the launch case of the events fixture, by its time in London
across daylight saving; a search rule that counts days from today, such as the Bulls' next game, by the weekdays they
fall on), which pair only with a run on a day like it. The camera picture hashed is the one the cases get
(`ZB_EVAL_CAMERA` or the fixture). The fixtures are versioned (`fake_web.VERSION`, and every file of `mocks/web/` is
hashed into `case_hash`).

**What a case's hash covers.** `case_hash` is taken from the case as it is scored: its turns, its checks (a scored-set
check by its function's source and the values it closes over; a suite check by its JSON), its env, its home (a home
function by its source), radio stations, `must` and the rest, and what its fixtures hold (`fixtures_of`: the music
library, the camera picture, the stand-in web's code and data, its seed, and the simulated Fire TV's code for a case
whose home starts one). So editing a check, a home function or a file of the stand-in web changes the hash of every
case that uses it, and those cases no longer pair with a baseline until they are run again; a comment in
`mocks/fake_web.py` counts too.

**The generated request set.** `suite/generate.py` (fixed seed) writes `suite/cases.json`, about 600 requests in
categories (timer, reminder, calendar, weather, home, route, ...) with feature tags (`asr`, `lang-xx`, `uk`, `us`,
`followup`, `compound`, `notool`, `clarify`, `search`, `camera`, `untrusted`: a memory after a web page or a photo, and a
card number that must never be searched for). The `list` category (ZB-124) holds lists and notes: things to buy or do,
untimed, go on a list and never become a reminder or a memory, a note is read back when asked, in other words too
after a new conversation, and a lasting fact about the user stays a memory, never a list item (one said as "note
that ..." may go to memory or to the notes list, kept once: memory-006, the owner's call). Edit the templates, regenerate, read the diff;
`--check` says whether the file is current. `agent_suite.py` runs it with the scored set's machinery and the same
environment: `--list`, `--tags a,b+c` (`+` means both), `--skip-tags`, `--only`, `--sample N --seed S` (a few from
every category), plus `--repeat`, `--fast`, `--json`. It prints pass rates per tag and the slowest cases. Checks are
declarative (`"kind"` in the file, compiled by `KINDS` in the runner) and accept every right answer: a reminder or a
calendar event for "remind me at 7" (the event with its alert, so that it goes off), several right tools, any of the
right numbers; and they require what a case means: "remind me in 20 minutes" is a timer named for what it is for, an
alarm a reminder that rings (`at` with `alarm`), "every Tuesday" a reminder that repeats (`at` with `repeat`). A check looks at the last turn unless it
names another (`"turn"`: a number, or `"all"` for every turn; `moved` looks at the whole conversation), and checks of
changes read the saved state as the scored set's do (`timers_saved`, `events_saved`, `memory`, `memory_lacks`, `list`:
the items on a list by name, or on any list);
`long_ok` lists the turns that may answer at length, which the owner wants for analytical follow-ups (so `max_words`
is for simple factual turns only; `max_calls` caps a tool, such as searches in a row; `not_sent` holds that no call
that went out carried what the app refuses to send). The `dialogue` category holds
threads of several turns generalised from saved conversations (`suite/from_conversation.py` drafts one). Each case
gets a small stand-in music library (`MUSIC_LIBRARY`, `lib/music.py`: tags, no sound) unless `ZB_EVAL_MUSIC_DIR`
names a folder; set it empty for the empty library that runs before 2026-11-19 had (9 music cases then failed on any
model). Run a sample or the tags you touched, not the whole set, unless asked.

**The scorer's own test.** `scorer_test.py` (offline, no service) feeds deliberately wrong transcripts that must fail
and right ones that must pass, one per check, each asserting its problem text; run it after any change to a check, and
add a wrong transcript for any new kind of mistake. It also runs the live sets' runner against a stand-in app, whose
trace can carry web searches (`trace_with_searches`): each turn keeps its own request's lines, and the summary, the
reports and the held-out judge read them as before.

**The gate** (`exp_compare.py`, its `--self-test` in the runner group) compares a variant with a baseline case by
case and by tag (repeat the same cases the same number of times on both sides before pooling) and ends with a verdict
(exit status 0 passes, 1 fails, 3 inconclusive, 4 incomplete): *fails* (an interval wholly below 0, overall, for a set
or a tag; a case with 6+ runs a side that lost half its passes; a critical case, the smart-home questions, refusals
after a web page and the stale yes, that did not pass every run), *incomplete* (a set it must judge has no compared
case; in a release, results without the manifest fields, under 90% of a set compared, a critical case missing),
*inconclusive* (the overall interval's lower end below the tolerable loss, `--tolerance`, 1.5 per 100 by default, or
repeats unbalanced between the sides) or *passes*. A failure outranks the rest. Each result carries a manifest:
`case_hash` (the compiled case), `scorer` (the scorer's version) and `trace`; only cases whose three agree on both
sides are compared, the rest are counted by reason, and results without them are compared by name only (the report
says so). A record that is not valid (no list of problems, an outcome its problems contradict, a `trace` its turns
contradict) and an unscorable run never count as a pass or as a zero: a case with no scorable run on a side is left
out, and an invalid record, an unscorable run of a critical case or over 2% unscorable runs make the verdict
*incomplete*. A tag's point estimate alone is noise at these sizes. How a release uses it (the roster, the held-out
run) is in AGENTS.md section 6.

**The reports.** The runners' `--trace` puts each turn's trace into `--json`; `exp_report.py` summarises such files
(completion beside every latency figure).

## tools/: real services, no AI

`web_contract.py` (group `web-contract`, run by name before a release) makes a handful of direct requests, no model,
to the real weather, place-name, exchange-rate and stock-price services, and checks that the stand-in's shapes (keys
and types, and every field the app reads) still match theirs. It needs the internet, so it is in no profile; it never
calls the search. `--self-test` checks the comparison itself offline (the runner group).

`search_contract.py` (group `search-contract`, offline, in the quick, offline and release profiles) holds each web
search service to its public documentation, for every service in the app's registry: `contracts/<kind>.json` is a
sample of what the documentation says (the address and method, how the key travels, where the query goes and the
parameters the app sends with their documented ranges, an answer's fields with their types and an example, the
headers an answer carries, and the answers to a refused key, a spent allowance, too many at once and a fault), with
the pages it was read from and the date. It compares the stand-in's shape of the service (`SEARCH_SHAPES` in
`mocks/fake_web.py`: its answer that found something and one that did not, and its bad days) and the app's provider
(`src/agent/search/providers/<kind>.cpp`: where it sends, the key's header, the query and parameters, the fields and
headers it reads, the service's own codes) with it, and the documentation's example with its own fields. A
difference the contract lists under `known`, with why, is reported and passes (the stand-in's are fixed when it
changes anyway, since its bytes are in every case's hash); any other fails, and so does a known one that no longer
happens. Its `notes` are printed with it (what the documentation leaves open). `--spend KIND --key-file PATH` makes
exactly one real search of a fixed question, with the key from a file only its owner can read, after the kind is
typed again at the terminal, and prints the status, whether the answer's shape matches, the time and the allowance
headers, never the key or a result's words. It spends the owner's allowance, so it is his alone: `run.py` refuses
any group whose command holds `--spend` or `--key-file` (`spends`), and the script refuses without a terminal or
inside a test's network boundary. `--self-test` (the same group) checks the comparison, each kind of difference
found, and `--spend`'s refusals and report against a local peer.

## mocks/: simulated devices and services, and fixtures

Shared by the folders above. The simulated devices and services, each started on 127.0.0.1 with a port the system
picks and `netguard.mock_env()`: `mock_tapo.py` (Tapo plugs, TPAP and KLAP), `firetv/` (a Fire TV, with test
certificates), `homekit/` (a HomeKit bridge), `hue/` (a Hue Bridge, with test certificates made by `make_certs.sh`),
`kasa/`, `wiz/` and `shelly/`; `mock_chat.py` (a chat-completions service that answers from a script) and
`fake_model.py` (a richer one, with speech and transcription, for `sim/agent_loop_test.py` and `sim/tools_cli.py`);
`fake_web.py` and `web/` (the stand-in web and its data). And the fixture photo every camera request gets,
`camera/sign.jpg`.

## The app's test modes and switches

**Command-line modes** in `src/main.cpp` (work in the `cli` build): `--ask "text"`, `--ask-wav FILE.wav` (a spoken
request, transcribed by the service), `--chat` (`/wav FILE.wav` in it is a spoken request too; in a build with the
experiments only, the tests' own, `/due MINUTES` lets the timers, reminders and calendar alerts due that much later go
off as on the device (`Agent::went_off`, as `App::fired` calls it), printed as `[due] label`, their notes riding with
the next request; it is no turn of its own in the records, and `--help` names it only in such a build; elsewhere it
would take the user's own reminders from the store), `--tool NAME 'JSON'` (the
result on standard output, each card it adds for the screen on standard error), `--steer "text"` / `--steer-wav FILE.wav`
(inject input during the first tool), `--talk-over MS[+LATE][:text]` (hold the microphone open during a request; with
`--talk-at tool|answer`, from its first tool or once its answer has begun, as TAB does; with `+LATE`, the words arrive
that long after it closes, as when the app connects to the phone), `--at-tool MS:new|esc[:text]` (MS ms after the first
tool starts, or with 0 as it starts and before it runs, a new conversation as DEL twice starts one, or a cancel as
ESC, then `text` typed; new without the records), `--cancel-at-answer` (ESC once the answer has begun),
`--follow-ups "a|b|c"` (chain requests inside one run), `--stt FILE.wav`, `--tts "text" OUT.raw`, `--codec-bench FILE.wav
FILE.opus` (time the MP3 and Opus codecs on this machine), `--discover` (smart-home scan), `--home-refresh` (read saved
smart-home devices), `--search-status`
(how each web search service stands and its use, asking Tavily what is left, as its settings page's button does),
`--dusk` (where the scenes' dusk and night are reckoned for, today's sun there and the light now; a home city whose
place is not known is looked up first, as the app does), `--prompt` /
`--schema` (the system prompt and tools a request would get now), `--shots DIR` (render every screen to PNG; `sim`
build), `--keydump`, `--version`. `--help` lists them; each is one row of `kOptions` in `main.cpp`.

**Environment switches**: `ZB_DRY_RUN=1` (tools do not play music, send infrared or switch devices), `ZB_NO_AUDIO=1`
(which `--ask`, `--ask-wav` and `--chat` set unless it is set; `ZB_NO_AUDIO=0` makes them speak, and the tests then put
a stand-in `pw-cat` on `PATH`), `ZB_FAKE_CAMERA=file.jpg`, `ZB_FAST_MODE=0|1`, `ZB_DATE_ORDER=dmy|mdy`,
`ZB_TEST_NETWORK=1` (a stand-in network, id `net-58678b031ae6e411`, instead of the real one: only devices at 127.x
addresses are contacted and nothing is scanned; use it for any smart-home test on a PC, never `--discover`),
`ZB_TEST_TETHER=1` (the radio acts as on a phone's connection).

**Measurement switches** (`src/agent/experiment.h`; compiled into the `cli` build only, CMake option
`ZB_EXPERIMENTS`, which CMake refuses outside the `cli` build): `ZB_EXP_TRACE=file` appends a JSON line per model call
(purpose, timings, token counts the service reports, size sent), per request (first sentence, tools, guards, second
look) and per service a web search asks (`search`: its kind, outcome, status and time, or the cache's answer; `req`
when it was in a request); no words, keys or model ids. `ZB_EXP_CACHE_BUST=1`, `ZB_EXP_TTS_PROBE=1`. `ZB_EXP_OFF=NAME[,NAME...]|all`
switches small-model controls off (`src/agent/controls.h`: `second_look`, `decide_note`, `claim_guards`, `say`,
`weekday_check`, `cancel_claims`, `date_spelling`); an unknown name stops the run, and the trace's start line names
those off. The variants once measured against the default (`ZB_EXP_TOOLS`, shorter tool text; `ZB_EXP_DECIDE`,
deciding without the second look; `ZB_EXP_CHECK_MODEL`) were retired, none adopted: set, any of them stops the run at
start, so an old command cannot measure the default under their name. `ZB_EXP_WEB` (the stand-in web) takes only plain
decimal `http://127.a.b.c[:port][/path]` and sends to the address it read, as `local`: no proxy, no redirect followed.
**The hardware guard:** `ZB_EXP_NO_HARDWARE=1`, which the live sets' runners set for every case, makes the camera
refuse unless `ZB_FAKE_CAMERA` names a picture, and the infrared transmitter refuse, so a test run never sends a real
photo to the service or a code into the room (`sim/tools_cli.py` checks it, and the stand-in's proxy and redirect
rules). `ZB_EXP_SCAN=file`: on `ZB_TEST_NETWORK`, where nothing is scanned, the short search for a smart-home device
that may have moved is made all the same: it hears nothing, and appends a line to the file, so an end-to-end test sees
whether a command looked for a device and what its error then says (`sim/shelly_e2e.py`, `sim/tapo_e2e.py`). With no
`ZB_EXP_*` variable set nothing sent or done changes (checked in `sim/agent_loop_test.py`).
