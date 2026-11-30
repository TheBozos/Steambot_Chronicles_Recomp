// The window's Cheats tab (F2, beside Controls and Video): ImGui widgets for sbc_cheats.h. Only in the window build.
#include "sbc_cheats.h"

#include "bozo/app/settings_tabs.h"
#include "imgui.h"

#include <string>

namespace sbc::cheats
{
    namespace
    {
        const char *stomachName(int32_t s)
        {
            static const char *names[] = {"starving", "hungry", "snacking", "sated", "stuffed", "lousy"};
            return s >= 0 && s < 6 ? names[s] : "?";
        }
    } // namespace

    void registerMenu()
    {
        bozo::app::ui::registerTab("Cheats", [] {
            auto toggle = [](const char *label, Cheat cheat, const char *description) {
                bool on = enabled(cheat);
                if (ImGui::Checkbox(label, &on))
                    setEnabled(cheat, on);
                ImGui::TextDisabled("%s", description);
                ImGui::Spacing();
            };
            const Status s = status();
            if (s.ready)
                ImGui::Text("Trotmobile: HP %.0f / %.0f, fuel %.0f / %.0f, boost %.0f / %.0f   Money: %d UR   Stomach: %s", s.hp,
                            s.hpMax, s.fuel, s.fuelMax, s.boost, s.boostMax, s.money, stomachName(s.stomach));
            else
                ImGui::TextDisabled("Not in play yet.");
            ImGui::Separator();
            toggle("Infinite HP", Cheat::InfiniteHealth, "Keeps the Trotmobile's HP at its maximum.");
            toggle("Infinite fuel", Cheat::InfiniteFuel, "Keeps the Trotmobile's fuel at its maximum.");
            toggle("Infinite boost", Cheat::InfiniteBoost, "Keeps the Trotmobile's boost at its maximum.");
            toggle("Infinite money", Cheat::InfiniteMoney, "Keeps 9,999,999 UR.");
            toggle("Never hungry", Cheat::NeverHungry, "Keeps Vanilla's stomach sated.");
            toggle("One-hit kills", Cheat::OneHitKills,
                   "Every other Trotmobile is left with 1 HP: the first hit defeats it (arena and story battles alike).");

            ImGui::SeparatorText("Teleport (bookmarks)");
            if (s.hasPosition)
                ImGui::Text("Vanilla: %.2f, %.2f, %.2f", s.x, s.y, s.z);
            else
                ImGui::TextDisabled("Vanilla is not on foot in play.");
            for (int slot = 0; slot < kPositionSlots; ++slot)
            {
                ImGui::PushID(slot);
                ImGui::Text("Bookmark %d", slot + 1);
                ImGui::SameLine(110);
                if (ImGui::Button("Save here"))
                    requestSavePosition(slot);
                ImGui::SameLine();
                ImGui::BeginDisabled(!hasSavedPosition(slot));
                if (ImGui::Button("Go"))
                    requestLoadPosition(slot);
                ImGui::EndDisabled();
                ImGui::PopID();
            }
            ImGui::TextDisabled("Saves where Vanilla stands and brings her back there later, on foot, in the same area.");
            const std::string text = positionStatus();
            if (!text.empty())
                ImGui::TextWrapped("%s", text.c_str());
        });
    }
} // namespace sbc::cheats
