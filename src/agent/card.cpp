#include "agent/card.h"

#include <algorithm>

namespace card {

void add(std::vector<Card> &cards, Card c) {
    if (c.rows.empty()) return;
    const auto same = std::find_if(cards.begin(), cards.end(),
                                   [&c](const Card &k) { return !c.group.empty() && k.group == c.group; });
    if (same == cards.end()) {
        cards.push_back(std::move(c));
        return;
    }
    for (Row &r : c.rows) {
        const auto at = std::find_if(same->rows.begin(), same->rows.end(), [&r](const Row &k) { return k.key == r.key; });
        if (at != same->rows.end()) *at = std::move(r);
        else same->rows.push_back(std::move(r));
    }
    same->title = std::move(c.title);
    same->lines = std::move(c.lines);
}

Layout layout(const Card &c) {
    const size_t n = c.rows.size();
    if (c.columns && n >= 2 && n <= kMaxColumns) return Layout::Columns;
    if (n <= 1) return Layout::One;
    return n <= 4 ? Layout::Table : Layout::Pairs;
}

size_t shown(const Card &c) { return std::min(c.rows.size(), kMaxRows); }

size_t more(const Card &c) { return c.rows.size() - shown(c); }

}  // namespace card
