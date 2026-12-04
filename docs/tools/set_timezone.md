# set_timezone

Moves the device's clock to the time zone where the user now is, for when they have travelled: "I've just landed in
New York, switch the clock over".

## When the model uses it

When the user says they are somewhere else now, or asks for another zone: "I'm in Tokyo now, change the time zone",
"switch the clock to Paris time", "we've arrived in Sydney, update the clock", "I'm back home in London, set the clock
back". The system prompt's opening describes the device as one its owner "carries while travelling".

Its neighbours:

- **The time somewhere else**, without moving the clock, is [world_time](world_time.md).
- **The device's other settings** (volume, brightness, spoken replies) are the `device` tool's
  ([device](device.md)); its status reports the zone in use but cannot change it.
- **Following the system's zone again** is not something this tool can do (an empty place is refused): the user
  clears the setting under *Settings, Device, Time zone*.

## What the model reads

One sentence: "Change the time zone this device uses, for when the user has travelled or asks to switch zone."

| Parameter | Type | What it is for |
|---|---|---|
| `place` | text, required | City or IANA zone the user is now in |

It takes no `say` (the model reads the result and words the confirmation), is always offered, its schema is fixed,
and it has no holding sentence and adds no card. While it runs the screen shows "Changing time zone".

## How it works

`t_set_timezone` in `src/agent/tools/set_timezone.cpp` finds the zone exactly as world_time does
([world_time, How it works](world_time.md#how-it-works)): a country of several zones is refused (`several_zones`), a
name that is a compiled zone file is used as it is (`util::timezone_exists`), anything else is looked up in the place
search (`geocode` in `src/agent/tools/places.cpp`, a network read through `fetch_json`) and its zone checked the same
way. Then two steps:

1. `Settings::update` (`src/core/settings.cpp`) sets `timezone` and saves `~/.config/zero-bot/settings.json` (mode
   0600), under the settings' lock.
2. `util::apply_timezone` (`src/core/util.cpp`) points the process's `TZ` at the zone, under `g_tz_mtx`, and counts the
   change (`util::timezone_changes`).

The zone is the app's own, not the system's: the app runs in it while the system keeps its own, and an empty setting
means the system's. The settings page's *Time zone* row makes the same two calls.

What follows from the change:

- **Every time the app reads or shows is in the new zone**: the time stamp on each user message, the system prompt's
  "Time zone" line and its list of the coming days (so the next request's prompt is not the cached one), date_info's
  "today", the calendar's and reminders' times.
- **A repeating reminder keeps its clock time.** "Every day at 7" set in London rings at 07:00 in New York: when the
  count of zone changes moves, `Store::follow_zone` (`src/core/store.cpp`) works each coming repeat out again from the
  clock time it was first set for, on the next read of the reminders (the app reads them every second).
- **One-off reminders, timers and calendar events stay the moments they were set for.** A flight at 13:00 in London
  shows at 08:00 in New York. The result's note tells the model this for the calendar ("Calendar entries keep their
  absolute moment, so they now show in the new zone."); it says nothing of reminders.
- **The scenes' dusk and night** move with it: a zone the user set, with a city of its own other than the home city's,
  tells `dusk::where_for` (`src/core/dusk.cpp`) that the user is travelling, and the sun is reckoned for that city.

It runs on the agent's worker thread; the place lookup is stopped by ESC like any read. There is no dry-run branch: in
the live sets it changes the settings in the test's own temporary folder.

## Results and errors

A JSON object (keys in alphabetical order). Moved to New York at 09:00 London time on Friday 4 December 2026:

```json
{"local_time_now":"Friday 2026-12-04 04:00","note":"Calendar entries keep their absolute moment, so they now show in the new zone.","timezone":"America/New_York"}
```

The errors are world_time's, with nothing saved: `place is required (a city or an IANA zone such as Europe/Lisbon)`;
`Brazil has more than one time zone; ask the user which city or state they mean`; `could not find a place called
'...'`; `no time zone known for ...`; and a failed lookup's own words. Each is in the shared
[failure shape](README.md#failures).

## Safety and privacy

- **What leaves the device:** the place name, when it is not a zone name, to the place search. In the two 0.7.0
  release runs, both seeds counted, the model sent a city name in all 28 calls.
- **No yes is asked**, even with [text from outside](README.md#text-from-outside) in view: only smart-home changes and
  memories wait for the [user's yes](README.md#the-users-yes). Asking again, or the settings page, undoes it.
- **A refused name changes nothing**: the settings are written only once the zone is known to be a real one, so a
  country folder that the C library would read as UTC never reaches them.

## Tests

Offline:

- `tests/sim/tools_cli.py`, "time zones that are not zones": "Brazil" refused, and the settings file holds no zone
  afterwards; "Europe/Lisbon" saved. The search checks there use it to make the app write its settings file again (a
  list of search services kept in order, a newer version's entry whole, an older file's key moved into the list).
- `tests/unit/timers_test.cpp`, `test_zone_change`: a daily 07:00 reminder set in London is due at 07:00 in New York
  after the zone changes, the next day's too, and still after a restart; a one-off stays the instant it was.
- `tests/unit/dusk_test.cpp`: a home city with another zone set (travelling) reckons the sun for that zone's city.
- `tests/unit/tools_test.cpp`, `test_zones`: what is and is not a zone.

Live:

- Scored set (`tests/agent/agent_eval.py`): `timezone` ("ive just landed in new york switch the clock over": must call
  it, with New York as the place). It is one of `CHANGES`, so a call counts only when it worked.
- Suite (`tests/agent/suite/generate.py`): tag `timezone`, 6 cases (New York, Tokyo, Paris, Sydney, Lisbon, back home
  in London), each checking the place sent.
- In the two 0.7.0 release runs (30 November 2026) every one of these called it and passed, on the everyday and the
  held-out seed alike. The pooled release gate, on the everyday seed, measured 100% for the tag.

## Decisions and lessons

- **A zone must be a zone file** (ZB-030, 18 November 2026): "Australia", "Brazil" and "Canada" are folders of the
  zone database, and `TZ` set to one silently means UTC. Such a name now gets a question for the user and is never
  saved.
- **Clock time for repeating reminders, instants for the rest** (the owner, 29 November 2026, ZB-124): a repeating
  reminder keeps the clock time it was set for in whatever zone the device is in, and a one-off reminder or a timer
  stays the moment it was set for. Before that change a "wake me every day at 7" set in London rang at 02:00 after the
  zone moved to New York. The README's *Travelling* note says the same to users.
- **Calendar events are still instants** (ZB-136, in the backlog): a weekly 07:00 event set in London shows and alerts
  at 02:00 in New York. Keeping its clock time needs one in the calendar's file, its tools and its editor. The same
  storage puts an all-day event (a birthday is kept as the moment its day began where it was saved) on the day before
  once the zone moves west of where it was saved.
- **The zone also says where the user is.** The scenes' dusk and night take a zone the user set, with a city other
  than the home city's, as a sign they are away (ZB-132), so that the night the art shows is the night where they are.

## Porting notes

Keep the zone as the app's own setting, and every stored time as an instant plus, for anything that repeats, the clock
time it was set for: a move then needs only the repeats worked out again. Switching the process's `TZ` (as here) is the
part not to copy: a time library that takes a zone per call leaves no window in which another thread reads a half-set
environment.
