// The user's yes: the conversation as far as it needs it, the questions waiting for an answer, the question the
// app puts, and what counts as a plain yes or a no. See consent.h.
#include "agent/consent.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <mutex>

#include "core/result.h"
#include "core/util.h"

namespace consent {

namespace {

constexpr unsigned long kAnswerWithinMs = 3 * 60 * 1000;   // a yes must come within this
constexpr size_t kMaxPending = 8;                            // open questions of one kind (Pool)
constexpr size_t kPools = 2;

// An action that needed the user's yes. It goes ahead only when the identical action is asked for again in
// the very next user message, that message reads as a yes, and the app put its question to the user in
// between.
struct Pending {
    Question q;
    unsigned long at_ms = 0;
    unsigned long turn = 0;      // the user message during which it was asked for
    bool asked = false;          // the app put its question to the user after it (put_question)
    bool refused = false;        // the user said no to it during this user message: its question is not put again
    bool held = false;           // held back behind the question its request put: put after the next request
};

std::mutex g_mtx;                // guards everything in this group
unsigned long g_turn = 0;        // user messages so far
std::string g_last_said;         // the newest user message
// While no user message has come since the conversation was cleared (g_spoken_in is not g_conversation), the request
// being worked on began in the old one: the clear came while one of its tools ran.
unsigned long g_conversation = 0;     // conversations cleared so far
unsigned long g_spoken_in = 0;        // g_conversation at the newest user message
// Text from outside (a web page, what a photo shows) the model has read. It stays in what the model sees
// until the conversation is cleared or grows past it, and could be steering the model for all that time,
// so every action that asks needs the user's yes until then: not only in the turn it was read in, and not
// only an action already put as a question.
bool g_untrusted = false;             // read since the conversation was last cleared ...
unsigned long g_untrusted_turn = 0;   // ... most recently during this user message
unsigned long g_context_from = 0;     // the oldest user message the model still sees
std::vector<Pending> g_pending[kPools];   // by Pool

std::vector<Pending> &pending(Pool pool) { return g_pending[static_cast<size_t>(pool)]; }

// Whether text from outside is still in what the model sees. The caller holds g_mtx.
bool steered_by_outside() { return g_untrusted && g_untrusted_turn >= g_context_from; }

// Whether an answer says no: a word of refusal ("no", "leave it", "nicht", "不要"), or the opposite of what was
// asked ("off" to a question about switching on).
bool says_no(const std::vector<std::string> &words, const std::string &action) {
    static const std::set<std::string> kRefusal = {
        "no", "nope", "nah", "not", "don", "dont", "never", "cancel", "stop", "wait", "later", "leave", "keep", "hold", "maybe",
        "nein", "nicht", "non", "pas", "não", "nao", "nee", "niet", "nie", "ne", "nem", "nunca", "jamais", "nada",
        "不", "不要", "不用", "不用了", "不行", "不了", "别", "別", "算了", "等等", "等一下", "いいえ", "いや", "いえ", "だめ", "ダメ",
        "やめて", "待って", "結構です", "아니", "아니요", "아니오", "아뇨", "안돼", "안돼요", "싫어", "싫어요", "잠깐", "하지마"};
    const char *opposite = action == "off" ? "on" : "off";
    return std::any_of(words.begin(), words.end(), [&](const std::string &w) { return kRefusal.count(w) || w == opposite; });
}

// A short answer that agrees and says nothing else: "yes", "yes please", "sure, go ahead", "yes, the bed
// heater", "好的", "はい、お願いします". Every word has to belong to an agreement, to the politeness around one, or
// to what the question was about (`names`: the thing's name, the word for its kind, a group's words, the words of
// a memory); a message that also says anything else is a new request ("please set a timer", "ok, what time is
// it"), and one that says no ("leave it off please", "yes, no wait", "off" to a question about switching on) is
// not a yes. An answer that is not recognised only means the action is not done.
bool sounds_like_yes(const std::vector<std::string> &words, const std::set<std::string> &names, const std::string &action) {
    if (words.empty() || words.size() > 10 || says_no(words, action)) return false;
    const bool switching_off = action == "off";
    // Words that agree, alone or together; "please" answers a question as a yes only when it is
    // all that was said.
    static const char *const kAgreeing[] = {"go ahead", "go on", "go for it", "do it", "do that", "please do", "of course",
                                            "that s right", "that s fine", "that s ok", "that s okay", "all right", "sounds good",
                                            "sure thing", "you bet", "uh huh", "mm hmm", "d accord", "bien sûr", "bien sur",
                                            "vas y", "por supuesto", "mach das", "mach es", "na klar", "va bene", "pode ser",
                                            "isso mesmo"};
    static const char *const kPlease[] = {"por favor", "s il vous plaît", "s il vous plait", "s il te plaît", "s il te plait"};
    static const std::set<std::string> kYes = {
        "yes", "yeah", "yea", "yep", "yup", "aye", "sure", "ok", "okay", "okey", "alright", "fine", "affirmative", "absolutely",
        "definitely", "certainly", "correct", "confirm", "confirmed", "mhm", "si", "sí", "oui", "ja", "jawohl", "genau", "klar",
        "sim", "tak", "da", "vale", "claro", "certo", "dale",
        "是", "是的", "好", "好的", "好啊", "对", "对的", "對", "對的", "行", "可以", "嗯", "当然", "當然", "没问题", "沒問題",
        "はい", "ええ", "うん", "お願い", "お願いします", "どうぞ", "もちろん", "了解", "네", "예", "응", "그래", "그래요", "좋아",
        "좋아요", "물론", "물론이죠", "부탁해", "부탁해요", "부탁합니다", "해줘", "해주세요"};
    // Allowed around an agreement, never one by themselves ("right" also gives directions).
    static const std::set<std::string> kAround = {"thanks", "thank", "you", "then", "just", "oh", "um", "uh", "er", "erm", "ah",
                                                  "well", "now", "right", "mate", "bitte", "danke", "merci", "gracias", "obrigado",
                                                  "obrigada", "grazie", "the", "it", "them", "that", "one", "all", "of", "turn",
                                                  "switch", "set", "on", "off", "谢谢", "謝謝", "请", "請", "ありがとう",
                                                  "ありがとうございます", "감사합니다", "고마워", "고마워요"};
    bool agreed = false, please = false, other = false;
    std::string joined = " ";
    for (const auto &w : words) joined += w + " ";
    auto take = [&](const char *phrase) {
        bool found = false;
        for (size_t at; (at = joined.find(" " + std::string(phrase) + " ")) != std::string::npos; found = true)
            joined.replace(at, strlen(phrase) + 2, " ");
        return found;
    };
    for (const char *phrase : kAgreeing) agreed = take(phrase) || agreed;
    for (const char *phrase : {"turn it", "switch it", "turn them", "switch them"})
        agreed = take((std::string(phrase) + (switching_off ? " off" : " on")).c_str()) || agreed;
    for (const char *phrase : kPlease) please = take(phrase) || please;
    for (const auto &w : util::split(joined, ' ')) {
        if (w.empty()) continue;
        if (kYes.count(w)) agreed = true;
        else if (w == "please") please = true;
        else if (kAround.count(w) || names.count(w)) other = true;
        else return false;   // it says something else as well
    }
    return agreed || (please && !other);
}

// Punctuation beyond ASCII, which ends a word as ASCII's does (util::plain): general punctuation (dashes, curly
// quotes, the ellipsis), guillemets and the Spanish marks, CJK punctuation and brackets, full-width forms.
bool punctuation(uint32_t c) {
    return c == 0xA1 || c == 0xAB || c == 0xBB || c == 0xBF || (c >= 0x2010 && c <= 0x205E) || (c >= 0x3000 && c <= 0x3003) ||
           (c >= 0x3008 && c <= 0x3011) || (c >= 0x3014 && c <= 0x301F) || c == 0x30FB || (c >= 0xFF01 && c <= 0xFF0F) ||
           (c >= 0xFF1A && c <= 0xFF20) || (c >= 0xFF3B && c <= 0xFF40) || (c >= 0xFF5B && c <= 0xFF65);
}

enum class Answer { None, Unclear, No };   // the user's answer to the question put: none yet, not a clear yes, a no

// What the model reads when the action waits: why, and the question the app puts; or that the user said no.
std::string confirm_text(const Question &q, Answer answer) {
    if (answer == Answer::No)
        return "CONFIRM: nothing has been " + q.undone + ", because the user said no, and they are not asked again in this "
               "request. Only if they ask for it once more, " + q.again + ".";
    const std::string why = answer == Answer::Unclear ? "the user's answer was not a clear yes" : q.reason;
    return "CONFIRM: nothing has been " + q.undone + (answer == Answer::Unclear ? "" : " yet") + ", because " + why +
           ". The app puts this question to the user after your reply, one question at a time: \"" + q.question +
           "\" Do not ask it yourself. Only if they answer yes to it, " + q.again + ".";
}

}  // namespace

std::string ask_first(const Question &asked, unsigned long now_ms) {
    std::lock_guard<std::mutex> lk(g_mtx);
    // A request of a conversation the user has since cleared does nothing more, and nothing of it is remembered: the
    // clear forgot what it read, and no answer could come to what it asks.
    if (g_spoken_in != g_conversation)
        return result::fail("nothing has been " + asked.undone + ", because the user started a new conversation");
    Question q = asked;
    std::vector<Pending> &open = pending(q.pool);
    Answer answer = Answer::None;
    for (auto it = open.begin(); it != open.end(); ++it) {
        if (it->q.signature != q.signature) continue;
        // Within one turn the rules give the current answer (the user may have just switched the
        // question off in settings); a question from the turn before, or one said no to, stays open
        // whatever they say.
        if (q.reason.empty() && (it->turn < g_turn || it->refused)) q.reason = it->q.reason;
        if (it->asked && g_turn == it->turn + 1) {   // this message answers the question put
            const std::vector<std::string> said = words_of(g_last_said);
            if (sounds_like_yes(said, it->q.words, it->q.action) && now_ms - it->at_ms <= kAnswerWithinMs) {
                open.erase(it);
                return "";
            }
            answer = says_no(said, it->q.action) ? Answer::No : Answer::Unclear;
        } else if (it->refused && it->turn == g_turn) {
            answer = Answer::No;   // said no to in this request already
        }
        open.erase(it);
        break;
    }
    if (q.reason.empty()) return "";
    open.push_back({q, now_ms, g_turn, false, answer == Answer::No});
    if (open.size() > kMaxPending) open.erase(open.begin());
    return confirm_text(q, answer);
}

std::string put_question(unsigned long now_ms) {
    std::lock_guard<std::mutex> lk(g_mtx);
    std::vector<Pending *> waiting, held;   // this request's questions not yet put; those held back by the one before
    for (auto &open : g_pending)
        for (auto &p : open) {
            if (p.turn == g_turn && p.asked) return "";   // this request has put its question: one at a time
            if (p.held) held.push_back(&p);
            else if (p.turn == g_turn && !p.refused) waiting.push_back(&p);
        }
    waiting.insert(waiting.end(), held.begin(), held.end());
    if (waiting.empty()) return "";
    // The first is put now, and answered by the next message; the rest wait behind it for the request after that.
    for (Pending *p : waiting) {
        p->turn = g_turn;
        p->held = true;
    }
    Pending &next = *waiting.front();
    next.held = false;
    next.asked = true;
    next.at_ms = now_ms;
    return next.q.question;
}

std::string outside_reason(const std::string &rule) {
    std::lock_guard<std::mutex> lk(g_mtx);
    if (!steered_by_outside()) return "";
    return (g_untrusted_turn == g_turn ? "this request involved text from outside (a web page or a photo), and "
                                       : "this conversation includes text from outside (a web page or a photo), and ") +
           rule;
}

std::vector<std::string> words_of(const std::string &text) {
    // Splitting at more marks only gives more, smaller words: an answer is still a yes only when every one of them is
    // allowed.
    std::string spaced;
    const auto *p = reinterpret_cast<const unsigned char *>(text.data());
    for (size_t i = 0; i < text.size();) {
        uint32_t cp = 0;
        const size_t len = util::utf8_at(p, text.size(), i, cp);
        if (len && punctuation(cp)) spaced += ' ';
        else spaced.append(text, i, len ? len : 1);
        i += len ? len : 1;
    }
    std::vector<std::string> out;
    for (const auto &w : util::split(util::plain(spaced), ' '))
        if (!w.empty()) out.push_back(w);
    return out;
}

std::string read_back_text(const std::string &text) {
    std::string said = text;
    while (!said.empty() && strchr(".!?;:", said.back())) said.pop_back();
    return said;
}

// ---------------------------------------------------------------- the conversation
void user_spoke(const std::string &text) {
    std::lock_guard<std::mutex> lk(g_mtx);
    ++g_turn;
    g_last_said = text;
    g_spoken_in = g_conversation;
    // A question is answered by the next message or not at all.
    for (auto &open : g_pending)
        open.erase(std::remove_if(open.begin(), open.end(), [](const Pending &p) { return p.turn + 1 < g_turn; }), open.end());
}

void saw_untrusted_text() {
    std::lock_guard<std::mutex> lk(g_mtx);
    g_untrusted = true;
    g_untrusted_turn = g_turn;
}

void conversation_reset() {
    std::lock_guard<std::mutex> lk(g_mtx);
    ++g_conversation;
    g_untrusted = false;
    for (auto &open : g_pending) open.clear();   // a yes in the new conversation answers nothing asked in the old one
}

void context_kept(size_t user_messages) {
    std::lock_guard<std::mutex> lk(g_mtx);
    // The messages kept are the newest ones: the oldest of them is this user message.
    if (user_messages <= g_turn) g_context_from = std::max(g_context_from, g_turn + 1 - user_messages);
}

namespace testing {
void reset() {
    std::lock_guard<std::mutex> lk(g_mtx);
    g_turn = 0;
    g_last_said.clear();
    g_conversation = g_spoken_in = 0;
    g_untrusted = false;
    g_untrusted_turn = 0;
    g_context_from = 0;
    for (auto &open : g_pending) open.clear();
}
}  // namespace testing

}  // namespace consent
