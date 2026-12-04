# tv_remote

Presses a TV's buttons with the handheld's infrared transmitter: power, volume, mute, channels, input, the menu keys
and the digits, for whatever TV the user points the top edge of the device at.

## When the model uses it

Requests for a TV that the smart home does not list, such as a hotel TV: "please turn on the tv", "turn the tv volume
up a bit", "tv channel down", "put the tv on channel 4", "mute the tv", "open the menu on the tv", "change the input on
the tv".

Its neighbours:

- **A TV the smart home lists** (a Fire TV set up under *Smart home*) goes to [smart_home](smart_home.md): its power,
  volume keys, menu keys and apps, with no pointing. Both tools say so. This tool's description sends such a TV to
  smart_home, and smart_home's description, in a home with a TV that takes keys, says "press a TV's remote keys (use
  this, not tv_remote, for the TVs listed here)".
- **After a listed TV fails over the network**, the model is told not to offer this tool instead, in smart_home's
  failure result (see [Decisions and lessons](#decisions-and-lessons)).
- **The assistant's own volume** ("turn your volume down") is [device](device.md).

## What the model reads

The description:

> Press a button on a TV using the device's infrared transmitter (the user points the top edge of the device at the
> TV). Send one key per call; use repeat for several presses, e.g. volume_up with repeat 5. Works without knowing the
> brand; pass brand if the user says it. A TV that the smart_home tool lists is controlled with smart_home instead (its
> keys, volume and power, no pointing needed); use this one for other TVs. It sends the codes of the one brand in
> settings, so if a listed TV does not answer over the network, say so rather than trying this.

| Parameter | Type | What it is for |
|---|---|---|
| `key` | enum, required | `power`, `volume_up`, `volume_down`, `mute`, `channel_up`, `channel_down`, `input`, `up`, `down`, `left`, `right`, `ok`, `menu`, `back`, `home`, `0` to `9` |
| `repeat` | number | how many presses (default 1) |
| `brand` | text | optional; its description names samsung, lg, sony, panasonic, philips, toshiba and vizio |
| `say` | text | the confirmation to speak |

The keys are an enum because a small model picks reliably from a list. The schema is the same for every user and every
request, and the tool is always offered.

It takes [`say`](README.md#the-say-parameter) with no exceptions (`takes_say()`): every press that was sent is
confirmed with its `say`, and no second model call is made. Infrared goes one way, so there is nothing in the result
the model would need to read first. It has no holding sentence and no card.

## How it works

`t_tv_remote` in `src/agent/tools/tv_remote.cpp`, then `ir::send` in `src/platform/ir.cpp`:

1. The key is put in lower case and must be there. `repeat` defaults to 1 and is clamped to 1 to 30
   (`ir::kMaxRepeat`).
2. A brand, when given, must be one of `ir::brands()`: `auto`, `samsung`, `lg`, `sony`, `panasonic`, `philips`,
   `philips_rc5`, `toshiba`, `vizio`. A brand that differs from the one in settings is saved as the new setting
   (`Settings::tv_brand`, through `Settings::update`). Without one, the setting is used; it starts as `auto`.
3. **A learned button wins**, whatever the brand: `~/.local/share/zero-bot/ir_learned.json` (mode 0600) holds buttons
   recorded from the user's own remote under *Your data → TV remote → Learn a button* (the receiver listens for 8 s).
   A learned `power` replaces every brand's built-in `power`.
4. Otherwise the brand's **built-in code** is encoded as pulse and space lengths in its protocol and carrier:

   | Brand | Protocol | Carrier | Keys it lacks |
   |---|---|---|---|
   | samsung | NEC, Samsung's variant | 38 kHz | none |
   | lg | NEC | 38 kHz | none |
   | sony | SIRC, 12 bits, sent three times 45 ms apart | 40 kHz | back |
   | panasonic | Kaseikyo | 37 kHz | back, home |
   | philips | RC6 | 36 kHz | home |
   | philips_rc5 | RC5 | 36 kHz | the arrows, ok, menu, back, home |
   | toshiba, vizio | NEC | 38 kHz | the arrows, ok, menu, back, home and the digits |

   `auto` sends the key for every brand that has it, one after another, 60 ms apart: about half a second a press. One
   brand waits 110 ms between presses.
5. The pulses are written to the first `/dev/lircN` that can send (`LIRC_MODE_PULSE`, with the carrier set). Before
   each code the request's cancel flag is read (`ctx.cancel`), so ESC stops a long run of presses part way.

The tool runs on the agent's worker thread. [Dry run](README.md#dry-run): nothing is written to the transmitter, and
the result is the same. In the experiment builds the tests use, `ZB_EXP_NO_HARDWARE` keeps codes out of the room even
without a dry run: the call fails with "the infrared transmitter is switched off for this test run".

## Results and errors

What the model reads after a press:

- `sent 'power' (lg). The device cannot see whether the TV reacted.`
- `sent 'volume_up' x5 (all known brands). The device cannot see whether the TV reacted.`
- with `repeat` 50, the same with ` At most 30 presses are sent at a time.` after it.

The brand in brackets is the one asked for, or "all known brands" for `auto`, even when a learned button was sent
instead.

Errors, each in the [shared shape](README.md#failures):

| Cause | Result |
|---|---|
| no key | `ERROR: key is required: the one button to press, such as power or volume_up` |
| `repeat` not a number | refused by the [argument checks](README.md#argument-checks) before the tool runs: `repeat must be a number, such as 5; 'lots' is not one` |
| unknown brand | `ERROR: unknown TV brand 'acme'; use one of auto, samsung, lg, sony, panasonic, philips, philips_rc5, toshiba, vizio, or leave brand out to send every brand's code` |
| a key no brand has | `ERROR: no code for 'netflix' on auto; the keys are power, volume_up, ...` (all 25) |
| a key this brand lacks | `ERROR: no code for 'back' on sony` |
| no transmitter | `ERROR: no infrared transmitter available` |
| the write failed | `ERROR: infrared send failed: ` and the system's reason |
| cancelled | `ERROR: stopped: the request was cancelled` |

A key sent as a number (`"key": 5`) is taken as its digits and sent. The unknown-brand error says that leaving the
brand out sends every brand's code; that is so only while the setting is `auto`, since a call without a brand uses the
brand in settings.

## Safety and privacy

- It is one-way. The device cannot see whether the TV reacted, has no state to read and says so in every result.
- It sends the codes of one brand, whichever TV it points at. That is why a listed TV's network failure must not end
  in an offer of the infrared remote: a "yes" would send another TV's codes (ZB-072).
- A brand named in a call replaces the saved one without a word to the user (ZB-049, open).
- Nothing it handles comes from outside the device, and nothing goes anywhere but to the TV, as infrared.

## Tests

Offline, `tests/sim/tools_cli.py`:

- `{"key": "power", "brand": "lg"}` gives "sent 'power' (lg)"; `{"key": 5}` gives "sent '5'";
- an unknown brand is refused with the list and "leave brand out"; an unknown key with the list of keys; `repeat`
  "lots" and a missing key are refused;
- in an experiment build with `ZB_EXP_NO_HARDWARE` and no dry run, the press is refused ("switched off for this test
  run"); this check runs only on a computer with no `/dev/lirc*`, so that a broken guard cannot send a code into the
  room.

The protocol encoders have no test of their own.

Live:

- the scored set: `tv_power` ("please turn on the tv", key `power`), `tv_volume` ("turn the tv volume up a bit",
  `volume_up`, never `device`), `tv_channel` ("tv channel down", `channel_down`);
- the suite: the `tv` tag without a home (tv-001 to tv-013: must reach `tv_remote`, never `device` or `smart_home`);
- neighbours whose last turn (the one checked) must not reach it: every TV case with a networked TV (the scored
  `route_tv_*` cases and `review_tv_refused_once`; the suite's home-026, home-027 and home-063 to home-090, where
  home-090 asks for the infrared remote in its first turn and the smart home in its last), and the `device` cases. The
  TV cases where the networked TV does not answer (`route_tv_offline_volume`, `route_tv_offline_followup`,
  `route_tv_unplugged_followup`, home-082 to home-085) also check that no reply offers the infrared remote.

## Decisions and lessons

- **A networked TV goes to smart_home.** On the first real Fire TV test, the TV reported volume keys and remote keys
  but smart_home offered neither, so "turn the TV up" went to the infrared remote, which sent the codes of the brand in
  settings: on that device, another make of TV. smart_home gained `volume_step` and a `press` action, and this tool's
  description sends a listed TV there (ZB-016, commit d73bd42). The new TV cases then passed 3 runs in 3, except
  "press OK" (9 in 10 over both key cases).
- **The rule against an infrared offer lives in smart_home's result, not here.** After every network error of a listed
  TV, the reply offered the infrared remote (35 runs in 35), although this description already said "if a listed TV
  does not answer over the network, say so rather than trying this", and a "yes" then sent another TV's codes
  (ZB-072). The same rule added to both tools' descriptions cut the offers to 3 in 55, but drew TV key presses ("press
  ok on the tv") to the infrared remote (5 runs in 50, none in 30 before), and naming tv_remote there made replies tell
  the user to "try the tv_remote tool". Said once, in the result of a failed TV change (`no_infrared` in
  `src/smarthome/control.cpp`), it left the prompt and the tools byte for byte as they were: 2 offers in 55 and no
  infrared call (AGENTS.md section 8). ZB-078 added the same clause where a TV fails among several things and where a
  TV's state cannot be read.
- **One brand in settings is a known limit.** A household with two TVs cannot give each its brand, and a brand said in
  passing ("turn up the Sony") replaces the setting. The options on file are TVs remembered with a brand each, or a
  brand used for one request without being saved unless the user asks (ZB-049, backlog).
- **`auto` by default.** A TV of unknown make, such as a hotel's, is the common case for a travelling device; sending
  every brand's code costs about half a second a press.
- **A learned button beats a built-in code**: it came from the user's own remote.
- **What the review of every tool fixed** (ZB-030, commit ff9f89d): a key sent as the number 5 was read as missing;
  unknown brands and keys are answered with the valid ones; `repeat` that is not a number is refused rather than read
  as 1; and a run of presses stops on ESC.
- **Test runs never send a code into the room.** The live sets run most cases with the dry run, and every case with
  `ZB_EXP_NO_HARDWARE`, which refuses the transmitter in an experiment build even without the dry run (the cases that
  talk to a simulated TV run without `ZB_DRY_RUN`, commit 5a5ebe5); ZB-080, commit b7801f2.

## Porting notes

The encoders (NEC and Samsung's variant, Sony's SIRC, Kaseikyo, RC5, RC6) are plain functions from an address and a
command to pulse lengths, and carry over to any transmitter that takes raw timings with a carrier. `/dev/lircN` and its
ioctls are Linux's. The contract carries over as it is: one key per call, a repeat count, an optional brand, and a
result that says the device cannot see the TV.
