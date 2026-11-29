// What a tool's result shows on the screen besides its words (ZB-126): a card with a title and a few rows, filled in
// code by the tool from the very figures its text for the model is made of, so that the card and the words cannot
// disagree. Nothing here is sent to the model. The cards of a request are joined as the tools add them and shown once
// it is answered, as a row of the chat after the answer; ui/card_view draws them.
#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace card {

// A picture from a font glyph; the screen picks the glyph and its colour.
enum class Icon { None, Sun, Cloud, Rain, Snow, Storm, Fog };

struct Row {
    std::string key;      // in a joined card, a later row with the same key replaces this one ("AAPL")
    Icon icon = Icon::None;
    std::string label;    // what the row is ("AAPL", "Today")
    std::string name;     // its name in full, where there is room ("Apple Inc.")
    std::string value;    // the figure ("231.40", "19°")
    std::string unit;     // small, after the figure ("USD")
    std::string detail;   // the second figure, or words ("1.24%", a day's low "12°", "light rain")
    std::string extra;    // a third ("in 5 days", a day's rain chance "70%", the weather now's "feels 12°")
    int tone = 0;         // +1 rising, -1 falling: the detail is shown green with ▲ or red with ▼, never colour alone
};

struct Card {
    std::string group;               // the cards of one group in a request join into one ("Shares"); "" stands alone
    std::string title;               // the heading of a card of one row, or of columns ("Apple Inc.", "Lisbon, Portugal")
    std::vector<std::string> lines;  // a card of one row: what more it says, under the detail
    Row now;                         // columns: the line above them (the weather now)
    std::vector<Row> rows;
    bool columns = false;            // the rows side by side (a forecast's days), under `now`
};

constexpr size_t kMaxRows = 8;      // shown at most; the rest are counted ("+2 more in the answer")
constexpr size_t kMaxColumns = 7;   // side by side at most (a week's forecast)

// Adds a tool's card to a request's: into the card of its group, if there is one (a row with the same key replaced in
// place, any other after the rest; the card takes the newcomer's title and lines, which it shows while it has one
// row), else after the others. A card without rows adds nothing.
void add(std::vector<Card> &cards, Card c);

enum class Layout {
    One,       // one row: its figure large, the title and lines beside it
    Table,     // 2 to 4 rows: a line each, under the group's name
    Pairs,     // 5 rows or more: two to a line, without the names
    Columns,   // 2 to kMaxColumns rows side by side, under `now`
};
Layout layout(const Card &c);

// How many rows are shown (at most kMaxRows), and how many are left off ("+N more in the answer").
size_t shown(const Card &c);
size_t more(const Card &c);

}  // namespace card
