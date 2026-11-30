// The window's Cheats tab (F2, beside Controls and Video): ImGui widgets for sbc_cheats.h. Only in the window build.
#include "sbc_cheats.h"

#include "bozo/app/settings_tabs.h"
#include "imgui.h"

#include <cstdio>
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

            ImGui::SeparatorText("Map warp");
            ImGui::Text("Now: area %d, map %d, entrance %d", s.area, s.subMap, s.entrance);
            static int selected = 0, entrance = 0;
            if (selected >= static_cast<int>(kDestinationCount))
                selected = 0;
            auto label = [](const Destination &d) {
                char text[96];
                std::snprintf(text, sizeof text, "%s (M_%02d_%02d)", d.name, d.area, d.subMap);
                return std::string(text);
            };
            ImGui::SetNextItemWidth(320);
            if (ImGui::BeginCombo("Destination", label(kDestinations[selected]).c_str()))
            {
                for (int i = 0; i < static_cast<int>(kDestinationCount); ++i)
                    if (ImGui::Selectable(label(kDestinations[i]).c_str(), i == selected))
                        selected = i;
                ImGui::EndCombo();
            }
            ImGui::SetNextItemWidth(120);
            ImGui::InputInt("Entrance", &entrance);
            if (entrance < 0)
                entrance = 0;
            if (ImGui::Button("Warp"))
                requestWarp(kDestinations[selected].area, kDestinations[selected].subMap, entrance);
            ImGui::TextDisabled("The game's own map change: the area loads and Vanilla starts at that entrance (a place of the");
            ImGui::TextDisabled("map: 0 is a quiet one; some entrances start a story scene). Warping ahead of the story can");
            ImGui::TextDisabled("leave its events out of order: save first.");
            const std::string text = positionStatus();
            if (!text.empty())
                ImGui::TextWrapped("%s", text.c_str());
        });
    }
} // namespace sbc::cheats
