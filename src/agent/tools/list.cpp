// The list tool: the lists the user keeps (shopping, to-do, notes, or any other they name), read only when asked
// for, never sent with every request as memories are. What the user calls a list is matched to it here, loosely (as
// a timer's label is), so the tool's schema and description stay the same whatever lists there are.
#include "agent/tools/common.h"

#include <algorithm>
#include <map>

#include "agent/consent.h"
#include "agent/tools/say_checks.h"
#include "agent/tools/sensitive.h"
#include "core/store.h"

namespace tools {

namespace {

// Sizes. A list is read only when asked for, but what the model reads of one stays in the conversation.
constexpr size_t kMaxItem = 300;       // bytes of one item: a note runs to a sentence or two
constexpr size_t kMaxItems = 100;      // items on one list
constexpr size_t kMaxLists = 20;
constexpr size_t kMaxBytes = 16000;    // of the items on every list together
constexpr size_t kMaxName = 40;        // bytes of a list's name
constexpr size_t kReadBytes = 1500;    // of items in one result; the rest are counted, not read
constexpr size_t kHintBytes = 300;     // of items named in an error ("which holds ...")

const char *const kSeeAll = " more; the user sees every item in Settings, Your data, Lists";

// The lists there are from the start, under every name they go by. An item with no list named goes on the first.
struct Known {
    const char *name;
    std::vector<std::string> called;   // as words() gives them
};
const Known kKnown[] = {{"Shopping", {"shopping", "shop", "grocery", "groceries", "grocery shopping"}},
                        {"To-do", {"to do", "todo", "todos", "to dos", "things to do", "task", "tasks"}},
                        {"Notes", {"note", "notes"}}};

std::string reply(const json &j) { return j.dump(-1, ' ', false, json::error_handler_t::replace); }

std::string plural(size_t n, const char *one) { return std::to_string(n) + " " + one + (n == 1 ? "" : "s"); }

// "'Milk', 'Eggs' and 'Bread'"
std::string quoted(const std::vector<std::string> &texts) {
    std::string out;
    for (size_t i = 0; i < texts.size(); ++i)
        out += std::string(i == 0 ? "" : i + 1 == texts.size() ? " and " : ", ") + "'" + texts[i] + "'";
    return out;
}

// Lower-case words of letters and digits, without those that say nothing about which list or item is meant.
std::vector<std::string> words(const std::string &text, bool of_name) {
    static const std::vector<std::string> kAny = {"the", "my", "our", "a", "an"};
    static const std::vector<std::string> kName = {"list", "lists", "of", "for"};
    static const std::vector<std::string> kItem = {"some"};
    const std::vector<std::string> &more = of_name ? kName : kItem;
    std::vector<std::string> out;
    for (const std::string &w : util::split(util::plain(text), ' '))
        if (!w.empty() && std::find(kAny.begin(), kAny.end(), w) == kAny.end() && std::find(more.begin(), more.end(), w) == more.end())
            out.push_back(w);
    return out;
}

std::string joined(const std::vector<std::string> &w) {
    std::string out;
    for (const std::string &x : w) out += (out.empty() ? "" : " ") + x;
    return out;
}

// Two words are the same when equal or, unless `exact`, when one is the other's plural ("egg" and "eggs", "box" and
// "boxes", "berry" and "berries"); never by their first letters alone, as timer labels are: "pea" is not "peanut".
bool same(const std::string &a, const std::string &b, bool exact) {
    if (a == b) return true;
    if (exact) return false;
    const std::string &s = a.size() < b.size() ? a : b, &p = a.size() < b.size() ? b : a;
    if (p == s + "s" || p == s + "es") return true;
    return s.size() > 1 && s.back() == 'y' && p == s.substr(0, s.size() - 1) + "ies";
}

// Every word said is a word of `have`.
bool within(const std::vector<std::string> &said, const std::vector<std::string> &have, bool exact) {
    return !said.empty() && std::all_of(said.begin(), said.end(), [&](const std::string &w) {
        return std::any_of(have.begin(), have.end(), [&](const std::string &h) { return same(w, h, exact); });
    });
}

// The items `said` means: those that read the same (capitals and punctuation aside); else those holding every word
// said; else holding each as singular or plural. `tier` says how close they are (3 to 1; 0: none is meant).
std::vector<size_t> meant(const std::string &said, const std::vector<ListItem> &items, int &tier) {
    const std::vector<std::string> w = words(said, false);
    for (tier = 3; tier > 0; --tier) {
        std::vector<size_t> out;
        for (size_t i = 0; i < items.size(); ++i)
            if (tier == 3 ? util::plain(items[i].text) == util::plain(said) : within(w, words(items[i].text, false), tier == 2))
                out.push_back(i);
        if (!out.empty()) return out;
    }
    return {};
}

// An item on the list already, in other capitals or as singular for plural ("egg" for "Eggs").
bool already(const std::string &text, const std::vector<ListItem> &items) {
    const std::vector<std::string> w = words(text, false);
    return std::any_of(items.begin(), items.end(), [&](const ListItem &i) {
        const std::vector<std::string> have = words(i.text, false);
        return util::plain(i.text) == util::plain(text) || (within(w, have, false) && within(have, w, false));
    });
}

// The list meant by what the user called it.
struct Which {
    std::string name;                  // as kept, or as a new list would be called
    bool kept = false;                 // one the user has, or one there is from the start (even with nothing on it)
    std::vector<std::string> could;    // more than one list could be meant: their names
};

// One of the lists there are from the start, under any of its names ("groceries" is the shopping list); else the
// user's own list of that name, or the only one whose name has every word said ("presents" is "Christmas presents");
// else a new list, called what the user called it without "list" and the "my" or "the" it begins with ("my list of
// things to pack" is "Things to pack", "groceries for the party" keeps its words).
Which which(const std::string &said, const std::vector<UserList> &lists) {
    Which out;
    const std::vector<std::string> w = words(said, true);
    const std::string name = joined(w);
    for (const Known &k : kKnown)
        if (std::find(k.called.begin(), k.called.end(), name) != k.called.end()) return {k.name, true, {}};
    for (const UserList &l : lists)
        if (joined(words(l.name, true)) == name) return {l.name, true, {}};
    for (const UserList &l : lists)
        if (within(w, words(l.name, true), false)) out.could.push_back(l.name);
    if (out.could.size() == 1) return {out.could[0], true, {}};
    if (out.could.size() > 1) return out;
    for (const std::string &part : util::split(clean_text(said), ' ')) {
        const std::string p = util::plain(part);
        if (p.empty() || p == "list" || p == "lists" || (out.name.empty() && words(part, true).empty())) continue;
        out.name += (out.name.empty() ? "" : " ") + part;
    }
    if (!out.name.empty() && out.name[0] >= 'a' && out.name[0] <= 'z') out.name[0] = static_cast<char>(out.name[0] - 'a' + 'A');
    return out;
}

std::string unclear_list(const std::string &said, const std::vector<std::string> &could) {
    return "more than one list could be meant by '" + util::truncate_utf8(clean_text(said), kMaxName) + "': " + quoted(could) +
           ". Ask the user which one, then call again with its name";
}

const UserList *find(const std::vector<UserList> &lists, const std::string &name) {
    const auto it = std::find_if(lists.begin(), lists.end(), [&](const UserList &l) { return l.name == name; });
    return it == lists.end() ? nullptr : &*it;
}

// "the lists are Shopping (3 items) and Notes (1 item)", for an error that says what there is.
std::string what_there_is(const std::vector<UserList> &lists) {
    if (lists.empty()) return "no list has anything on it yet";
    std::string out;
    for (size_t i = 0; i < lists.size(); ++i)
        out += std::string(i == 0 ? "" : i + 1 == lists.size() ? " and " : ", ") + lists[i].name + " (" +
               plural(lists[i].items.size(), "item") + ")";
    return (lists.size() == 1 ? "the only list is " : "the lists are ") + out;
}

// The list the arguments name, one the user has or one there is from the start; "" when they name none, or (with
// `err` set) when it is not one of those or more than one could be meant.
std::string named_list(const json &a, const std::vector<UserList> &lists, std::string &err) {
    const std::string said = str_arg(a, "list");
    if (words(said, true).empty()) return "";
    const Which w = which(said, lists);
    if (!w.could.empty()) err = unclear_list(said, w.could);
    else if (!w.kept) err = "there is no list called '" + util::truncate_utf8(clean_text(said), kMaxName) + "'; " + what_there_is(lists);
    return err.empty() ? w.name : "";
}

// What the model reads of some items, at most `limit` bytes of them; `left` counts the others. An item that came from
// outside makes what the model sees hold text from outside again (consent.h): its words may be a web page's.
json read_out(const std::vector<ListItem> &items, size_t limit, size_t &left) {
    json out = json::array();
    size_t used = 0;
    for (const ListItem &i : items) {
        if (used + i.text.size() > limit) { ++left; continue; }
        used += i.text.size();
        out.push_back(i.text);
        if (i.outside) consent::saw_untrusted_text();
    }
    return out;
}

// The items sent, each with control characters as spaces and hidden ones gone (clean_text), one text alone as a list
// of one; "" when they may be kept, else why not.
std::string items_arg(const json &a, std::vector<std::string> &out) {
    const auto it = a.find("items");
    if (it == a.end() || it->is_null()) return "";
    const json list = it->is_array() ? *it : json::array({*it});
    for (const json &e : list) {
        const std::string text = clean_text(e.is_string() ? e.get<std::string>() : e.is_number() ? e.dump() : "");
        if (text.empty()) continue;
        if (text.size() > kMaxItem)
            return "each item must be under " + std::to_string(kMaxItem) + " bytes (about as many letters of English); one is " +
                   std::to_string(text.size());
        if (const std::string kind = sensitive_number(text); !kind.empty())
            return "an item holds " + kind + ", and such numbers are never kept on a list. Add it without the number, or "
                   "tell the user it cannot be kept";
        out.push_back(text);
    }
    return "";
}

// Why `fresh` cannot go on list `name` (`made`: a new one), or "".
std::string too_full(const std::vector<UserList> &lists, const std::string &name, bool made, const std::vector<ListItem> &fresh) {
    size_t bytes = 0, items = fresh.size();
    for (const ListItem &i : fresh) bytes += i.text.size();
    for (const UserList &l : lists)
        for (const ListItem &i : l.items) {
            bytes += i.text.size();
            if (l.name == name) ++items;
        }
    if (made && lists.size() >= kMaxLists)
        return "there are already " + std::to_string(kMaxLists) + " lists, the most there can be: " + what_there_is(lists) +
               ". Put it on one of them, or ask the user which list to clear";
    if (items > kMaxItems)
        return "the " + name + " list would have " + std::to_string(items) + " items, and a list holds at most " +
               std::to_string(kMaxItems) + ". Ask the user which items to take off it first";
    if (bytes > kMaxBytes)
        return "the lists are full: this would make " + std::to_string(bytes) + " bytes of items, and they hold at most " +
               std::to_string(kMaxBytes) + ". Ask the user which list to clear or which items to take off";
    return "";
}

std::string add(const json &a) {
    std::vector<std::string> items;
    if (const std::string err = items_arg(a, items); !err.empty()) return fail(err);
    if (items.empty()) return fail("items is required for add: what goes on the list, one entry each, e.g. [\"Milk\", \"Eggs\"]");
    const std::vector<UserList> lists = Store::get().lists();
    const std::string said = str_arg(a, "list");
    const Which w = words(said, true).empty() ? Which{kKnown[0].name, true, {}} : which(said, lists);
    if (!w.could.empty()) return fail(unclear_list(said, w.could));
    const UserList *list = find(lists, w.name);
    if (!list && w.name.size() > kMaxName) return fail("a list's name is a word or a few, under " + std::to_string(kMaxName) + " bytes");
    std::vector<ListItem> on_it = list ? list->items : std::vector<ListItem>(), fresh;
    json added = json::array(), there = json::array();
    const bool outside = consent::outside_in_view();
    for (const std::string &t : items) {
        if (already(t, on_it)) { there.push_back(t); continue; }
        on_it.push_back({t, outside});
        fresh.push_back({t, outside});
        added.push_back(t);
    }
    if (const std::string full = too_full(lists, w.name, !list, fresh); !full.empty()) return fail(full);
    Store::get().add_to_list(w.name, fresh);
    json out = {{"list", w.name}, {"added", added}, {"items_on_it", on_it.size()}};
    if (!there.empty()) out["already_on_it"] = there;
    return reply(out);
}

// One list's items as the model reads them.
json one_list(const std::string &name, const std::vector<ListItem> &items, size_t limit, size_t &used) {
    size_t left = 0;
    json out = {{"list", name}, {"items", read_out(items, limit, left)}};
    for (const auto &i : out["items"]) used += i.get<std::string>().size();
    if (items.empty()) out["empty"] = true;
    if (left) out["not_read"] = plural(left, "item") + kSeeAll;
    return out;
}

std::string show(const json &a) {
    const std::vector<UserList> lists = Store::get().lists();
    std::string err;
    const std::string name = named_list(a, lists, err);
    if (!err.empty()) return fail(err);
    size_t used = 0;
    if (!name.empty()) {
        const UserList *list = find(lists, name);
        return reply(one_list(name, list ? list->items : std::vector<ListItem>(), kReadBytes, used));
    }
    json all = json::array();   // none named: every list, read out together
    for (const UserList &l : lists) all.push_back(one_list(l.name, l.items, kReadBytes - used, used));
    json out = {{"lists", all}};
    if (lists.empty()) out["empty"] = "every list is empty";
    return reply(out);
}

// The items `said` means on the lists searched (list `name`, or every list for ""), the closest the words come on any
// of them (meant()), each with its list.
std::vector<std::pair<const UserList *, const ListItem *>> closest(const std::string &said, const std::vector<UserList> &lists,
                                                                   const std::string &name) {
    int best = 0;
    std::vector<std::pair<const UserList *, const ListItem *>> found;
    for (const UserList &l : lists) {
        if (!name.empty() && l.name != name) continue;
        int tier = 0;
        const std::vector<size_t> hits = meant(said, l.items, tier);
        if (hits.empty() || tier < best) continue;
        if (tier > best) found.clear();
        best = tier;
        for (size_t i : hits) found.push_back({&l, &l.items[i]});
    }
    return found;
}

// The failure when nothing said is on the lists searched: where it was looked for, and what that list holds.
std::string not_there(const std::vector<std::string> &missing, const std::vector<UserList> &lists, const std::string &name) {
    std::string where = name.empty() ? "on any list; " + what_there_is(lists) : "on the " + name + " list";
    if (const UserList *list = find(lists, name)) {
        size_t left = 0;
        std::vector<std::string> holds;
        for (const auto &t : read_out(list->items, kHintBytes, left)) holds.push_back(t.get<std::string>());
        where += ", which holds " + quoted(holds) + (left ? " and " + plural(left, "item") + " more" : "");
    } else if (!name.empty()) {
        where += ", which is empty";
    }
    return fail(quoted(missing) + (missing.size() == 1 ? " is not " : " are not ") + where);
}

std::string remove(const json &a, Context &ctx) {
    std::vector<std::string> said;
    if (const std::string err = items_arg(a, said); !err.empty()) return fail(err);
    if (said.empty()) return fail("items is required for remove: which items to take off. To empty a whole list, use clear");
    if (const std::string more = claims_new(a, ctx, "removing takes items off a list and puts nothing on it",
                                            "To change an item, send the add of the new one first and this remove after it, "
                                            "in one reply; or send say naming only what was taken off");
        !more.empty())
        return fail(more);
    const std::vector<UserList> lists = Store::get().lists();
    std::string err;
    const std::string name = named_list(a, lists, err);   // none named: each item is looked for on every list
    if (!err.empty()) return fail(err);
    std::map<std::string, std::vector<std::string>> going;   // list: items
    json removed = json::array(), unclear = json::array();
    std::vector<std::string> missing;
    for (const std::string &s : said) {
        const auto found = closest(s, lists, name);
        if (found.empty()) {
            missing.push_back(s);
        } else if (found.size() == 1) {
            std::vector<std::string> &texts = going[found[0].first->name];
            if (std::find(texts.begin(), texts.end(), found[0].second->text) == texts.end()) texts.push_back(found[0].second->text);
        } else {
            std::vector<ListItem> could;
            for (const auto &f : found) could.push_back(*f.second);
            size_t left = 0;
            unclear.push_back({{"said", s}, {"could_be", read_out(could, kHintBytes, left)}});
        }
    }
    for (const auto &g : going) {
        Store::get().remove_from_list(g.first, g.second);   // one taken off meanwhile in Settings is gone all the same
        for (const std::string &t : g.second) removed.push_back({{"item", t}, {"list", g.first}});
    }
    if (removed.empty() && !unclear.empty())
        return fail("more than one item could be meant: " + reply(unclear) + ". Ask the user which, then call again with its words");
    if (removed.empty()) return not_there(missing, lists, name);
    json out = {{"removed", removed}};
    if (!missing.empty()) out["not_found"] = missing;
    if (!unclear.empty()) out["unclear"] = unclear;
    return reply(out);
}

std::string clear(const json &a) {
    const std::vector<UserList> lists = Store::get().lists();
    std::string err;
    const std::string name = named_list(a, lists, err);
    if (!err.empty()) return fail(err);
    if (name.empty()) return fail("say which list to clear (list): " + what_there_is(lists));
    return reply({{"cleared", name}, {"items_removed", Store::get().clear_list(name)}});
}

std::string t_list(const json &a, Context &ctx) {
    const std::string action = util::lower(str_arg(a, "action"));
    if (action == "add") return add(a);
    if (action == "remove") return remove(a, ctx);
    if (action == "show") return show(a);
    if (action == "clear") return clear(a);
    return fail("action must be add, remove, show or clear");
}

// show: what is on the list is in the result. A result that says something was on it already, not found, or not
// clear is for the model to read too: the say was written before that was known.
bool say_confirms(const json &args, const std::string &result) {
    const std::string action = util::lower(str_arg(args, "action"));
    if (action != "add" && action != "remove" && action != "clear") return false;
    const json r = util::parse_untrusted_json(result);
    return r.is_object() && !r.contains("already_on_it") && !r.contains("not_found") && !r.contains("unclear");
}

}  // namespace

Tool make_list() {
    return {"list", "Lists",
            "Lists the user keeps: shopping, to-do, notes, or any other they name. add puts items on a list, several at "
            "once; remove takes them off; show reads a list (every list when none is named); clear empties one. With no "
            "list named, add uses the shopping list. A short-lived note ('note that I parked on level 3') goes on notes and "
            "is read back with show ('where did I park?'). A lasting fact about the user, however it is said, is for "
            "memory_save; anything at a time is a reminder. Calling this is the only way a list is changed or read.",
            obj({{"action", E("What to do", {"add", "remove", "show", "clear"})},
                 {"list", S("The list's name as the user said it ('shopping', 'to-do', 'notes', 'packing'); leave out when "
                            "they named none")},
                 {"items", A("For add and remove: one entry per item, e.g. [\"Milk\", \"Eggs\"]; a note is one entry")}},
                {"action"}), t_list,
            takes_say("Only for add, remove and clear; omit for show.", say_confirms)};
}

}  // namespace tools
