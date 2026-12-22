// The trainer menu (F5) of both cities: the shared tabbed menu (src/ui/tab_menu.h) with GTA Stories' pages. What the rows do is in
// vcs/vcs_trainer.cpp and lcs/lcs_trainer.cpp, picked by common/trainer_select.h. Main thread.
#pragma once

namespace stories::trainer
{
    void install();         // the `trainermenu` command (state, open, rows, select, pick, back, close); `trainer` is the actions' own
    void toggleFastForward(); // on at the World page's speed, or off
    void prepare();         // the tabs are there from now on
    bool isOpen();
    void draw(bool toggle); // each host frame; toggle: its key or button was pressed
}
