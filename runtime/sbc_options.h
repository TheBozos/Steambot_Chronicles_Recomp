// The port's own options, kept in <user folder>/steambot.ini and set from the pause menu (sbc_menu.cpp) or the settings
// window's Game tab (app/sbc_options_ui.cpp).
#pragma once

#include <cstdint>

namespace sbc::options
{
    enum Option
    {
        kSimpleSteering, // 0 / 1: the Trotmobile driven with the left stick alone (sbc_steer.h)
        kCameraSide,     // 0 / 1: on foot, the right stick's left and right swapped (sbc_camera.h)
        kCameraHeight,   // 0 / 1: on foot, its up and down swapped
        kMusicVolume,    // 0 to 100 (%): the music's volume alone (sbc_music.h)
        kCount
    };

    int get(Option option);
    // Held to the option's range, used at once and written to the player's file when there is one (useFile).
    void set(Option option, int value);
    // The player's file: read now, written by set. A run that plays nobody's game (a hidden window, a pad script) has
    // none unless PS2X_USER_DIR names a folder. An option's environment variable (SBC_SIMPLE_STEERING,
    // SBC_CAMERA_INVERT_X, SBC_CAMERA_INVERT_Y, SBC_MUSIC_VOLUME) goes over the file for that run.
    void useFile();
    // The settings window's Game tab (only in the window build).
    void registerMenu();
}
