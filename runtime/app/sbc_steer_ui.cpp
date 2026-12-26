// The settings window's Game tab (F2, beside Controls and Video): the port's own options. Only in the window build.
#include "sbc_steer.h"

#include "bozo/app/settings_tabs.h"

namespace sbc::steer
{
    void registerMenu()
    {
        bozo::app::ui::registerTab("Game", [] {
            bozo::app::ui::heading("Trotmobile");
            bool on = simple();
            if (bozo::app::ui::toggleRow("Simple steering",
                                         "Drive with the left stick alone: up and down move, left and right turn. The right "
                                         "stick sidesteps. Off: a stick for each side of the machine, as on the PS2.",
                                         &on))
                setSimple(on);
        });
    }
} // namespace sbc::steer
