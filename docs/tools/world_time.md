# world_time

The time now in another city or time zone, or what a time where the user is comes to there: "what time is it in
Tokyo", "if it's 3pm here, what time is it in New York".

## When the model uses it

For the clock somewhere else: "what time is it in Tokyo right now", "is it late in Auckland", "what time is it in New
York and in Tokyo" (two calls), "what's the weather in Tokyo and what time is it there" (beside `weather`), and, with
`local_time`, "if it's 3pm here what time is it in Tokyo". In fast mode the second look (`kSecondLook` in
`src/agent/guards.cpp`) sends back a draft that states "the time in another place" from memory.

What does not need it:

- **The user's own time.** Every user message begins with its local date and time in brackets, and the description
  says so: "The current local date and time are already in your instructions; do not call this for the user's own
  time." The second look lists "the current local time" among what may be answered without a tool.
- **Moving the device's own clock** when the user has travelled ("I've just landed in New York") is
  [set_timezone](set_timezone.md).
- **A time given in the other place** ("when it's 9am in Tokyo, what time is it here?") is not a parameter:
  `local_time` is always the user's own. The model can call without it and compare the two times it gets back, but it
  then does that step itself.

## What the model reads

The description is the two sentences quoted above and its first: "The current time in another place, or what a given
local time corresponds to there."

| Parameter | Type | What it is for |
|---|---|---|
| `place` | text, required | City or IANA zone, e.g. `"Tokyo"` or `"America/New_York"` |
| `local_time` | text | Optional local time to convert, `YYYY-MM-DD HH:MM`; omit for now |

It takes no `say`, is always offered, its schema is fixed, and it has no holding sentence and adds no card. While it
runs the screen shows "Checking the time".

## How it works

`t_world_time` in `src/agent/tools/world_time.cpp`:

1. **A country or region of several zones is refused.** `several_zones` (`src/agent/tools/places.cpp`) asks whether
   the name, however it is capitalised, is a folder of the zone database ("Australia", "Brazil", "Canada", "US",
   "Europe").
2. **A zone name is used as it is.** `util::timezone_exists` (`src/core/util.cpp`) accepts a name only when it is a
   compiled zone file under `/usr/share/zoneinfo` (it begins `TZif`), with no `..` and no leading `/`. No network is
   needed: "Asia/Tokyo", "UTC", and the database's single-zone country names ("Japan", "Portugal").
3. **Anything else is a place name**, looked up with `geocode` (`places.cpp`) in Open-Meteo's place search, the service
   the [weather](weather.md) tool uses too: one result, English names. A name the service does not know as a whole
   ("paris france", "portland oregon": speech has no commas) is tried again without its last words, up to three times,
   preferring a result in the region those words name. The result's zone must pass the same `timezone_exists` check.
4. **The times.** `local_time`, if given, is read in the device's own zone (`util::parse_local`, which refuses dates and
   clock times that do not exist); otherwise it is now. `util::format_time_in` writes the moment in the place's zone,
   `util::format_time` in the device's. A `local_time` in the hour the clocks go back over has two moments, and
   `parse_local` leaves the choice to `mktime`, which may take either (`util::make_local`, which works out the repeats
   of reminders and events, always takes the earlier: AGENTS.md section 8).

The lookup is a read through `fetch_json` ([web reads](README.md#web-reads)): a GET, sent once more after a failure on
the way, each read within 20 seconds, stopped by ESC through the request's cancel flag; in tests it goes to the
stand-in web.
A "city region" name can take up to four reads. The place's name (at most 80 bytes) and country (60) are cleaned of
control and invisible characters before the model reads them ([clean text](README.md#clean-text)).

Writing a time in another zone switches the process's `TZ` variable for that one call, under `g_tz_mtx` in
`util.cpp`, and puts it back. The app's own time functions take that lock; other code reading the environment on
another thread does not, which AGENTS.md (section 3) lists as still open.

Nothing is written to disk; it runs on the agent's worker thread. There is no dry-run branch: it only reads.

## Results and errors

A JSON object (keys in alphabetical order). Asked at 09:00 on Friday 4 December 2026 in London about "Tokyo":

```json
{"place":"Tokyo, Japan","time_here":"Friday 2026-12-04 09:00 (UTC+0000)","time_there":"Friday 2026-12-04 18:00 (UTC+0900)","timezone":"Asia/Tokyo"}
```

With a zone name, `place` is the name as sent. Both times carry the weekday, the date and the offset, so the answer can
say "it's 6 in the evening there, nine hours ahead of you" without clock arithmetic.

| Case | What the model reads |
|---|---|
| no place | `ERROR: place is required (a city or an IANA zone such as Asia/Tokyo)` |
| a country or region of several zones | `ERROR: Australia has more than one time zone; ask the user which city or state they mean` |
| a place the service does not know | `ERROR: could not find a place called 'Florbington'. No weather or time is available for it; ask the user which town or city they mean` |
| a place with no usable zone | `ERROR: no time zone known for ...` |
| a `local_time` that is not a real one | `ERROR: local_time must be a real date and time written like 2026-03-14 18:30 (24-hour clock); '2030-12-01 26:00' is not one` |
| the lookup failed | `ERROR: no internet connection`, `ERROR: the service answered with an error (HTTP 503)`, or what went wrong on the way |

## Safety and privacy

- **What leaves the device:** the place name, and only when it is not a zone name, to the place search. In the two
  0.7.0 release runs, both seeds counted, the model sent a city name in 76 of 80 calls, so in practice nearly every
  call makes the lookup. No key,
  nothing else of the user's.
- **Text from the network** (the place's name and country) is cleaned and capped, and the zone it names is used only
  if it is a real zone file, so a hostile answer cannot point `TZ` at another file.
- It changes nothing and needs no yes.

## Tests

Offline:

- `tests/sim/tools_cli.py`, "time zones that are not zones": "Australia" refused with the question to ask; Asia/Tokyo
  at `2030-12-01 09:00` comes out at `18:00 (UTC+0900)`; 26:00 refused. `no_real_web`: a call for "Auckland" through
  the live sets' own runner reaches the stand-in web and nothing else.
- `tests/unit/tools_test.cpp`: `test_zones` (country folders, the database's tables, `../../etc/passwd`, `/etc/passwd`
  and an empty name are not zones) and `test_dates` (`util::parse_local` refuses 29 February 2027, 25:00, minute 99).
- `tests/agent/scorer_test.py`: a world_time whose city lookup failed does not count as a call made (the scorer reads
  it as one of `WEB_READS` in `tests/agent/agent_eval.py`).

Live (its lookups go to the stand-in web, `tests/mocks/fake_web.py`, which keeps a gazetteer):

- Scored set: `world_time` ("what time is it in tokyo right now": the answer must give Tokyo's time now) and its
  neighbour `local_time` ("what time is it": must not call it).
- Suite: tag `world_time`, 12 cases: eight cities, each checked against its zone, "is it late in auckland", "if its 3pm
  here what time is it in tokyo" (`convert`, the converted time checked), a follow-up "and in sydney", and "tokio"
  (`asr`). Elsewhere: `route-012` (on a network with smart-home devices, must not call `smart_home`), `compound-003`
  and `compound-010`. The neighbours that must not call it are the `clock` cases ("what time is it", "have you got the
  time").
- In the two 0.7.0 release runs (30 November 2026) every `world_time` case, and the scored `world_time`, called it and
  passed, on the everyday and the held-out seed alike; the scored `local_time` never called it. The pooled release
  gate, on the everyday seed, measured 100% for the tag.

## Decisions and lessons

- **A zone must be a zone file.** The review of every tool with hostile arguments (ZB-030, 18 November 2026) found that
  "Australia", "Brazil", "Canada" and `zone.tab` passed as time zones: they are folders and tables in the zone
  database, and the C library reads `TZ` set to one of them as UTC, without a word. A wrong time said with confidence;
  now such a name gets a question for the user instead.
- **Check what exists before using it** (AGENTS.md section 8): `parse_local` refuses 31 February and 25:00, which
  `mktime` would quietly turn into another day.
- **"City region" as speech gives it.** The place search does not match "paris france" as one name, and speech
  brings no comma; so the leading words are searched and a result in the region named preferred. It is capped at three
  extra reads, because a long string of words would otherwise cost one request per word.
- **Names from web services are data** (18 November 2026): the place name and country are cleaned and capped before
  the model sees them.
- **Not for the user's own time.** The device's clock rides on every user message (so the system prompt stays the
  same between calls and the service's cache holds), and the description says not to call this for it; the scored
  `local_time` case and the suite's `clock` cases hold the model to that.

## Porting notes

The contract carries over as it is: a zone name used directly, anything else looked up, both times returned with their
offsets. On another platform use a time library that takes a zone per call (C++20's `<chrono>` zones, or the
language's own) rather than switching the process's `TZ`, which no other thread can be kept from reading. The zone
database's path and its country folders belong to Linux's `tzdata`; the place search is a free service with no key,
and any geocoder that returns an IANA zone will do.
