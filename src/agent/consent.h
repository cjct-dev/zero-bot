// The user's yes (AGENTS.md section 4). Some actions go ahead only at the user's own word: a smart-home
// change the safety rules hold back (home::execute), and, while text from outside (a web page, what a photo
// shows) is still in what the model sees, every smart-home change and every memory saved or forgotten
// (memory_save, memory_delete). Such an action is remembered as a question, which the app itself puts to the
// user, word for word, after the model's reply (put_question). It goes ahead only when the identical action is
// asked for again in the very next user message, that message reads as a short, plain yes, and the app put its
// question in between. Nothing the model passes or words can stand in for this. The request loop reports the
// conversation here.
#pragma once
#include <cstddef>
#include <set>
#include <string>
#include <vector>

namespace consent {

// The kinds of question, each with its own open questions, so that one kind never pushes out another's:
// a smart-home change, and a memory saved, replaced or forgotten.
enum class Pool { Home, Memory };

// An action that may need the user's yes, and its question.
struct Question {
    std::string signature;   // the action exactly: only the same signature asked for again is the same action
    std::string reason;      // why it needs a yes now; "" when it needs none (an open question about it still does)
    std::string question;    // what the app asks the user, e.g. "Shall I turn on Bed heater?"
    std::string action;      // "on" or "off" for a switch: the opposite word in an answer is no yes
    std::set<std::string> words;   // what an answer may name besides agreeing ("yes, the heating", "yes, remember it")
    std::string undone;      // what has not happened: "changed" (nothing has been changed yet)
    std::string again;       // what the model does after a yes: "call smart_home again with the same request"
    Pool pool = Pool::Home;
};

// "" when the action may go ahead: it needs no yes, or the app put its question to the user in the reply to
// their previous message, within three minutes of `now_ms`, and they have just said yes. Otherwise the action
// is remembered and the CONFIRM text for the model is returned. An action once put as a question keeps
// needing the yes in the next message even when what made it need one has passed, so "no" stops it; after a
// no, its question is not put again in that request. An ERROR, with nothing remembered, for a request older
// than the conversation (conversation_reset).
std::string ask_first(const Question &q, unsigned long now_ms);

// The question the app puts after this request's answer, word for word, or "": one question at a time, so a
// yes answers exactly the one the user heard, within three minutes of `now_ms`. From this call on it counts as
// put: the caller shows it, and speaks it when the answer is spoken. The first action of the request still
// waiting for a yes is asked; the others are held back and put one by one after the next requests' answers (or
// asked afresh when the model asks for them again); none the user said no to in this request.
std::string put_question(unsigned long now_ms);

// Why an action needs a yes because text from outside is still in what the model sees, ending in `rule`
// ("devices change only at the user's own word"); "" when no such text is in view.
std::string outside_reason(const std::string &rule);
// Whether text from outside is in what the model sees now (outside_reason is "" when not), or may be: a request of a
// cleared conversation, still under way, counts as one that saw it (conversation_reset forgot what it read).
bool outside_in_view();

// The words of a text as questions and answers are compared: letters and digits, lower case (util::plain),
// split at punctuation beyond ASCII too ("好的。", "“yes”", "that’s fine").
std::vector<std::string> words_of(const std::string &text);

// A text as a question reads it back: without its closing punctuation ("Shall I remember this: " + it + "?").
std::string read_back_text(const std::string &text);

// ---- the conversation, as the request loop reports it
// A user message: an open question is answered by this or not at all. When it says no to the question put, the
// questions held back behind that one are dropped, unasked; the note for the model says which ("" when none was).
std::string user_spoke(const std::string &text);
// Whether the newest user message said no to the question the app put before it (the model then answers first, so
// the no is acknowledged before any other question).
bool said_no();
// The answer to the newest message was cut short (TAB, ESC) while it was still being spoken: the question it carried
// may not have been heard, so it no longer counts as put, and those held back behind it drop out.
void answer_cut_short();
// A tool has just handed the model text from outside (a web page, a photo). From now on every action that
// asks outside_reason() needs the user's yes, for as long as the model can still see that text: until the
// conversation is cleared, or has grown so long that the message it came with is dropped.
void saw_untrusted_text();
// The conversation was cleared: nothing read in it is seen by the model any more, and no question asked in it
// is still open. A request of it still under way (one of its tools was running) changes and remembers nothing
// more: ask_first refuses every smart-home change and memory until the user's next message.
void conversation_reset();
// How many of the user's messages (the newest) the model is still shown, reported each time the loop
// shortens the conversation; text from outside read before the oldest of them is gone.
void context_kept(size_t user_messages);

namespace testing {
void reset();   // forgets the conversation: its messages, the text from outside, the open questions
}

}  // namespace consent
