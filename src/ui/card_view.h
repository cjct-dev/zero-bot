// A tool's result card (agent/card.h) drawn as one object of the chat: its arrangement follows card::layout, in the
// app's colours and fonts. Nothing on it moves, so it is drawn once when it comes and once when it goes.
#pragma once
#include "agent/card.h"
#include "lvgl.h"

namespace card_view {

// The card, `width` wide, as a child of `parent`. Names too long for their room are cut with dots; figures never are.
lv_obj_t *build(lv_obj_t *parent, const card::Card &c, int32_t width);

}  // namespace card_view
