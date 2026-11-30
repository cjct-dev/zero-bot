// The app controller's state and parts, shared by the files that make it up: app.cpp (wiring, the
// agent's events, recording, the first-run guide, run_app), app_keys.cpp (what each key does),
// app_status.cpp (the status bar and footer, timers, alerts, the screen's light, the periodic work)
// and shots.cpp (--shots). Nothing else includes it: the rest of the program sees only ui/app.h.
#pragma once
#include <atomic>
#include <ctime>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "agent/speech.h"
#include "core/timers.h"
#include "platform/audio.h"
#include "platform/keys.h"
#include "ui/alarm_view.h"
#include "ui/art/art_view.h"
#include "ui/art/pick.h"
#include "ui/breath_view.h"
#include "ui/chat_view.h"
#include "ui/key_guide.h"
#include "ui/menu.h"
#include "ui/models.h"
#include "ui/screen_idle.h"

namespace ui {

inline constexpr unsigned long kDoubleTapMs = 450;     // two presses this close together count as a double tap
inline constexpr unsigned long kEscHoldMs = 1200;      // hold ESC this long to leave the app
inline constexpr double kMinSpeechSeconds = 0.4;
inline constexpr double kMaxSpeechSeconds = 90;
// The footer, the chat, the menu, the breathing exercise and the timers are updated this often (about
// 15 times a second: ChatView::tick and Menu::tick count in these ticks) while any of them moves or
// waits for something (App::lively); otherwise the main loop sleeps to the next second's work.
inline constexpr unsigned long kTickMs = 66;
// The rest of the periodic work: reminders, the screen's light and music holds every second, the
// status bar's clock, battery and connection every five (and with them, while unknown, the home city's place).
inline constexpr unsigned long kSecondMs = 1000, kIndicatorsMs = 5000;
// After anything happens (a key, something posted, the end of a request) the ticks go on this long
// before the main loop sleeps to the next second (sleep_ms).
inline constexpr unsigned long kSettleMs = 1000;
// The service's model list, while it cannot be reached: asked again after this long, doubling up to the most.
inline constexpr unsigned long kModelRetryMs = 15000, kModelRetryMaxMs = 5 * 60 * 1000;
// The home city's place, when the geocoding service could not be asked: asked again after this long, or as soon
// as the connection comes back.
inline constexpr unsigned long kHomeRetryMs = 15 * 60 * 1000;

extern std::atomic<bool> g_exit;   // set to leave the main loop (run_app)

// A photo's thumbnail, shown in the chat, lives in the cache folder until its chat row goes
// (ChatView::add_image). Rows are not deleted when the app ends, so the next start clears those.
inline constexpr const char *kThumbPrefix = "thumb_";
void remove_old_thumbnails();

struct Shots;   // --shots: what its groups of screens share (shots.cpp)

struct App {
    ChatView chat;
    art::ArtView art;                 // the scene of what plays, in front of the chat while nobody uses it (ui/art)
    art::Weather weather;             // the city's, by session (ui/art/pick.h)
    Menu menu;
    BreathView breath;
    AlarmView banner;                 // over everything else while timers have ended or reminders come due
    // What the banner shows, and the ring when a timer ends or an alarm comes due. Its sound gives way,
    // for a few seconds at most, while the assistant's voice is coming out of the speaker, so the
    // name can be heard. The alarm ends the ring itself after a minute; the sound's own limit is only
    // a backstop a little beyond that.
    timers::Alarm alarm{timers::Alarm::Sound{
        [] {
            audio::AlarmSound::get().start([] { return SpeechQueue::get().playing(); },
                                           static_cast<int>(timers::kRingMs) + 5000);
        },
        [] { audio::AlarmSound::get().stop(); }}};
    // The status bar's countdown is worked out from these ends, read again only when timers change.
    int timer_revision = -1;
    std::vector<time_t> timer_ends;
    // The key press that silenced an alarm or answered a reminder: its repeats and its release do nothing more.
    Key spent_key = Key::None;
    std::string spent_text;
    // A breathing exercise the assistant has asked for, started once its spoken reply has finished.
    std::string breath_pattern;
    int breath_minutes = 0;
    audio::Recorder recorder;
    unsigned long rec_start = 0;
    unsigned long last_delete = 0;   // for the double tap that starts a new conversation
    // DIAGNOSTICS (temporary, ZB-051): SPACE once opens settings, twice saves the conversation.
    // Without the diagnostics, SPACE would open settings at once again (open_menu in handle_key).
    keyguide::DoubleTap space_tap{kDoubleTapMs};
    // Volume and brightness keys: what the footer shows for a moment, and settings waiting to be
    // written once the key has been let go (so a held key does not rewrite the file ten times a second).
    std::string level_text;
    unsigned long level_until = 0, settings_dirty_at = 0;
    bool muted = false;
    unsigned long esc_down = 0;
    bool esc_armed = false;
    screen::Idle idle;                // when the screen dims and goes off, and when a scene comes (screen_idle.h)
    bool on_battery = false;          // the battery's gauge says discharging (update_indicators): for Dynamic art
    unsigned long last_tick = 0, last_second = 0, last_indicators = 0, last_model_try = 0;
    unsigned long quiet_since = 0;    // since when nothing has needed the ticks (sleep_ms); 0 while something does
    // Choosing models without the user (auto_select_models): how long until the service is asked again,
    // the service (address and key) whose list has been read, and whether the device was online when
    // update_indicators last looked (taken as yes at the start, which asks anyway).
    unsigned long model_retry_ms = kModelRetryMs;
    llm::Service models_listed_for;
    bool was_online = true;
    std::atomic<bool> selecting_models{false};
    bool warned_models = false;
    // The home city's place (locate_home): a look-up under way; the city and country the service did not know,
    // not asked about again in this run; and, after a failure on the way, when to ask again.
    bool locating_home = false;
    std::string home_unknown;
    unsigned long home_retry_at = 0;
    // While the app tries the phone (when_online): input that waits to be handed over, in the order it came.
    bool connecting_phone = false;
    std::vector<std::function<void()>> waiting_input;

    // ------------------------------------------------------------ setup
    void wire_agent();
    void auto_select_models();
    std::optional<llm::Service> models_wanted() const;
    void models_answered(const models::List &list, const std::string &err, const llm::Service &service);
    void follow_connection(bool online);
    void locate_home(bool online);
    void welcome();

    // ------------------------------------------------------------ recording
    void start_recording();
    void finish_recording(bool submit);
    void when_online(std::function<void()> send);
    void wait_for_phone(std::function<void()> send);
    void phone_tried();
    void drop_waiting_input();
    void run_setup();

    // ------------------------------------------------------------ keys (app_keys.cpp)
    void open_menu();
    void save_conversation();
    bool settings_may_open();
    void settle_keys(unsigned long now);
    void new_conversation();
    void apply_volume(int percent);
    static std::string level_bar(const char *label, int percent);
    void show_level(const std::string &text);
    bool control_key(const KeyEvent &ev);
    std::string station_chosen;   // the station being checked, until it plays or is given up
    unsigned long station_chosen_at = 0;
    void change_station(int step);
    void handle_key(const KeyEvent &ev);
    // handle_key's steps, in the order a key is offered to them
    bool spent(const KeyEvent &ev);
    bool alarm_key(const KeyEvent &ev);
    bool breath_key(const KeyEvent &ev);
    void escape_key(const KeyEvent &ev, unsigned long now);
    void settings_key(const KeyEvent &ev);
    void talk_key(const KeyEvent &ev, unsigned long now);
    void typing_key(const KeyEvent &ev);
    void chat_screen_key(const KeyEvent &ev, unsigned long now);
    void short_escape();

    // ------------------------------------------------------------ periodic work (app_status.cpp)
    void update_footer();
    void update_indicators();
    void update_timers(unsigned long now_ms);
    void fired(const std::vector<timers::Fired> &list);
    void sync_banner();
    void check_alerts();
    void set_light(screen::Light from, screen::Light to);
    bool wake_screen(unsigned long now);
    void tick_screen(unsigned long now, bool busy);
    // What plays, as a scene of the art: its name ("radio") and title, or none.
    struct Playing {
        std::string scene, title;
    };
    Playing playing();
    Playing station_playing(const std::string &name);
    Playing song_playing(const std::string &path);
    std::string playing_of;           // what playing() last looked up (a station's name, a song's path)...
    Playing playing_found;            // ...and its scene
    void follow_art(unsigned long now, const Playing &what);
    void periodic();
    bool lively();
    unsigned long sleep_ms(unsigned long now);
    void note_activity() { quiet_since = 0; }

    // ------------------------------------------------------------ screenshots (shots.cpp)
    // Each group of screens starts where the one before it left the screen and the menu.
    int render_shots(const std::string &dir);
    void shots_chat(Shots &shots);
    void shots_dark_chat(Shots &shots);
    void shots_keys(Shots &shots);
    void shots_volume(Shots &shots);
    void shots_art(Shots &shots);
    void shots_breathing(Shots &shots);
    void shots_timers(Shots &shots);
    bool reminders_answered(Shots &shots);
    void shots_sample_data(Shots &shots);
    void shots_setup(Shots &shots);
    void shots_settings(Shots &shots);      // the top page and its sections; the next four on the way
    void shots_data(Shots &shots);
    void shots_lists(Shots &shots);
    void shots_smart_home(Shots &shots);
    void shots_radio(Shots &shots);
    void shots_web_search(Shots &shots);
    void shots_dark_settings(Shots &shots);
    void shots_cards(Shots &shots);
    bool diagnostics_shots(Shots &shots);   // DIAGNOSTICS (temporary)
    void shots_idle(Shots &shots);          // checked, not pictured: last
};

}  // namespace ui
