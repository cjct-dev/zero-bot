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

// "a, b and c"
std::string listed(const std::vector<std::string> &parts) {
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) out += std::string(i == 0 ? "" : i + 1 == parts.size() ? " and " : ", ") + parts[i];
    return out;
}

// "'Milk', 'Eggs' and 'Bread'"
std::string quoted(std::vector<std::string> texts) {
    for (std::string &t : texts) t = "'" + t + "'";
    return listed(texts);
}

// A kept list's name as it goes into a result. A list made while text from outside was in view may be named in a
// page's words, so its name read back makes what the model sees hold text from outside again (consent.h), as an item
// from outside does (read_out).
std::string name_of(const UserList &l) {
    if (l.outside) consent::saw_untrusted_text();
    return l.name;
}

// Lower-case words of letters and digits, without those that say nothing about which list or item is meant.
std::vector<std::string> words(const std::string &text, bool of_name) {
    static const std::vector<std::string> kAny = {"the", "my", "our", "a", "an"};
    static const std::vector<std::string> kName = {"list", "lists", "of", "for"};
    static const std::vector<std::string> kItem = {"some"};
    const std::vector<std::string> &more = of_name ? kName : kItem;
    auto in = [](const std::vector<std::string> &l, const std::string &w) { return std::find(l.begin(), l.end(), w) != l.end(); };
    std::vector<std::string> out;
    for (const std::string &w : util::split(util::plain(text), ' '))
        if (!w.empty() && !in(kAny, w) && !in(more, w)) out.push_back(w);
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

// The same item in other capitals, without "the" or "some", or as singular for plural ("egg" for "Eggs").
bool same_item(const std::string &a, const std::string &b) {
    const std::vector<std::string> wa = words(a, false), wb = words(b, false);
    return util::plain(a) == util::plain(b) || (within(wa, wb, false) && within(wb, wa, false));
}

bool already(const std::string &text, const std::vector<ListItem> &items) {
    return std::any_of(items.begin(), items.end(), [&](const ListItem &i) { return same_item(text, i.text); });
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

const UserList *find(const std::vector<UserList> &lists, const std::string &name) {
    const auto it = std::find_if(lists.begin(), lists.end(), [&](const UserList &l) { return l.name == name; });
    return it == lists.end() ? nullptr : &*it;
}

// The list meant by what the user called it.
struct Which {
    std::string name;                     // as kept, or as a new list would be called; "" when none was named
    bool kept = false;                    // one the user has, or one there is from the start (even with nothing on it)
    const UserList *list = nullptr;       // the user's list, when they have it
    bool partial = false;                 // found by only some of its words ("presents" for "Christmas presents")
    std::vector<const UserList *> could;  // more than one list could be meant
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
        if (std::find(k.called.begin(), k.called.end(), name) != k.called.end())
            return {k.name, true, find(lists, k.name), false, {}};
    for (const UserList &l : lists)
        if (joined(words(l.name, true)) == name) return {l.name, true, &l, false, {}};
    for (const UserList &l : lists)
        if (within(w, words(l.name, true), false)) out.could.push_back(&l);
    if (out.could.size() == 1) return {out.could[0]->name, true, out.could[0], true, {}};
    if (out.could.size() > 1) return out;
    for (const std::string &part : util::split(clean_text(said), ' ')) {
        const std::string p = util::plain(part);
        if (p.empty() || p == "list" || p == "lists" || (out.name.empty() && words(part, true).empty())) continue;
        out.name += (out.name.empty() ? "" : " ") + part;
    }
    if (!out.name.empty() && out.name[0] >= 'a' && out.name[0] <= 'z') out.name[0] = static_cast<char>(out.name[0] - 'a' + 'A');
    return out;
}

// The name a result gives the list meant: a kept one's through name_of.
std::string name_of(const Which &w) { return w.list ? name_of(*w.list) : w.name; }

std::string unclear_list(const std::string &said, const std::vector<const UserList *> &could) {
    std::vector<std::string> names;
    for (const UserList *l : could) names.push_back(name_of(*l));
    return "more than one list could be meant by '" + util::truncate_utf8(clean_text(said), kMaxName) + "': " + quoted(names) +
           ". Ask the user which one, then call again with its name";
}

// "the lists are Shopping (3 items) and Notes (1 item)", for an error that says what there is.
std::string what_there_is(const std::vector<UserList> &lists) {
    if (lists.empty()) return "no list has anything on it yet";
    std::vector<std::string> each;
    for (const UserList &l : lists) each.push_back(name_of(l) + " (" + plural(l.items.size(), "item") + ")");
    return (lists.size() == 1 ? "the only list is " : "the lists are ") + listed(each);
}

// The list the arguments name, one the user has or one there is from the start; an empty name when they name none,
// or (with `err` set) when it is not one of those or more than one could be meant.
Which named(const json &a, const std::vector<UserList> &lists, std::string &err) {
    const std::string said = str_arg(a, "list");
    if (words(said, true).empty()) return {};
    const Which w = which(said, lists);
    if (!w.could.empty()) err = unclear_list(said, w.could);
    else if (!w.kept)
        err = "there is no list called '" + util::truncate_utf8(clean_text(said), kMaxName) + "'; " + what_there_is(lists);
    return err.empty() ? w : Which{};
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

// The items sent (for add, or else for remove), each with control characters as spaces and hidden ones gone
// (clean_text), one text alone as a list of one; "" when they may be used, else why not. More than a list can hold is
// refused before anything is matched.
std::string items_arg(const json &a, std::vector<std::string> &out, bool adding) {
    const auto it = a.find("items");
    if (it == a.end() || it->is_null()) return "";
    const json list = it->is_array() ? *it : json::array({*it});
    if (list.size() > kMaxItems) return "send at most " + std::to_string(kMaxItems) + " items in one call, as many as a list holds";
    for (const json &e : list) {
        const std::string text = clean_text(e.is_string() ? e.get<std::string>() : e.is_number() ? e.dump() : "");
        if (text.empty()) continue;
        if (text.size() > kMaxItem)
            return "each item must be under " + std::to_string(kMaxItem) + " bytes (about as many letters of English); one is " +
                   std::to_string(text.size());
        if (const std::string kind = sensitive_number(text); !kind.empty())
            return "an item holds " + kind + ", and such numbers are never kept on a list" +
                   (adding ? ". Add it without the number, or tell the user it cannot be kept"
                           : ", so none is there to take off. Say which item to take off without the number");
        out.push_back(text);
    }
    return "";
}

// Why `fresh` cannot go on list `name` (`made`: a new one; `shown`: its name as a result gives it, name_of), or "".
std::string too_full(const std::vector<UserList> &lists, const std::string &name, const std::string &shown, bool made,
                     const std::vector<ListItem> &fresh) {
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
        return "the " + shown + " list would have " + std::to_string(items) + " items, and a list holds at most " +
               std::to_string(kMaxItems) + ". Ask the user which items to take off it first";
    if (bytes > kMaxBytes)
        return "the lists are full: this would make " + std::to_string(bytes) + " bytes of items, and they hold at most " +
               std::to_string(kMaxBytes) + ". Ask the user which list to clear or which items to take off";
    return "";
}

// Why a new list may not be called `name`, or "".
std::string bad_name(const std::string &name) {
    if (name.size() > kMaxName) return "a list's name is a word or a few, under " + std::to_string(kMaxName) + " bytes";
    if (const std::string kind = sensitive_number(name); !kind.empty())
        return "a list's name holds " + kind + ", and such numbers are never kept. Name the list without the number, or tell "
               "the user it cannot be kept";
    return "";
}

std::string add(const json &a) {
    std::vector<std::string> items;
    if (const std::string err = items_arg(a, items, true); !err.empty()) return fail(err);
    if (items.empty()) return fail("items is required for add: what goes on the list, one entry each, e.g. [\"Milk\", \"Eggs\"]");
    const std::vector<UserList> lists = Store::get().lists();
    const std::string said = str_arg(a, "list");
    const Which w = words(said, true).empty() ? which(kKnown[0].name, lists) : which(said, lists);
    if (!w.could.empty()) return fail(unclear_list(said, w.could));
    if (const std::string bad = w.kept ? "" : bad_name(w.name); !bad.empty()) return fail(bad);
    std::vector<ListItem> on_it = w.list ? w.list->items : std::vector<ListItem>(), fresh;
    json added = json::array(), there = json::array();
    const bool outside = consent::outside_in_view();
    for (const std::string &t : items) {
        if (already(t, on_it)) { there.push_back(t); continue; }
        on_it.push_back({t, outside});
        fresh.push_back({t, outside});
        added.push_back(t);
    }
    const std::string shown = name_of(w);
    if (const std::string full = too_full(lists, w.name, shown, !w.list, fresh); !full.empty()) return fail(full);
    Store::get().add_to_list(w.name, fresh, outside && !w.kept);   // the name of a list there from the start is the app's
    json out = {{"list", shown}, {"added", added}, {"items_on_it", on_it.size()}};
    if (!w.kept) out["new_list"] = true;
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
    const Which w = named(a, lists, err);
    if (!err.empty()) return fail(err);
    size_t used = 0;
    if (!w.name.empty()) return reply(one_list(name_of(w), w.list ? w.list->items : std::vector<ListItem>(), kReadBytes, used));
    json all = json::array();   // none named: every list, read out together
    for (const UserList &l : lists) all.push_back(one_list(name_of(l), l.items, kReadBytes - used, used));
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
std::string not_there(const std::vector<std::string> &missing, const std::vector<UserList> &lists, const Which &w) {
    std::string where = w.name.empty() ? "on any list; " + what_there_is(lists) : "on the " + name_of(w) + " list";
    if (w.list) {
        size_t left = 0;
        std::vector<std::string> holds;
        for (const auto &t : read_out(w.list->items, kHintBytes, left)) holds.push_back(t.get<std::string>());
        where += ", which holds " + quoted(holds) + (left ? " and " + plural(left, "item") + " more" : "");
    } else if (!w.name.empty()) {
        where += ", which is empty";
    }
    return fail(quoted(missing) + (missing.size() == 1 ? " is not " : " are not ") + where);
}

std::string remove(const json &a, Context &ctx) {
    std::vector<std::string> said;
    if (const std::string err = items_arg(a, said, false); !err.empty()) return fail(err);
    if (said.empty()) return fail("items is required for remove: which items to take off. To empty a whole list, use clear");
    // An item put on a list earlier in this request lets the say speak of it, as the makers claims_new knows do; only
    // here, so that the other tools' cancels and deletes judge their says exactly as before lists.
    static const std::regex more("\\b(corrected|replaced|swapped)\\b");
    const bool added = std::find(ctx.worked.begin(), ctx.worked.end(), "list:add") != ctx.worked.end();
    if (const std::string claim = added ? "" : claims_new(a, ctx, "removing takes items off a list and puts nothing on it",
                                                          "To change an item, send the add of the new one first and this "
                                                          "remove after it, in one reply; or send say naming only what was "
                                                          "taken off", &more);
        !claim.empty())
        return fail(claim);
    const std::vector<UserList> lists = Store::get().lists();
    std::string err;
    const Which w = named(a, lists, err);   // none named: each item is looked for on every list
    if (!err.empty()) return fail(err);
    std::map<const UserList *, std::vector<std::pair<std::string, std::string>>> going;   // list: (item, what was said)
    json removed = json::array(), unclear = json::array();
    std::vector<std::string> missing;
    for (const std::string &s : said) {
        const auto found = closest(s, lists, w.name);
        // With no list named, only the item itself goes: words that only come close may be a note's on another list.
        if (found.size() == 1 && (!w.name.empty() || same_item(s, found[0].second->text))) {
            if (found[0].second->outside) consent::saw_untrusted_text();
            auto &texts = going[found[0].first];
            if (std::none_of(texts.begin(), texts.end(), [&](const auto &t) { return t.first == found[0].second->text; }))
                texts.push_back({found[0].second->text, s});
        } else if (found.empty()) {
            missing.push_back(s);
        } else {
            std::vector<ListItem> could;
            for (const auto &f : found) could.push_back(*f.second);
            size_t left = 0;
            unclear.push_back({{"said", s}, {"could_be", read_out(could, kHintBytes, left)}});
        }
    }
    for (const auto &g : going) {
        std::vector<std::string> texts;
        for (const auto &t : g.second) texts.push_back(t.first);
        Store::get().remove_from_list(g.first->name, texts);   // one taken off meanwhile in Settings is gone all the same
        for (const auto &t : g.second) {
            json one = {{"item", t.first}, {"list", name_of(*g.first)}};
            if (!same_item(t.first, t.second)) one["said"] = t.second;   // the item the words came closest to
            removed.push_back(one);
        }
    }
    if (removed.empty() && !unclear.empty())
        return fail("it is not clear which item is meant: " + reply(unclear) +
                    ". Ask the user which, then call again with its words");
    if (removed.empty()) return not_there(missing, lists, w);
    json out = {{"removed", removed}};
    if (!missing.empty()) out["not_found"] = missing;
    if (!unclear.empty()) out["unclear"] = unclear;
    return reply(out);
}

std::string clear(const json &a) {
    const std::vector<UserList> lists = Store::get().lists();
    std::string err;
    const Which w = named(a, lists, err);
    if (!err.empty()) return fail(err);
    if (w.name.empty()) return fail("say which list to clear (list): " + what_there_is(lists));
    json out = {{"cleared", name_of(w)}, {"items_removed", Store::get().clear_list(w.name)}};
    // Only some of its name was said: the model says which went.
    if (w.partial) out["named_as"] = util::truncate_utf8(clean_text(str_arg(a, "list")), kMaxName);
    return reply(out);
}

std::string t_list(const json &a, Context &ctx) {
    const std::string action = util::lower(str_arg(a, "action"));
    if (action == "add") return add(a);
    if (action == "remove") return remove(a, ctx);
    if (action == "show") return show(a);
    if (action == "clear") return clear(a);
    return fail("action must be add, remove, show or clear");
}

// show: what is on the list is in the result. So is what the say could not know when it was written: something on
// the list already, not found or not clear, an item taken off that is not quite the one said, a list made new, or one
// cleared that was named by only part of its name.
bool say_confirms(const json &args, const std::string &result) {
    const std::string action = util::lower(str_arg(args, "action"));
    if (action != "add" && action != "remove" && action != "clear") return false;
    const json r = util::parse_untrusted_json(result);
    if (!r.is_object()) return false;
    for (const char *key : {"already_on_it", "not_found", "unclear", "new_list", "named_as"})
        if (r.contains(key)) return false;
    for (const json &one : util::jget(r, "removed", json::array()))
        if (one.contains("said")) return false;
    return true;
}

}  // namespace

Tool make_list() {
    return {"list", "Lists",
            "Lists the user keeps: shopping, to-do, notes, or any other they name. add puts items on a list, several at "
            "once; remove takes them off; show reads a list (every list when none is named); clear empties one. With no "
            "list named, add uses the shopping list. A note that matters only for now ('note that I parked on level 3') goes "
            "on notes, read back with show when asked. Anything about the user that stays true, however it is said, is for "
            "memory_save; anything at a time is a reminder. Calling this is the only way a list is changed or read.",
            obj({{"action", E("What to do", {"add", "remove", "show", "clear"})},
                 {"list", S("The list's name as the user said it ('shopping', 'to-do', 'packing'; 'notes' for a note that matters "
                            "only for now); leave out when they named none")},
                 {"items", A("For add and remove: one entry per item, e.g. [\"Milk\", \"Eggs\"]; a note is one entry")}},
                {"action"}), t_list,
            takes_say("Only for add, remove and clear; omit for show.", say_confirms)};
}

}  // namespace tools
