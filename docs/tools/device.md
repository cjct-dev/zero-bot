# device

Reads and changes the settings of the handheld the assistant runs on: how loud it is, how bright its screen is,
whether it speaks its answers, and a status of the battery, the Wi-Fi, the volume and the brightness.

## When the model uses it

Requests about the assistant itself: "turn your volume down to 40 percent", "you're too loud", "can you speak a bit
louder", "make your screen brighter", "set the brightness to 50 percent", "how much battery have you got left",
"stop reading your answers out loud", "turn your voice back on".

Its neighbours:

- A TV's volume goes to [smart_home](smart_home.md) when the smart home lists the TV, otherwise to
  [tv_remote](tv_remote.md). A smart speaker's volume ("set the kitchen speaker volume to 20") goes to smart_home.
- Starting, stopping and skipping music is [music](music.md); there is no separate music volume, because the device
  volume is the volume of everything the device plays.
- The time zone, which the status reports, is changed by [set_timezone](set_timezone.md).

## What the model reads

The description, whose wording was measured (see [Decisions and lessons](#decisions-and-lessons)):

> Read or change the settings of this device, the one you run on: its volume is how loud you speak and play, its
> screen is yours. setting=status reports battery, Wi-Fi, volume and brightness.

| Parameter | Type | What it is for |
|---|---|---|
| `setting` | enum, required | `status`, `volume`, `brightness` or `spoken_replies` |
| `value` | number | for `volume` or `brightness`: 0 to 100 |
| `on` | boolean | for `spoken_replies`: true to speak answers aloud, false for text only |
| `say` | text | the confirmation to speak; its note says "Omit for status." |

It takes [`say`](README.md#the-say-parameter) (`takes_say("Omit for status.", say_confirms)`). A volume, brightness or
spoken-replies change that worked is confirmed with its `say` and no second model call. A status never is:
`say_confirms` turns it down, because the result holds what the model has not seen yet (the battery level), so the
answer has to be written after the result. It is always offered, last in the list, and has no holding sentence and no
card.

## How it works

`t_device` in `src/agent/tools/device.cpp` reads the settings once (`Settings::get()`, a snapshot) and goes by `setting`:

- **status** builds a JSON object: `volume_percent`, `brightness_percent`, `spoken_replies`, `timezone` (the one set,
  or the system's), `battery_percent` when the fuel gauge gives a reading (`power::battery()`, the bq27220's `capacity`),
  and `wifi` when the device is connected (`net_status::wifi(4000)`). The Wi-Fi line is Network Manager's own list,
  `nmcli -t -f ACTIVE,SSID,SIGNAL dev wifi list --rescan no`, with a 4 s limit: the row of the network it is on, split
  at the colons nmcli does not escape (`net_status::parse_wifi`: a `\:` in a name is the name's own). The model reads it
  as `{"network": NAME, "signal_percent": SIGNAL}` (`wifi_json`): the name cleaned with `clean_text` and capped at 32
  bytes, the signal only when it is a number; off the user's own networks the name counts as text from outside
  ([below](#safety-and-privacy)).
- **volume** clamps the value to 0 to 100 (`num_arg` takes finite numbers only, `clamp_int` brings them into range), saves it with
  `Settings::update`, then sets the output with `audio::set_volume`: `wpctl set-volume @DEFAULT_AUDIO_SINK@`, a 3 s limit.
  That is the volume of the default output, so speech, music and the radio all follow it.
- **brightness** clamps the value to 5 to 100, saves it, and writes it to the backlight (`display::set_brightness`).
  A 0 would switch the backlight off, so the tool cannot leave the screen dark.
- **spoken_replies** takes `on`, or a `value` as a number (0 is off), and saves `Settings::speak_replies`. With it off,
  a spoken request's answer is shown and not spoken (AGENTS.md section 4, "Typed or spoken").

The settings are written to `~/.config/zero-bot/settings.json` (mode 0600) through `Settings::update`, which makes the
change under the settings lock and saves. The tool runs on the agent's worker thread, so the `nmcli` and `wpctl`
subprocesses never hold up the screen. It reads nothing from the internet.

[Dry run](README.md#dry-run): the setting is still saved, but neither `wpctl` nor the backlight is touched.

## Results and errors

| Call | Result |
|---|---|
| `{"setting": "status"}` | `{"battery_percent":82,"brightness_percent":60,"spoken_replies":true,"timezone":"Europe/London","volume_percent":70,"wifi":{"network":"ExampleNet","signal_percent":78}}` |
| `{"setting": "volume", "value": 40}` | `volume set to 40%` |
| `{"setting": "volume", "value": 1e300}` | `volume set to 100%` |
| `{"setting": "brightness", "value": 2}` | `brightness set to 5%` |
| `{"setting": "spoken_replies", "on": false}` | `spoken replies off` |

The volume and brightness results give the value as saved, after the clamp, so a model that asked for 2% learns it
got 5%.

The tool's own errors:

- `ERROR: value is required: a number from 0 to 100` (volume or brightness without a value);
- `ERROR: on is required for spoken_replies: true to speak answers aloud, false for text only`;
- `ERROR: setting must be status, volume, brightness or spoken_replies`.

Wrong types are refused before the tool runs ([argument checks](README.md#argument-checks)): `"value": "nan"` gets
`value must be a number, such as 5; 'nan' is not one`, and `"on": "perhaps"` gets
`on must be true or false, not 'perhaps'`, while `"on": "no"` and `"on": 1` are taken as meant.

## Safety and privacy

The Wi-Fi line carries the name of the network the device is on, which goes to the AI service only when the user asks
for the status. On a hotel's or a café's network that name is someone else's words, so it is cleaned as kept text is
(`clean_text`: control characters as spaces, characters that show as nothing gone), capped at 32 bytes (the most a
Wi-Fi name can be), and given on its own, as a JSON string, apart from the signal (ZB-140).

Off the user's own networks it is also read back as text from outside (`consent::saw_untrusted_text`,
[text from outside](README.md#text-from-outside)): when the network the device is on now (`home::network_now`, the
smart-home layer's own look, cached a few seconds) is not one the user has set up for the smart home (no saved entry
for it, `home::scanned`), or the device is on a phone's tether. A hotel's or a café's name then puts every smart-home
change, memory and list item after it under the user's yes for as long as the model can see it; memories and lists are
kept on any network, so a smart home's absence there is no protection. On a network the user has set up, the name is
the user's own and is not marked, or every status read at home would make every change after it ask (ZB-140, the
coordinator's refinement after review).

## Tests

Offline, `tests/sim/tools_cli.py`:

- the status holds `volume_percent`; a volume of 1e300 is 100%; `"nan"` is refused; a brightness of 2 is 5%;
  `spoken_replies` without `on` is refused; an unknown setting (`wifi`) is refused;
- the status with a stand-in `nmcli` on the path whose network's name holds an escaped colon, a zero-width space, a
  control character and more than 32 bytes: the name comes out cleaned and capped, the signal as a number;
- the runner's boolean rule on this tool: `"perhaps"` refused, `"no"` and `1` taken as meant.

Offline, `tests/unit/core_test.cpp`, `test_wifi_list`: nmcli's rows read, escaped colons and backslashes included.

Offline, `tests/sim/agent_loop_test.py`, `wifi_name_off_the_users_network`: with a stand-in `nmcli`, a status read on a
network the user has not set up makes the memory asked for next wait for the user's yes; on the user's own network (the
stand-in network saved with a home) it is saved at once.

Live:

- the scored set (`tests/agent/agent_eval.py`): `volume` ("turn your volume down to 40 percent", never `tv_remote`),
  `route_own_volume_home` (the same with a smart home that has a TV and a speaker: never `smart_home` or `tv_remote`),
  `route_own_volume_tv_home` ("turn your volume up" beside a networked TV);
- the suite: the `device` tag (device-001 to device-011, each must reach `device` and not `tv_remote`), and route-003,
  route-009 and route-011 with a smart home present;
- neighbours that must not reach it: `route_speaker_volume` and the TV volume cases (`route_tv_volume_steps`,
  `route_tv_down_plain` and the TV volume cases among the suite's home-063 to home-090), which must not call `device`.

## Decisions and lessons

- **The description says whose volume and screen they are.** It used to say only "this device's own settings". When
  the list tool came in, "can you speak a bit louder" (device-004) got "I can't change my voice volume",
  with no call, in 6 runs of 8 (2 in 8 called `device`, against 7 in 8 on the main branch), and "make your screen
  brighter" (device-005) called it in 5 runs of 8 (7 in 8 on main). The second look let those replies through. Saying
  "the one you run on: its volume is how loud you speak and play, its screen is yours" made both 8 in 8 (commit
  91d03ac, during ZB-124). No word about this tool had changed: a longer tool list moved its routing (AGENTS.md
  section 8, "A longer list of tools moved behaviour").
- **spoken_replies never toggles.** It once flipped the setting when `on` was missing. A `say` is written before the
  call ("Spoken replies are off now"), so the outcome has to be what was asked for; without `on` the call is refused
  (ZB-030's review of every tool, commit ff9f89d).
- **The status does not rescan Wi-Fi.** It once asked Network Manager to scan again: that takes seconds, and on this
  board's radio, which Wi-Fi and Bluetooth share, a scan also interrupts Bluetooth audio. The list Network Manager
  already has is enough for "which network am I on" (ZB-030).
- **Numbers the model sends are clamped only once they are finite.** Converting a double that is not finite or not in
  range to an int is undefined, and it crashed another tool (`date_info`); `clamp_int` takes finite values and brings
  them into range first (AGENTS.md section 8, "The model").
- **The status's `say` is not spoken.** The battery level is in the result, not in anything the model wrote before
  the call, so a confirmation written up front could only guess it.

## Porting notes

The contract carries over: four settings, a status as one JSON object, never a toggle, and no confirmation for the
status. The plumbing does not: the volume goes through PipeWire's `wpctl`, the Wi-Fi through Network Manager's `nmcli`,
the battery through this board's fuel gauge in `/sys/class/power_supply/`, and the brightness through its PWM
backlight in `/sys/class/backlight/`.
