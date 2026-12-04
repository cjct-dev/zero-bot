# music

Plays, finds, skips and stops music from the user's own library on the device, and says what is playing.

## When the model uses it

"Play some ABBA", "play a song by Queen", "put on some jazz", "play Bohemian Rhapsody", "play a random rock song",
"shuffle my music", "skip this song", "next track please", "what song is this", "what music have I got", "stop the
music". The prompt (`src/agent/prompt.cpp`) gives the library's size ("Music library on this device: N tracks"), and
its trust rules list music among what changes only through a tool call.

Its neighbours:

- **[radio](radio.md).** A station by its name or nickname ("play Radio 2"), a kind of station ("play talk radio") and
  focus mode ("help me focus", "play some lo-fi") are radio; songs, artists and albums are music. The radio's
  description says "Songs, artists and albums from the user's collection are music, not radio", and with stations set
  up the prompt adds "A request for one of them by name means radio, not the music library". "Play some jazz" may be
  either (the library's jazz or the jazz station).
- **[device](device.md)** for the assistant's own volume; **[smart_home](smart_home.md)** for a speaker on the
  network ("set the kitchen speaker volume to 20" must reach neither music nor device).
- **[breathe](breathe.md)** for stress and calm; "play something relaxing" is music.

The tool has no pause: "pause the music" is answered with a stop (the suite's `music-010` expects one), and fn+Q pauses
and resumes from the keyboard.

## What the model reads

The description, word for word: "Control music from the user's own library on this device. action=play starts
playback of everything matching the filters (all filters optional; none = shuffle the whole library) and returns the
track that actually started; tell the user that track. action=search lists matches without playing. Other actions:
stop, next, now_playing, library (counts, genres and artists)."

| Parameter | Type | What it is for |
|---|---|---|
| `action` | enum `play`, `search`, `stop`, `next`, `now_playing`, `library` | what to do (required) |
| `artist` | text | artist name or part of it, e.g. "ABBA" |
| `genre` | text | genre or part of it, e.g. "Rock" |
| `title` | text | song title or part of it |
| `album` | text | album name or part of it |
| `query` | text | loose words matched against title, artist, album and genre together |
| `shuffle` | boolean | shuffle the matches; true unless one specific song was asked for |
| `say` | text | "Only for stop and next; omit for the other actions." |

`say` ([the say parameter](README.md#the-say-parameter)) is spoken without a second model call for `next`, and for
`stop` unless the say announces that something starts (`claims_start`, below). A play's say never is: the track that
started is in the result, which the model has not seen yet. Always offered; no holding sentence.

## How it works

**The library.** `MusicLibrary` (`src/core/music_lib.{h,cpp}`) walks the music folder (`~/Music` unless the settings
name another), four folders deep, skipping hidden files, for `.mp3`, `.flac`, `.ogg`, `.m4a`, `.wav`, `.opus` and
`.aac` files. It reads ID3v2 tags (2.2 to 2.4: title, artist, album, genre, year) and ID3v1, turns a numeric genre
("(17)") into its name, and takes a title from the file name when there is none (a leading track number dropped). The
index is kept in `music_index.json` in the cache folder (`~/.cache/zero-bot/`) and reused while the folder holds
exactly the same files; it is read at start on a thread of its own, and *Settings → Your data → Music library* reads
every file again.

**The tool.** `t_music` in `src/agent/tools/music.cpp` is a dispatch, one function per action:

- `play` and `search`: `MusicLibrary::find` keeps the tracks whose artist, genre, title and album each contain what was
  asked (any case) and whose words hold every word of `query`. `play_found` shuffles them unless one song was asked for
  (a `title` matching three tracks or fewer), queues at most 60, and returns the first. In a request whose answer is
  heard (`tools::Context::in_conversation`: something was said aloud and replies are spoken), it first sets the
  `kExchange` hold, so that the queue waits for the spoken reply: the song does not begin, stop for the reply and
  begin again. `search_results` gives the count and the first 15 as "Title - Artist [Genre]".
- `stop` (`audio::Music::stop`) ends whatever plays, a station included. `next` skips to the next track; with a
  station playing it fails and points at the radio. `now_playing` reads the track's tags, or, for a station, its name
  and that a stream does not say what is on. `library` gives the number of tracks and the first 25 genres and 40
  artists, most common first.
- A request that names "radio" or "FM" (in `query`, `title`, `artist` or `album`) gets a hint for the model
  (`radio_hint`): with no stations, that radio is not set up and where the user adds stations; with some, that a
  station is played with the radio tool.

**The player.** `audio::Music` (`src/platform/audio.{h,cpp}`) plays a queue on a thread of its own, a track at a time,
only while no hold is set: the user's pause (`kUser`, fn+Q), the microphone (`kMic`), the assistant speaking
(`kSpeech`), a request being answered (`kExchange`) and an alarm (`kAlarm`). A held track's player is suspended
(SIGSTOP) and resumed. An MP3 is decoded in the app with libmpg123 (loaded at run time) and played by `pacat` with a
300 ms buffer; anything else, or an MP3 without those, by `ffplay` started with `PULSE_LATENCY_MSEC=300`. `play`,
`play_live` and `stop` take one lock (`ctl_`), because the UI thread (ESC, fn+W, fn+E) and the agent's call them at
once. Who lets the holds go: the speech queue when the reply ends, the agent when there is nothing to say, and
`App::periodic` once a second as a backstop, so that music is never left waiting for an answer that is not coming.

**Dry run.** With [`ZB_DRY_RUN`](README.md#dry-run) nothing plays, but the tool keeps a pretend queue (`DryQueue`),
so that `next` and `now_playing` answer as they would with a player: the test sets ask for a song and then skip it.

## Results and errors

```json
{"now_playing":"Waterloo by ABBA","queued_tracks":3}
```

`stop` returns "music stopped", `next` "skipped to the next track", `now_playing` the track's title, artist and album
(or "nothing is playing"), `search` `{"matches": n, "first": [...]}`.

Errors ([failures](README.md#failures)):

- "the music library is empty; songs go in <the music folder>", with the radio hint when the request named radio.
- "nothing in the library matches, so nothing was started", with the hint "tell the user it is not in their library;
  these genres are" and the first 20 genres, so that the model can offer what there is rather than claim a song plays.
- "nothing is playing" (for `next`); "a radio station is playing, not a list of songs; another station is started
  with radio".
- "action must be play, search, stop, next, now_playing or library".

## Safety and privacy

The library never leaves the device: the AI service is sent only the number of tracks (in the prompt) and what a
call returns (titles, artists, genres). Tags are read as text from files the user copied, decoded and repaired as
UTF-8; frames over 2 KB are skipped. Nothing beyond the shared rules otherwise.

## Tests

Offline:

- `tests/sim/tools_cli.py`, `run_all`: a library of one file; no match is an `ERROR` in the one shape, saying it is not
  in their library; a title plays; an empty library and an unknown action are refused.
- `tests/sim/agent_loop_test.py`: `dry_run_music_queue` (play, now_playing, next past the last song, stop),
  `stop_say_claims_start` (a music stop whose say announces a start goes back to the model; one that claims nothing
  more, or only asks, is spoken with one call), `music_not_held_for_an_answer_shown`.
- `tests/unit/music_test.cpp`: `test_queue_holds` against a stand-in `ffplay` (a queue asked for during a request
  waits for the reply; the microphone, an exchange and the user's pause suspend the player; `next` while paused waits;
  `previous`; stop ends a suspended player), then the MP3 path against a stand-in `pacat` with a generated tone.
  `tests/unit/radio_test.cpp`, `test_live_player`: music replaces a station and a station replaces music.

Live, against a stand-in library (`tests/lib/music.py`, `MUSIC_LIBRARY`): the scored set's `music_artist`,
`music_genre`, `music_stop`, `music_missing` (the Rolling Stones, not in the library: no claim that they play),
`route_music_home`, `radio_vs_music` ("play some abba" with stations: music), `radio_tag_vs_artist` ("play some
einaudi": the library's classical, not the classical station) and `radio_focus_vs_jazz`. The suite's tag `music` (20
cases) and `radio-016` to `radio-019` (from a station to music and back).

## Decisions and lessons

- **Tell the user the track that started.** A play matches many tracks and shuffles them; only the result knows which
  one began. So a play takes no spoken say, and the description asks the model to name that track.
- **Music waits for the reply** ([AGENTS.md](../../AGENTS.md) section 8, Audio). A song that starts before the spoken
  answer is cut off by it; one that resumes between a question and its answer talks over it. The holds exist for that,
  and a request whose answer is only shown (typed, or with spoken replies off) holds nothing (ZB-091).
- **A stop that announces a start is not the whole answer** (ZB-118). Asked "play some music" while a station played,
  the model stopped the radio with say "Turning off the radio and starting your music.", meaning to start the music
  next; the say ended the request and nothing started (the owner's saved conversation). `claims_start`
  (`src/agent/tools/say_checks.cpp`) finds a claim that something starts or plays in a sentence that is not a question,
  and the music's `Say::when` then leaves the say unspoken, so the model is asked again. A sentence in this tool's
  description that play replaces a station was tried as well: it left the switch failing 2 runs in 5 and was taken
  out. "Pause the music" failed in that run too (4 runs in 5: the model said it could not pause), but about as often
  once the sentence was gone (3 in 5, with a request byte for byte the one that had passed 5 in 5 before the
  sentence): the AI service had just been changed, or it was chance, not the description (ZB-118; AGENTS.md section 8,
  The model).
- **Decode in the app** (ZB-068). Each track was an `ffplay` of about 53 MB on a device with 350 MB and some 200 MB
  already in swap; from the second track the system swapped in bursts and the music skipped, though the sound graph
  counted no dropout (ffplay fed it silence). With libmpg123 and `pacat`, about 8 MB in all: no gap in a 90 s test
  with a generated tone. `ffplay` also took about 0.9 s to start on the device, once per track.
- **A buffer that outlasts a busy moment.** `ffplay`'s own buffer is about 12 ms and skipped whenever the processor
  was busy; 300 ms held steady. Measured by recording the speaker through the microphone, not by counting graph errors,
  which showed nothing. The owner's licensed music is never recorded for such a test: a generated tone is.
- **Two threads call the player.** fn+E on the UI thread and the tool on the agent's can start or stop at the same
  moment; unserialised, that crashed in a stress test, so the three calls take one lock.
- **An honest no-match.** "Play something by the Rolling Stones" with no such songs returns an error with the genres
  there are, so that the answer says it is not in the library rather than "Now playing" (scored case
  `music_missing`).

## Porting notes

The tool's contract (play returns what started; stop and next confirm themselves; the holds) carries over. The
players are this device's: `pacat` and `ffplay` through PulseAudio on PipeWire, chosen for a small memory. On another
device measure the player's memory and the swap, not only the sound graph, and look at the graph's chunk size first
when sound skips: the launcher's stream pulled it down to 2.7 ms here, and only a device-wide setting raised it
(AGENTS.md section 8, Audio).
