#!/bin/sh
# Device-free unit tests: the smart-home layer (store, names, schema, safety rules, locking,
# pairing, the Tapo driver's refusals, colours), the drivers' own tests (Fire TV, HomeKit, Hue,
# Kasa, WiZ, Shelly) and the helpers they share (drivers/support), the HTTP options for devices, the timers (the timer tool, storage, the
# countdown, the alarm and its player), the radio (the station file, the tool, the check of a
# stream, the player's live mode), the keys (what each does on the chat screen, and the key guide),
# when the screen dims and goes off, what the other tools stand on (calculator, dates, time
# zones, helper programs, card and ID numbers, hidden characters, the user's yes, the result cards), what every thread shares (one file saved by two threads, the settings,
# all-day alerts when the clocks change, the store's lock while its files are written, the main
# loop's sleep and what wakes it) and the small shared helpers (failure shape, battery,
# Wi-Fi list, default route, monotonic count, start of a day, numeric and typed dates, an event's
# next time, the breathing timing), dusk and night from the sun (sunrise and sunset, polar day and
# night, the zone tables' coordinates, the home city's place in the settings), the speaker stopped on
# another thread, the microphone's route with a plug in the jack, the music player (its queue under
# the holds, its MP3 path), which models are chosen (ui/models.h), a streamed reply's parts (agent/llm_stream.h), web search's layer against
# stand-in services (agent/search), the art engine (ui/art: the canvas, its pictures, every scene's frames and
# what they send the panel, which scene plays for what) and the diagnostics (the activity log and saved conversations; temporary). Nothing but 127.0.0.1 is contacted, and no AI
# service, sound or screen is needed (stand-ins take the place of pw-cat, pacat, amixer and ffplay).
#
#   tests/unit/run_unit.sh                          build into build/unit and run
#   ZB_UPDATE_SNAPSHOTS=1 tests/unit/run_unit.sh    rewrite tests/unit/snapshots/*.json from the current schema
#   ZB_BUILD_WRAPPER=cmd tests/unit/run_unit.sh     run each compile through cmd (e.g. a lock on a shared machine)
#   ZB_UNIT_BUILD_ONLY=1 tests/unit/run_unit.sh     build the test programs (the drivers' *_cli too) and stop
#   ZB_UNIT_SKIP_SCRIPTS=1 tests/unit/run_unit.sh   leave out tests/sim/tools_cli.py and tests/sim/agent_loop_test.py
#                                                   (tests/run.py runs them as groups of their own)
#
# When the command-line build exists (build/cli/zero_bot), the timer and radio tools are also run
# through it, zero_bot --tool timer '{...}', with a fresh, temporary state folder, the system
# prompt and tool list are checked to say nothing of radio until stations are listed, the other
# tools that need no network are run too (tests/sim/tools_cli.py: good, wrong and hostile arguments),
# and the request loop is run against a scripted chat service (tests/sim/agent_loop_test.py). CXX
# picks the compiler (default g++). Exits non-zero when anything fails.
set -eu
cd "$(dirname "$0")/../.."   # the repository: every path below is from there
OUT=build/unit
mkdir -p "$OUT"
CXX="${CXX:-g++}"
FLAGS="-std=c++17 -O1 -g -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Isrc -Ithird_party \
 -DZB_VERSION=\"unit\" -DZB_DESKTOP=1 -DZB_CLI_ONLY=1"
WRAP="${ZB_BUILD_WRAPPER:-}"
state=$(mktemp -d)
trap 'rm -rf "$state"' EXIT INT TERM

# Every driver in src/smarthome/drivers/ is built: registry.cpp names each family's make_<family>_driver(),
# so a family registered there (AGENTS.md section 9) links here with nothing else to change.
DRIVERS=$(echo src/smarthome/drivers/*.cpp)
# The smart-home layer asks the user's yes through agent/consent.cpp.
APP="src/smarthome/store.cpp src/smarthome/targets.cpp src/smarthome/control.cpp src/smarthome/tool.cpp
     src/smarthome/discovery.cpp src/smarthome/tapo.cpp $DRIVERS src/agent/consent.cpp src/core/util.cpp src/platform/proc.cpp
     src/platform/sys.cpp src/platform/net_status.cpp src/net/http.cpp"
# The timers need only these, with util.cpp and proc.cpp from above.
TIMERS="src/core/timers.cpp src/core/store.cpp src/platform/audio.cpp src/platform/codec.cpp"
# The radio needs these on top of the smart-home objects (for its name cleaning; net_status.cpp for the
# tether) and audio.cpp.
RADIO="src/core/radio.cpp src/core/tether.cpp"
# The tools' foundations: the calculator, the check for card and ID numbers, the memory and list tools (with the store,
# the settings and say's checks), the calendar, reminder and timer tools (with the timers from TIMERS), the result cards
# and the tool runner (tools_test.cpp gives it a stand-in registry), with util.cpp, proc.cpp, sys.cpp and consent.cpp
# from above and common.cpp from SEARCH.
TOOLS="src/agent/calc.cpp src/agent/tools/sensitive.cpp src/agent/tools/memory_save.cpp src/agent/tools/memory_delete.cpp
       src/agent/tools/list.cpp src/agent/tools/say_checks.cpp src/agent/card.cpp src/agent/tools/run.cpp
       src/agent/tools/events.cpp src/agent/tools/calendar_add.cpp src/agent/tools/calendar_update.cpp
       src/agent/tools/calendar_list.cpp src/agent/tools/reminder.cpp src/agent/tools/timer.cpp"
# DIAGNOSTICS (temporary): the activity log and saved conversations, with util.cpp from above.
DIAG="src/core/activity.cpp src/core/settings.cpp"
# What an older version left behind (core_test), with util.cpp and proc.cpp from above.
UPGRADE="src/core/upgrade.cpp"
# The shared helpers core_test checks, with net_status.cpp and sys.cpp from APP, and the breathing timing.
HELPERS="src/platform/power.cpp src/core/breath.cpp"
# Dusk and night from the sun, with settings.cpp from DIAG and util.cpp and proc.cpp from above.
DUSK="src/core/dusk.cpp"
# What every thread shares: files saved at once, the settings, the calendar's alerts (store.cpp
# from TIMERS, util.cpp from above, settings.cpp from DIAG).
# Web search's layer and every service built in (agent/search), with settings.cpp and activity.cpp from DIAG (each
# service asked is noted in the activity log) and the smart-home objects (the layer marks a web page's words as
# untrusted): providers/registry.cpp names each service's
# make_<kind>_provider(), so a service registered there links here with nothing else to change.
SEARCH="src/agent/search/search.cpp src/agent/search/usage.cpp $(echo src/agent/search/providers/*.cpp) src/agent/tools/web.cpp src/agent/tools/common.cpp"
# The art engine without its view (ui/art): every scene in scenes/ links here as it is added (registry: scenes.cpp),
# and which scene plays for what (pick.cpp, with util.cpp and proc.cpp from above).
ART="src/ui/art/canvas.cpp src/ui/art/assets.cpp src/ui/art/scenes.cpp src/ui/art/pick.cpp $(echo src/ui/art/scenes/*.cpp)"

obj_of() { echo "$OUT/$(echo "$1" | tr '/' '_' | sed 's/\.cpp$/.o/')"; }

# Objects are rebuilt only when their source or a header in src/ is newer.
newest_header=$(find src -name '*.h' -newer "$OUT/.stamp" 2>/dev/null | head -n 1 || true)
for src in $APP $TIMERS $RADIO $TOOLS $DIAG $UPGRADE $HELPERS $DUSK $SEARCH $ART tests/unit/art_test.cpp tests/unit/dusk_test.cpp tests/unit/search_test.cpp tests/unit/activity_test.cpp tests/unit/core_test.cpp tests/unit/smarthome_test.cpp tests/unit/http_test.cpp tests/unit/timers_test.cpp tests/unit/mic_route_test.cpp tests/unit/music_test.cpp tests/unit/speaker_test.cpp \
           tests/unit/radio_test.cpp tests/unit/tools_test.cpp tests/unit/firetv_test.cpp tests/unit/firetv_cli.cpp \
           tests/unit/homekit_test.cpp tests/unit/homekit_cli.cpp tests/unit/hue_test.cpp tests/unit/hue_cli.cpp \
           tests/unit/kasa_test.cpp tests/unit/kasa_cli.cpp tests/unit/wiz_test.cpp tests/unit/wiz_cli.cpp \
           tests/unit/shelly_test.cpp tests/unit/shelly_cli.cpp tests/unit/support_test.cpp src/ui/key_guide.cpp tests/unit/key_guide_test.cpp \
           src/ui/screen_idle.cpp tests/unit/screen_idle_test.cpp tests/unit/models_test.cpp tests/unit/llm_stream_test.cpp; do
    obj=$(obj_of "$src")
    if [ ! -f "$obj" ] || [ "$src" -nt "$obj" ] || [ -n "$newest_header" ]; then
        echo "compiling $src"
        $WRAP $CXX $FLAGS -c "$src" -o "$obj"
    fi
done
touch "$OUT/.stamp"
objs=""
for src in $APP; do objs="$objs $(obj_of "$src")"; done
timer_objs="$(obj_of src/core/util.cpp) $(obj_of src/platform/proc.cpp)"
for src in $TIMERS; do timer_objs="$timer_objs $(obj_of "$src")"; done
$WRAP $CXX -o "$OUT/smarthome_test" "$OUT/tests_unit_smarthome_test.o" $objs -lcurl -lcrypto -lpthread
$WRAP $CXX -o "$OUT/http_test" "$OUT/tests_unit_http_test.o" $objs -lcurl -lcrypto -lpthread
$WRAP $CXX -o "$OUT/timers_test" "$OUT/tests_unit_timers_test.o" $timer_objs -ldl -lpthread
$WRAP $CXX -o "$OUT/mic_route_test" "$OUT/tests_unit_mic_route_test.o" $timer_objs -ldl -lpthread
$WRAP $CXX -o "$OUT/music_test" "$OUT/tests_unit_music_test.o" $timer_objs -ldl -lpthread
# write() wrapped, so the test can hold the speaker's writer between taking the pipe and writing to it.
$WRAP $CXX -o "$OUT/speaker_test" "$OUT/tests_unit_speaker_test.o" $timer_objs -ldl -lpthread -Wl,--wrap=write
radio_objs="$(obj_of src/platform/audio.cpp) $(obj_of src/platform/codec.cpp)"
for src in $RADIO; do radio_objs="$radio_objs $(obj_of "$src")"; done
$WRAP $CXX -o "$OUT/radio_test" "$OUT/tests_unit_radio_test.o" $radio_objs $objs -lcurl -lcrypto -ldl -lpthread
$WRAP $CXX -o "$OUT/tools_test" "$OUT/tests_unit_tools_test.o" "$(obj_of src/agent/calc.cpp)" "$(obj_of src/core/util.cpp)" \
    "$(obj_of src/platform/proc.cpp)" "$(obj_of src/agent/tools/sensitive.cpp)" "$(obj_of src/agent/tools/common.cpp)" \
    "$(obj_of src/agent/card.cpp)" "$(obj_of src/agent/tools/run.cpp)" \
    "$(obj_of src/agent/consent.cpp)" "$(obj_of src/agent/tools/memory_save.cpp)" "$(obj_of src/agent/tools/memory_delete.cpp)" \
    "$(obj_of src/agent/tools/list.cpp)" "$(obj_of src/agent/tools/say_checks.cpp)" "$(obj_of src/core/store.cpp)" "$(obj_of src/core/settings.cpp)" \
    "$(obj_of src/platform/sys.cpp)" "$(obj_of src/agent/tools/events.cpp)" "$(obj_of src/agent/tools/calendar_add.cpp)" \
    "$(obj_of src/agent/tools/calendar_update.cpp)" "$(obj_of src/agent/tools/calendar_list.cpp)" \
    "$(obj_of src/agent/tools/reminder.cpp)" "$(obj_of src/agent/tools/timer.cpp)" "$(obj_of src/core/timers.cpp)" \
    "$(obj_of src/platform/audio.cpp)" "$(obj_of src/platform/codec.cpp)" -ldl -lpthread
# The Fire TV driver's own tests; firetv_cli is what tests/sim/firetv_e2e.py drives against its mock.
$WRAP $CXX -o "$OUT/firetv_test" "$OUT/tests_unit_firetv_test.o" $objs -lcurl -lcrypto -lpthread
$WRAP $CXX -o "$OUT/firetv_cli" "$OUT/tests_unit_firetv_cli.o" $objs -lcurl -lcrypto -lpthread
# The same for the HomeKit driver (tests/sim/homekit_e2e.py drives homekit_cli).
$WRAP $CXX -o "$OUT/homekit_test" "$OUT/tests_unit_homekit_test.o" $objs -lcurl -lcrypto -lpthread
$WRAP $CXX -o "$OUT/homekit_cli" "$OUT/tests_unit_homekit_cli.o" $objs -lcurl -lcrypto -lpthread
# The same for the Hue driver (tests/sim/hue_e2e.py drives hue_cli).
$WRAP $CXX -o "$OUT/hue_test" "$OUT/tests_unit_hue_test.o" $objs -lcurl -lcrypto -lpthread
$WRAP $CXX -o "$OUT/hue_cli" "$OUT/tests_unit_hue_cli.o" $objs -lcurl -lcrypto -lpthread
# The same for the Kasa driver (tests/sim/kasa_e2e.py drives kasa_cli).
$WRAP $CXX -o "$OUT/kasa_test" "$OUT/tests_unit_kasa_test.o" $objs -lcurl -lcrypto -lpthread
$WRAP $CXX -o "$OUT/kasa_cli" "$OUT/tests_unit_kasa_cli.o" $objs -lcurl -lcrypto -lpthread
# The same for the WiZ driver (tests/sim/wiz_e2e.py drives wiz_cli).
$WRAP $CXX -o "$OUT/wiz_test" "$OUT/tests_unit_wiz_test.o" $objs -lcurl -lcrypto -lpthread
$WRAP $CXX -o "$OUT/wiz_cli" "$OUT/tests_unit_wiz_cli.o" $objs -lcurl -lcrypto -lpthread
# The same for the Shelly driver (tests/sim/shelly_e2e.py drives shelly_cli).
$WRAP $CXX -o "$OUT/shelly_test" "$OUT/tests_unit_shelly_test.o" $objs -lcurl -lcrypto -lpthread
$WRAP $CXX -o "$OUT/shelly_cli" "$OUT/tests_unit_shelly_cli.o" $objs -lcurl -lcrypto -lpthread
# The helpers the drivers share (drivers/support): JSON depth, UTF-8, MAC digits, hex, digests, certificates.
$WRAP $CXX -o "$OUT/support_test" "$OUT/tests_unit_support_test.o" "$(obj_of src/smarthome/drivers/support.cpp)" \
    "$(obj_of src/core/util.cpp)" "$(obj_of src/platform/proc.cpp)" -lcrypto -lpthread
# What each key does on the chat screen, and the key guide that lists them (no screen needed).
$WRAP $CXX -o "$OUT/key_guide_test" "$OUT/tests_unit_key_guide_test.o" "$(obj_of src/ui/key_guide.cpp)"
# When the screen dims and goes off, and the backlight a crash puts back (no screen needed).
$WRAP $CXX -o "$OUT/screen_idle_test" "$OUT/tests_unit_screen_idle_test.o" "$(obj_of src/ui/screen_idle.cpp)" "$(obj_of src/platform/sys.cpp)"
# Which models are chosen without the user, and which settings offer (ui/models.h: inline, nothing to link).
$WRAP $CXX -o "$OUT/models_test" "$OUT/tests_unit_models_test.o"
# A streamed chat reply: its lines across chunks, its answer cleared of thinking markers (agent/llm_stream.h: inline).
$WRAP $CXX -o "$OUT/llm_stream_test" "$OUT/tests_unit_llm_stream_test.o"
# Files saved by two threads at once, the settings shared between threads, all-day alerts when the clocks change,
# the store's lock while its files are written (fsync wrapped, so the test can make a write slow), the
# main loop's sleep and what wakes it (core/ui_queue.h: inline).
$WRAP $CXX -o "$OUT/core_test" "$OUT/tests_unit_core_test.o" "$(obj_of src/core/settings.cpp)" "$(obj_of src/core/store.cpp)" \
    "$(obj_of src/core/upgrade.cpp)" "$(obj_of src/core/util.cpp)" "$(obj_of src/platform/proc.cpp)" \
    "$(obj_of src/platform/net_status.cpp)" "$(obj_of src/platform/power.cpp)" "$(obj_of src/platform/sys.cpp)" \
    "$(obj_of src/core/breath.cpp)" -lpthread \
    -Wl,--wrap=fsync
# Dusk and night from the sun (core/dusk.h), and the home city's place in the settings.
$WRAP $CXX -o "$OUT/dusk_test" "$OUT/tests_unit_dusk_test.o" "$(obj_of src/core/dusk.cpp)" \
    "$(obj_of src/core/settings.cpp)" "$(obj_of src/core/util.cpp)" "$(obj_of src/platform/proc.cpp)" -lpthread
# Web search's layer against stand-in services (no service built in is asked).
search_objs="$(obj_of src/core/settings.cpp) $(obj_of src/core/activity.cpp)"
for src in $SEARCH; do search_objs="$search_objs $(obj_of "$src")"; done
$WRAP $CXX -o "$OUT/search_test" "$OUT/tests_unit_search_test.o" $search_objs $objs -lcurl -lcrypto -lpthread
# The art engine: the canvas, PNG decoding (libpng), every scene against its panel budget and its animation (the
# breathing scene with the breathing timing, which it follows), which scene plays for what.
art_objs="$(obj_of src/core/util.cpp) $(obj_of src/platform/proc.cpp)"
for src in $ART; do art_objs="$art_objs $(obj_of "$src")"; done
$WRAP $CXX -o "$OUT/art_test" "$OUT/tests_unit_art_test.o" $art_objs "$(obj_of src/core/breath.cpp)" -lpng -lz -lpthread
# DIAGNOSTICS (temporary): saved conversations.
$WRAP $CXX -o "$OUT/activity_test" "$OUT/tests_unit_activity_test.o" "$(obj_of src/core/activity.cpp)" \
    "$(obj_of src/core/settings.cpp)" "$(obj_of src/core/util.cpp)" -lpthread
if [ "${ZB_UNIT_BUILD_ONLY:-}" = 1 ]; then
    echo "built the unit test programs into $OUT (ZB_UNIT_BUILD_ONLY=1: nothing run)"
    exit 0
fi

failed=0
echo "=== smart home"
"$OUT/smarthome_test" tests/unit/snapshots || failed=1
echo "=== http options"
python3 -I tests/unit/http_peer.py "$OUT/http_test" || failed=1
echo "=== Fire TV driver"
"$OUT/firetv_test" tests/mocks/firetv || failed=1
echo "=== HomeKit driver"
"$OUT/homekit_test" || failed=1
echo "=== Hue driver"
"$OUT/hue_test" tests/mocks/hue || failed=1
echo "=== Kasa driver"
"$OUT/kasa_test" || failed=1
echo "=== WiZ driver"
"$OUT/wiz_test" || failed=1
echo "=== Shelly driver"
"$OUT/shelly_test" || failed=1
echo "=== the drivers' shared helpers"
"$OUT/support_test" tests/mocks || failed=1
echo "=== keys"
"$OUT/key_guide_test" || failed=1
echo "=== screen off"
"$OUT/screen_idle_test" || failed=1
echo "=== model choice"
"$OUT/models_test" || failed=1
echo "=== a streamed reply: lines and thinking markers"
"$OUT/llm_stream_test" || failed=1
echo "=== core: files saved at once, settings shared between threads, all-day alerts and clock changes, the store's lock, the lists' store, the main loop's sleep, an old drop-in, dates said, typed and repeated, breathing"
"$OUT/core_test" "$state/core" || failed=1
echo "=== dusk and night: sunrise and sunset, polar day and night, the zone tables, the home city's place"
"$OUT/dusk_test" "$state/dusk" || failed=1
echo "=== web search: the registry, outcomes, set up or not, what the model reads"
"$OUT/search_test" "$state/search" || failed=1
echo "=== art: the canvas, its pictures, every scene's frames and what they send the panel, which scene plays for what"
"$OUT/art_test" || failed=1
echo "=== diagnostics: saved conversations (temporary)"
"$OUT/activity_test" "$state/activity" || failed=1

echo "=== radio"
TMPDIR="$state" python3 -I tests/unit/radio_peer.py "$OUT/radio_test" || failed=1

echo "=== tools: calculator, dates, time zones, helper programs, card and ID numbers, hidden characters, the user's yes, the list tool, events, reminders and timers from outside, result cards"
TZ=UTC "$OUT/tools_test" "$state" || failed=1

echo "=== timers"
# As someone would run the binary by hand: no XDG folders set, and a home that holds data of its
# own, which the tests must leave exactly as it was (they keep to a temporary folder of their own).
home="$state/home"
mkdir -p "$home/.local/share/zero-bot"
for f in calendar memory reminders; do
    printf '[{"id":1,"text":"%s kept","due":1,"created":1}]\n' "$f" > "$home/.local/share/zero-bot/$f.json"
    cp "$home/.local/share/zero-bot/$f.json" "$state/$f.expected"
done
env -u XDG_CONFIG_HOME -u XDG_DATA_HOME -u XDG_CACHE_HOME HOME="$home" TMPDIR="$state" TZ=UTC "$OUT/timers_test" || failed=1
echo "=== the built-in microphone with a plug in the jack"
"$OUT/mic_route_test" || failed=1
echo "=== music: the queue under the holds; MP3 decoded in the app and played by pacat"
"$OUT/music_test" || failed=1
echo "=== the speaker written on one thread, stopped on another"
TMPDIR="$state" "$OUT/speaker_test" || failed=1
for f in calendar memory reminders; do
    if ! cmp -s "$home/.local/share/zero-bot/$f.json" "$state/$f.expected"; then
        echo "FAIL the tests changed $f.json in the home folder they were run from"
        failed=1
    fi
done

cli=build/cli/zero_bot
if [ ! -x "$cli" ]; then
    echo "=== $cli not built: the timer tool and request loop checks through it were skipped"
    exit $failed
fi

echo "=== the timer tool through the command-line build"
tool_state="$state/cli"
mkdir -p "$tool_state"
passed=0
tool_failed=0
# expect ARGS TEXT: the tool's result for ARGS must contain TEXT.
expect() {
    result=$(HOME="$tool_state" XDG_CONFIG_HOME="$tool_state/config" XDG_DATA_HOME="$tool_state/data" \
             XDG_CACHE_HOME="$tool_state/cache" ZB_DRY_RUN=1 ZB_TEST_NETWORK=1 "$cli" --tool timer "$1") || true
    case "$result" in
        *"$2"*) passed=$((passed + 1)) ;;
        *) tool_failed=$((tool_failed + 1)); echo "FAIL --tool timer '$1'"; echo "     expected: $2"; echo "     got:      $result" ;;
    esac
}
expect '{"action":"start","minutes":5,"label":"food out of the oven"}' '"label":"Food out of the oven"'
expect '{"action":"start","minutes":60,"label":"Study"}' '"length":"1 hour"'
expect '{"action":"start","seconds":90}' '"label":"90 second timer"'
expect '{"action":"list"}' '"label":"Food out of the oven"'
expect '{"action":"cancel"}' 'ERROR: 3 timers are running'
expect '{"action":"cancel","label":"studying"}' '"cancelled":["Study"]'
expect '{"action":"add_time","minutes":10,"label":"oven"}' '"added":"10 minutes"'
expect '{"action":"add_time","minutes":10,"label":"oven"}' '"time_left":"2'
expect '{"action":"cancel","label":"pizza"}' "ERROR: no running timer is called 'pizza'"
expect '{"action":"start"}' 'ERROR: give the length'
expect '{"action":"start","minutes":2000}' 'ERROR: a timer runs for at most 24 hours'
expect '{"action":"cancel","all":true}' '"cancelled":["90 second timer","Food out of the oven"]'
expect '{"action":"list"}' '"note":"no timer is running"'
expect '{"action":"start","minutes":5}' '"label":"5 minute timer"'
expect '{"action":"start","minutes":25}' '"label":"25 minute timer"'
expect '{"action":"cancel","label":"twenty-five minute timer"}' '"cancelled":["25 minute timer"]'
echo "timer tool: $passed passed, $tool_failed failed"
[ "$tool_failed" -eq 0 ] || failed=1

echo "=== radio through the command-line build"
# A dry run: stations are matched and nothing is checked or played.
radio_state="$state/radio-cli"
mkdir -p "$radio_state/config/zero-bot"
passed=0
radio_failed=0
in_radio_state() {
    HOME="$radio_state" XDG_CONFIG_HOME="$radio_state/config" XDG_DATA_HOME="$radio_state/data" \
        XDG_CACHE_HOME="$radio_state/cache" ZB_DRY_RUN=1 ZB_TEST_NETWORK=1 "$@"
}
# radio_expect WHAT OUTPUT TEXT [absent]: OUTPUT must contain TEXT (or, with "absent", must not, ignoring case).
radio_expect() {
    if [ "${4:-}" = absent ]; then
        if printf '%s' "$2" | grep -qi -- "$3"; then radio_failed=$((radio_failed + 1)); echo "FAIL $1: \"$3\" should not appear"
        else passed=$((passed + 1)); fi
    else
        case "$2" in
            *"$3"*) passed=$((passed + 1)) ;;
            *) radio_failed=$((radio_failed + 1)); echo "FAIL $1"; echo "     expected: $3"; echo "     got:      $2" ;;
        esac
    fi
}
# No station file: no tool, and not a word about radio in the system prompt.
radio_expect "the tool list with no station file" "$(in_radio_state "$cli" --schema)" '"name": "radio"' absent
radio_expect "the system prompt with no station file" "$(in_radio_state "$cli" --prompt)" 'radio' absent
radio_expect "the tool list without radio still has music" "$(in_radio_state "$cli" --schema)" '"name": "music"'
radio_expect "the radio tool with no stations" "$(in_radio_state "$cli" --tool radio '{"action":"play","station":"Radio 2"}')" \
    'ERROR: no radio stations are set up'
printf '{"stations": []}\n' > "$radio_state/config/zero-bot/radio.json"
radio_expect "the tool list with an empty station list" "$(in_radio_state "$cli" --schema)" '"name": "radio"' absent
radio_expect "the system prompt with an empty station list" "$(in_radio_state "$cli" --prompt)" 'radio' absent
cat > "$radio_state/config/zero-bot/radio.json" <<'STATIONS'
{"stations": [
  {"name": "Test Radio Two", "nicknames": ["T2"], "url": "http://127.0.0.1:9/two.m3u8"},
  {"name": "Test Jazz", "url": "http://127.0.0.1:9/jazz.mp3", "low_data_url": "http://127.0.0.1:9/jazz-low.mp3"}
]}
STATIONS
radio_expect "the tool list with stations" "$(in_radio_state "$cli" --schema)" '"name": "radio"'
radio_expect "the station names as allowed values" "$(in_radio_state "$cli" --schema)" '"Test Radio Two",'
radio_expect "the system prompt with stations" "$(in_radio_state "$cli" --prompt)" 'played with radio: Test Radio Two, Test Jazz'
radio_expect "play by nickname" "$(in_radio_state "$cli" --tool radio '{"action":"play","station":"t2"}')" '{"playing":"Test Radio Two"}'
radio_expect "play by name said in words" "$(in_radio_state "$cli" --tool radio '{"action":"play","station":"test radio two"}')" \
    '{"playing":"Test Radio Two"}'
radio_expect "an unknown station" "$(in_radio_state "$cli" --tool radio '{"action":"play","station":"Radio 4"}')" \
    'ERROR: the user has no station called "Radio 4"'
radio_expect "a phone's connection" "$(ZB_TEST_TETHER=1 in_radio_state "$cli" --tool radio '{"action":"play","station":"Test Jazz"}')" \
    '"stream":"low data'
radio_expect "stop" "$(in_radio_state "$cli" --tool radio '{"action":"stop"}')" 'radio stopped'
echo "radio through the command-line build: $passed passed, $radio_failed failed"
[ "$radio_failed" -eq 0 ] || failed=1

if [ "${ZB_UNIT_SKIP_SCRIPTS:-}" = 1 ]; then
    echo "=== tests/sim/tools_cli.py and tests/sim/agent_loop_test.py left out (ZB_UNIT_SKIP_SCRIPTS=1)"
    exit $failed
fi

echo "=== the other tools that need no network, through the command-line build"
python3 -I tests/sim/tools_cli.py "$cli" || failed=1

echo "=== the request loop against a scripted chat service"
python3 -I tests/sim/agent_loop_test.py -q "$cli" || failed=1
exit $failed
