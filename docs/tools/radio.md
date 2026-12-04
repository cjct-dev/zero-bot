# radio

Plays live internet radio from the user's own list of stations, by name, by nickname or by kind ("talk radio"), and
stops it. "Help me focus" plays the station the user tagged `focus`. The app ships no stations: until the user has
listed some, the tool does not exist for the model.

## When the model uses it

"Play Radio 2" (a nickname), "put on Harbour FM", "can you put the jazz station on", "play talk radio", "put some
classical radio on", "stop the radio"; and focus mode: "help me focus", "help me study", "play some lo-fi", "put on
some study music", "I need something to concentrate to".

Its neighbours:

- **[music](music.md)**: songs, artists and albums from the user's library. "Play some ABBA" is music even with
  stations; "play some Einaudi" is the library's classical, not the classical station. "Play some jazz" may be either.
  Switching between the two works from either side ("play some music" while a station plays).
- **[breathe](breathe.md)**: "help me relax", "help me breathe" and "help me calm down" are breathing, not focus music.
- **[timer](timer.md)**: "I want to study for an hour, can you set a timer" and "set a focus timer for 25 minutes" are
  timers.
- **[web_search](web_search.md)**: what is on a station now. A stream does not say (see the decisions), and the
  description says so.
- With no stations set up, "play Radio 2" calls no radio tool and the answer says radio is not set up; a station the
  user does not have, or a tag no station has ("put on a country station"), plays nothing and the answer says so
  rather than guessing another station.

## What the model reads

Both the description and the parameters are made for each request from the user's station file
(`radio::tool_spec` in `src/core/radio.cpp`, wired as the tool's `spec` in `src/agent/tools/radio.cpp`). With no
stations the spec is null and the tool is left out of the request, as `web_search` is without a search service.

The description, with the user's stations filled in ("Harbour FM" first in this example):

> Live radio from the user's own list of stations: 'play Harbour FM', 'turn the radio off'. *(focus sentence)*
> action=play starts a station once you have finished speaking, in place of any music playing; action=stop ends it
> (music stop does too). Songs, artists and albums from the user's collection are music, not radio. The stream does
> not say which programme or song is on; to find out, use web_search.

The last clause is there only when web search is set up. The focus sentence (`focus_note`) is one of two:

- With a station tagged `focus`: 'For focus or study music or lo-fi, or help to focus, study or concentrate ("help me
  study" on its own asks for this), play the tag "focus" rather than offering it.' The words "or lo-fi" are left out
  when a station has a `lofi` tag of its own.
- Without: 'No station has the tag "focus": asked for focus or study music or lo-fi, or help to focus or study, do not
  guess a station; say they can add the tag "focus" to one in their station file, radio.json.'

| Parameter | Type | What it is for |
|---|---|---|
| `action` | enum `play`, `stop` | what to do (required) |
| `station` | enum: the stations' names | "For play: the station", then the nicknames as data: 'Other names the user has for them: "Harbour" is "Harbour FM"; ...' |
| `tag` | enum: every tag the stations have | only when some station has tags: "For play, a kind of station instead of a station: the first of theirs that has it plays. The tags, with the station each plays: "pop", "local": "Harbour FM"; "talk", "news": "Northern Radio 4"" |
| `say` | text | "The one short sentence to speak to the user once this has worked, in their language, e.g. "Here is Harbour FM."" |

The schema brings its own `say` ([the say parameter](README.md#the-say-parameter)). It is spoken without a second
model call for a play that worked, unless the result carries a note (the mobile-data warning, which the model has to
pass on in its own words); never for a stop (ZB-118, below). No holding sentence.

The system prompt has one line about radio, also only with stations (`radio::prompt_line`): "- Radio stations the user
has set up, played with radio: Harbour FM, Northern Radio 2, .... A request for one of them by name means radio, not
the music library. Only the user can add a station (in a file on the device); you cannot."

Since the schema is made at run time, the runner does not check these arguments ([argument checks](README.md#argument-checks));
`radio::run_tool` reads them itself. A value that is not text counts as not given, capitals and punctuation do not
matter in a name or a tag, and a call with a station or a tag but no action is a play.

## How it works

**The station file** is `~/.config/zero-bot/radio.json`, written by the user by hand (README, Radio); the app never
writes it. `radio::parse` takes a list of stations, or one under `"stations"`, and allows comments, since people edit
it. Each station has a `name`, a `url`, and optionally `nicknames`, a `low_data_url` and `tags`. Names, nicknames and
tags are cleaned as smart-home names are (`home::clean_name`: control characters as spaces; double quotation marks of
every script, `\`, `<`, `>`, `{`, `}` and backticks removed; at most 40 bytes); tags are lower case, each once.
Limits: 50 stations, 8 nicknames and 8 tags a station, a file of 256 KB. A station without a name or a web address,
or with the name of one before it, is left out, a nickname two stations share stays with the first, and each problem
is listed in words for *Settings → Your data → Radio stations*. `radio::stations` keeps the list and reads the file
again only when it changes: one `stat` per request when nothing has.

**Which station.** A name wins over a tag (`chosen`). `radio::find` compares what was said in a plain form (lower
case, words of letters and digits, "zero" to "ten" as digits, "&" as "and", so "radio two" is "Radio 2"): first a
name, then a nickname, said in full; then words that pick out exactly one station ("six jazz" for "City Radio 6
Jazz"); then a name all of whose words are in what was said, the longest winning ("City Radio 2" for a station called
"Radio 2"). Two stations that fit equally are none. A tag plays the first station in the user's order that has it
(`radio::tagged`).

**A phone's connection.** `radio::metered_link` says whether the internet comes through a phone: a Bluetooth tether
(`bnep`) or a USB link whose driver is one phones and mobile modems use (the same list as smart-home discovery's).
There the station's `low_data_url` plays; a station without one plays its usual stream, and the result tells the model
to mention the data it uses. A phone's Wi-Fi hotspot looks like any Wi-Fi network and is not counted.

**The check before playing** (`radio::check`): the stream's address is opened for a moment as the player will open it,
with a 5 s connection limit and 8 s in all, and ended once 16 KB have come (a stream never ends by itself). ESC ends
it at once, also while nothing arrives (`http::Request::cancel_too`). What goes wrong becomes a sentence for the user:
no internet connection, or the server could not be reached ("it may be off the air, or its address may have changed");
a refusal (401, 403, 451: "usually means it is not available in this country"); an address gone (404, 410); a busy
server (429); a fault (5xx); a web page rather than a stream; nothing sent. An HLS playlist is left to the player. A
`.pls` or plain `.m3u` playlist file is followed to the first web address it names, at most two playlists deep: the
player cannot open one itself. Before any of this, the tool fails if `ffplay` is not installed.

**Playing.** In a request whose answer is heard, the tool sets the music's `kExchange` hold first, then
`audio::Music::play_live` (`src/platform/audio.cpp`) replaces whatever plays, music included. The live mode
(`Music::run_live`) runs `ffplay` with `-rw_timeout` 15 s and a 300 ms buffer, started so that it dies with the app.
While any hold is set (the microphone, the assistant speaking, a request being answered, the user's pause, an alarm)
the player is ended rather than suspended, and afterwards the station is joined again at the live point. A player that
ends by itself is started again after 1 s, then 3 s; after three failures in a row, each within 75 s of its start, the
station is given up, a note on the chat screen says why, and the same words ride along with the user's next message
(`Agent::add_context`), so that the model knows.

**Stop.** `audio::Music::stop` ends whatever plays: "stop the radio" stops music too, and the music tool's stop ends a
station.

**Outside the tool.** fn+W and fn+E move to the previous and next station in the list, and *Settings → Your data →
Radio stations* plays one to try it. Both go through `radio::check_async`, the same check on a thread of its own, whose
answer reaches the UI thread through `uiq::post`; a station chosen meanwhile wins. The status bar shows the station's
name, cut short rather than scrolled, since a station plays for hours. With *Dynamic art* on, the screen shows the
station's scene when left alone (README, Settings); a station tagged `focus`, `lofi`, `study`, `chill`, `ambient` or
`downtempo` shows the city.

**Dry run.** With [`ZB_DRY_RUN`](README.md#dry-run) nothing is checked or played; the result is what it would be.

## Results and errors

```json
{"playing":"Harbour FM"}
```

On a phone's connection, either `"stream": "low data, because the internet connection is the phone's"`, or:

```json
{"note":"The internet connection is the phone's and this station has no low-data address: tell the user that it uses about 30 to 70 MB of mobile data an hour.","playing":"Harbour FM"}
```

A stop returns "radio stopped". Errors ([failures](README.md#failures)), every station's name in double quotes:

- 'the user has no station called "Radio 4", so nothing was played. Their stations are "Harbour FM", ...'
- 'none of the user's stations has the tag "country", so nothing was played. Their tags are "pop", "talk", .... The
  user can add tags to their stations in the file ~/.config/zero-bot/radio.json'
- '"Harbour FM" did not play: the station refused to play it here, which usually means it is not available in this
  country. Tell the user' (and the other reasons of the check).
- "give the station to play: one of ..."; "action must be play or stop".
- "the player (ffplay) is not installed on this device, so radio cannot play".
- "no radio stations are set up, so nothing was played. Tell the user that they can add their own in the file
  ~/.config/zero-bot/radio.json; settings, Your data, Radio stations says how": the tool is not offered then, so the
  model reads this only if it calls a tool it was not given.

## Safety and privacy

- **The user's own stations.** The app ships none, the model cannot add one (the prompt says so), and nothing about a
  station is committed to the repository.
- **What the AI service sees.** The stations' names, nicknames and tags are in every request (the schema and the
  prompt); their stream addresses never are (README, Privacy). A path in a result is written with `~` for the home
  folder (`radio::shown_path`). A station is played straight from its own server.
- **Addresses.** Only `http://` and `https://`, at most 2,048 bytes, with no space or control character: the address
  goes straight to the player, which would open a local file or another protocol just as readily. A playlist from the
  network is followed only to such an address; an entry that is a local file, a player option or another protocol is
  passed over.
- **Names cannot become instructions.** In every sentence for the model a name stands in double quotes, and
  `home::clean_name` has removed every kind of double quotation mark from it, so a name cannot end its quotes.
- **Mobile data.** On a phone's connection the low-data stream plays, or the user is told what the station costs.
- **Nothing left playing.** The player dies with the app: a crash or a kill does not leave a station playing (and
  using data) with nothing to stop it.

## Tests

Offline:

- `tests/unit/radio_test.cpp`, run through `tests/unit/radio_peer.py` (a pretend radio server): the station file
  (empty, missing, malformed, names cleaned, nicknames, tags, read again when it changes), `radio::find`, the tool absent
  with no stations, its spec and the prompt's line, a station by tag, the dry run (play as the default action, an
  unknown station, the phone's connection with and without a low-data address); `test_check` (a stream, HLS, a slow
  trickle, refused, gone, fault, busy, a web page, nothing sent, a playlist naming no stream, a playlist of playlists,
  an address nothing answers, `file://` refused, `.pls` and `.m3u` followed, a hostile playlist's other entries passed
  over); `test_check_cancelled` (ESC at 300 ms ends a check within 2.5 s); against a stand-in `ffplay`,
  `test_live_player` (a hold ends the player and the station is joined again, a pause, a stream that ends is joined
  again, three failures give up with a reason, music and a station replace each other), `test_concurrent_starts`,
  `test_player_ends_with_app` (the app killed, its player gone), `test_tool_plays` (a playlist followed, a refusal
  leaves the playing station alone, the station waits for the reply) and `test_check_async` (the newest choice only).
- `tests/sim/tools_cli.py`, `station_tags`: the tags as the model reads them (each once, lower case, with the station
  each plays), both focus sentences, a tag played, a name winning over a tag, an unknown tag's error.
- `tests/sim/agent_loop_test.py`: `stop_say_claims_start` (a radio stop is never the whole answer, whatever its say)
  and `first_request_every_tool` (radio offered beside web search and the smart home, the first request under its size
  tripwire).
- `--shots`: the radio settings page and its help; a station chosen in settings is checked before it plays and says
  why it did not ("Closed FM did not play").

Live, against made-up station files on addresses nothing answers (`EVAL_RADIO`, `EVAL_TAGGED_RADIO` in
`tests/agent/agent_eval.py`; every case runs in dry run): 23 scored cases, `radio_*` (by nickname, by name, a nickname
phrase, stop, music against radio, an unknown station, none set up, talk and classical tags, a tag against an artist,
an unknown tag, and focus mode: five phrasings, each beside a neighbour that must not play it, by name, and with no
focus tag). The suite's tag `radio` (26 cases, among them `focus`, `tag`, `switch` and the routes `route-013` to
`route-019`). After a change to the radio, `tests/run.py --profile change` names the scored set's `radio_*` cases to
run five times.

## Decisions and lessons

- **A tool of its own, absent until there are stations** (ZB-047). The model never tries radio on a device that has
  none, the prompt says nothing about it, and a station added to the file is there at the next request.
- **Names as allowed values, nicknames as data.** The station's name is an `enum`, as smart-home devices are
  (AGENTS.md section 8: give tools the allowed names as an enum); the code matches what was said, number words
  included, and refuses a guess.
- **Only the user adds a station.** One answer in four offered to add a station before the prompt's line said "Only
  the user can add a station (in a file on the device); you cannot."
- **Tags and focus mode** (ZB-058). The owner first asked for lo-fi made on the device; after hearing a prototype they
  chose a lo-fi radio station instead, then asked for tags so that "play talk radio" works as well. Focus mode is the
  tag `focus`. The first wording ("help to focus, study or concentrate") left "help me study" met with "What are you
  studying?" or an offer of focus music: 2 runs in 10 played it. Naming the phrase and saying to play rather than offer
  made it 9 in 10, with the neighbours unchanged (AGENTS.md section 8: a request that names a need rather than a thing).
  With no station tagged `focus`, "put on some study music" passed 2 runs in 5 with the first wording of that sentence
  (once the jazz station was guessed) and 5 in 5 with the present one.
- **Nothing that differs between runs in the description.** The sentence for a missing focus tag first named the
  station file's full path, which is each test run's own folder; every such case missed the service's cached prefix
  (about 8 s to the first byte instead of under 1 s). It now says "radio.json"; a path the model needs goes in a
  result.
- **A stop's say never ends the request** (ZB-118). Asked "play some music" while a station played, the model stopped
  the radio with say "Turning off the radio and starting your music." and meant to start the music next; the say ended
  the request and nothing started (the owner's saved conversation). Catching the claim (`claims_start`) was not enough:
  the model then said only "Radio off." (4 runs in 5 played nothing), and a sentence in the music tool's description
  still left 2 in 5. Now a radio stop is always followed by another model call (radio-016 to radio-019: 20 runs in
  20), which costs "stop the radio" one short call.
- **Check the stream before playing.** A refusal, a gone address or a web page becomes a reason the model can pass on,
  instead of a player that starts and ends in silence. `ffplay` cannot open a `.pls` or plain `.m3u` file ("Failed to
  open file"), which the README promises work: the check follows them. The first version of fn+W, fn+E and the
  settings page gave the address straight to the player, so a playlist station played when asked for and failed from
  the keys; an independent review found it, and every way of starting a station now goes through the check.
- **ESC must end the check.** The check first ended the stream only when data arrived, so a server that took the
  request and sent nothing held it, and ESC, for its whole 8 s. A second cancel flag ends it at once (`radio_test`:
  under 2.5 s, against 8 s before).
- **A live stream is ended, not suspended.** Held while the user speaks, a suspended stream's connection is dropped by
  the server and its audio is stale when resumed; ending the player and joining again plays the live point and uses no
  data meanwhile.
- **How long counts as played.** A server that sent its opening burst and then nothing was measured ending the player
  after 31 s (about twice the 15 s read timeout); with 30 s as "played for a while", such a station was joined again
  every half-minute for ever. 75 s counts as played, so three such failures give up.
- **The player dies with the app.** The independent review of the first version found that a crashed app left its
  station playing with nothing to stop it; the player is started with `proc::spawn(..., die_with_parent)`.
- **One lock for the player.** fn+E on the UI thread and the tool on the agent's thread starting a station at once
  crashed a stress test; `Music::ctl_` takes them one at a time.
- **Player options are checked first.** `ffplay` refuses to start on an option nothing consumed, so an option is added
  only after checking it with `ffprobe`; `-rw_timeout` is safe for any http(s) address.
- **Choose live-only HLS.** One public broadcaster's HLS master playlist pointed at variants with hours of rewind: a
  playlist of about 200 KB that the player read again every 6.4 s segment, more data than the sound. Its live-only
  variant of one quality was 600 bytes. The README tells users to pick such an address.
- **"What's on" is a search.** The stations tried sent an empty `StreamTitle`, or one carrying advert markers, so the
  tool does not read it; with web search set up the description points there.
- **A station name never scrolls.** Scrolling text redraws the status bar many times a second, for as long as the
  station plays (hours); an independent review of the app found it.
- **Not done: a hint to the transcription.** "Play radio two" was once transcribed "play radio too"; sending the
  station names to the speech service as a hint was proposed and dropped by the owner's choice (ZB-114).

## Porting notes

The design carries over: a tool whose schema is built from the user's own list and is absent without one, names as
allowed values matched in code, a check of the stream before playing it, a stop that never ends the request, and a
live stream ended and joined again rather than paused. The player, the metered-link test (Linux interface names and
USB drivers) and the data figure belong to this device. Whatever plays the stream must die with the app.
