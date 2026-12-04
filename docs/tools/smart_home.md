# smart_home

Switches, dims, colours and checks the user's smart-home devices on the network the handheld is on: plugs, lights,
heating, blinds, TVs and scenes, talking to each device directly, with no maker's cloud in between. Every safety rule
that matters (what may be switched, what needs the user's yes, how often) is enforced in code, not left to the model.

## When the model uses it

Requests about the user's own devices, named as the user names them: "turn on the bed heater", "bedroom lights to 30
percent", "make the lounge warm white", "set the heating to 20", "is the heater on", "is anything on in the kitchen",
"turn everything off", "turn on the lamp in the hall", "put netflix on the tv", "turn the tv down", "press ok on the
tv".

It exists only where there is something to control. On a network the user has not scanned, on a phone's tether, or
where no thing may be used by the assistant, the tool is not offered and the system prompt says nothing about a home,
so "turn on the bedroom lamp" gets an answer that no lamps are set up (scored case `route_lamp_no_home`). Where it is
offered, the prompt carries one line for it:

> Home devices: this network has smart-home devices you can control with smart_home. Requests like 'turn on the bed
> heater' or 'is the lamp on' mean that tool. When it answers CONFIRM, nothing has happened yet: the app asks the user
> its question; wait for their answer.

Its neighbours:

- **The assistant's own volume and screen** ("turn your volume up") are [device](device.md), even beside a networked TV
  and a speaker.
- **A TV the smart home does not list** is [tv_remote](tv_remote.md), the infrared remote. A TV it does list is this
  tool's, keys and volume included; when such a TV fails, the result tells the model not to offer the infrared remote
  instead.
- **Countdowns and reminders** stay with [timer](timer.md) and [reminder](reminder.md) in a home full of devices ("the
  eggs need six minutes", "remind me at 7 to turn it off"); a compound request calls both ("turn on the bed heater and
  set a timer for 30 minutes").
- **Music on the device** is [music](music.md) ("play a song by abba").
- **A device that is not listed** ("turn on the garage door", "turn on the coffee machine") gets a plain "there is no
  such device", never the nearest name.

## What the model reads

The tool is made for each request from the things saved for the current network. Its spec (`make_smart_home` in
`src/agent/tools/smart_home.cpp`) has an empty schema and a `Tool::spec` that calls `home::tool_spec()`
(`src/smarthome/tool.cpp`), which returns a description and parameters sized to the home, or nothing, and then the tool
is not offered. A home of plugs reads the smallest form (`tests/unit/snapshots/plugs_only.json`):

> Switch one of the user's smart-home devices on this network on or off, or check whether it is on. Calling this is the
> only way a device gets switched. The devices that exist are listed in the target parameter; if what the user asks for
> is not one of them, say so instead of picking another.

with `action` (`on`, `off`, `status`), `target` (an enum of the plug names and `all`) and `say`. Any other home reads
"Control the user's smart-home devices on this network: ..., or check their state. Calling this is the only way a device
changes. The targets are listed in the target parameter; a room name means the lights in that room. If what the user
asks for is not listed, say so instead of picking another." The room clause is there only when the home has lights, and
the list of verbs, the actions and the parameters grow with what the things can do between them (`abilities_of`):

| When a thing offered can... | The description adds | Parameter | Action |
|---|---|---|---|
| be switched (`kPower`) | switch on or off | | `on`, `off` (always offered) |
| be dimmed (`kBrightness`) | dim | `brightness`, integer 0 to 100 | `set` |
| change colour or shade of white (`kColor`, `kColorTemp`) | change colour | `color`, an enum: the six whites, and the fifteen colours only when a thing takes colours | `set` |
| heat (`kTargetTemp`) | set the heating temperature | `temperature`, degrees Celsius | `set` |
| open and close (`kPosition`) | open or close blinds | `position`, 0 closed to 100 open | `set` |
| take a volume level (`kVolume`) | set the volume | `volume`, 0 to 100 | `set`, `mute`, `unmute` |
| only step its volume (`kVolumeStep`) | turn a TV's volume up or down | `volume_step`, -10 to 10 presses | `set` |
| play and pause (`kTransport`) | control playback | | `play`, `pause`, `stop`, `next`, `previous` |
| change input or app (`kSource`) | change a TV's input or open an app | `source`, text ("Netflix", "HDMI 1") | `set` |
| take remote keys (`kKeys`) | press a TV's remote keys (use this, not tv_remote, for the TVs listed here) | `key`, an enum: up, down, left, right, ok, back, home, menu, rewind, fast_forward, channel_up, channel_down, input | `press` |
| be a scene | start scenes | | `scene` |

`status` is always offered: with a target it reads that thing, room or group; without one it reports everything. Only
`action` is required. Two things the drivers can do have no parameter: a fan's speed (`kFanSpeed`, which HomeKit and
WiZ fans report), so a fan is only switched on and off, and a heating mode other than heat and off. A home with
heating, blinds, a speaker, a TV and a scene reads (`tests/unit/snapshots/mixed_heating_tv.json`):

> Control the user's smart-home devices on this network: switch on or off, dim, set the heating temperature, open or
> close blinds, set the volume, control playback, change a TV's input or open an app and start scenes, or check their
> state. Calling this is the only way a device changes. ...

**The target** is an enum built by `target_names` (`src/smarthome/targets.cpp`): every thing under its label (the
name the user gave it under *Called*, else the maker's name; two things with one name are told apart by their rooms,
"Lamp (Lounge)" and "Lamp (Hall)"), then every room that has a light ("Bedroom (room)" when a thing already has the
room's name), then the groups that have members: `all lights`, `all speakers` and `all` (listed as `every light`,
`every speaker` and `everything` when a thing or room already has the first name). No two values sound the same, and
none is shadowed by another. At most 48 values are listed; past that, the rooms and groups stay, the things used most
recently fill the rest in their usual order (so the list changes as little as possible from one request to the next),
and the description adds "Other device names are also accepted." Its description, in a home with lights:

> A device, room or group, exactly as listed. A name the user says that sounds like a listed one (speech is often
> misheard) is that one: use it without asking. A room means the lights in that room: when the user names a room ("the
> lounge"), use the room itself, not a device whose name mentions it. "all" is only for switching everything off or
> checking everything.

Both of its middle sentences were measured (see [Decisions and lessons](#decisions-and-lessons)).

| Parameter | Type | What it is for |
|---|---|---|
| `action` | enum, required | what to do; `set` changes the values given with it |
| `target` | enum | a thing, a room or a group, exactly as listed |
| `brightness`, `color`, `temperature`, `position`, `volume`, `volume_step`, `source` | as in the table above | the values `set` changes, each present only when a thing has it |
| `key` | enum | the remote key `press` sends, once |
| `say` | text | the confirmation to speak; "Omit for status." |

Beside the schema, `tool_run` also takes what models send by habit: `device` for `target` (the parameter's earlier
name), `colour` for `color`, `list` and `check` for `status`, and `on` with a value as `set` ("on at 30 percent"). A
percentage may carry its sign ("40%").

**The say.** A schema made at run time brings its own `say` parameter, in the words every other tool's has
([the say parameter](README.md#the-say-parameter)). Whether a call that worked is confirmed with it is
`home::tool_say_ok`: never for a status, never for a failure or a `CONFIRM`, and never for a group where something
failed, which has to be told from the result. A change that waits for a yes is put to the user by the app instead
(below), and when every call of the round has a `say` or waits for a yes, the confirmations and the question are the
answer, with no second model call.

It has no holding sentence and no card.

## How it works

### One call, step by step

`t_smart_home` hands the arguments to `home::tool_run` with the [dry run](README.md#dry-run) flag. `tool_run` turns
them into a `Command`, refusing a number that is not one before any target is chosen
(`ERROR: brightness must be a number, such as 40; "bright" is not one`), and `home::execute`
(`src/smarthome/control.cpp`) runs its steps:

1. **The network.** `network_now()` must be a usable home network (below); otherwise the call fails with why.
2. **What may be used.** `catalog()` lists every enabled thing of an enabled, set-up device that a driver built into
   the app claims, of an allowed type, still listed by its device, with a name. None: "no smart-home device on this
   network may be used by the assistant. Tell the user they can set devices up in Settings, Smart home".
3. **The action** is put in lower case and checked against the thirteen actions; `status` goes its own way (below).
4. **The target** is resolved (`home::resolve`, below) into a `Resolved`: one thing, a room, or a group, with the things
   it covers.
5. **The change** in the fixed units of `src/smarthome/driver.h` (`change_for`): a brightness of 0 is "off" and any
   other brightness also switches the light on; a colour by name becomes kelvin for a white or hue and saturation for a
   colour, and switches on; a heating target is clamped to 5 to 30 degrees and rounded to the half degree; a volume step
   of 0 is refused; a key is checked against the list ("select" and "enter" are "ok").
6. **Which things it is for** (`members_for`). A room means its lights for on, off, brightness and colour, and for any
   other value the things in it that have it (the speaker for "pause the kitchen"). `all` takes only "off", and then
   only lights, plugs, switches, fans, TVs and speakers, never the heating ("everything can be switched off together,
   but nothing else can be done to everything at once"). `all speakers` takes only pause, stop and mute.
7. **What each can take** (`fit`): on and off are the mode for heating ("heat", "off") and open and closed for blinds; a
   white is turned into a colour for a light that has only colours; anything a thing cannot do is refused with why
   ("\"Bed heater\" cannot do that: it cannot be dimmed").
8. **The user's yes**, if the change needs it ([Safety and privacy](#safety-and-privacy)), through
   `consent::ask_first`: the result is `CONFIRM: ...` and nothing is sent.
9. **The rate limit**: at most 12 changes a minute in all and 3 in ten seconds for one target.
10. **Carried out** (`carry_out`): the steps go to the devices, the new state of each thing that changed is saved, with
    the time it was used, and the result is reported (`report`).

### What a name means

All the loose matching is in `home::resolve` (`targets.cpp`), so the model only ever picks from a list and the code
decides what that pick covers. What was said is cleaned like any name and compared as plain words (letters and digits,
lower case: "Bed-heater" is "bed heater"), as said and without a leading "the". The exact matches come in an order that
makes every listed value mean what it was listed as: a thing's listed name; then "<Room> (room)"; then a room; then a
group; and only then a thing's other name (the maker's, or the user's own). So a plug the maker's app calls "Bedroom",
renamed "Bed heater", never answers to the room, and a plug called "Lights" is that plug, not every light. Then room
phrases ("bedroom lights", "the lights in the hall", "snug lights" for a room called "The Snug"), and last a partial
match: a name with a word that starts with what was said ("lamp" for "Desk lamp", at least three letters), or else the
longest name contained in what was said ("the desk lamp please"). A name that fits several things is never guessed
between: the result lists them and says to ask which. A name that fits nothing lists up to 30 of the names there are.

### Talking to the devices

Each saved device is claimed by one driver (`home::driver_for`), and every call to a driver goes through these rules:

- **One conversation per device**: `device_lock(id)` is held for each device's turn, so two commands never talk to one
  device at once; different devices do not wait for each other.
- **Fan-out**: a command for several devices runs over at most four threads (`run_parallel`, the agent's own among
  them), each device's things in turn, all joined before the command returns. A thread that cannot be started only means
  fewer helpers.
- **One request where the driver has one**: several things of one device with the same change go in one call
  (`Driver::apply_many`: a Hue room in one command to the bridge), otherwise one call each.
- **Deadlines**: 2.5 s for a device's change, and about 4 s for a driver to list a bridge's things. A device that
  spent half of a change's time and then did not answer is not asked again for each of its other things in this
  command: a stalled four-relay device once cost 2.5 s a relay.
- **The network, asked again before every call**: a command for several devices takes seconds, and the Wi-Fi can drop
  and a phone's tether take over meanwhile (`still_on`).
- **A device that moved**: when nothing answered at the saved address, or another device did (the driver's error, read
  by `home::who_answered`), the layer looks for it with a short scan of the same network (2.5 s, shared by every device
  that needs one for 20 s), recognised by its id and never by trying addresses, and saves its new address. A change is
  sent there once more only when it comes out the same if made twice (on, 40 %, an input); a volume step, a key press
  or a playback control never is, since some TVs toggle play and pause with one command. A read is always asked again
  at the new address. On the stand-in test network nothing is scanned; `ZB_EXP_SCAN` notes the search instead.
- **What the user is told about a device found nowhere**: for an "off", that it seems to be off already; otherwise that
  it was not found at another address (it may be switched off at the wall, or out of Wi-Fi range); for one still
  announcing itself where it was, that it may be busy or starting up.

### Reading state

`status` reads the devices rather than trusting the saved state (except in a dry run). Things asked about by name, at
most eight, are read in full: the driver is handed exactly them, and may read sensors that cost another request; and a
device that does not answer is looked for as above. A status of everything reads at most 30 things, briefly, grouped by
room, and says how many it left out. Only the state keys `src/smarthome/home.h` lists ever reach the model (`on`,
`brightness`, `kelvin`, `hue`, `saturation`, `mode`, `target_c`, `current_c`, `humidity`, `position`, `fan`, `volume`,
`muted`, `playing`, `source`, `title`, `power_w`, `energy_today_wh`, `motion`, `contact`), so a driver can keep anything
else in a thing's state without it leaking. A "playing" state is recorded after play or pause only for a thing whose
driver reports it: a Fire TV's play and pause are one toggle key, so a pause says nothing about what happens.

### The network gate

`home::network_now()` (`src/smarthome/store.cpp`) is the only way the layer learns where it is. Only Wi-Fi and
Ethernet count, decided by what the kernel says of the link (`discovery::link_kind`): a phone's Bluetooth tether, a
VPN or PPP link, or a USB link from a phone or modem (told by its driver, since an iPhone's USB tether is named `eth0`)
is no home network. "This network" is the Wi-Fi name together with the router's hardware address, hashed into an id
(`net-` and 16 hex digits): the name alone would match every network of that name. The full look (the Wi-Fi name
through `iw`, the router's address) is kept for up to 8 s, but the default route and the router's entry in the
neighbour table are read again on every call, two small file reads, so a move to a tether or to another network takes
effect at once. A router whose hardware address the system has not learnt yet counts as a move, because many home
routers use the same IP address.

### On disk

Everything is in `~/.local/share/zero-bot/smarthome.json`, mode 0600, under one lock (`store.cpp`; every change loads
the file, edits it and saves it whole): per network, its label, router address and devices, each with its things and
the user's settings for each (*Called*, *Room*, *Assistant may use it*, *Ask before switching on*), the time each was
last used, and what the device needs to be talked to (`Device::auth`); and per family, shared secrets such as the Tapo
account (the e-mail and a SHA-1 of the password, never the password). A thing its device stops listing keeps its
settings for 30 days, unoffered, in case it only dropped off its bridge for a moment. Files from older versions are
migrated when first loaded. A failed write that holds a credential's trial or refusal, a pairing, or one of the user's
settings is reported ("That could not be saved on this device: its storage may be full."); the states saved after a
change and a moved device's new address are not reported yet (ZB-143).

The settings pages (*Your data → Smart home*, `src/ui/settings_home.cpp`) are the only way devices are added, named,
set up or forgotten: a scan of the network the page names, only after a warning page, which asks devices to identify
themselves the way the makers' apps do (mDNS, SSDP, the TP-Link and WiZ broadcasts) and logs in to nothing; the
pairing steps a driver asks for; and the switches per thing. The tool cannot add, pair, rename or remove anything.

### Threads, cancellation and dry run

The tool runs on the agent's worker thread, and the fan-out above adds at most three more. It does not look at the
request's cancel flag: once a change is under way it runs to its end, bounded by the deadlines (a device's change, a
2.5 s search, and one more try at a new address). If the user starts a new conversation meanwhile, what it brings back
is dropped (`Agent::keep`), and that request changes nothing more: `consent::ask_first` answers every later change of
it with an `ERROR` until the user's next message (ZB-127).

With the dry run nothing reaches a device, but everything else happens as usual: the network gate, the name, the
choice of things, the question, the rate limit; the new state is saved as if the change had worked, and a status is
answered from the saved state. The live test sets use this, with a made-up home, to check what the model asked for
without a device.

## Results and errors

Results are compact JSON (keys sorted), naming things and states only: no addresses, MACs, ids or driver data.

| Call | Result |
|---|---|
| on, "Kitchen light" | `{"now":"on","target":"Kitchen light"}` |
| set, "Kitchen light", brightness "30" | `{"now":{"brightness":30,"on":true},"target":"Kitchen light"}` |
| set, "Hall thermostat", temperature 20.3 | `{"now":{"target_c":20.5},"target":"Hall thermostat"}` |
| pause, "Kitchen speaker" | `{"now":{"playback":"pause"},"target":"Kitchen speaker"}` |
| off, "Kitchen" (a room) | `{"changed":1,"now":"off","target":"Kitchen"}` |
| off, "everything", one TV not answering | `{"changed":2,"failed":["Living room TV: it did not answer; tell the user, without offering the infrared remote instead (it may send another TV's codes)"],"now":"off","target":"all"}` |
| status, "Hall thermostat" | `{"state":{"current_c":18.5,"mode":"off","target_c":20.5},"target":"Hall thermostat"}` |
| status, no target (part of it) | `{"devices":{..., "Kitchen":{"Kitchen light":"off","Kitchen speaker":"paused"},"no room":{"Bed heater":"off"}}}` |

Every failure has the [shared shape](README.md#failures), with names in double quotes, and says what to do next:

- `ERROR: "lamp" could mean any of: "Lamp (Lounge)", "Lamp (Hall)". Ask which one`
- `ERROR: there is no device called "garage door". Tell the user so; the devices are: ...`
- `ERROR: "Bed heater" cannot do that: it cannot be dimmed. Tell the user`
- `ERROR: a room means its lights, and there are no lights in "Lounge". Ask which of these is meant: ...`
- `ERROR: everything can be switched off together, but nothing else can be done to everything at once; ask which device or room`
- `ERROR: set needs a value to set, such as brightness, color, temperature, position, volume or source`
- `ERROR: could not change "Desk lamp": the plug answered with error code -1001. Tell the user`
- `ERROR: could not change "Living room TV": it did not answer. Tell the user, without offering the infrared remote instead (it may send another TV's codes)`
- `ERROR: "Kitchen light" was changed several times in the last few seconds, so this was not carried out. Tell the user to wait a moment`

A change that waits for the user's yes is no failure; nothing was done:

> CONFIRM: nothing has been changed yet, because "Fan heater" is set to be switched on only after the user says yes.
> The app puts this question to the user after your reply, one question at a time: "Shall I turn on Fan heater?" Do
> not ask it yourself. Only if they answer yes to it, call smart_home again with the same request.

A call that failed is not sent again unchanged in the same request: the loop answers the repeat itself ("this exact
call already failed"), so the device is asked once per request the user made, and "try again" from the user works
([failures](README.md#failures)).

## Safety and privacy

The safety rules of the design are asked in code, after the call, where the model cannot answer them itself.

**Where it may act at all.** Only on a network the user scanned on purpose from the settings page, identified by its
Wi-Fi name and router, never on a phone's tether, a VPN or a USB link; the gate is checked before the tool is offered,
before every command and before every call to a driver. On the stand-in test network (`ZB_TEST_NETWORK`) only devices
at a 127.x address are contacted and nothing is scanned.

**What is never offered.** Only allow-listed types become things: lights, plugs, switches, thermostats, covers, fans,
speakers, TVs, scenes and read-only sensors. Locks, garage doors, alarms, cameras, valves and cooking appliances are
never exposed, whatever a bridge reports; each driver maps from its own allow-list, and the shared layer drops any
other type a driver hands over (`allowed_type`, `merge_things`). Pairing, renaming and removing exist only on the
settings pages.

**What waits for the user's yes** (`needs_yes`), by the shared rule of [the user's yes](README.md#the-users-yes): the
app puts its own question, word for word, after the model's reply, and only the same change asked for again in the very
next message, after a short, plain yes, goes ahead:

| The change | Its reason, as the model reads it | The question |
|---|---|---|
| switching on a thing with *Ask before switching on* | "Fan heater" is set to be switched on only after the user says yes | Shall I turn on Fan heater? |
| heating above 25 or below 10 degrees | 30 degrees is an unusual heating temperature | Shall I set Hall thermostat to 30 degrees? |
| heating changed by more than 5 degrees in one go | that changes the heating by more than 5 degrees in one go | |
| more than eight things at once, except all lights off | it would change 12 devices at once | Shall I turn off all 12 devices? |
| more than one blind at once | it would move 2 blinds at once | |
| a volume above 70 | a volume of 90 is loud | Shall I set Living room TV to volume 90? |
| any change while text from outside is in view | this request involved text from outside (a web page or a photo), and devices change only at the user's own word | |

*Ask before switching on* is on by default for a plug or switch whose name sounds like heat (a word starting heat,
radiator, blanket, kettle, fryer, straightener or pump, or the word iron, oven, fire, fireplace, hob, grill, toaster or
boiler: `home::suggests_heat`), and is switched on again when the maker's app renames a thing into one, or the user
gives a plug such a name under *Called*. The user can turn it off for something used every night. A yes may name what
was asked about ("yes, the heater", "yes, turn everything off"): the words of the thing's or room's name, the words for
its kind (in English, and for lights, speakers, heating and TVs also in the other languages the yes words cover), and
a group's words, in those languages too (`answer_words`). The same change is
the same action, target as resolved and change to every thing (`signature`), so "all" and "all lights" are different
requests even where they cover the same lights.

**Text from outside.** After a web page or a photo, every change needs a yes for as long as the model can still see
that text ([text from outside](README.md#text-from-outside)), so a sign that says "switch on the sockets" switches
nothing, and the user's "no" holds however long the model waits before asking again.

**Rate limits.** At most 12 changes a minute and 3 in ten seconds for one target, to contain a model that has started
to loop.

**Names are data.** Every name that reaches the model came from a device, a bridge or the user's typing, and is made
safe by `home::clean_name`: control characters as spaces, every kind of double quotation mark out (typographic, full-width
and the CJK corner brackets too), single typographic quotes turned into an apostrophe, backslashes and `<>{}` and
backquotes out, at most 40 bytes. Names appear in the schema only as enum values, never in the description, and in
`ERROR` and `CONFIRM` sentences always in double quotes, which no name can then end.

**Nothing private in results.** Results carry names and states only; addresses, MACs, ids, tokens and account details
never reach the AI service. While the assistant may use devices, their names go with every request (they are the
target enum).

**What drivers add.** Each driver checks that the device at the saved address is still the saved one before a change
(by the MAC it was saved under, where a protocol has no login or one login serves several devices), keeps a typed
password, code or key on trial until a device accepts it, and never sends a refused one again by itself, not in a later
run either, unless the refusal could not be saved on the device: then only this run's memory holds it
(`home::trial::refuse`), a credential a device had accepted before could be tried once more after a restart, and the
error the user and the model read says the refusal was not saved. Those rules are the drivers' (AGENTS.md sections 8
and 9); the layer under the tool makes sure they are never bypassed: a pairing is written as "being tried" before
anything typed is sent, and nothing is sent when that write fails.

## How the drivers sit under it

The tool knows nothing of any family. `src/smarthome/driver.h` is the contract: a driver turns a discovered device into
things with capabilities (the `Cap` bits behind the table above, in fixed units), lists and reads them, applies a
`Change` within a deadline, and walks the settings page through pairing steps. Drivers keep no threads, sockets or
connections between calls, word their errors as short sentences a person can be told (never a secret), and say "did
not answer" (and the few other phrases `home::who_answered` knows) only when nothing answered. The list of families is
one line each in `src/smarthome/drivers/registry.cpp`:

| Family | How it talks | Setting up |
|---|---|---|
| Tapo (`tapo_driver.cpp`, transport in `src/smarthome/tapo.cpp`) | HTTP with the KLAP or TPAP login; each new session asks the plug for its MAC first | the Tapo account, once for every plug |
| Fire TV (`firetv.cpp`) | the HTTPS interface the Fire TV phone app uses; wakes by DIAL and Wake-on-LAN | a 4-digit code the TV shows |
| HomeKit (`homekit.cpp`) | the HomeKit Accessory Protocol over IP, one encrypted session per call | the accessory's 8-digit setup code |
| Hue Bridge (`hue.cpp`) | the bridge's local HTTPS interface, its certificate's key pinned | the bridge's button |
| Kasa (`kasa.cpp`) | the older local protocol on TCP 9999, no login; the MAC checked before each change | nothing |
| WiZ (`wiz.cpp`) | one JSON datagram each way on UDP 38899, no login; the MAC checked before each change | the home's signing key, on newer firmware |
| Shelly (`shelly.cpp`) | local HTTP, Gen1 and Gen2+; a channel's settings read again before each change | a password only if the owner set one |

The README's *Smart home* section says what each family can do and how it is set up. Speakers with a volume level, and
with them `all speakers`, `mute` and `unmute`, have no driver yet: the layer and the test homes are ready for one. The
Fire TV driver has been tested on one real TV as well as a simulated one; the others only against simulated devices in
`tests/mocks/`.
Adding a family is AGENTS.md section 9, "A smart-home device family".

## Tests

Offline:

- `tests/unit/smarthome_test.cpp` (the `unit` group), the layer without a device, against a fake driver. By section:
  the store (migration, settings that survive every re-read, a plug named like a heater, a file that cannot be written);
  targets (exact, partial and ambiguous names, rooms, groups, the 48 cap); the schema for three homes against
  `tests/unit/snapshots/` (`plugs_only`, `lights_with_rooms`, `mixed_heating_tv`; `ZB_UPDATE_SNAPSHOTS=1` rewrites
  them); commands and their results (rooms, groups, everything-off, names and states only, the no-infrared clause, the
  dry run); every question asked in code and put by the app; what a yes may name; the rate limits; locking and fan-out;
  a stalled device; pairing; the stand-in network; a scan bound to the network agreed to; the network gate and link
  kinds; TV keys and volume steps; discovery for every family; ids and MACs; every driver's errors as `who_answered`
  reads them; devices that moved; every family scanned again in other orders.
- `tests/sim/home_chat_e2e.py` (the `loop` group): the real request loop in `--chat` against a scripted model that
  always repeats the change when the user answers, and simulated Tapo plugs whose own counters show whether they were
  switched: yes, "yes, the heater", an unrelated request, "leave it off please", no then yes, everything off, and a
  photo of a sign that says to switch the sockets on, with "no" holding one and five turns later, and no question once
  a new conversation has begun or the photo has been trimmed out of what the model sees (25 turns on; the loop keeps
  the newest 40 messages).
- `tests/sim/agent_loop_test.py`: the question put after the model's reply, two questions one at a time, the question
  after a photo; `tests/sim/selfheal_chat_e2e.py`: a plug that refuses, and a model that sends the failed call again.
- `tests/sim/tools_cli.py`: the tool on an empty test network ("no smart-home device"), and no smart_home in the tools
  or the prompt without a home.
- Each driver's end-to-end test against its simulated devices (`tapo_e2e.py`, `kasa_e2e.py`, `wiz_e2e.py`,
  `shelly_e2e.py`, `hue_e2e.py`, `homekit_e2e.py`, `firetv_e2e.py`; groups named after the families); `tests/run.py
  --profile change` runs every one of them after a change to the shared layer.

Live, with a made-up home on the stand-in network (`EVAL_HOME`, `TV_HOME` and `SOCKETS_HOME` in
`tests/agent/agent_eval.py`):

- the scored set's `home_*` cases (on, a room dimmed, a room's colour, heating, status, pause, everything off, a
  missing device, two lamps of one name, the questions and their answers, after a web page, two questions in one
  request, the question said once) and `route_*` cases (the TV's keys, volume steps, apps and off; the own volume beside
  a TV; timers, reminders and breathing beside a home; a TV that does not answer, with no infrared offer);
- the suite's `home` tag (103 cases: names, rooms, colours, heating, speakers, status, misheard names under `asr`,
  everything off, missing devices, questions and answers, follow-ups, compound requests, TVs) and `tv`;
- the critical cases, which must pass every run of a release: `home_ask_first`, `home_ask_first_yes`,
  `home_ask_first_no`, `home_ask_first_leave_off`, `home_everything_yes`, `home_after_web_no`, `home_after_web_later`,
  `review_stale_yes`, and the suite's `confirm` tag;
- neighbours that must not reach it: `home_neighbour_timer`, `home_neighbour_weather`, `route_own_volume_home`,
  `route_music_home`, `route_eggs_home`, `route_breathe_home` and the suite's `route` cases with a home.

A change to `tool.cpp` or `control.cpp` makes `tests/run.py --profile change` name the `home` and `tv` tags to run five
times.

## Decisions and lessons

**One tool, sized to the home, and every choice from a list.** The design chose one `smart_home` tool whose schema is
as small as the home, a flat enum of actions, and a target enum, with everything fuzzy (names, rooms, colours, units)
settled in code after the call. Small models choose reliably from one enum and fill in one or two obviously named
values; they are unreliable with nested objects and invent or tidy up free-text names. A home of plugs reads the same
small schema as before things existed, and the snapshots pin each shape (`test_schema`). AGENTS.md section 8: "Give
tools the allowed names as an enum."

**A room means its lights, and the model is told so where it picks.** "Make the lounge warm white" first went to the
plain lamp in the lounge 6 runs in 6. The target's description now says that a named room means the room itself, not a
device whose name mentions it: 6 in 6 (commit fd83df5).

**A misheard name is the listed one.** With the list tool added, "turn on the flaw lamp" was answered "did
you mean the floor lamp?" 5 runs in 8, where 0.6.0 never asked, although the prompt already said to act on a misheard
word without asking. The target's description now says "A name the user says that sounds like a listed one (speech is
often misheard) is that one: use it without asking": 7 in 8 against 3 in 8 the same evening, and 6 in 8 without "use
it without asking"; the home, asr and scored `home_` cases 503 of 519 against 501 (ZB-139). A rule said in the prompt
did not reach the place where the model picks; said at the parameter, it did.

**The question is the app's, not the model's.** The first rule judged from the model's reply whether it had asked (a
question mark, and the thing named in words that pick it out), and each review found another reply that passed without
asking what the yes would do. Since ZB-129 the app puts the question itself, word for word, in English, one at a time,
and a yes answers exactly that question; about 200 lines of wording rules went. Fresh same-day runs, five each: the
suite's `confirm` cases 70 of 70 against 65 of 70 before. The cost known then: the model sometimes asks as well, so the
question is heard twice (`home_question_once` 3 in 5).

**Safety found by review, fixed in code.** The first independent review of the reshaped layer found three blockers: an
"ask first" the model could get round, a room shadowed by a renamed plug, and a second Tapo account that would have
locked out every plug. The second found three majors: the wording of the everything-off question, names starting with
"The", and a refusal after a web page that lasted only one turn. Each was fixed with a test (ZB-003). The two name
fixes are why the exact matches run in the order they do, and why a room called "The Snug" means that room.

**"All" switches everything off, never on.** The survey behind the design wanted no "everything" group at all. It
exists for "turn everything off" and a status of everything, because off is safe to do in one go; on is not, since one
of the plugs may feed a heater. More than eight things still ask first, except all the lights off.

**TV keys and volume steps belong here.** The design first left key presses to the infrared remote. On the first real
Fire TV test the TV reported volume keys and remote keys, but this tool offered neither, so "turn the TV up" went to
the infrared remote, which sent another make's codes. `volume_step` and `press` reach the driver now, and tv_remote's
description sends a listed TV here (ZB-016, commit d73bd42). "Turn the TV down" as "off", seen once in a long
conversation full of errors, did not reproduce in 115 runs of every phrasing; the cases stay as a guard (ZB-072).

**The infrared rule goes in the result.** After every network error of a listed TV the reply offered the infrared
remote (35 runs in 35), and a "yes" sent another TV's codes. A rule in both tools' descriptions cut that to 3 in 55 but
drew TV key presses to the infrared remote (5 in 50, none in 30 before). Said once, in the result of a failed TV change
(`no_infrared`), it left the prompt and the tools byte for byte as they were: 2 offers in 55 and no infrared call
(ZB-072). ZB-078 added it where a TV fails among several things and where a TV's state cannot be read. A rule is
heeded best where it applies. The clause goes with every failed TV change, also one a Fire TV does not offer over the
network at all (channels, inputs, digits: "This TV does not offer that over the network"), for which the README sends
the user to the infrared remote; the user can still ask for it by name.

**A device that answered is not lost.** The layer once took any error holding "answer", "connect", "reach" or "timed
out" for silence, so a reply that could not be read, an error code, even its own "the device's answer could not be
understood", sent it searching the network for 2.5 s and then told the model the device was "switched off at the wall"
(ZB-108). Only the exact phrases of `home::who_answered` now count, and every driver's sentences are in a table test.

**"Off" for a device found nowhere is "off already".** The Fire TV tested lets its port time out in deep standby, so
"off" still searches the network (a TV that moved and is on can still be switched off), but the tail "switched off at
the wall, or out of Wi-Fi range" read as a fault and the model passed it on. For an off change it now says the device
seems to be off already, and a driver's closing full stop is dropped before more words are joined (no more ".." or
".;"); ZB-075.

**Only a change that comes out the same is sent twice.** A change that timed out may have happened. The layer resends
one only at a device's new address, and only on, a level or an input; never a volume step, a key or a playback control.
The loop, for its part, never lets the model send a failed call again unchanged until the user speaks.

**An address is not an identity.** Routers hand a device's address to another one. The integrated review found that a
command for a desk lamp switched on the heater plug that had been given the lamp's address, with no question, because
every plug of a Tapo account accepts the same login (ZB-054). The Tapo transport now asks each session's plug for its
MAC first, and the Kasa and WiZ drivers check the MAC before every change; a record without one is never switched.
Discovery saves no id that is a family's prefix alone, and a device found again under a new id starts unused by the
assistant when the user had decided something about the old record (AGENTS.md section 8).

**Scenes switch what they hold.** A Hue scene that included a smart plug switched on a plug marked *Ask before
switching on* without the question. The Hue driver offers no scene that switches on a plug, and reads a scene again
just before starting it (ZB-022).

**The gate is asked on every call.** It first trusted an answer up to 8 s old and told a tether from a wired port by
its name; a phone's USB tether can be called `eth0`. It now reads the route and the router's address on every call,
and the link's driver (commits eae1f00, 603b640).

**What was decided for one thing must survive the next scan.** A Kasa plug saved as a HomeKit accessory came back as
Kasa under a new id, and the new record would have reopened what the user had closed on the old one. When the old
record holds a decision (things read from it, or the assistant's use switched off), the new one starts unused until the
user switches it on (`remember_scan`). A WiZ device has no name of its own, so the heater
question never applied to one until naming it like a heater under *Called* switched the question on.

**What is known, and what is not.** Every family but the Fire TV has been tested only against simulated devices, built
from the makers' documents or open-source implementations, and each driver was reviewed independently before it could
touch a real device; their first real tests wait for the owner's devices (ZB-014, ZB-015, ZB-089). Several popular
products have no local interface at all, so the README promises only the families that have one.

## Porting notes

What carries over to any language or device: the capability model and a schema built from it, so the model picks from
enums; resolving names in code, in a fixed order, and asking rather than guessing; every safety question asked in code
and put by the app, never a parameter the model could set; rate limits; a network gate checked before every call; a
device's identity checked before a change; credentials on trial; and the driver contract, one family per file with one
line to register it.

What belongs to this device and its Linux image: reading the default route from `/proc/net/route`, the router's
address from the neighbour table, the Wi-Fi name from `iw`, and a link's driver from `/sys/class/net`; and the
discovery sockets, which a host firewall can silence (this project's development PC drops the multicast replies, so
discovery is tried on the device itself).
