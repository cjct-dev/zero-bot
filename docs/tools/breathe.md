# breathe

Starts a guided breathing exercise that takes the whole screen once the assistant has finished its sentence: box
breathing, slow breathing or calming sighs, five minutes unless the user says otherwise.

## When the model uses it

When the user says they are stressed, anxious, overwhelmed, cannot settle or sleep, or asks to meditate, breathe or
calm down: "I'm feeling really stressed right now", "I can't sleep", "help me calm down", "can we do a three minute
breathing exercise", "je suis très stressé".

Its neighbours:

- **[radio](radio.md)'s focus mode.** "Help me focus", "help me study" and "I need something to concentrate to" play
  the station tagged `focus` and must not start a breathing exercise; "help me relax", "help me breathe" and "help me
  calm down" must start one and must not play the radio. The radio tool's description names the focus phrases; the
  breathing tool's names stress and calm.
- **[timer](timer.md).** "Set a focus timer for 25 minutes" is a timer. The exercise counts its own time.
- **[memory_save](memory_save.md).** "I'm stressed" is a state of the moment, not a lasting fact about the user: the
  suite's breathing cases also check that nothing is remembered.

## What the model reads

The description, word for word: "Show a guided breathing exercise on the screen, which paces the breath. Use it when
the user says they are stressed, anxious, overwhelmed, cannot settle or sleep, or asks to meditate, breathe or calm
down. Start it straight away; do not ask which kind or for how long unless they bring it up, and do not give advice
instead."

| Parameter | Type | What it is for |
|---|---|---|
| `pattern` | enum `box`, `calm`, `sigh` | box: in, hold, out, hold for four seconds each (the default). calm: in for four, out for six. sigh: two breaths in and one long breath out, "good for winding down" |
| `minutes` | number | 1 to 20; left out, the usual five |
| `say` | text | the sentence spoken once the exercise is set to start |

It takes `say` ([the say parameter](README.md#the-say-parameter)) with no exceptions: every call that works is
confirmed with its say, without a second model call. Nothing can go wrong once the arguments are read, so the
confirmation is fully known up front. It is always offered; no holding sentence (it returns at once).

## How it works

`t_breathe` in `src/agent/tools/breathe.cpp` reads the pattern and the minutes and hands them to the screen through
`tools::Context::on_breathe`. The rest is not the tool's:

- **The timing** is in `src/core/breath.{h,cpp}`, with no drawing, so that it can be tested without a screen.
  `breath::pattern` gives box (4, 4, 4, 4 s), calm (4 s in, 6 s out: six breaths a minute) or sigh (2.5 s in, 1.2 s
  "sip in a little more", 6.5 s out). It also takes `slow` and `coherent` for calm and `sighing` and `cyclic` for sigh,
  and anything else is box: the runner only brings an enum value's capitals into line
  ([argument checks](README.md#argument-checks)) and lets other words through. `breath::clamp_minutes` makes the
  length 1 to 20, five for anything not a sensible number (NaN, under half a minute), and caps a huge value before
  rounding it. `breath::session_ms` ends the session on a whole breath, at the end of the cycle in which the time runs
  out: five minutes of box breathing is 304 s, 19 breaths. `breath::at` says, for a moment of the session, which step
  it is in, its seconds left, and how full the breath is (eased at both ends).
- **The start** waits for the reply. `Agent::Turn::run` wires `on_breathe` to the app's event (`AgentEvents::breathe`),
  which `App::wire_agent` (`src/ui/app.cpp`) posts to the UI thread as a pending pattern and length. `App::periodic`
  (`src/ui/app_status.cpp`) starts it only once the microphone is closed, the agent is idle with nothing queued and
  the speech queue is done, so the user hears the whole sentence first. It then closes settings and any text being
  typed, wakes the screen and keeps it lit for the whole exercise; an alarm's banner stays in front.
- **The screen** is `BreathView` (`src/ui/breath_view.cpp`): the breathing scene over the whole screen with *Dynamic
  art* on, a counter on black with it off (README, Breathing exercise). A soft chime sounds when the last breath is
  done.
- **Keys** (`App::breath_key`, `src/ui/app_keys.cpp`): ESC ends it; TAB ends it and starts listening, "since wanting
  to say something is a fair reason to stop"; every other key is ignored, so that a stray press does not break the
  calm.

Nothing is written to disk and nothing goes over the network. In the command-line build there is no screen and
`on_breathe` is unset: the tool returns its result and nothing is shown. There is nothing for
[dry run](README.md#dry-run) to stop.

## Results and errors

A result, as the model reads it when it gave no say:

```json
{"minutes":5,"note":"The exercise appears on screen as soon as you finish speaking, and the user follows the screen. Say one short, calm sentence and nothing more.","started":"Box breathing"}
```

The tool itself never fails. The only errors are the runner's ([argument checks](README.md#argument-checks)): a
`minutes` that is not a number ("minutes must be a number, such as 5; 'a few' is not one"). Empty text for `minutes`
counts as not given, so it becomes five.

## Safety and privacy

Nothing beyond the shared rules. It changes nothing outside the app, keeps nothing and sends nothing.

## Tests

Offline:

- `tests/unit/core_test.cpp`, `test_breathing`: each pattern's cycle, a session ending on a whole breath (304 s for
  five minutes of box breathing, exactly six calm breaths in a minute), the steps and their seconds, the level eased
  and finished empty.
- `tests/sim/tools_cli.py`, `run_all`: `minutes` of "a few" refused by the runner, "" read as five, `1e300` capped
  at 20.
- `--shots` (`src/ui/shots.cpp`): the breathing screens, with the art and as a counter, and `breathing_rules_ok`
  (the scene end to end through `follow_art`). `tests/unit/art_test.cpp` holds the breathing scene's frames and what
  it may send the panel.

Live: the scored set's `stressed`, `meditate`, `breathe_minutes` (three minutes asked, `minutes` 3 sent),
`route_breathe_home` (with a smart home: not `smart_home`, not `timer`), `radio_focus_vs_relax` and
`radio_focus_vs_breathe` (breathing, not the focus station). The suite's tag `breathe` (13 cases, one in French), and
`route-013` ("help me calm down": breathing, not radio). The neighbours that must not reach it: the focus cases
(`radio_focus_help`, `radio_focus_study`, `radio_focus_concentrate`, suite `radio-001` to `radio-007`).

## Decisions and lessons

- **Start at once, no questions, no advice.** A person who says they are stressed is helped by the exercise, not by a
  question about which kind they want or a paragraph of tips; the description says so in as many words, and the result
  asks for "one short, calm sentence and nothing more".
- **Five minutes by default.** The code's own note (`breath.h`): analyses of breathing practice find sessions shorter
  than five minutes less effective, and no clear gain from longer ones. The cap of 20 keeps a slip ("an hour") from
  holding the screen.
- **Whole breaths.** A session that stopped mid-breath would end on a held or half-taken breath; it runs on to the end
  of the cycle instead.
- **After the sentence, not over it.** The exercise takes the whole screen; started at once it would cover the answer
  the user is still hearing. The app waits for the speech queue to finish.
- **The description says what the screen does, not what it looks like.** The first exercise was an orb, and the
  description and the result told the model so; when the orb became a scene, the model could still pass on "follow the
  orb". Both now say the screen paces the breath. Live, the 13 breathing suite cases and the 4 scored ones, five runs
  each: 85 runs in 85 passed, and no answer mentioned an orb (ZB-064).

## Porting notes

`breath.{h,cpp}` is plain timing with no platform in it and carries over as it is. What belongs to this device is the
full-screen view, keeping the screen lit, and the rule that the exercise waits for the spoken reply; any port with a
screen and a voice needs that ordering too.
