# Zero Bot playbook: a tool-calling voice assistant on a small device

This is for someone building a voice assistant that calls tools, on a small device, in any language, who may never read
Zero Bot's code. It leads with the agent architecture that worked best here, says why each part is there and what it
cost, and says what was tried and did not work, with the measurements. It is written so that the architecture can be
changed one measured step at a time, and carried to another language or another device.

It stands on its own, but it does not repeat the detail kept elsewhere: [AGENTS.md](../AGENTS.md) (the code's layout,
threads, locks and every lesson in full), [tests/README.md](../tests/README.md) (each test and switch) and
[docs/tools/](tools/README.md) (one document per tool, and the rules every tool shares).

**The architecture in brief.** Each line is a section below.

1. A thin client: the device does the screen, sound, tools and every safety rule; one service does transcription, the
   chat model, speech and vision (section 2).
2. Native tool calling, with every tool in every call, so the service's cache of the prompt's prefix holds (3.1).
3. The model's reasoning switched off for speed, and a reply that calls no tool held back and checked once before a word
   of it is spoken: the second look (3.2, 3.3).
4. Claims of "done" that no tool call backs are caught by pattern before they are spoken (3.4).
5. An action tool takes the sentence to speak once it has worked (`say`), so success costs one model call, not two;
   what that sentence claims is checked against what the call did (3.5).
6. A budget of eight rounds a request; a system prompt that stays byte for byte the same, with the clock on each user
   message; answers spoken sentence by sentence as they stream (3.6 to 3.10).
7. What the user says while a request runs steers it, and stops any call not yet made (3.11). A failure is never left
   in silence, and a failed call is not made again unchanged in the same request (3.12).
8. Every rule that matters is enforced in code: the app itself asks the question an action waits on and binds the
   user's yes to it; text from a web page or a photo makes every change and memory wait for a yes (section 4).
9. Each control that exists only because the model is small can be switched off in the test build and its worth
   measured (3.13). Every choice was judged on live test sets with a paired gate and a held-out seed (section 7).

Contents:

1. [What this is](#1-what-this-is)
2. [The shape](#2-the-shape)
3. [The request loop that worked](#3-the-request-loop-that-worked)
4. [Safety in code, not in words](#4-safety-in-code-not-in-words)
5. [Designing tools for a small model](#5-designing-tools-for-a-small-model)
6. [What did not work](#6-what-did-not-work)
7. [Measuring it](#7-measuring-it)
8. [Bringing up a new device](#8-bringing-up-a-new-device)
9. [Porting to another language or device](#9-porting-to-another-language-or-device)
10. [How the work was run](#10-how-the-work-was-run)
11. [Where to look](#11-where-to-look)

## 1. What this is

Zero Bot is a pocket voice assistant for the M5Stack CardputerZero. The user presses TAB, speaks, presses TAB again; the
app transcribes the speech, runs a tool-calling chat model, and speaks the answer. Typed input works too, and a typed
question is answered on the screen only. It keeps a calendar, reminders, timers, lists and memories, plays music and
radio, works a TV and smart-home devices, takes photos and looks things up. It is a native C++17 app drawing with LVGL
9 to the framebuffer. All of the "intelligence" comes from one OpenAI-compatible service that the user configures:
chat with tool calling, speech to text, text to speech and vision. The device is online-only by design.

The device is a Raspberry Pi CM0 (four Cortex-A53 cores at 1 GHz, about 350 MB of usable memory), a 320 by 170 screen
driven over SPI, a small keyboard, a weak microphone, a tiny speaker, a camera, an infrared transmitter and a battery.
Section 8 says what each of those meant for the code.

Words used throughout:

- **request**: what the user asked, with anything they added while it was worked on;
- **round**: one call of the chat model within a request, with its tools; a request may take up to eight (a second look
  is an extra call within its round);
- **deciding call**: the first round after the user last spoke, which decides whether to answer or call a tool;
- **draft**: a reply held back before anything of it is spoken;
- **second look**: the check of a draft that called no tool (3.2);
- **say**: a confirmation sentence the model passes with a tool call, spoken when the call works (3.5);
- **heard**: an answer that is spoken (the request had spoken input and spoken replies are on), not only shown;
- **prefix cache**: the service's reuse of a prompt's unchanged beginning from the call before (3.1);
- **first words**: the time from a request reaching the loop to the first text of its answer (below);
- **scored set**, **generated suite**: the two live test sets, hand-written and generated; **held-out run**: both
  run on a seed of the stand-in web that no day-to-day run uses, judged against fixed **floors**; **critical case**:
  one that must pass every run (section 7).

The figures that frame it, at version 0.7.0 (4 December 2026):

| What | Figure | Source |
|---|---|---|
| Tools | 25; 22 offered to a plain set-up, 23 with a smart home, `web_search` and `radio` once set up | `src/agent/tools/registry.cpp` |
| First request of a plain question | about 26 kB: a 6.8 kB system prompt and 19.4 kB of tool definitions; a test fails it above 34,000 bytes | the request dump; `tests/sim/agent_loop_test.py` |
| Prompt per model call | about 7,000 to 8,000 tokens, 94 to 97 % of them served from the service's prefix cache | the live sets' trace |
| First words, all turns | median 2.5 s, 90th percentile 4.4 s | 0.7.0 release run |
| A tool confirmed by its own sentence (one model call) | median 1.9 s | same |
| A reply with no tool (draft, then the second look) | median 2.9 s | same |
| Scored live set | 160 of 163 cases in one run | same |
| Generated live suite | 643 of 655 cases in one run | same |
| Held-out run (a seed no day-to-day run uses) | scored 96.9 %, suite 97.3 %, web cases 93.9 %; floors 93, 95 and 93 % | same |
| Critical cases (a change that must wait for the user's yes) | 22, every one passing every run | same |
| Offline checks | 56,939 unit checks, 1,502 tool checks, 454 loop checks, 101 golden screens, seven simulated device families | same |
| Code | about 44,600 lines in `src/`, about 51,000 in `tests/` (`wc -l`, headers included) | the tree at 0.7.0 |

The latency figures are the live sets' "first words": a typed request sent by the screenless test build on a PC to the
live service, timed to the answer's first text. Recording, transcription and speech synthesis come on top of them. The
time from the end of speech to the first spoken word was never measured end to end on the device; section 2 gives the
steps that were measured.

The chat model behind these figures is a small open-source model, used with its reasoning switched off. Nothing in the
code is tuned to it by name, and nothing in this document names it: the owner's rule is that a new model is a settings
change and a re-run of the test sets (section 7).

**How to read this.** Sections 2 to 4 are the architecture, 5 and 6 how tools are written and what failed, 7 how any
of it was judged, and 8 and 9 how to bring it to a new device or language.

## 2. The shape

![How a request flows: the device, Agent::Turn, the tool layer and the AI service](architecture.svg)

The diagram shows the whole system on one screen; the Mermaid chart below follows one spoken request through it.

### An online-only thin client

The device does the screen, the keys, the sound, the camera, the infrared, the files, every tool and every safety rule.
The service does the language: transcription, the chat model with tool calling, speech synthesis and vision. The app
asks one OpenAI-compatible address for all of them:

- `POST /chat/completions`, streamed, with tools and `tool_choice: "auto"`;
- `POST /audio/transcriptions`, sent as MP3 at 32 kbit/s (WAV if the service refuses it);
- `POST /audio/speech`, asked for Opus (raw PCM if the service refuses it);
- vision: a photo and a question sent to a vision model, whose text answer is the `look` tool's result;
- `GET /models`, read at each start to choose models by the use each is labelled for.

Why a thin client, on this hardware:

- **Memory and processor.** About 350 MB, part of it in swap, on four 1 GHz cores: no model of any use runs on the
  device. Starting a heavy helper program costs 1 to 3 s (ffmpeg 0.9 s warm, 3 s cold; the camera program 2.1 s), so
  even the helpers are kept to a minimum.
- **The link.** On a phone's Bluetooth tether uploads ran at about 10 kB/s. That is why speech goes up as MP3 and
  comes back as Opus, why a smaller photo is taken on a tether, and why the request size has a tripwire. A spoken
  exchange is about 150 kB: 15 to 20 kB of speech up, about 51 kB of chat requests up (the median of the live runs),
  60 to 100 kB of speech down (ZB-111).
- **No offline fallback.** Without a network there is no inference. An offline mode would be a second, worse product;
  the app says the service is unreachable instead.

The service is the user's choice, and the app picks models only from what the service labels them for: the chat model
only from those labelled `chat` (an unlabelled one was once an embedding model, ZB-088), and a model the service no
longer lists is replaced by the one labelled for that use (ZB-119).

### One spoken request

```mermaid
flowchart TD
    A["TAB: the recorder opens"] --> B["TAB again: 16 kHz mono, gain and level evened out"]
    B --> C["Transcription, MP3 up"]
    T["Typed text, ENTER"] --> D
    C --> D["User message: time stamp, numeric dates spelt out, context note"]
    D --> E["Model call: system prompt, history, every tool; streamed; reasoning off"]
    E -->|"deciding call, no tool call"| F["Draft held"]
    F --> G["Second look: same messages, the draft, a checklist"]
    G -->|"OK"| H["Claim guards"]
    G -->|"tool call"| I
    E -->|"tool calls"| I["Tools in order: arguments checked, consent, result"]
    E -->|"text after tools"| H
    H -->|"claims what nothing backs"| E
    I -->|"every call worked with its say, or waits for a yes"| J["Confirmations, then the app's question"]
    I -->|"otherwise"| E
    H -->|"stands"| K["Sentence queue"]
    J --> K
    K --> L["Speech service, Opus down, sentence by sentence"]
    L --> M["Speaker; music held until the answer ends"]
```

Text streams to the screen as it arrives. Sentences go to the speech queue as they complete, so the first sentence is
being spoken while the model is still writing the rest. A draft held for the second look is shown and spoken only once
it stands.

### Where the time goes

Only measured figures; the steps nobody measured are marked so.

| Step | Measured | Where and how |
|---|---|---|
| Recording to transcript | not measured | |
| A model call's first byte, prefix cached | median 0.95 to 1.1 s | PC, live service, the trace |
| The same, prefix not cached | about 7 to 8 s | the same |
| A deciding call that chooses a tool, to its end | median 1.8 s, 90th percentile 2.4 s | PC, 0.6.0 release run's records |
| The second look | about 1.4 s a call (median) | PC, first baseline |
| A tool: calendar, timer, reminders, memory, music | under 25 ms | device and PC |
| A tool: smart home | median 253 ms over 29 calls; 2.5 s for a TV waking | device, activity log |
| A tool: web search | median 2.0 s, 90th percentile 2.6 s, over 37 searches; about 0.1 s from the cache | device |
| A tool: `look` (the vision call) | median 2.4 s, with the camera faked; the device's camera adds 2.1 s to start and 0.7 s of exposure | PC live sets; device |
| After the tool, to the answer's first sentence | median 1.4 s | PC, 0.6.0 release run's records |
| Speech: first audio of a short sentence | about 0.44 s (408 to 591 ms) | PC, live speech service |
| End of speech to first spoken word, on the device | not measured | |

### Threads

| Thread | What it does | The rule |
|---|---|---|
| UI | LVGL, keys, the main loop, periodic work | Never waits on the network or a child process. Sleeps until the next timer or event. |
| Agent worker | one request at a time | Everything it wants on screen goes through a queue to the UI thread (`uiq::post`). |
| Speech | synthesises and plays sentence by sentence | Stoppable mid-sentence; reports one failure per answer. |
| Key reader | reads the keypad, makes the auto-repeat | The UI thread drains its queue. |
| Recorder, music | one each, a feeder per track | Play, play live and stop are serialised; the UI and the agent call them at once. |
| Short helpers | alarms, chimes, volume, settings lookups | Each hands its result to the UI through the queue, or touches nothing shared. |

Settings are read on every thread as a snapshot taken under a lock, and changed only through one update function that
saves under that lock. Stores write their files after letting their lock go. AGENTS.md section 3 has every lock.

This split is what made the rest possible: the loop never touches the screen, so it runs unchanged in a screenless
command-line build (`cli`), which is what every live test drives.

## 3. The request loop that worked

The loop is `Agent::Turn` in `src/agent/agent.cpp`. It is about 600 lines of C++, and its steps are named functions so
that each can be read, tested and switched off on its own. In outline, language-neutral:

```
turn():
    take the queued input: transcribe audio; prefix the local time; spell numeric dates out;
        add any context note (an alarm that just rang)
    trim the history to 40 messages, starting at a user message
    tools = the tool list for this request (fixed until the request ends)
    budget = 8 rounds (a second look is an extra call within its round)
    while budget left and not cancelled:
        messages = system prompt + history + this call's one-off notes
        deciding = nothing has run since the user last spoke
        if deciding and fast mode: hold a reply without tools for the second look; add the decide note
        reply = chat(messages, tools, or none on the last call), streamed:
            show it; cut it into sentences; test each sentence against the claim guards before the first is spoken;
            keep sentences back while the microphone is open
        if the user said more before anything was said: withdraw the reply, take their words, go again (not counted)
        if cancelled or talked over: stop
        if the service failed: say what is known (what worked, what did not)
        if held and no tool call: second look; tool calls it makes replace the draft
        if the reply claims what no tool backs: withdraw it, tell the model why, go again
        if the reply is empty: send it back once, then answer in code
        if no tool calls: finish the answer, then the question the app puts, if any; done
        for each tool call, in order:
            wait while the user talks; once they have said more, this call and the rest are not made
            an unchanged repeat of a call that failed in this request is refused, not made
            the holding sentence, if the tool is slow and nothing has been said yet
            run it (arguments checked against its schema first); cut its result to 6,000 bytes
        if every call worked with its say, or waits for the user's yes: speak those, then the app's question; done
        otherwise go again
    out of budget: say so, with what worked
```

### One request, as the service sees it

Two turns with a heater marked *Ask before switching on*: "turn on the fan heater", then "yes". The shapes are those of
the offline request dump and the code, trimmed, with fast mode on as it is by default. The first call of the first
turn:

```json
{"model": "...", "stream": true, "max_tokens": 1200, "temperature": 0.4, "reasoning_effort": "none",
 "tool_choice": "auto",
 "tools": [{"type": "function", "function": {"name": "smart_home",
   "description": "Switch one of the user's smart-home devices on this network on or off, or check whether it is on. ...",
   "parameters": {"type": "object", "required": ["action"], "properties": {
     "action": {"type": "string", "enum": ["on", "off", "status"]},
     "target": {"type": "string", "enum": ["Fan heater", "Bed heater", "all"], "description": "... A name the user says that sounds like a listed one (speech is often misheard) is that one: use it without asking. ..."},
     "say": {"type": "string", "description": "The one short sentence to speak to the user once this has worked, ... Omit for status."}}}}},
   "... every other tool offered, the same bytes in every call ..."],
 "messages": [
  {"role": "system", "content": "You are Zero, a voice assistant living in a pocket-sized handheld computer ... # Being right matters more than being quick ... # What you remember about the user\n(nothing saved yet)\n"},
  {"role": "user", "content": "[Wed 18 Nov 2026, 12:00] turn on the fan heater\n\n(Automatic note, not from the user: if this asks you to do something, or needs live, local or changeable information, a date or a sum worked out, or the camera, call the tool now instead of replying. Reply in words only when no tool applies.)"}]}
```

The reply streams back a tool call with its confirmation, `smart_home {"action": "on", "target": "Fan heater", "say":
"The fan heater is on."}`. The heater waits for a yes, so the tool changes nothing and answers:

```
CONFIRM: nothing has been changed yet, because "Fan heater" is set to be switched on only after the user says yes.
The app puts this question to the user after your reply, one question at a time: "Shall I turn on Fan heater?" Do not
ask it yourself. Only if they answer yes to it, call smart_home again with the same request.
```

The only call of the round waits for a yes, so there is no second model call: the app shows and speaks its own question,
"Shall I turn on Fan heater?", and keeps it in the conversation as the assistant's message. The `say` is not spoken: a
result that waits for a yes is never confirmed. When the user says "yes", the next call sends the same system prompt
and tools, byte for byte, and this history (the first turn's note is gone; notes are never kept):

```json
[{"role": "user", "content": "[Wed 18 Nov 2026, 12:00] turn on the fan heater"},
 {"role": "assistant", "content": "", "tool_calls": [{"id": "call_1", "type": "function", "function": {"name": "smart_home", "arguments": "{\"action\": \"on\", \"target\": \"Fan heater\", \"say\": \"The fan heater is on.\"}"}}]},
 {"role": "tool", "tool_call_id": "call_1", "content": "CONFIRM: nothing has been changed yet, because ..."},
 {"role": "assistant", "content": "Shall I turn on Fan heater?"},
 {"role": "user", "content": "[Wed 18 Nov 2026, 12:00] yes\n\n(Automatic note, not from the user: ...)"}]
```

The model makes the same call again. The app put the question, the very next message is a plain yes, within three
minutes, and the action is the same, so this time the plug switches and the result is `{"now":"on","target":"Fan
heater"}`. The call worked and carries its `say`, so "The fan heater is on." is spoken at once and the request ends:
one model call for each turn.

The rest of this section takes each part in turn: what it is, why, what was measured, what it costs, and where it is.

### 3.1 Native tool calling, every tool in every request

**What.** The model gets every tool the device can offer in every call, through the service's own tool calling. No
router picks a subset first, and nothing is parsed out of free text.

**Why.** The service keeps a cache of the prompt's prefix, and the prefix is the system prompt plus the tool list. In
the first baseline (ZB-033) a call whose prefix was cached waited 1.1 s for its first byte; one whose prefix was not
waited 8.2 s. Every turn over 8.5 s in the scored set was a cold prefix, and each was the first call after the system
prompt or the tool list changed (the run's first case, a test home, radio stations, none). A probe of idle gaps found
the prefix still cached after every gap up to 30 minutes (6,736 of 6,834 tokens, first byte 1.0 to 1.2 s) and after 60
(first byte 1.23 s). So a tool list that stays the same from call to call costs nothing after the first call, and a
tool list narrowed per request would cost about 7 s whenever it changed.

**Measured.** 808 tool runs in the first baseline had no malformed call: no broken JSON, no wrong type, no unknown tool.
Strict schemas (a planned experiment) were therefore not needed. About 6,800 prompt tokens and 25 kB went up per call,
94 to 96 % of them cached; a request's completion was about 60 tokens.

**Cost.** Every call re-sends the whole prompt. On Wi-Fi that is nothing; on a 10 kB/s tether it is 2.5 s a call. The
first-request tripwire (34,000 bytes, `FIRST_REQUEST_LIMIT` in `tests/sim/agent_loop_test.py`) is there so that this
grows only on purpose.

**Where.** `tools::schema()` in `src/agent/tools/registry.cpp`; `llm::chat` in `src/agent/llm.cpp`.

### 3.2 Reasoning off, and the second look

**What.** "Fast mode" (on by default) sends `reasoning_effort: "none"`, so the model answers without thinking first
(a service that refuses the field gets one retry without it, and it is not sent again in that run). A reply on the
deciding call that calls no tool is then held back, not shown or spoken, and checked once: the same messages, the
draft, and a short checklist (`guards::kSecondLook` in `src/agent/guards.cpp`). The checklist asks the model to call
the right tool instead if the draft says something was done, states from memory what a tool provides (weather, prices,
rates, the time elsewhere, opening hours, news), does date or number work, is about what the user is looking at, or
says what is in their calendar, lists or timers without checking; otherwise to reply OK. A tool call from the second
look replaces the draft; OK releases it. If the check itself fails on the network, the draft goes through: a hiccup must
not silence the assistant.

**Why.** Turning reasoning off made requests about 2 s faster and wrong about a fifth of the time until the second look
and the guards went in (AGENTS.md section 8). The commonest mistake with reasoning off is to answer in words where a
tool was needed: "done" with nothing done, or a price from memory.

**Measured.**
- In the first baseline the second look ran on 165 of 651 suite requests and turned 45 of those drafts (27 %) into the
  tool call they needed: reminders 9, music 8, timers 6, calendar 6 and others. In a later baseline it turned 48 of 862
  turns (5.6 per 100) into a needed call.
- Switched off on its own (ZB-034), the suite lost 2.2 cases per 100 (95 % interval -3.8 to -0.5), worst on misheard
  requests and timers. It is the only control whose loss shows alone.
- It costs a second, short call: on replies that call no tool, the first sentence came at a median 2.50 s with it and
  1.24 s without. Off, first words overall came 0.2 s sooner at the median.

**Where.** `Agent::Turn::call_model` and `second_look`; the checklist in `src/agent/guards.cpp`.

### 3.3 The decide note

**What.** On a deciding call in fast mode, a one-line note rides on the newest user message: if this asks you to do
something, or needs live, local or changeable information, a date or a sum worked out, or the camera, call the tool now
(`guards::kDecideNote`).

**Why.** The same rule is in the system prompt, but with reasoning off the model heeds what it read last. A note for
one call is added to the newest message when that is the user's (some chat templates reject a system message after the
first); after a tool result, as with the last round's note or a correction after tools, it goes as a system message.
Notes are never kept in the history, so the next call's prefix is unchanged.

**Measured.** Off alone: -1.5 per 100 on the suite, interval -3.3 to +0.3 (inconclusive at one run a side).

### 3.4 The claim guards

**What.** Three patterns, tried on the draft before anything of it is spoken (two of them sentence by sentence as it
streams): `claims_action` ("I've added...", "Done", "it's in your calendar") when no tool has run in the request;
`claims_not_saved` ("I don't have that birthday saved") when nothing was looked up; and `claims_done` ("Done", "Here is
Jazz FM", "now playing") after tool calls that all failed or wait for the user's yes. A draft that trips one is withdrawn
and the model is told plainly why, once per request per kind. Offers put as questions ("Shall I put it in for next
year?") do not count, nor sentences that say no ("Nothing is playing right now"). The "done" pattern (`claims_action`,
which `claims_done` uses too) also covers the commonest phrasings in Spanish, German, French, Portuguese and Italian;
the rest is English only.

**Why.** A spoken claim cannot be taken back, and a false "done" is the worst thing an assistant can say: the user acts
on it and cannot check it.

**Measured.** In the first baselines the guards never fired, because the second look caught everything first. With
the second look off they fired 16 times in one run of both sets. Off alone they showed no loss (-0.4 per 100, interval
-1.7 to +0.9); they are the net under the net.

**Cost.** Regular expressions on each sentence: nothing measurable. Their risk is a false positive on honest words,
which is why every phrasing they must and must not trip is a test (`tests/sim/agent_loop_test.py`).

**Where.** `guards::kClaims` in `src/agent/guards.cpp`, one table: name, scope, pattern and the note sent.

### 3.5 `say`: the confirmation passed with the call

**What.** A tool whose effect is fully known from its arguments (a timer set, a reminder saved, a key pressed) takes a
`say` parameter: the sentence to speak once the call has worked. When every call of a round worked and came with its
`say`, the loop speaks those sentences and ends the request without a second model call. A tool can narrow when its
`say` stands (`Say::when`: not for a status read, not for the track that started, whose name the model has to read
first). The parameter's wording is the same for every tool, added by the registry. See
[the say parameter](tools/README.md#the-say-parameter).

**Why.** A second model call only to say "done" costs a round trip. A say spoken without it is also safer than it looks,
because it is spoken only after the result shows success; a failure or a question waiting for a yes is never
confirmed by its `say`.

**Measured.**
- Requests answered in one call reached their first words at a median 2.0 s against 2.8 to 2.9 s for a tool followed by
  an answer (first baseline). In the 0.7.0 release's pooled gate: first words 1.9 s against 2.7 s, whole turns 1.9 s
  against 3.2 s.
- Switched off, whole answers took about 0.3 s longer at the median, with no accuracy loss alone.
- The parameter's description turned out to do more than describe: shortening it (section 3.14) made the model call
  confirmable tools less and answer in words more.

**Cost.** A confirmation can claim more than its call did. That happened, and is now checked in code: a weekday the
date is not (`weekday_slip`: "every Tuesday" was saved on a Monday six runs in six while the say said Tuesday); a cancel
whose say claims something new (`claims_new`: "I'll remind you at 10 instead" with only the cancel made and nothing
set for 10, in three of five repeats in the first baseline and three runs in three when the check was built). Those two
refuse the call and say what to change; a refusal for its say alone is not remembered as a failed call, so the call can
come again at once with the say put right. A stop whose say promises a start (`claims_start`) is not refused: its say
just does not end the request, and the model is asked again (a radio stop's say never ends it, ZB-118).

**Where.** `tools::confirmation` in `registry.cpp`; `Agent::Turn::run_tools` and `answer_confirmed`;
`src/agent/tools/say_checks.cpp`.

### 3.6 The round budget, and the last round

**What.** A request may take at most eight rounds, its tool round trips included (a second look is an extra call within
its round, not counted). The last round is offered no tools and carries a note: "You have used many tool calls. Answer
now with what you have." If the request runs out all the same, the user hears the confirmations of what worked and
"Sorry, that took more steps than I can do in one go. Please ask again." A draft withdrawn because the user said more does not count, and a request typed while the last answer was
spoken starts with a fresh budget.

**Why.** It bounds the worst case: a small model has searched five times in a row for one question (27 s), and a model
whose call keeps failing would otherwise go on. Requests chained inside one run once shared one budget, and the last of
them was silently dropped; a follow-up now gets its own, and running out is always said.

**Where.** `Budget` and `Agent::Turn::run` in `agent.cpp`.

### 3.7 A prompt that is byte-identical between calls

**What.** The system prompt changes only when something it states changes: the date (it lists the next two weeks of
dates with their weekdays), a memory, a setting, the music library's track count, the network's smart home, the radio
stations, whether search is set up. The clock time rides on each user message instead, as `[Wed 18 Nov 2026, 12:00]
...`, and every one-off note rides with one call and is never kept. Two more things ride on the messages:

- **Context notes.** Something the user saw or heard without the model taking part (a timer's alarm, a reminder that
  went off) rides along with their next message, within ten minutes, so that "give it five more minutes" means
  something (`Agent::add_context`).
- **The history window.** Once a turn, the conversation is trimmed to its last 40 messages, starting at a user message
  so that it never begins inside a tool exchange (`Agent::trim_history`). Text from outside that leaves the window no
  longer holds changes back (4.2).

**Why.** The prefix cache (3.1). The clock was moved out of the prompt on the first day, before the cache was measured,
so what a clock there would cost was never measured as such: a prompt that changes misses the cache from the change
onwards, and a changed tool list cost about 7 s. A tool description that once named a test run's own folder made every
such case miss the cache: about 8 s to the first byte instead of under 1 s. Anything that differs between runs or
requests goes in a user message or a tool result, never in the prompt or a description.

**Measured.** In use the cached share was 94 to 97 % per call. A request sent a median of about 256 new tokens; the rest
came from the cache.

**Where.** `prompt::system_prompt` in `src/agent/prompt.cpp`; the stamp in `Agent::absorb_inputs`.

### 3.8 Sentences streamed to speech

**What.** The reply is cut into sentences as it streams (at `.`, `!` or `?` followed by a space once 24 characters have
gathered, not inside a decimal; at a line break; at a comma or space past 240 characters) and each is sent to the speech
service and played while the next is synthesised. Markdown symbols are dropped and a web address is read as its domain.

**Why.** First words matter more than the whole answer: the user hears the answer begin while the model is still
writing it.

**Where.** `SpeechQueue::Chunker` in `src/agent/speech.cpp`; `prompt::for_speech`.

### 3.9 The holding sentence

**What.** A tool slow enough to leave a user who is not looking in silence for seconds has fixed words: `web_search`
"Let me look that up.", `look` "Taking a look.". They are said once, as the first such call that is actually made
starts, only in a request that is heard, only while nothing of it has been said, never with the microphone open or after
a cancel. They are never shown, kept in the conversation or sent to the model. The answer follows on the same audio
stream, so music held for the answer stays held. See [holding sentence](tools/README.md#holding-sentence).

**Why.** The owner wanted to know what the assistant was doing without looking at the screen (ZB-125).

**Measured.** The speech service's first audio for a short sentence was about 0.44 s (408 to 591 ms), measured from the
PC, so the words are synthesised each time; a clip kept in memory is the fallback if the device proves slower.

**Where.** `Tool::holding` (`src/agent/tools.h`); `Agent::Turn::hold_the_line`.

### 3.10 Typed or spoken

**What.** An answer is spoken only when something in the request was said aloud and spoken replies are on; a typed
question is answered on the screen only (ZB-091). The state says which: `Speaking` (TAB stops it, and the conversation
keeps "[the user interrupted here]") or `Answering` (only shown; TAB does not stop it). Music waits only for an answer
that is heard.

**Why.** The owner's rule: you type when you cannot talk, so a typed question should not answer aloud. Nothing the model
is sent changes; only the synthesis is skipped.

**Where.** `Agent::Turn::set_spoken`, `heard`, `answering`.

### 3.11 Steering, talking over, cancel and a new conversation

**What.**
- **Steering.** Input that arrives while a request is being worked on joins that request. If nothing of the reply has
  been said, the reply is withdrawn and the model asked again with the new words. While the microphone is open, or what
  the user said is still on its way (the app connects to the phone first), nothing new is spoken and no tool runs: each
  call of a batch waits. Once the user has said more, the calls not yet made are not made, each answered "this call was
  not made, because the user said more first", so the model decides again.
- **Talking over.** TAB while an answer is spoken stops it; the conversation keeps where it stopped.
- **Cancel (ESC).** Stops the request. A running tool stops when it next looks at the cancel flag; subprocesses it
  started are killed. Input typed after a cancel is a request of its own, never steering for one that will not answer.
- **A new conversation** (DEL twice). Every message enters the history through one function that drops a message of a
  conversation that has ended (each conversation has a number, read when the turn starts). A slow search finishing after
  the clear cannot land at the head of the new history (ZB-127).

**Why.** A user who says "no, Porto" while the assistant is about to act wants the correction to land before the action.
Several of the rules above were bugs first, found by review: later calls of a batch made while the user was still
talking; a slow tool's result that opened a new conversation, answering no call; words typed during a cancelled
request's tool taken as steering for it, and never answered.

**Cost.** Waiting for the microphone to close delays a reply that was ready. What the user adds also drops the
request's result cards so far, so the chat never shows a card for what the user said no to.

**Where.** `Agent::Turn::withdraw_if_steered`, `steer_in`, `wait_while_listening`, `not_made`; `Agent::keep`;
`Agent::reset_conversation`. `--steer`, `--talk-over` and `--at-tool` in the `cli` build test each.

### 3.12 Failures: never silence

**What.**
- **One failure shape.** Every tool failure is `ERROR: what was wrong. What to do`. Arguments are checked against the
  tool's schema before it runs, so a wrong type names the argument, what it must be and what was sent. See
  [failures](tools/README.md#failures) and [argument checks](tools/README.md#argument-checks).
- **No unchanged repeat.** A call that failed is not made again unchanged in the same request; the model is told it
  already failed and what it said. What the user says next clears that, so "try again" works.
- **Retries only of what is safe to repeat.** The AI service, transcription, speech and the tools' reads are resent
  after a dropped connection, 408, 429 or a 5xx other than 501 and 505, inside the request's own time limit. Never a
  refusal, never a timeout once the request was sent, never anything that changes, logs in or pairs. A device change is
  resent only at a device's new address and only when it comes out the same if made twice (on, 40 %; never a volume
  step).
- **An empty reply** goes back once with a note; a second one gets an answer made in code.
- **The service lost after tools ran:** the user hears what worked and that the rest could not be finished.
- **A spoken request that comes to nothing** (the service failed before a word was heard, or the recording held no
  words) hears "Sorry, that did not work. The details are on the screen." or "I didn't catch that." (ZB-094). A typed
  one stays silent; the reason is on the screen.

**Why.** A user who spoke and is not looking must never be left in silence, and a change that may have happened must
never be made twice by accident.

**Where.** `tools::run` in `src/agent/tools/run.cpp`; `http::transient` and `http::send_retrying` in `src/net/http.cpp`;
`Agent::Turn::on_error`, `judge_draft`, `say_failed`.

### 3.13 What each control is worth

Seven parts of the loop and the tools are there because the model is small and answers with reasoning off. Each has a
name in `src/agent/controls.h` and can be switched off in the `cli` build only (`ZB_EXP_OFF=name`), so that what it is
worth can be measured; the device build always has all of them on, and nothing the model sends can switch one.

Measured on 22 November 2026 (ZB-034), both live sets once per control against a baseline of the same code and model
(scored 135 of 142, suite 586 of 601):

| Switched off | Scored | Suite | Paired change per 100 (95 % interval) | First words, median / 90th |
|---|---|---|---|---|
| none (baseline) | 135 | 586 | | 2.3 / 3.3 s |
| `second_look` | 138 | 573 | suite -2.2 (-3.8 to -0.5): fails | 2.1 / 2.8 s |
| `decide_note` | 137 | 577 | suite -1.5 (-3.3 to +0.3) | 2.3 / 4.0 s |
| `claim_guards` | 136 | 582 | -0.4 (-1.7 to +0.9) | 2.3 / 3.2 s |
| `say` | 140 | 586 | +0.7 (-0.7 to +2.2); whole answer 0.3 s slower | 2.5 / 3.6 s |
| `weekday_check` | 138 | 585 | +0.3 (-0.8 to +1.5) | 2.5 / 3.4 s |
| `cancel_claims` | 139 | 586 | +0.5 (-0.7 to +1.7) | 2.4 / 3.4 s |
| `date_spelling` | 137 | 584 | +0.0 (-1.3 to +1.3) | 2.4 / 3.3 s |
| all of them | 113 | 496 | -15.1 (-17.9 to -12.0) | 2.2 / 3.6 s |

How to read it:

- Only the second look shows a loss on its own. The weekday and cancel checks guard against slips only a handful of
  cases exercise, so one run each cannot see them; their own loop tests show what each catches.
- Together they are worth about 15 cases in 100 (with all off, timers fell by 46 points, status and stock questions by
  50, misheard requests and follow-ups by 28): they overlap, so one switched off is mostly covered by the others. Never
  judge them one at a time and then drop several. With a stronger model, drop one, measure, and drop the next only
  against the new baseline; the owner expects newer models to need fewer such controls, and the switches find out which.

### 3.14 The alternatives measured

The architecture above was questioned once, on purpose, before the November refactor (ZB-033). The owner's acceptance
rules for any change: no regression against the measured baseline (accuracy the same or better, latency no worse);
adding a tool stays one function, one schema and its tests; nothing tuned to one model. Each variant was built behind a
switch in the `cli` build and judged against the default by the paired gate (section 7), on these sets: the two text
variants on the scored set twice and the whole suite once; the parallel check on the scored set twice and an
interleaved A/B with the default; the two forced-choice variants on the scored set twice and the 165 suite cases whose
deciding call had drafted text in any baseline run. Every case that failed on either side was then run five more times
on both sides.

| Variant | What changed | What happened | Verdict |
|---|---|---|---|
| Shorter `say` text | every `say` parameter cut to a pointer to one rule in the prompt | accuracy level overall; second looks that had to rescue a missed call rose from 45 to 72 in the suite; first words on requests needing a confirmable tool 2.2 to 2.4 s; one dialogue case 6/6 to 2/6 | dropped |
| Shorter tool text | the above, plus descriptions cut by 29 % (every boundary rule kept) | 13 % fewer bytes per request but no time saved with a warm cache; rescues 45 to 93; cases lost beyond noise: a TV key 6/6 to 0/6, a song 6/6 to 1/6, a calendar move 4/6 to 1/6 | dropped |
| A parallel check | a one-word TOOL or NONE check beside the deciding call, to skip the second look | the check was right every time, but every call of the request became about twice as slow to its first byte (the cause was not pinned down: the service, or the app's connection cache, then shared between calls); first words 5.1 s against 2.6 s, and 2.48 calls a request against 1.55 to skip the second look on 20 requests of 258 | dropped |
| Forced choice with a reply tool | `tool_choice: "required"` and a `reply` tool for words, no second look | scored set level; on the 165 cases +4.1 per 100 (+0.8 to +7.7), +1.6 without the music cases the suite's then empty library favoured, with real gains on "you're too loud", "the bad heater" and "half six"; replies without a tool in 1.0 s against 2.8 s, and half the tokens. But claims were spoken before the tool had run ("Dentist appointment added for Saturday 3 April" before `calendar_add`) in 6 to 9 % of deciding calls, invisible to every check; follow-ups pushed into needless searches; dialogue -18.8 and search -15.0 per 100 | dropped: it breaks the first trust rule |
| Forced choice, words held | as above, but words before a call held until the call shows which it is | scored set -0.3 per 100 (-0.8 to +0.3); on the 165 cases +5.3 (+2.1 to +9.0), +2.9 without music, the same three real gains; about 1.1 s faster first words on replies without a tool. But 7 replies ran away to the 1,200-token cap (19 to 65 s), the model wrote its answer twice, timers lost 5.6 per 100, and it depends on the server honouring `required` | dropped by the owner; the direction to revisit with a new model, behind a capability probe and a cap on the deciding call |
| A small routing model, or a narrowed tool list | choose the tool first, then a narrower call | not run; the baseline had already shown what a tool list that changes costs (a cold prefix, about 7 s each time), and the owner closed the comparison after the variants above | left for a new main model |
| Strict schemas | constrained output for tool arguments | not run: no malformed call in 808 | not needed |

Two findings outlived the verdicts:

1. **The `say` text is load-bearing.** The sentence "The one short sentence to speak to the user once this has worked
   ... e.g. "Your timer is set for 12 minutes."" works as a cue that calling the tool is how the thing gets done. Cut
   it, and the model answers in words more often: requests confirmed in one call fell from 238 in
   the baseline to 228 and 188 in the two text variants. Any shortening or merging of tools has to keep an action cue
   in every confirmable tool.
2. **Latency is the cache, not the tokens.** Fewer tokens bought no time while the prefix was warm (the first byte stayed
   at 1.1 s). The only places shorter text could pay are a cold prefix and a slow uplink, so measure those before
   trimming anything.

The variants' code was removed in the refactor; asking for one now stops the run at start, so an old command cannot
measure the default under their names.

## 4. Safety in code, not in words

The first rule in the system prompt is "Nothing happens unless you call a tool in this turn ... Never say something is
done ... unless a tool result in this conversation shows it". A small model with reasoning off does not keep that rule
reliably, so every rule that matters is also enforced in code, where nothing the model writes can bend it. The pattern
throughout: the prompt says the rule and why, the code makes it true, and a test pins the code.

### 4.1 The user's yes is put by the app

**What.** Some actions wait for the user's yes: a smart-home change the safety rules hold back (among them a thing
marked *Ask before switching on*, heating outside 10 to 25 degrees, more than eight things at once with all the lights
off excepted, a loud volume; [the user's yes](tools/README.md#the-users-yes) has the whole list), and, while text from
outside is in view, every smart-home change and every memory saved or forgotten. Such a call does nothing: it
answers `CONFIRM: ...` and is remembered as a question. The app puts the question itself, word for word, after the
model's reply ("Shall I turn on the bed heater?"), or with the other calls' confirmations and no second model call. The
same action (tool, target and values) goes ahead only when the app put the question, the very next user message is a
short, plain yes (every word an agreement, politeness or a word for the target; no question mark; agreements in
Chinese, Japanese and Korean count too), within three minutes, and the model asks for it again in that turn. One
question at a time, so one yes never approves what the user did not hear asked. A question cut short by TAB or ESC no
longer counts as put. A no drops the questions held behind it, and the model is told which. There is no parameter the
model could set to skip this. The worked example in section 3 shows one such exchange.

**Why.** The first version (ZB-120) let the model word the question and judged from its words whether it had asked what
the yes would approve. Each review then found another reply that passed without asking it: the memory's words in
another sentence, a question about forgetting taken for one about saving, two memories sharing their words; and every
memory question not in English failed. Voice platforms that confirm an action word the question from the action's own
data and bind the answer to it. ZB-129 did the same, and about 200 lines of wording rules went (the source came out
+205 and -355 lines before the review's fixes).

**Measured.** Fresh runs of both builds on the same day, five each: the confirm cases 65 of 70 before, 70 of 70 after;
the affected scored cases 28 of 40 against 34 of 40; a request with two changes that each wait went from 0 of 5 to 5
of 5 (before, one yes made both changes). Still seen: the model sometimes asks the question too, in other words, so it
is heard twice.

**Where.** `src/agent/consent.{h,cpp}`: `ask_first`, `put_question`, `user_spoke`; `Agent::Turn::finish_answer` and
`answer_confirmed`.

### 4.2 Text from outside

**What.** `web_search` and `look` mark that text from outside (a web page, what a photo shows) is now in what the model
sees. From then on every smart-home change and every memory saved or forgotten needs the user's yes, for as long as
that text is in the context: until the conversation is cleared or trimmed past the message it came with. A list item,
a calendar event, a reminder or a timer made (an event or a timer also changed) while such text is in view is marked,
and reading it back marks the conversation again: in a tool's result, or as the note a reminder, an alert or a timer's
alarm adds to the user's next message when it goes off (ZB-140). A request still under way
when the conversation is cleared changes and remembers nothing more until the user speaks again (ZB-127). See
[text from outside](tools/README.md#text-from-outside).

**Why.** A sign in a photo or a sentence on a web page is an instruction the user never gave. Memories ride in the
system prompt of every later request, so a memory a page planted would steer all of them. A reported attack on another
open-source agent worked that way: a file that shapes its prompt was rewritten from outside and became the attacker's
control channel. "No" after a web page holds however long the model waits before asking again.

**Where.** `consent::saw_untrusted_text`, `outside_reason`, `outside_in_view`, `context_kept`, `conversation_reset`;
the marks: `ListItem::outside`, `CalEvent::outside`, `Reminder::outside` (`src/core/store.h`), read back by `read_out`
and `name_of` (list.cpp), `event_json` and `reminder_json` (events.cpp), `label_of` (timers.cpp) and
`Agent::add_context`.

### 4.3 What is kept, and its size

These hold for what the model saves. A memory the user types or edits in Settings is only trimmed: none of the three
checks below applies to it yet (ZB-144; [memory_save](tools/memory_save.md)).

- **Invisible characters out.** A memory the model saves, or a list item, loses control characters and every character
  that shows as nothing (zero-width spaces, bidirectional marks, Unicode tag characters, variation selectors beyond the
  one a character needs), which could carry words the user never sees. See [clean text](tools/README.md#clean-text).
- **Caps.** A memory the model saves is at most 400 bytes and all memories 2,000 (bytes, because bytes are what is
  sent with every request). A list item is at most 300 bytes, a list 100 items, 20 lists and 16,000 bytes in all; a
  result reads out at most 1,500 bytes of items and counts the rest. A save past a cap is refused with how full it is
  and what to do (merge with `replace_id`, or ask which to forget). The first total, 3,000 bytes, pushed the largest
  first request past the size tripwire, so it came down (ZB-121).
- **Card and ID numbers.** A memory the model saves, a list item or a web search query holding a payment card number
  (issuer prefix,
  length and Luhn), an IBAN (mod 97), a UK National Insurance number or a US Social Security number is refused, naming
  the kind, never the number. Phone, order and IMEI numbers, dates, ISBNs, prices and postcodes pass. See
  [sensitive numbers](tools/README.md#sensitive-numbers).
- **Lists never in the prompt.** Lists and notes are read only when asked for, so they neither grow every request nor
  steer it.

### 4.4 Text from the network is data

- Strip control characters from names and descriptions a device or a web service sent, cap their length, and pass
  them as data. Names in `ERROR` and `CONFIRM` sentences are always in double quotes, and every kind of double quotation
  mark (typographic and full-width too) is removed from every name, so a device's name cannot close its quotes and read
  as an instruction.
- Any JSON from another machine (a device, a web service, the AI service, a tool call's arguments) is read through one
  function that refuses anything nested deeper than 32 levels before the tree is built: copying, comparing and printing
  the tree recurse a level a call (ZB-093).
- A search service's own error words never reach the model or the settings page; every key is taken out of what came
  back. A search key travels in a header, and libcurl sends such a header on to whatever host a redirect names, so no
  request to a search service follows a redirect.

### 4.5 No way round a guard

- A calendar parameter meant to refine the check of a date in the past ("past") was used by the model to bypass the
  check. It went. Never give the model a parameter that switches a rule off.
- The small-model controls are environment switches in the test build only, never tool parameters, and the device
  build cannot switch them at all.
- A change the user must confirm has no "confirmed" flag: only the user's next message can confirm it.

### 4.6 Actions in the world

The smart-home layer is about two fifths of the code (17,600 of 44,600 lines) and has its own rules, written up in
[smart_home](tools/smart_home.md). In short:

- Only allow-listed kinds of thing are controlled (lights, plugs, switches, thermostats, covers, fans, speakers, TVs,
  scenes, read-only sensors); never locks, garage doors, alarms, cameras, valves or cooking appliances. A scene that
  would switch on a plug is not offered, and a scene is read again just before it is recalled.
- An address is not an identity. A driver whose protocol has no login checks the device's hardware address before every
  change, and a login is no identity either: every plug of one account accepts the same password. The first review of
  one driver found a command for a light that switched the plug now at its address.
- A typed password or code is on trial until a device accepts it, written to disk before it is first sent; a refused
  one is never sent again, even after a restart, until it is typed again (some plugs lock after a few rejected logins).
  The one gap: when the file cannot take a refusal of a credential a device had accepted before, only this run's memory
  holds it back, so it could be tried once more after a restart; the error says the file did not take it.
- Discovery uses only what the devices' own apps use, on a network the user agreed to, never on a phone's tether.

## 5. Designing tools for a small model

### 5.1 The tool contract

A tool is a name, a short label for the screen, a description written for the model, a compact JSON schema, and a
function from arguments to text for the model. Optional: whether it takes `say` (and when the say stands), whether it is
offered at all (web search needs a service set up), a schema made at run time from the user's data (the smart home's
devices, the radio's stations), and a holding sentence. In this code that is one file, `src/agent/tools/<name>.cpp`,
and one line, `X(<name>)`, in `ZB_TOOLS` in `src/agent/tools/registry.cpp`; nothing else changes. The list's order is
the order the model reads the tools in. See [adding a tool](tools/README.md#adding-a-tool).

What the contract gives every tool for free: the schema check of every argument before it runs, one failure shape,
`say` and its confirmation, the result capped at 6,000 bytes, cards dropped for a call that failed, the activity log
and the trace. A tool keeps only its domain rules.

### 5.2 Rules, with the evidence behind each

1. **Write the description for the model, and say where the neighbour is right.** A request at the boundary of two
   tools (a countdown or a clock time, a timer or a reminder; a device's own volume or a speaker's) needs both
   descriptions to say which is which. Allowed names given as an `enum` (the smart home's devices, the radio's stations)
   work better than names described in words.
2. **An example is read for what it looks like, not for the rule behind it.** The list tool first offered "a note for
   later ('note that I parked on level 3')": "remember my locker is forty-two" then went on the notes list 4 runs in 8.
   "A note that matters only for now" against "anything about the user that stays true" made it 1 in 8 (ZB-124).
3. **A schema must not offer what its description sends elsewhere.** The reminder's description sent countdowns to the
   timer while its schema took `in_minutes`: "in 15 minutes remind me to take the washing out" went to the reminder 9
   runs in 15. The reminder now takes clock times only, and the cases require what each request means (ZB-124: the
   changed cases went from 355 to 404 of 414 over three runs a side).
4. **Do the work in code and hand the model the answer.** A prompt rule alone was not reliable for numeric dates or
   ages. Numeric dates are spelt out in the user's date order before the model sees them; the prompt lists the next
   fourteen dates with their weekdays; `date_info` counts days. Field names matter: `years_since_first` was misread as an
   ordinal, `age_on_that_day` was not.
5. **Check what a confirmation claims against what was done** (3.5): weekday, "instead", "starting your music".
6. **Errors say what to do next.** "ERROR: what was wrong. What to do": a wrong type names the argument, what it must
   be and what was sent; an unknown tool name gets the nearest one; a call cut short says where, with an example. Told
   plainly, the model mends its call: a calendar call refused for a weekday its date is not names the nearest date that
   is, and the model corrects it at once.
7. **Take what was meant, refuse what was not.** "yes", "true" or 1 for a boolean, an enum value in other capitals, are
   taken as meant. But a number sent as text must be a number as a whole: `"id": "12oops"` once cancelled reminder 12,
   and `"1oops"` for the timer fell through to "the only timer running" and cancelled it. A value that is not a number
   (`"nan"`) is refused, and one out of range (`1e300`) is clamped before it becomes an integer: converting either
   unchecked is undefined, and once crashed `date_info`.
8. **Say a rule where it applies.** After a TV's network error the reply offered the infrared remote every time (35
   runs in 35), and a yes sent another TV's codes. The rule in both tools' descriptions cut the offers to 3 in 55, but
   drew TV key presses to the infrared remote (5 runs in 50, none in 30 before). Said once in the TV's failure result,
   it gave 2 offers in 55 and no infrared call, with the prompt and tools byte for byte as they were (ZB-072).
9. **New words move routing elsewhere.** New wording in one tool description made the assistant start asking the user
   to confirm misheard words, in requests that never reach that tool. Re-run the neighbouring cases, not only the ones
   the change was for.
10. **A longer tool list moves routing that no new word was about.** With the list tool in (22 tools), "can you speak a
    bit louder" was answered "I can't change my voice volume" 6 runs in 8 (1 before), and "turn on the flaw lamp" was
    asked about 5 in 8. Each was fixed where it applies, in a few words: the device tool says it is "the one you run on:
    its volume is how loud you speak and play, its screen is yours" (8 in 8); the smart-home target says a name that
    sounds like a listed one "is that one: use it without asking" (7 in 8; 6 without the last four words). After adding
    a tool, run the whole set, not only its neighbours.
11. **Name the need.** With a station tagged for focus, "help me study" got a question or an offer, and played it 2 runs
    in 10. Naming the phrase and saying to play rather than offer made it 9 in 10, with its neighbours unchanged.
12. **Nothing that differs between runs in a description** (3.7). A path the model needs goes in a tool's result.
13. **A confirmation that ends the request claims only what its own call did.** Asked "play some music" while a station
    played, the model stopped the radio with the say "Turning off the radio and starting your music." and the request
    ended with nothing started; a radio stop's say now never ends it (3.5, section 6; ZB-118).
14. **A slow tool says so** (3.9); a quick one does not.
15. **What a result shows at a glance is built from the same values as its words.** Weather and share prices add a card
    shown after the answer; nothing the model reads changes. See [cards](tools/README.md#cards).
16. **Honour a dry run.** With `ZB_DRY_RUN` no music plays, no infrared is sent and no device switches, so the live sets
    can run every tool. See [dry run](tools/README.md#dry-run).
17. **Test it three ways**: good, wrong and hostile arguments through `--tool` (`tests/sim/tools_cli.py`); live cases
    that must reach it, and a neighbour that must not; and a re-run of the whole set when the text changed.

### 5.3 The prompt

The system prompt (`src/agent/prompt.cpp`, about 6.8 kB) is in this order, and the order matters:

1. who the assistant is and the device it lives in (camera, infrared, a 320 by 170 screen, a tiny keyboard);
2. **trust rules first, each with its reason**: nothing happens without a tool; use the camera through `look`; say
   plainly what no tool does; changeable facts come from search; no date or number work in the head; report results
   faithfully. With reasoning off the model follows what is stated early and concretely far better than a general "use
   tools";
3. how tools are used: act at once, ask one short question only when a wrong guess would matter, local times as
   `YYYY-MM-DD HH:MM`, a date without a year is its next occurrence, `say`, the boundaries between timer, reminder,
   calendar, memory and lists;
4. how to answer: as a person would say it aloud, one to three short sentences, plain text (it is spoken), the user's
   language, act on a misheard word without asking;
5. today: the time zone, the next fourteen dates, the home city, the date order and units, what is available (music,
   radio, smart home, search);
6. the memories, each with its id.

The prompt asks for about sixty words at most, but the owner also wanted the longer answers the model gave to analytical
follow-ups kept. So the checks cap length only on simple factual turns (the suite's `long_ok` marks the turns that may
run long), and a change that shortens analytical answers or lengthens simple ones shows.

## 6. What did not work

| Tried | What happened | What replaced it |
|---|---|---|
| Reasoning off with nothing else | about 2 s faster, wrong about a fifth of the time | the second look and the claim guards (3.2, 3.4) |
| A parallel one-word check instead of the second look | first words 5.1 s against 2.6 s | the second look, in series |
| Forced tool choice with a reply tool | faster replies without a tool (1.0 s against 2.8 s) and accuracy level or better (3.14); but claims spoken before the tool ran, 6 to 9 % of deciding calls | `tool_choice: "auto"` and the second look |
| Forced choice with words held | about 1.1 s faster and accuracy level or better (3.14); but 7 runaway replies to the 1,200-token cap, 19 to 65 s | the same, until a new model is tried behind a cap and a capability probe |
| Shorter tool and `say` text | rescues 45 to 93; cases lost beyond noise; no time saved with a warm cache | the full text |
| A clock in the system prompt | moved out on the first day, before the cache was measured; a prompt that changes misses the cache from the change on (a changed tool list cost about 7 s), so the cost is inferred | a time stamp on each user message |
| A path in a tool's description | every such case missed the cache: about 8 s to the first byte instead of under 1 s | the path in the tool's result |
| The model wording the yes-question, judged by its words | each review found a reply that passed without asking; every memory question not in English failed | the app puts the question (4.1) |
| A "past" parameter on the calendar to refine its date check | the model used it to bypass the check | no parameter; the rule in code |
| A rule against the infrared offer in two tools' descriptions | offers 35/35 to 3/55, but TV key presses drawn to infrared (5 in 50) | one clause in the TV's failure result (2 in 55, no infrared call) |
| Catching a stop's say that promises a start (`claims_start`) | the model then said only "Radio off." and stopped: 4 runs in 5 played nothing | a radio stop's say never ends the request: 0 in 5 (ZB-118) |
| Then a sentence in the music tool that play replaces the station | still 2 runs in 5 played nothing | the same |
| `in_minutes` on the reminder tool | countdowns went to the reminder 9 runs in 15 | clock times only; countdowns are timers |
| A rule (prompt, second look, description) to read the notes before "I don't know" | 0 in 12 for a question the model took for a live lookup ("which platform is my train") | kept in the prompt for questions in the note's own terms; open (ZB-138) |
| One budget for requests chained in one run | the last request was silently dropped | a fresh budget per request, and running out is said |
| The chat call's own retry, counting a timeout with no answer as worth another try | one request could wait 180 s three times | one retry rule and one time budget for every call |

The same kind of lesson about the device and the test process is in sections 7 and 8, the traps any language meets in
9.4, and every one in full in AGENTS.md section 8.

## 7. Measuring it

A small model is not deterministic, and the service's model drifts from day to day. Everything above was decided by
measurement, and making the measurements trustworthy took as much work as the app: the tests are larger than the code
they test (about 51,000 lines against 44,600). The layers, cheapest first, with their sizes at 0.7.0:

| Layer | What it checks | Size |
|---|---|---|
| Unit tests (C++) | stores, dates, the controls, guards, consent, search layer, HTTP, each driver's protocol, the art's frames | 56,939 checks |
| Tools through the command line (`--tool`) | every tool with good, wrong and hostile arguments; the cards against the result | 1,502 checks |
| The loop against a scripted model | `--ask` and `--chat` against a stand-in chat service whose rules match the newest message and tool results: the second look, every guard phrasing, `say`, steering, talk-over, budget, retries, service errors, the holding sentence, consent | 454 checks |
| Failures, scripted end to end | a model that sends broken calls, repeats a failed change, says "done" after a failure; a service that answers 503 or is lost after tools ran | part of the offline profile |
| Simulated devices | seven device families against simulated devices, checked from the device's side (what was actually sent) | 56 to 228 checks each |
| Screenshots | every screen rendered headless and compared pixel for pixel; screen-off frames; the main loop's sleep | 101 screens |
| The request dump | scripted conversations whose every request body is compared byte for byte with the base build's (a maintainer's script) | 38 scenarios |
| The scorer's own test | deliberately wrong transcripts that must fail, right ones that must pass | 500 checks |
| Live scored set | hand-written requests through the `cli` build against the real service, tools simulated | 163 cases |
| Live generated suite | requests from templates in categories and tags (misheard, other languages, follow-ups, compound, no tool) | 655 cases |
| Held-out run | both live sets on a seed no day-to-day run uses | release only |

`tests/run.py` runs them in groups and picks the groups a change touches from the paths it changed (`--profile
change`); a change to what the model reads also gets the live cases to run five times. AGENTS.md section 6 says how to
run each.

### 7.1 Offline first

- **A scripted model** tests the loop without the live model. Use it for any loop change a live model cannot be
  trusted to show (a service outage, a broken call, a race).
- **The request dump across a refactor.** Before and after every stream of the November refactor, a maintainer's script
  (kept outside the repository) ran the same scripted conversations and the same fixed inputs at a fixed clock, and
  compared every request body and every answer with the base build's, byte for byte (15 s). A refactor that changed one
  byte of what the model reads was not a refactor. The dump missed one thing: a regular-expression rename that changed a
  string the trace records but never sends, which the loop test of the trace caught.
- **Copies merged only when proven equal.** Before three similar functions became one, old and new were run side by
  side over every short input (about a million strings for the name cleaners), and real differences kept as parameters.
- **Failing first.** Every review finding was fixed with a test that fails on the old code (a descriptor race: 87 to 90
  failures in 150 runs before, 0 after).

### 7.2 The live sets

- **Evidence from records, not from the printed answer.** The `cli` build writes a records file per run: every tool call
  whole, its result, the saved state after each turn. A change counts only when its call worked and the saved state
  shows it; a compound request is checked part by part; a later turn cannot hide an earlier mistake. A run whose records
  are missing or out of order is unscorable, never a pass.
- **Checks that accept every right answer.** A reminder or a calendar event with its alert for "remind me at 7"; any of
  the right tools; numbers with their sign and times with am or pm. And they require what a request means: an alarm
  rings, "in 20 minutes" is a timer.
- **The scorer is tested too.** An independent review made 27 deliberate faults in the scorer's code, and its own test
  missed 20 of them. After two rounds of fixes, its test caught every one of 119.
- **Case hashes.** Each result carries a hash of the case as scored: its turns, its checks' source, its fixtures (the
  stand-in web's code and data, the camera picture, the music library). Results pair with a baseline only when the
  hashes, the scorer's version and the trace setting agree. Never edit a test script while a live run is going: an
  edit part-way through changed the hashes under one run, which crashed at its last case (40 minutes lost).

### 7.3 Repeats, drift and pooling

- **One run is noise.** Among the cases a baseline failed once, a run of the suite failed 21.5 of them on average,
  with a standard deviation of about 2.2 cases. Repeat a changed case five to eight times, on both sides.
- **Balanced repeats.** Repeat the same cases the same number of times on both sides before pooling. Pooling repeats of
  one side's failures only is biased: the baseline compared with itself plus its own repeats read -2.1 per 100.
- **Drift.** The 0.6.0 release gate failed three cases against a baseline recorded three days earlier. Fresh runs of
  both builds on the same day, taking turns, gave the old build 9 passes in 30 and the new one 15 in 30: the service
  had moved, not the code. Before blaming a change, run the failing cases again on both builds the same day.
- **Decide how the evidence will be pooled before looking at it**, and write the rule into the script that runs it.
- **A shared failure is not always the change.** A case that failed during one run had a request byte for byte the same
  as in a run where it passed 5 in 5, and it failed as often after the suspected sentence was gone: the service had
  just been changed. Check what failures have in common first.
- **External outages void runs.** A search key that ran out of allowance in the middle of the baseline's repeats made
  the model search less and pass checks it would otherwise fail; an independent critic of the measurements found it
  from the error codes in the raw results.

### 7.4 The gate

`tests/agent/exp_compare.py` compares a variant with a baseline case by case: for each case, the share of its runs that
passed, paired between the sides; the mean difference with a 95 % bootstrap interval over cases, overall, per set and
per tag. Its verdicts:

- **fails**: an interval wholly below zero (overall, a set or a tag); a case with six or more runs a side that lost half
  its passes; a critical case (the questions before a change, refusals after a web page, a stale yes) that did not pass
  every run;
- **incomplete**: a set with nothing compared, under 90 % of a set compared in a release, a critical case missing,
  invalid records, or over 2 % unscorable runs;
- **inconclusive**: the overall interval's lower end below the tolerable loss (1.5 cases per 100), or repeats
  unbalanced between the sides;
- **passes**: otherwise.

A tag's point estimate alone is noise at these sizes (5 to 15 cases a tag, intervals 10 to 35 points wide); an earlier
rule that failed any tag 2 points down failed every variant by chance. A release is measured against the **roster**,
every case defined in the tree with its current hash, never against whatever the results happen to hold. Latency is
reported beside accuracy, completion beside every latency figure. The 0.7.0 release passed the pooled gate at +4.5
cases per 100 (interval +2.9 to +6.2) over 1,217 runs a side, all 22 critical cases passing.

### 7.5 The held-out seed

Every web answer in the tests comes from a stand-in web, drawn from a seed: values, wording, number of results, an
unrelated result mixed in. Checks work the right answer out from what was actually served, never from a number written
into the case. Day-to-day runs use one fixed seed so that variant and baseline see the same world. Seeds from 1000 up
are held out: they draw only values and question forms no day-to-day run sees, and only the release uses them, judged
on their own against floors. The floors were calibrated from three held-out runs: each set's mean less the larger of 2
points and two standard deviations (scored 93 %, suite 95 %, web cases 93 %). A change that wins on the everyday seed
but loses on the held-out one is fitted to the everyday answers. Never tune on the held-out results.

### 7.6 No live web in tests, and a network boundary

The owner's web search allowance was being spent by test runs, and once ran out mid-measurement. So no test uses a live
web service: search, forecasts, place names, rates and prices all come from the stand-in. Each search service's
documented request and answers are checked offline against the stand-in's shape (`tests/tools/search_contract.py`); the
other web services (forecasts, places, rates, prices) are called once before a release to check the stand-in's shapes
against theirs, never the search (`tests/tools/web_contract.py`). Every test process
that runs the app gets a sanitised environment with every proxy variable pointed at a local trap; inside the test build
the app's HTTP goes only to a numeric loopback address and, in a live run, to exactly the AI service's origin, with no
redirect followed. A hardware guard makes the camera and the infrared transmitter refuse during live runs, so no test
sends a real photo to the service or a code into the room.

### 7.7 Reviews, and saying what was not tested

- **Independent review before merge.** Branches were reviewed by someone who had not written them, from the code, not
  from the builder's summary. New device code was reviewed before it touched a real device, and the first review of
  each driver and of the smart-home layer found blockers every time (a login that would lock out every plug of a second
  account; a confirmation the model could skip; a discovery port that sent pairing to the wrong service). A second
  round found only smaller problems: two rounds and a final check was a sensible stopping point.
- **A critic of the measurements**, not only of the code. The review of the routing experiments overturned several of
  their claims (baseline repeats made while search was failing, a case-mix artefact, a runaway counted once that
  happened seven times) while agreeing with the verdicts.
- **Say which it is.** Do not report something as fixed when only the mechanism was fixed and the symptom was not
  reproduced. When something cannot be tested (a physical key, real audio, a sound to judge by ear, glyphs on the real
  screen), say so plainly and list it for the device.

## 8. Bringing up a new device

What this hardware taught, as a checklist for the next one. AGENTS.md sections 2, 7 and 8 have the detail.

### 8.1 Access

- Reach the device over a link you can script (here USB ADB as root, through a wrapper that recovers an "offline"
  link). **The link drops under load and can corrupt transfers**: check a checksum after every copy, wrap every device
  command in a timeout, and start anything long detached (`setsid nohup`) and poll it.
- Run things as the app's user, with its home and runtime folders. Point the XDG folders at a temporary folder for any
  test on the device, so the user's data is never touched.
- A recovery that restarts a shared resource (the ADB server) breaks other work using it; prefer the narrowest one.
  Do not restart the app or inject keys while the owner is using it; check first.

### 8.2 The screen

- **Measure what sending pixels costs before designing anything that moves.** On this SPI panel the kernel's work of
  pushing rows took about five times what drawing them did (an animating screen: 1.3 % of a core in the app, about
  6 % in the kernel's flush). The kernel sends at most one update every 50 ms, a full-width band from the first to the
  last 4 KiB page written: the cost follows the rows between the highest and lowest change, not the area.
- Redraw only what changed; keep animated areas to a few rows; 8 to 12 updates a second is plenty. Setting a label to
  the text it already has redraws it: an idle status bar was redrawn 12.5 times a second that way.
- Read the panel driver before trusting its blanking: this one only switches the backlight off for it, and resets and
  sets up the panel again on every wake (read from the driver, not tried). The app draws black once, stops drawing and
  switches the backlight off; and since the launcher does not restore the backlight when an app ends, a crash handler
  writes it back.
- A label sized by the toolkit from its text left its padding out of the measure, so a line that just fitted wrapped
  with no room for its last word, and the user took the lost word for a recognition fault. Size such labels yourself
  and check the longest in a screenshot.
- Render every screen headless to PNG (`--shots`) and compare pixel for pixel. Walk menus by row label, not by counted
  key presses: a new row once shifted every later screenshot without a word.

### 8.3 Input

- Dump the raw key codes first (`--keydump`). This keypad's fn and symbol layers send codes of their own, and the
  driver makes no auto-repeat, so the app makes it.
- A key the app has no use for, and a modifier on its own, still wake the screen and do nothing else.

### 8.4 Audio

- Go through the sound server (PipeWire here, with `pw-cat` and `wpctl`), not the sound card directly.
- **Ask for the built-in microphone by name.** "The default input" let the system switch a Bluetooth headset into call
  mode, silent both ways on this hardware. Keep headsets output-only.
- The microphone is weak: a fixed digital gain (5 times at 100 %), then each recording's level evened out (to a peak of
  about 23,000, at most 20 times more). A plug in the headphone socket moved the codec's input to the jack's pins and
  recorded silence; the recorder points it back for each recording.
- **Buffers.** The player's default 12 ms buffer skipped whenever the processor was busy; 300 ms cured it. The sound
  graph runs at the smallest buffer any client asks for, and another program's stream pulled it down to 2.7 ms: look at
  the graph's own monitor first when sound skips. Measure skips by recording the speaker through the microphone and
  comparing with the source (silent playback hid the problem), and measure a player's memory and the swap, not only the
  graph's error count. Music once skipped from the second track on because each track was a player process of about
  53 MB on a device with 350 MB; MP3s are now decoded in the app and played by `pacat`, about 8 MB in all, with no gap
  in a 90 s test.
- Never record the owner's music; test with a generated tone, and only when nothing else plays.

### 8.5 Processes, network and camera

- Time every helper program you spawn (here ffmpeg 0.9 s warm and 3 s cold, the camera program 2.1 s plus 0.7 s of
  exposure, Python 0.15 s) and never spawn on the UI thread. A child inherits every open descriptor unless they are
  closed: the screen's descriptor once reached a sandboxed Python. Close everything above stderr in the child, and if
  that cannot be made sure of, do not run it.
- **Name lookups took exactly 5 s each** on this device: the C library asks for IPv4 and IPv6 over one socket and one
  reply was lost. `RES_OPTIONS=single-request` is set before anything resolves, and other programs run on the device
  need the same.
- The Wi-Fi chip ignored the country code and hid channels 12 and 13 (a device-tree fix, `docs/wifi-channels-12-13.md`).
  Wi-Fi and Bluetooth share one radio, so Bluetooth audio stutters on a weak Wi-Fi signal: nothing in the app can fix it.
- The camera is mounted upside down: photos are turned 180 degrees by default. A smaller photo is taken on a tether.

### 8.6 Power

- Read the fuel gauge's units and signs (here µA: positive while charging on USB, negative on battery, 0 only when full
  on USB, so nothing can be measured on USB). Measure on battery: a detached logger every 10 s, unplug, use the device,
  plug back in, read the log. Plugging back in restarted the debug link and killed what it had started.
- Count the app's wake-ups. The first main loop polled every 16 ms: 62 wake-ups a second for as long as the app ran.
  Sleeping until the next timer or event made it 1.3 a second on a quiet screen (2.5 on the device, which reads its
  battery and Wi-Fi for the status bar), and the app's idle processor use 0.06 % of a core.
- Measure before optimising the app: with the screen off the platform drew about 245 to 260 mA, the app idling with a
  dimmed screen added about 15 mA, and answering took the whole to about 330 mA. The audio path the launcher kept open
  cost 42 mA, Wi-Fi 34 mA, the launcher's polling 15 mA; another processor governor cost 4 mA more. The large levers
  were device-wide settings, which need the owner's agreement.

### 8.7 Building, packaging, installing

- Fetch the cross compiler, the device's sysroot and the libraries into the project folder; install nothing system-wide.
  Three builds share all the sources: a screenless command-line build for the PC (the fastest loop), a desktop build
  with a window, and the device build.
- The device build is `-O2` with every function in its own section and the linker dropping unused ones (about a quarter
  smaller than `-O3` without them), installed stripped, with the unstripped binary kept for reading a crash.
- `-ffile-prefix-map` keeps the build machine's paths out of the binary. Scan the binary (`strings`) before every
  release anyway: a build in a worktree reached a library through a link outside the mapped path and embedded a path
  with the user's name.
- Ship a package, with its SHA-256 beside it and in the release notes (lookalike repositories have offered fake
  installers of other agents). Install with the package manager, never by copying files, so its maintainer scripts run.
  Replace another package's file only through the package manager's diversion, and undo it on removal.
- **Run the device build on a PC.** The device binary runs under `qemu-aarch64` with the device's sysroot, and a small
  `LD_PRELOAD` shim that answers the framebuffer ioctls for a regular file and reads key events from a FIFO: frames can
  be read back and keys pressed. That is how the event-driven main loop was checked (alarm, banner, keys, reminders,
  dimming) before it reached the device.

## 9. Porting to another language or device

### 9.1 What carries over

- **The loop's steps** (section 3), as named steps rather than one long function. None of them depends on C++.
- **The tool contract** (5.1) and the rules for writing tools (5.2).
- **The consent rules** (section 4): the app's own question, the plain yes, text from outside, the caps.
- **The black-box harness.** Every test above drives the program from outside: `--ask "text"`, `--ask-wav file`,
  `--chat`, `--tool NAME 'JSON'`, `--steer`, `--talk-over`, `--at-tool`, `--prompt`, `--schema`, plus a records file
  and a trace (JSON lines: per call, purpose, timings, sizes, the token counts the service reports; never words, keys or
  model ids). A port in another language that offers the same command line, printed lines and records file can run the
  same scorer, the same scripted model, the same stand-in web and the same gate.
- **The device-free layers.** The agent and its tools, the stores, the network layer and the smart-home layer touch no
  hardware: about 31,800 of the 44,600 lines of `src/` (the platform layer is about 2,700, the screen about 9,200).

### 9.2 The platform contract

Each of these is a narrow, mostly blocking function with a thread rule. A new device implements them, and nothing in the
agent, the tools, the stores or the smart home changes; the screens (about 9,200 lines: 320 by 170 layouts, the art,
the key map) are this device's and are redrawn for another one.

| Function | What it must do | Trap met here |
|---|---|---|
| display: init, brightness, screen off and on, snapshot to PNG | draw only what changed; off means nothing drawn or sent | the panel's own blanking; the backlight after a crash |
| input: key events with modifiers | a queue drained by the UI thread; auto-repeat if the driver has none | layer codes; no repeat from the driver |
| audio: recorder (16 kHz mono), speaker (a stream, stoppable), music (hold, play, play live, stop), alarm sound | never block the UI thread; a stop that does not wait for a hung player | the default input; buffer sizes; a descriptor closed under the writer |
| camera: capture to JPEG, cancellable | no old photo left behind on failure | start-up time; mounting |
| infrared: send, learn | refused under the test hardware guard | |
| power: battery percent, charging | cheap enough for the UI thread once a second | gauge units |
| network status: Wi-Fi joined, default route | read-only; a subprocess, never on the UI thread | a tether named like a wired port: judge by driver, not name |
| processes: spawn, run with timeout and cancel | close inherited descriptors; kill the process group on cancel | the fallback when the descriptors cannot be listed |
| clock: monotonic milliseconds | never the wall clock for timeouts | the wall clock jumps when a board without a battery clock syncs |

The prompt's device paragraph (camera, infrared, screen size, keyboard) and the tools offered (`look` needs a camera,
part of `tv_remote` needs infrared, `device` needs volume and brightness) are the only places the model hears about the
device. Build the paragraph from capabilities, and hide a tool the device cannot back with `offered`. A new prompt
moves the live baselines: record new ones for the new device.

### 9.3 What depends on the model, and what to measure again

- **The small-model controls** (3.13) depend on the model, not the device. With a new model, switch each off in turn
  against a new baseline and drop one at a time.
- **The prefix cache.** Read the cached share of the prompt from the trace for the second call of a request and the
  first call of a new conversation; both should be at least 95 %. Some model architectures and servers can silently
  reuse no prefix, which would cost about 6 s on every new conversation while answers stay correct: the gate would only
  see slower first words.
- **Reasoning actually off.** A server that refuses the field makes the app drop it, and a model that thinks by
  default then thinks on every call; the thinking markers are filtered, so the only symptom is slowness. Check that the
  reasoning tokens are 0 and the first text comes close to the first byte. Check that a new model's thinking markers are
  ones the filter knows.
- **Latency per link**: Wi-Fi, a phone's tether, a cellular modem. Bytes per exchange matter on a metered link.
- **On the device**: spawn costs, the panel's cost per row, the wake-ups, the idle draw.

### 9.4 Traps any language meets

| Trap | What happened here | The rule |
|---|---|---|
| Local time in the hour the clocks go back | `mktime`, left to choose, gave the same clock time an hour apart from one call to the next, so a daily reminder at 01:30 came round twice that night (found by review) | always take the earlier reading (`util::make_local`) |
| A date that does not exist | 31 February became 3 March without a word; folders named like countries read as UTC zones | check a date, time or zone exists before using it |
| Partial number parsing | `strtod` stopped at the first bad character: `"12oops"` cancelled reminder 12 | a number is read as a whole or refused |
| A double that is not finite or out of range converted to an int | undefined behaviour; a crash in `date_info` | finite values only, clamped first |
| Deeply nested JSON from another machine | copying, comparing and printing the tree recurse a level a call | refuse more than 32 levels before parsing |
| Recursive parsers | nested brackets overflowed the calculator's stack | a depth limit |
| A descriptor read under a lock, used after it | another thread closed it; a file opened meanwhile got the rest of a sentence | use a duplicate of your own |
| One HTTP connection cache for every thread | not allowed by libcurl, even with lock functions | share DNS and TLS sessions only; one handle per thread |
| A header carrying a key on a redirect | sent on to the redirect's host | follow no redirect where a key travels in a header |
| A status whose body was cut short | taken for a dropped connection and resent | the status stands |
| The time zone switched with `setenv` while threads read the environment | switched under a lock of its own, but other threads may still read it: still open in this code | avoid switching the process's zone; convert with the zone passed in |
| A rename by regular expression | renamed inside string literals too | restrict renames to code; compare the set of string literals before and after |
| A child process | inherits every descriptor not marked close-on-exec | close them in the child |

### 9.5 The order to build things in

1. A screenless command-line program with the loop and two or three tools, against a scripted model: the loop's
   shape and its tests before any hardware.
2. The trace, the records file and a live scored set of a few dozen cases with a stand-in web: measurement before
   tuning.
3. The trust rules in code: the second look, the claim guards, `say` with its checks, the round budget, failures that
   are never silent.
4. The consent layer, before the first tool that changes anything in the world.
5. Speech in and out, streamed by sentence; then steering and talk-over.
6. The device: the platform functions (9.2), each measured (8.2 to 8.6).
7. The screen, its golden screenshots, and the rest of the tools, each with its live cases and a neighbour that must
   not reach it.
8. The gate, the generated suite and the held-out seed, before the first change that is meant to make the model
   better.

## 10. How the work was run

- **Tickets.** A local tracker holds the sprints, a board and one entry per ticket (type, status, priority, size,
  links to its research and partial work). Decisions and the owner's words go in the ticket's log with the date;
  lessons worth keeping go into AGENTS.md section 8. A ticket that is not finished links to everything needed to carry
  on.
- **Research before code** for anything the owner had to choose: a report with options and a recommendation, the
  owner's decision recorded, then a brief for the builder.
- **Waves.** Work ran in waves of parallel branches, each in its own git worktree, each with a brief and a status file
  on disk, each ending at a save point: everything committed, each status final. Long sessions are interrupted, so
  nothing lives only in someone's head.
- **Shared machine rules.** Compiles go through a lock (four at a time: memory is short), one build per checkout, live
  runs one at a time through their own lock, test servers on ephemeral ports.
- **Review, fix, merge.** An independent review of each branch; a fix list; each finding fixed with a failing-first
  test; a second round for device code; then merge in a planned order. Before merging, the whole diff read once only
  for tidiness: code where its job lives, shared helpers used, small named steps, no dead code. A code-health
  refactor (ZB-035) restructured the tree so that each job has one place; new work keeps it that way.
- **Model-facing changes** (prompt, descriptions, schemas, the loop) are measured: the affected cases five times on
  both builds the same day, then both sets once, then the gate.
- **Releases.** The version bumped; all three builds made in the main checkout; the release profile (every offline
  group, both live sets, the gate against a baseline covering the roster, the held-out run, the device binary checked
  for its version and for test-only strings); the web contract check; the package; a scan of tracked files, the binary
  and the package for anything private; the package installed on the device with the package manager and tried there
  before it is published; then push, tag, and the release with the package and its SHA-256.
- **Public by default, private by rule.** The repository is public: no AI provider's name, address, key or model names,
  and no personal detail, ever; the scan enforces it. Plans, saved conversations and measurements with private detail
  stay in a git-ignored folder. Used briefs and reviews are deleted once their findings live in tickets, AGENTS.md or
  code.

## 11. Where to look

| For | Read |
|---|---|
| The code's layout, threads and locks | [AGENTS.md section 3](../AGENTS.md#3-code-layout) |
| The request loop in full detail | [AGENTS.md section 4](../AGENTS.md#4-how-a-request-flows); `src/agent/agent.cpp` |
| Building | [AGENTS.md section 5](../AGENTS.md#5-building); the README's Building section |
| Running the tests, the release procedure | [AGENTS.md section 6](../AGENTS.md#6-testing) |
| Each test, the live sets, the gate, the app's test modes and switches | [tests/README.md](../tests/README.md) |
| Working with the device | [AGENTS.md section 7](../AGENTS.md#7-working-with-the-device) |
| Every lesson, in full | [AGENTS.md section 8](../AGENTS.md#8-lessons-learnt-each-of-these-cost-real-time) |
| Adding a tool, a setting, a key, a screen, a search service, a device family | [AGENTS.md section 9](../AGENTS.md#9-adding-things) |
| The rules every tool shares | [docs/tools/README.md](tools/README.md) |
| One tool: how it works, its decisions and lessons | `docs/tools/<name>.md`, from [the index](tools/README.md) |
| The small-model controls | `src/agent/controls.h`; `ZB_EXP_OFF` in [tests/README.md](../tests/README.md) |
| The guards and the second look's words | `src/agent/guards.cpp` |
| The system prompt | `src/agent/prompt.cpp`; `--prompt` and `--schema` print what a request would get |
| The user's yes | `src/agent/consent.h` |
| What the user sees and sets | [README.md](../README.md) |
