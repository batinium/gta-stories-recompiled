// The launcher's own file dialog, for a Linux session that has none: a Steam Deck's Game Mode (gamescope) shows one window at a
// time and its desktop portal has no file chooser (docs/LINUX.md "Game Mode"), and a small system may have no portal, zenity or
// kdialog. main.cpp runs the frames while it is up (platform::setOwnPicker).
#pragma once

#include "core/math.h"
#include "platform/platform.h"

#include <filesystem>

namespace screens
{
    void openFilePicker(const platform::PickRequest &request);
    bool filePickerOpen();
    void cancelFilePicker();
    bool filePickerResult(std::filesystem::path &out); // false when cancelled
    void drawFilePicker(core::Rect window);            // on top of everything; nothing when it is closed
}
