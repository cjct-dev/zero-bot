// The banner shown when a timer ends or a reminder comes due (timers::Alarm): what it is, in large type,
// and the keys that answer it. It lies over whatever is on screen: the chat, a menu or the breathing exercise.
#pragma once
#include <string>

#include "lvgl.h"

class AlarmView {
public:
    void create(lv_obj_t *parent);     // create it after the other views, so that it starts in front
    // Shows the banner, or changes what it says; only what has changed is redrawn. With `snooze` (a
    // reminder is on it) its keys are snooze, done and talk; else stop and talk.
    void show(const std::string &title, const std::string &labels, bool snooze = false);
    void hide();
    bool visible() const { return visible_; }
    void raise();                      // in front again, after another view has brought itself forward
    static bool hints_fit();           // the keys' line fits the banner in the real font (--shots checks it)

private:
    lv_obj_t *root_ = nullptr, *title_ = nullptr, *labels_ = nullptr, *hint_ = nullptr;
    std::string shown_title_, shown_labels_;
    bool visible_ = false, snooze_ = false;
};
