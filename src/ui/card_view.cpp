#include "ui/card_view.h"

#include <algorithm>
#include <optional>
#include <string>

#include "ui/theme.h"

using namespace theme;

namespace card_view {

namespace {

constexpr int32_t kLeft = 7;        // from the card's inner edge to its words
constexpr int32_t kRight = 6;
constexpr int32_t kRowH = 15;       // a line of a table
constexpr int32_t kHeadH = 21;      // a table's heading and the rule under it
constexpr int32_t kWordsAt = 144;   // where the words beside a large figure start, at the least
constexpr int32_t kColumnsH = 84;   // a forecast: the weather now, a rule, and four lines a day

// The glyphs are DejaVu Sans's (theme::init): a glyph a font lacks shows as an empty box, and DejaVu has no
// sun behind a cloud, so a part-cloudy sky is a cloud. Fog is the weather map's three lines.
const char *glyph(card::Icon i) {
    switch (i) {
        case card::Icon::Sun: return "☀";
        case card::Icon::Cloud: return "☁";
        case card::Icon::Rain: return "☂";
        case card::Icon::Snow: return "❄";
        case card::Icon::Storm: return "⚡";
        case card::Icon::Fog: return "≡";
        case card::Icon::None: break;
    }
    return "";
}

uint32_t glyph_color(card::Icon i) {
    switch (i) {
        case card::Icon::Sun: case card::Icon::Storm: return kThink;
        case card::Icon::Rain: return kAccent;
        case card::Icon::Snow: return kText;
        default: return kDim;
    }
}

uint32_t tone_color(int tone) { return tone > 0 ? kOk : tone < 0 ? kListen : kDim; }

// The second figure with the arrow of its tone, so that a rise or fall never rests on colour alone ("▲ 1.24%");
// `tight` leaves out the space.
std::string change(const card::Row &r, bool tight) {
    if (r.detail.empty() || r.tone == 0) return r.detail;
    return std::string(r.tone > 0 ? "▲" : "▼") + (tight ? "" : " ") + r.detail;
}

int32_t width_of(const std::string &s, const lv_font_t *f) {
    lv_point_t sz;
    lv_text_get_size(&sz, s.c_str(), f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return sz.x;
}

enum class Align { Left, Right, Centre };

// One line of text with its middle at `cy`: starting at x (Left), ending at x (Right) or centred on it. With a `room`
// (none: no limit), text wider than that is cut with dots, to nothing where there is no room: a name or a line of
// words, never a figure.
lv_obj_t *put(lv_obj_t *card, const std::string &s, const lv_font_t *f, uint32_t col, int32_t x, int32_t cy,
              Align a = Align::Left, std::optional<int32_t> room = std::nullopt) {
    lv_obj_t *l = label(card, s.c_str(), f, col);
    int32_t w = width_of(s, f);
    if (room && w > *room) {
        w = std::max<int32_t>(*room, 1);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_size(l, w, lv_font_get_line_height(f));
    }
    lv_obj_set_pos(l, a == Align::Left ? x : a == Align::Right ? x - w : x - w / 2, cy - lv_font_get_line_height(f) / 2);
    return l;
}

void rule(lv_obj_t *card, int32_t x, int32_t y, int32_t w, int32_t h) { lv_obj_set_pos(box(card, w, h, kLine), x, y); }

// The frame, `inner_h` high inside its border; what is put in it is placed from its inner corner.
lv_obj_t *frame(lv_obj_t *parent, int32_t width, int32_t inner_h) {
    lv_obj_t *card = box(parent, width, inner_h + 2, kPanel);
    lv_obj_set_style_radius(card, 6, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, color(kLine), 0);
    return card;
}

// One row: its figure large, with the title, the change and the lines beside it. The figure is in the 40 px font while
// the words still fit beside it, else in the 16 px one.
lv_obj_t *one(lv_obj_t *parent, const card::Card &c, int32_t width) {
    static const card::Row kNone;
    const card::Row &r = c.rows.empty() ? kNone : c.rows[0];
    const int32_t right = width - 2 - kRight;
    const std::string moved = change(r, false);
    int32_t words = width_of(moved, body()) + (r.extra.empty() ? 0 : 4 + width_of(r.extra, small()));
    for (const std::string &l : c.lines) words = std::max(words, width_of(l, small()));
    const int32_t icon_w = r.icon == card::Icon::None ? 0 : width_of(glyph(r.icon), large()) + 8;
    const int32_t unit_w = r.unit.empty() ? 0 : 2 + width_of(r.unit, small());
    const lv_font_t *fig = kLeft + icon_w + width_of(r.value, huge()) + unit_w + 10 + words <= right ? huge() : large();
    const int32_t h = std::max<int32_t>(52, 6 + kRowH + (r.detail.empty() ? 0 : kRowH) + 12 * static_cast<int32_t>(c.lines.size()) + 6);
    lv_obj_t *card = frame(parent, width, h);
    const int32_t mid = h / 2;
    int32_t x = kLeft;
    if (icon_w) put(card, glyph(r.icon), large(), glyph_color(r.icon), x, mid);
    x += icon_w;
    put(card, r.value, fig, kText, x, mid + 1);
    x += width_of(r.value, fig);
    if (unit_w) put(card, r.unit, small(), kDim, x + 2, mid + (fig == huge() ? 10 : 3));
    x = std::max(x + unit_w + 10, kWordsAt);
    const int32_t room = right - x;
    put(card, c.title, bold(), kText, x, 13, Align::Left, room);
    int32_t cy = 29;
    if (!r.detail.empty()) {
        put(card, moved, body(), tone_color(r.tone), x, cy);
        if (!r.extra.empty()) put(card, r.extra, small(), kDim, x + width_of(moved, body()) + 4, cy + 1);
        cy += kRowH;
    }
    for (const std::string &l : c.lines) {
        put(card, l, small(), kDim, x, cy - 1, Align::Left, room);
        cy += 12;
    }
    return card;
}

// A table's heading: the group's name, and how many rows are left off; then a rule.
void heading(lv_obj_t *card, const card::Card &c, int32_t right) {
    put(card, c.group, bold(), kText, kLeft, 11);
    if (const size_t more = card::more(c))
        put(card, "+" + std::to_string(more) + " more in the answer", small(), kFaint, right, 11, Align::Right);
    rule(card, kLeft - 1, kHeadH - 2, right - kLeft + 2, 1);
}

// Two to four rows, a line each: the label, the name (cut where it is long), the figure with its unit, the change.
// Each column is as wide as its widest entry, so that the figures line up.
lv_obj_t *table(lv_obj_t *parent, const card::Card &c, int32_t width) {
    const size_t n = card::shown(c);
    const int32_t right = width - 2 - kRight;
    int32_t label_w = 0, value_w = 0, unit_w = 0, change_w = 0;
    for (size_t i = 0; i < n; ++i) {
        const card::Row &r = c.rows[i];
        label_w = std::max(label_w, width_of(r.label, bold()));
        value_w = std::max(value_w, width_of(r.value, body()));
        unit_w = std::max(unit_w, width_of(r.unit, small()));
        change_w = std::max(change_w, width_of(change(r, false), body()));
    }
    const int32_t unit_x = right - change_w - 8 - unit_w;
    const int32_t value_r = unit_w ? unit_x - 3 : unit_x, value_l = value_r - value_w;
    label_w = std::min(label_w, value_l - 8 - kLeft);   // a label longer than its room is cut, the figures never
    const int32_t name_x = kLeft + label_w + 8, name_room = value_l - 8 - name_x;
    lv_obj_t *card = frame(parent, width, kHeadH + kRowH * static_cast<int32_t>(n) + 3);
    heading(card, c, right);
    for (size_t i = 0; i < n; ++i) {
        const card::Row &r = c.rows[i];
        const int32_t cy = kHeadH + 7 + kRowH * static_cast<int32_t>(i);
        put(card, r.label, bold(), kText, kLeft, cy, Align::Left, label_w);
        put(card, r.name, small(), kDim, name_x, cy, Align::Left, name_room);
        put(card, r.value, body(), kText, value_r, cy, Align::Right);
        if (!r.unit.empty()) put(card, r.unit, small(), kFaint, unit_x, cy + 1);
        put(card, change(r, false), body(), tone_color(r.tone), right, cy, Align::Right);
    }
    return card;
}

// Five rows or more (up to card::kMaxRows), two to a line without the names: the label, the figure, the change.
lv_obj_t *pairs(lv_obj_t *parent, const card::Card &c, int32_t width) {
    const size_t n = card::shown(c);
    const int32_t right = width - 2 - kRight, lines = static_cast<int32_t>((n + 1) / 2);
    const int32_t mid = (kLeft + right) / 2;
    int32_t value_w = 0, change_w = 0;
    for (size_t i = 0; i < n; ++i) {
        value_w = std::max(value_w, width_of(c.rows[i].value, body()));
        change_w = std::max(change_w, width_of(change(c.rows[i], true), small()));
    }
    lv_obj_t *card = frame(parent, width, kHeadH + kRowH * lines + 3);
    heading(card, c, right);
    rule(card, mid, kHeadH + 1, 1, kRowH * lines - 2);
    for (size_t i = 0; i < n; ++i) {
        const card::Row &r = c.rows[i];
        const int32_t x = i % 2 ? mid + 7 : kLeft, cell_r = i % 2 ? right : mid - 6;
        const int32_t cy = kHeadH + 7 + kRowH * static_cast<int32_t>(i / 2);
        put(card, r.label, bold(), kText, x, cy, Align::Left, cell_r - change_w - width_of(r.value, body()) - 8 - x);
        put(card, r.value, body(), kText, cell_r - change_w - 4, cy, Align::Right);
        put(card, change(r, true), small(), tone_color(r.tone), cell_r, cy + 1, Align::Right);
    }
    return card;
}

// A forecast's weather now, on the line above the days: its picture, the figure, the place, the words and their figure.
// Where the line is short of room the place and then the words are cut, never the figure.
void now_line(lv_obj_t *card, const card::Card &c, int32_t right) {
    int32_t x = kLeft;
    if (c.now.icon != card::Icon::None) {
        put(card, glyph(c.now.icon), large(), glyph_color(c.now.icon), x, 13);
        x += width_of(glyph(c.now.icon), large()) + 6;
    }
    if (!c.now.value.empty()) {
        put(card, c.now.value, large(), kText, x, 13);
        x += width_of(c.now.value, large()) + 6;
    }
    const std::string words = c.now.extra.empty() || c.now.detail.empty() ? c.now.detail : c.now.detail + " ·";
    const int32_t extra_w = c.now.extra.empty() ? 0 : width_of(c.now.extra, small()) + 3;
    const int32_t room = right - x - 8 - extra_w, title_w = width_of(c.title, bold());
    const int32_t words_w = std::max(0, std::min(width_of(words, small()), room - std::min(title_w, 80)));
    put(card, c.title, bold(), kText, x, 13, Align::Left, std::min(title_w, room - words_w));
    if (!c.now.extra.empty()) put(card, c.now.extra, small(), kDim, right, 14, Align::Right);
    if (words_w > 0) put(card, words, small(), kDim, right - extra_w, 14, Align::Right, words_w);
}

// A day's picture and high, side by side: the fonts and the gap between them.
struct High {
    const lv_font_t *glyph, *figure;
    int32_t gap;
};

int32_t high_width(const card::Row &r, const High &h) {
    return (r.icon == card::Icon::None ? 0 : width_of(glyph(r.icon), h.glyph) + h.gap) + width_of(r.value, h.figure);
}

// A forecast: the weather now (now_line), then a column a day: the day, the picture and the high, the low, the extra
// figure. Where one column has no room for a picture beside a bold high (a hot week's three digits, a cold one's minus
// sign), every day's are set in the small font, so that no day loses its picture and the row stays even.
lv_obj_t *columns(lv_obj_t *parent, const card::Card &c, int32_t width) {
    const int32_t right = width - 2 - kRight, n = static_cast<int32_t>(c.rows.size());
    const int32_t left = kLeft - 2, colw = (right + 1 - left) / n;
    lv_obj_t *card = frame(parent, width, kColumnsH);
    now_line(card, c, right);
    rule(card, kLeft - 1, 26, right - kLeft + 2, 1);
    High high = {body(), bold(), 3};
    for (const card::Row &r : c.rows)
        if (high_width(r, high) > colw - 4) high = {small(), small(), 2};
    for (int32_t i = 0; i < n; ++i) {
        const card::Row &r = c.rows[i];
        const int32_t cx = left + colw * i + colw / 2;
        if (i) rule(card, left + colw * i, 31, 1, 48);
        put(card, r.label, small(), i ? kDim : kText, cx, 36, Align::Centre);
        const bool icon = r.icon != card::Icon::None && high_width(r, high) <= colw - 4;
        const int32_t icon_w = icon ? width_of(glyph(r.icon), high.glyph) + high.gap : 0;
        const int32_t start = cx - (icon_w + width_of(r.value, high.figure)) / 2;
        if (icon) put(card, glyph(r.icon), high.glyph, glyph_color(r.icon), start, 50);
        put(card, r.value, high.figure, kText, start + icon_w, 50);
        put(card, r.detail, small(), kDim, cx, 63, Align::Centre);
        if (!r.extra.empty()) put(card, r.extra, small(), kAccent, cx, 75, Align::Centre);
    }
    return card;
}

}  // namespace

lv_obj_t *build(lv_obj_t *parent, const card::Card &c, int32_t width) {
    switch (card::layout(c)) {
        case card::Layout::Columns: return columns(parent, c, width);
        case card::Layout::Table: return table(parent, c, width);
        case card::Layout::Pairs: return pairs(parent, c, width);
        case card::Layout::One: break;
    }
    return one(parent, c, width);
}

}  // namespace card_view
