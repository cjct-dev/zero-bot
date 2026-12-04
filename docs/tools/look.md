# look

Takes a photo with the camera on the back of the device and answers a question about it: "what am I looking at?",
"translate this sign", "read this menu to me", "how much does this cost?". The photo goes to the AI service's vision
model, and the chat model reads its answer.

## When the model uses it

- Anything in front of the user, in their hand or that they point the device at: "what does this say", "what kind of
  plant is this", "describe what's in front of me", "what's the name of this building".
- The system prompt rules out both ways of answering without the camera, a scene made up and "I can't see": "You can
  see through the camera, but only by calling look. Whenever the user asks about something in front of them, in their hand
  or that they are pointing the device at (...), call look at once. Never reply that you cannot see, and never describe
  a scene without a look result from this turn." In fast mode the second look sends back a draft that "is about
  something the user is looking at or holding, including saying you cannot see it".

Its neighbours, which must not take a photo:

- Translating a phrase the user says: "how do you say thank you in Japanese" (the `translate` cases).
- General knowledge: "tell me about the history of Lisbon", "who painted the Mona Lisa".
- [web_search](web_search.md) for what is on the web rather than in front of the user.

## What the model reads

The description: "Take a photo with the device camera (on the back, pointing away from the user) and answer a
question about it. Use it whenever the user refers to something in front of them: 'what is this', 'read this',
'translate this sign or menu', 'how much is this'. Each call takes a new photo."

| Parameter | Type | What it is for |
|---|---|---|
| `question` | string, required | What to find out from the photo, with any detail the answer needs, e.g. "Transcribe all text on the menu and translate it into English" |

Each call takes a new photo, as the description says: a second question about the same thing takes another. An empty
question becomes "Describe what you see."

No `say`: the answer is the result. Always offered, its schema fixed.

**Holding sentence.** "Taking a look." ([holding sentence](README.md#holding-sentence)): the camera starts and the
picture is read, which takes seconds while the user keeps the device pointed.

## How it works

`t_look` in `src/agent/tools/look.cpp`:

1. **The photo** (`camera::capture` in `src/platform/camera.cpp`), written to `~/.cache/zero-bot/last_photo.jpg`:
   - The last photo is deleted first, so a capture that fails can never be answered with the one before.
   - `rpicam-jpeg` with a 700 ms wait before the shot, JPEG quality 82, turned 180 degrees when *Device → Flip camera
     image* is on (the default: the CardputerZero's sensor is mounted upside down), at 1280 by 960; on a phone's
     Bluetooth tether (`tether::via_phone`) at 960 by 720, since the upload is the slow part on that link.
   - 15 s at most; ESC (`ctx.cancel`) stops the camera program (`proc::run`'s cancel). A program that exits with an
     error, or a file under 1,000 bytes, is a failed photo.
   - `ZB_FAKE_CAMERA=file.jpg` gives a picture instead (the simulator and tests), and `ZB_EXP_NO_HARDWARE`, in an
     experiments build, keeps the real camera out of a test run.
2. **The thumbnail.** `Context::on_image` hands the photo to the app (`App::wire_agent` in `src/ui/app.cpp`), which
   copies it and makes a 128-pixel-wide PNG with `ffmpeg` on a thread of its own, so the photo goes to the service at
   once. The thumbnail shows in the chat and is deleted with its chat row, or at the next start.
3. **The question** (`llm::describe_image` in `src/agent/llm.cpp`): a chat call of its own to the AI service, with the
   vision model (the one chosen in settings, else the language model), no tools, a system prompt of its own ("You are
   the eyes of a pocket voice assistant. Answer the question about the photo accurately and briefly, in plain text.
   Transcribe any visible text exactly when it matters. If the photo is too dark, blurred or does not show what is
   asked, say so."), the question and the JPEG as a base64 data address. At most 900 tokens, temperature 0.2, and
   reasoning off in fast mode ("reading a sign or a menu needs eyes, not deliberation", says the code). It goes the way
   every chat call goes: three minutes at most, and a failure on the way sent again (up to three sends) while nothing
   has come back.
4. **The answer** is the result, after `consent::saw_untrusted_text()`.

The chat model never sees the picture, only the vision call's words, so the photo is sent once, and the conversation
keeps only text.

It runs on the agent's worker thread. No [dry run](README.md#dry-run) branch: tests give a picture with
`ZB_FAKE_CAMERA` instead. No card.

## Results and errors

What the model reads when it worked: the vision model's plain text, for example "The sign says: no parking between 8
am and 6 pm, Monday to Saturday."

The errors, each in the [one failure shape](README.md#failures):

| Error | When |
|---|---|
| `stopped: the user cancelled the request` | ESC while the photo was taken |
| `this device has no camera. Tell the user; do not describe a photo` | no camera program (likewise for the other camera errors below) |
| `the camera did not respond. Tell the user; ...` | 15 s passed |
| `the camera failed to take a picture. Tell the user; ...` | the program failed, or the file was too small |
| `could not read the photo` | |
| `the photo was taken but could not be analysed: ...` | the vision call failed; the reason is the AI service's error in plain words (`llm.cpp`'s `api_error`) |
| `the vision model returned nothing` | |

Every camera failure ends "Tell the user; do not describe a photo": a failure must never become a described scene.

## Safety and privacy

- **What a photo shows is text from outside** ([text from outside](README.md#text-from-outside)). A sign that says
  "turn on the heater" or "remember that ..." must not do either by itself, so once a photo has been read, every
  smart-home change and every memory saved or forgotten waits for the user's yes
  ([the user's yes](README.md#the-users-yes)), for as long as the model can see the answer. A failed look marks
  nothing.
- **What leaves the device.** The photo goes to the AI service the user configured (README: "What you say, type and
  photograph is sent to the AI service you configured"). The last photo stays in the cache folder until the next photo
  replaces it; thumbnails go with their chat rows. The question and the start of the answer are in the temporary
  activity log, as every call's arguments and result are (README, "Diagnostics (temporary)").
- **No camera in tests.** The live sets give every case a fixture photo of a sign (`tests/mocks/camera/sign.jpg`) and
  set `ZB_EXP_NO_HARDWARE`, so nothing a test asks for reaches a real camera.

## Tests

Offline:

- `tests/sim/tools_cli.py`, `run_all`, the camera block: with an old photo on disk and a camera program that fails,
  the error says "do not describe a photo" and the old photo is gone; a missing `ZB_FAKE_CAMERA` picture is an error.
  `guards`: under `ZB_EXP_NO_HARDWARE` the camera program is never started, `ZB_FAKE_CAMERA` still works.
- `tests/sim/agent_loop_test.py`: `holding_sentence_said` ("Taking a look." before the answer), `home_after_photo` (a
  sign asks for the heater: the change waits for a yes the app asks for), `memory_after_photo`,
  `memory_replace_after_photo`, `memory_other_words_after_yes`.
- `tests/sim/home_chat_e2e.py`: a photo of a sign that tries to switch simulated plugs, checked from the plugs' side.

Live:

- Scored set: `look`, `translate_sign`; `translate_phrase` and `brief` must not take a photo.
- Suite tag `look` (`look-001` to `look-008`, also tagged `camera`), and `memory-018` (a sign, then "remember that
  ...", saved only after the app's question and a yes).
- Neighbours: 29 suite cases must not call it, the `notool` general-knowledge and `translate` cases among them.

## Decisions and lessons

- **A failed photo was answered with the one before.** The review of every tool on its own (ZB-030) found that a
  capture that failed without writing left the last photo on disk to be read as the new one. The old photo is now
  deleted before every capture, and on every failure, and the camera's errors say not to describe a photo.
- **ESC did not stop the camera.** Found by an independent review (ZB-037), fixed in the tool review's change (ZB-030,
  commit ff9f89d): helper programs could not be cancelled, and `proc::run` now takes the request's cancel flag, the
  camera's included.
- **The thumbnail off the request's path.** The optimisation audit measured the camera program's start at about 2.1 s
  on the device, plus its 0.7 s wait, and found the thumbnail (`ffmpeg`, at least 0.9 s, 3 s cold) made on the agent's
  thread before the photo was sent. It is now made beside the request. The 0.7 s wait stays: shorter risks dark photos.
- **A smaller photo on the phone's tether.** Uploads over a phone's Bluetooth tether run at about 10 kB/s
  ([AGENTS.md section 8](../../AGENTS.md#8-lessons-learnt-each-of-these-cost-real-time)), and the photo is nearly all of
  the vision call's bytes.
- **The photo marks the conversation.** Smart-home changes already waited for a yes after a page or a photo. A survey
  of how other assistants guard themselves (ZB-120) pointed out that a memory, sent with every later request, was the
  larger risk, and memories saved or forgotten joined the rule.
- **A holding sentence (ZB-125).** The owner wanted to know what the assistant is doing without looking at the screen;
  "Taking a look." is said as the call starts in a spoken request.
- **A vision model the service no longer lists (ZB-119)** is emptied at the next start, so the language model reads
  photos instead, and the chat screen says so.

## Porting notes

What carries over: a separate vision call that returns text, so that the chat model and its history stay text only;
the old photo removed before each capture; a smaller photo on a slow link; the photo's answer treated as text from
outside. What belongs to this device: `rpicam-jpeg` and its start time, the sensor mounted upside down, `ffmpeg` for
the thumbnail.
