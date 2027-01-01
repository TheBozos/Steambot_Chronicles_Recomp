// The settings window's Game tab (F2, beside Controls and Video): the port's own options. Only in the window build.
#include "sbc_options.h"

#include "bozo/app/settings_tabs.h"

namespace sbc::options
{
    namespace
    {
        void toggle(Option option, const char *label, const char *description)
        {
            bool on = get(option) != 0;
            if (bozo::app::ui::toggleRow(label, description, &on))
                set(option, on ? 1 : 0);
        }
    } // namespace

    void registerMenu()
    {
        bozo::app::ui::registerTab("Game", [] {
            bozo::app::ui::heading("Trotmobile");
            toggle(kSimpleSteering, "Simple steering",
                   "Drive with the left stick alone: up and down move, left and right turn. The right "
                   "stick sidesteps. Off: a stick for each side of the machine, as on the PS2.");
            bozo::app::ui::heading("Camera on foot");
            toggle(kCameraSide, "Swap left and right", "The right stick turns the camera the other way. Off: as on the PS2.");
            toggle(kCameraHeight, "Swap up and down",
                   "The right stick raises and lowers the camera the other way. Off: as on the PS2.");
            bozo::app::ui::heading("Sound");
            int volume = get(kMusicVolume);
            if (bozo::app::ui::sliderRow("Music volume",
                                         "The music alone, the songs you play included. Voices, effects and the sounds "
                                         "around you stay as they are. 0: no music.",
                                         &volume, 0, 100, "%d%%"))
                set(kMusicVolume, volume);
        });
    }
} // namespace sbc::options
