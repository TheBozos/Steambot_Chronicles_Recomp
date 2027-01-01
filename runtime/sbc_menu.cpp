// The port's options inside the game's own pause menu (START), drawn as the game draws its rows (sbc_port.h, menu).
//
// The pause menu: "~PAUSE~" (a sprite of texture 15099), then its rows in the font system's text ("Return to Title
// Screen.", "Resume."; the selected one's alpha pulses, 0x10 to 0x80 over 32 frames). Its cursor is the word at
// 0x55cdf8, moved by 0x1484d0 between 1 and 2 (2 Resume, the last row, where it starts and where Down does nothing),
// 0x55ce00 its step (0 the rows, 1 the question "Return?"; 0x10e010). The port reads the menu from the
// frame's 2D (sbc_2d.cpp: the title sprite and the text lines under it) and adds its rows under the game's, in the
// game's font, size, colour and pulse:
// - Video Settings.: widescreen, then the window's settings (resolution, display, render scale, anti-aliasing,
//   texture filtering, texture upscale, frame rate), applied at once and saved to video.ini (the window build only);
// - Controls.: the Trotmobile's steering, the camera on foot (sbc_options.h);
// - Sound.: the music's volume;
// - Cheats.: the Cheats tab's toggles (sbc_cheats.h);
// - Quit Game.: No / Yes.
// Video Settings, Controls, Sound and Cheats are pages of their own (the game's rows and "~PAUSE~" hidden, a title and the page's rows
// in their place, each with its value; Left / Right change it, the last row "Back." or Circle / Triangle go back).
//
// Input: the pad is wrapped. With the game's cursor on its last row, a newly pressed Down (the d-pad or the left stick)
// is kept from the game and moves to the port's first row; while the port has the cursor the game reads an idle pad.
// Up from the port's first row gives the pad back; the buttons held then stay kept from the game until let go (so that
// the game, its last read idle, does not see them as newly pressed). START goes to the game from the port's rows
// (it resumes the game); the port lets go of the menu when the pause screen goes. SBC_MENU_TRACE=1 prints the moves.
#include "sbc_port.h"
#include "sbc_cheats.h"
#include "sbc_options.h"

#ifdef SBC_WITH_WINDOW
#include "bozo/app/video_settings.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string>
#include <vector>

namespace sbc::menu
{
    namespace
    {
        using namespace bozo::libs;

        constexpr uint32_t kPauseCursor = 0x55cdf8u, kPauseStep = 0x55ce00u; // the pause menu's row, its step
        constexpr int32_t kResume = 2;                                        // the cursor on Resume (the last row)

        enum class Mode
        {
            Game,     // the game has the pad
            Rows,     // the port's rows, under the game's
            Video,    // Video Settings' page
            Controls, // Controls' page
            Sound,    // Sound's page
            Cheats,   // Cheats' page
            Quit,     // Quit Game's page
        };

        struct Choice
        {
            std::string label;
            std::vector<std::string> values; // empty: a row without a value ("Back.")
            int value = 0;
        };

        Host g_host;
        std::mutex g_mutex;
        bool g_traced = false;

        struct State
        {
            uint8_t *ram = nullptr;
            bool pause = false; // the last frame showed the pause menu
            int gameRows = 0;   // its rows
            Mode mode = Mode::Game;
            int row = 0;        // the port's row: on its rows, or the page's
            int topRow = 0;     // the port's row the page was opened from
            uint32_t pulse = 0; // frames since the selection moved (the selected row's alpha)
            uint16_t kept = 0;  // buttons kept from the game until let go
            uint16_t prev = 0;  // last frame's buttons (the newly pressed ones)
            uint32_t frame = ~0u;
        } g;

        void trace(const char *what)
        {
            if (g_traced)
                std::printf("[sbc:menu] %s (row %d)\n", what, g.row);
        }

        std::vector<std::string> topRows()
        {
            std::vector<std::string> out;
            if (g_host.video)
                out.push_back("Video Settings.");
            out.push_back("Controls.");
            out.push_back("Sound.");
            out.push_back("Cheats.");
            out.push_back("Quit Game.");
            return out;
        }

#ifdef SBC_WITH_WINDOW
        namespace video = bozo::app::video;
        constexpr float kScales[] = {0.5f, 0.75f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f};
        constexpr int kSamples[] = {0, 2, 4, 8};
        constexpr int kSmoothing[] = {0, 1, 2, 4, 8, 16};

        template <typename T, size_t N> int nearest(T value, const T (&table)[N])
        {
            int best = 0;
            for (int k = 0; k < static_cast<int>(N); ++k)
                if (std::fabs(double(table[k]) - double(value)) < std::fabs(double(table[best]) - double(value)))
                    best = k;
            return best;
        }

        video::Settings settingsNow()
        {
            const video::Shared s = video::shared();
            return s.open ? s.applied : video::edited();
        }

        // The frame rates offered: the game's (0), the monitor's (-1), and a set one (video.ini, PS2X_FRAME_RATE).
        std::vector<int> frameRates(const video::Settings &s)
        {
            std::vector<int> rates = {0, -1};
            if (s.frameRate > 0)
                rates.push_back(s.frameRate);
            return rates;
        }

        std::vector<Choice> videoRows()
        {
            std::vector<Choice> out;
            const video::Shared shared = video::shared();
            const video::Settings s = shared.open ? shared.applied : video::edited();
            out.push_back({"Widescreen", {"Off", "On"}, s.widescreen ? 1 : 0});
            Choice res{"Resolution", {}, 0};
            for (size_t k = 0; k < shared.resolutions.size(); ++k)
            {
                res.values.push_back(std::to_string(shared.resolutions[k].first) + " x " +
                                     std::to_string(shared.resolutions[k].second));
                if (shared.resolutions[k].first == s.width && shared.resolutions[k].second == s.height)
                    res.value = static_cast<int>(k);
            }
            if (res.values.empty())
                res.values.push_back(std::to_string(s.width) + " x " + std::to_string(s.height));
            out.push_back(res);
            out.push_back({"Display", {"Windowed", "Fullscreen", "Borderless"}, static_cast<int>(s.mode)});
            out.push_back({"Render Scale", {"0.5x", "0.75x", "1x", "1.5x", "2x", "3x", "4x"}, nearest(s.renderScale, kScales)});
            out.push_back({"Anti-Aliasing", {"Off", "2x", "4x", "8x"}, nearest(s.antiAliasing, kSamples)});
            out.push_back({"Texture Filtering", {"As PS2", "Trilinear", "2x Aniso", "4x Aniso", "8x Aniso", "16x Aniso"},
                           nearest(s.textureSmoothing, kSmoothing)});
            out.push_back({"Texture Upscale", {"Off", "2x", "4x"},
                           s.textureUpscale.factor >= 4 ? 2 : s.textureUpscale.factor >= 2 ? 1 : 0});
            Choice rate{"Frame Rate", {}, 0};
            const std::vector<int> rates = frameRates(s);
            for (size_t k = 0; k < rates.size(); ++k)
            {
                rate.values.push_back(rates[k] == 0    ? std::string("30 (Console)")
                                      : rates[k] == -1 ? (shared.monitorRefresh > 0
                                                              ? "Monitor (" + std::to_string(shared.monitorRefresh) + " Hz)"
                                                              : std::string("Monitor"))
                                                       : std::to_string(rates[k]));
                if (rates[k] == s.frameRate)
                    rate.value = static_cast<int>(k);
            }
            out.push_back(rate);
            return out;
        }

        void setVideo(int row, int value)
        {
            video::Settings s = settingsNow();
            const video::Shared shared = video::shared();
            switch (row)
            {
            case 0: s.widescreen = value == 1; break;
            case 1:
                if (value >= 0 && value < static_cast<int>(shared.resolutions.size()))
                    s.width = shared.resolutions[value].first, s.height = shared.resolutions[value].second;
                break;
            case 2: s.mode = static_cast<video::WindowMode>(value); break;
            case 3: s.renderScale = kScales[value]; break;
            case 4: s.antiAliasing = kSamples[value]; break;
            case 5: s.textureSmoothing = kSmoothing[value]; break;
            case 6: s.textureUpscale.factor = static_cast<uint8_t>(value == 2 ? 4 : value == 1 ? 2 : 1); break;
            case 7:
            {
                const std::vector<int> rates = frameRates(s);
                if (value >= 0 && value < static_cast<int>(rates.size()))
                    s.frameRate = rates[value];
                break;
            }
            default: return;
            }
            video::post(s, true); // applied at the window's next frame and saved to video.ini
        }
#else
        std::vector<Choice> videoRows() { return {}; }
        void setVideo(int, int) {}
#endif

        constexpr cheats::Cheat kCheats[] = {cheats::Cheat::InfiniteHealth, cheats::Cheat::InfiniteFuel,
                                             cheats::Cheat::InfiniteBoost,  cheats::Cheat::InfiniteMoney,
                                             cheats::Cheat::NeverHungry,    cheats::Cheat::OneHitKills};
        constexpr const char *kCheatNames[] = {"Infinite HP",    "Infinite Fuel", "Infinite Boost",
                                               "Infinite Money", "Never Hungry",  "One-Hit Kills"};

        std::vector<Choice> cheatRows()
        {
            std::vector<Choice> out;
            for (size_t k = 0; k < std::size(kCheats); ++k)
                out.push_back({kCheatNames[k], {"Off", "On"}, cheats::enabled(kCheats[k]) ? 1 : 0});
            return out;
        }

        std::vector<Choice> controlRows()
        {
            const auto on = [](options::Option o) { return options::get(o) ? 1 : 0; };
            return {{"Trotmobile", {"Two Sticks", "Left Stick"}, on(options::kSimpleSteering)},
                    {"Camera Left / Right", {"Normal", "Swapped"}, on(options::kCameraSide)},
                    {"Camera Up / Down", {"Normal", "Swapped"}, on(options::kCameraHeight)}};
        }
        constexpr options::Option kControls[] = {options::kSimpleSteering, options::kCameraSide, options::kCameraHeight};

        // The music's volume by tenths (a value set between two in F2 shows as the nearest).
        std::vector<Choice> soundRows()
        {
            Choice volume{"Music Volume", {"Off"}, (options::get(options::kMusicVolume) + 5) / 10};
            for (int tenth = 1; tenth <= 10; ++tenth)
                volume.values.push_back(std::to_string(tenth * 10) + "%");
            return {volume};
        }

        // A page's rows, "Back." last (Quit Game's: No, Yes).
        std::vector<Choice> pageRows(Mode mode)
        {
            std::vector<Choice> out;
            if (mode == Mode::Quit)
                return {{"No", {}, 0}, {"Yes", {}, 0}};
            out = mode == Mode::Video ? videoRows() : mode == Mode::Controls ? controlRows()
                  : mode == Mode::Sound ? soundRows() : cheatRows();
            out.push_back({"Back.", {}, 0});
            return out;
        }

        const char *pageTitle(Mode mode)
        {
            return mode == Mode::Video      ? "Video Settings"
                   : mode == Mode::Controls ? "Controls"
                   : mode == Mode::Sound    ? "Sound"
                   : mode == Mode::Cheats   ? "Cheats"
                                            : "Quit the game?";
        }

        void select(Mode mode, int row)
        {
            g.mode = mode;
            g.row = row;
            g.pulse = 0;
        }

        // Back to the port's rows, on the row the page came from.
        void leavePage()
        {
            select(Mode::Rows, g.topRow);
            trace("back to the rows");
        }

        // A newly pressed button while the port has the cursor.
        void press(uint16_t pressed, uint16_t held)
        {
            if (g.mode == Mode::Rows)
            {
                const std::vector<std::string> rows = topRows();
                if (pressed & kPadUp)
                {
                    if (g.row == 0)
                    {
                        g.mode = Mode::Game;
                        g.kept = held;
                        trace("the pad back to the game");
                    }
                    else
                        select(Mode::Rows, g.row - 1);
                }
                else if ((pressed & kPadDown) && g.row + 1 < static_cast<int>(rows.size()))
                    select(Mode::Rows, g.row + 1);
                else if (pressed & (kPadCircle | kPadTriangle))
                {
                    g.mode = Mode::Game;
                    g.kept = held;
                    trace("the pad back to the game");
                }
                else if (pressed & kPadCross)
                {
                    const std::string &row = rows[static_cast<size_t>(g.row)];
                    g.topRow = g.row;
                    select(row == "Video Settings." ? Mode::Video
                           : row == "Controls."     ? Mode::Controls
                           : row == "Sound."        ? Mode::Sound
                           : row == "Cheats."       ? Mode::Cheats
                                                    : Mode::Quit,
                           0);
                    trace(row.c_str());
                }
                return;
            }
            std::vector<Choice> rows = pageRows(g.mode);
            const int count = static_cast<int>(rows.size());
            if (pressed & (kPadCircle | kPadTriangle))
                leavePage();
            else if (pressed & kPadUp)
                select(g.mode, (g.row + count - 1) % count);
            else if (pressed & kPadDown)
                select(g.mode, (g.row + 1) % count);
            else if (pressed & (kPadLeft | kPadRight | kPadCross))
            {
                Choice &c = rows[static_cast<size_t>(g.row)];
                if (g.mode == Mode::Quit)
                {
                    if (!(pressed & kPadCross))
                        return;
                    if (g.row == 1 && g_host.quit)
                    {
                        std::printf("[sbc:menu] Quit Game\n");
                        g_host.quit();
                    }
                    else
                        leavePage();
                    return;
                }
                if (c.values.empty())
                {
                    if (pressed & kPadCross)
                        leavePage(); // Back.
                    return;
                }
                const int n = static_cast<int>(c.values.size());
                int value = (pressed & kPadLeft) ? (c.value + n - 1) % n : (c.value + 1) % n;
                if (g.mode == Mode::Sound && !(pressed & kPadCross)) // a volume stops at its ends
                    value = std::clamp(c.value + ((pressed & kPadLeft) ? -1 : 1), 0, n - 1);
                if (g.mode == Mode::Video)
                    setVideo(g.row, value);
                else if (g.mode == Mode::Controls)
                    options::set(kControls[g.row], value);
                else if (g.mode == Mode::Sound)
                    options::set(options::kMusicVolume, value * 10);
                else
                    cheats::setEnabled(kCheats[g.row], value == 1);
                if (g_traced)
                    std::printf("[sbc:menu] %s: %s\n", c.label.c_str(), c.values[static_cast<size_t>(value)].c_str());
            }
        }

        int32_t readWord(const uint8_t *ram, uint32_t address)
        {
            int32_t v;
            std::memcpy(&v, ram + (address & 0x1FFFFFCu), 4);
            return v;
        }

        // The d-pad, and the left stick past half its way as the d-pad's directions.
        uint16_t buttonsOf(const PadInputState &s)
        {
            uint16_t b = s.buttons;
            if (s.ly < 0x40)
                b |= kPadUp;
            else if (s.ly > 0xC0)
                b |= kPadDown;
            if (s.lx < 0x40)
                b |= kPadLeft;
            else if (s.lx > 0xC0)
                b |= kPadRight;
            return b;
        }

        void idle(PadInputState &s, uint16_t pass)
        {
            s.buttons &= pass;
            s.lx = s.ly = s.rx = s.ry = 0x80;
            for (size_t k = 0; k < s.pressure.size(); ++k)
                if (!(s.buttons & kPadPressureOrder[k]))
                    s.pressure[k] = 0;
        }

        struct Wrapped final : PadInput
        {
            PadInput *inner = nullptr;
            void read(uint32_t frame, int player, PadInputState &out) override
            {
                if (inner)
                    inner->read(frame, player, out);
                else
                    out.connected = player == 0;
                if (player != 0)
                    return;
                std::lock_guard<std::mutex> lock(g_mutex);
                const uint16_t now = buttonsOf(out);
                uint16_t pressed = 0;
                if (frame != g.frame) // once a frame (the game may read the pad more than once)
                {
                    pressed = now & static_cast<uint16_t>(~g.prev);
                    g.prev = now;
                    g.frame = frame;
                }
                g.kept &= now;
                if (!g.pause)
                    g.mode = Mode::Game;
                if (g.mode == Mode::Game)
                {
                    const bool last = g.ram && readWord(g.ram, kPauseCursor) == kResume && readWord(g.ram, kPauseStep) == 0;
                    if (g_traced && (pressed & kPadDown))
                        std::printf("[sbc:menu] Down in the game (frame %u): pause %d, rows %d, cursor %d\n", frame, g.pause ? 1 : 0,
                                    g.gameRows, g.ram ? readWord(g.ram, kPauseCursor) : -1);
                    if (g.pause && last && (pressed & kPadDown) && !(now & (kPadUp | kPadCross)))
                    {
                        select(Mode::Rows, 0);
                        trace("the port's rows");
                    }
                    else
                    {
                        if (g.kept)
                        {
                            out.buttons &= static_cast<uint16_t>(~g.kept);
                            if (g.kept & (kPadUp | kPadDown))
                                out.ly = 0x80;
                            if (g.kept & (kPadLeft | kPadRight))
                                out.lx = 0x80;
                        }
                        return;
                    }
                }
                else if (pressed)
                    press(pressed, now);
                // The port has the cursor: the game reads an idle pad (START still its own from the port's rows).
                idle(out, g.mode == Mode::Rows ? kPadStart : 0);
            }
            void rumble(int player, bool small, uint8_t large) override
            {
                if (inner)
                    inner->rumble(player, small, large);
            }
        } g_pad;

        // The selected row's alpha, as the game pulses its own: 0x80 down to 0x10 and back over 32 frames.
        uint32_t pulseAlpha(uint32_t t)
        {
            const double a = 72.0 + 56.0 * std::cos(6.283185307179586 * static_cast<double>(t % 32u) / 32.0);
            return static_cast<uint32_t>(std::lround(a));
        }
    } // namespace

    void install(Host host)
    {
        g_host = std::move(host);
        g_traced = std::getenv("SBC_MENU_TRACE") != nullptr;
    }

    void installPad(PadState &pad)
    {
        if (pad.input != &g_pad)
            g_pad.inner = pad.input;
        pad.input = &g_pad;
    }

    Look frame(uint8_t *ram, const Pause &pause, std::vector<Line> &lines)
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g.ram = ram;
        g.pause = pause.shown;
        g.gameRows = pause.rows;
        Look look;
        if (!pause.shown)
        {
            g.mode = Mode::Game;
            return look;
        }
        if (g.mode == Mode::Game)
            return look;
        ++g.pulse;
        const uint32_t rgb = pause.rgba & 0x00FFFFFFu;
        const auto colour = [&](bool selected) { return rgb | ((selected ? pulseAlpha(g.pulse) : 0x80u) << 24); };
        if (g.mode == Mode::Rows)
        {
            look.steadyGame = true;
            const std::vector<std::string> rows = topRows();
            for (size_t k = 0; k < rows.size(); ++k)
                lines.push_back({rows[k], pause.x, pause.lastY + pause.pitch * static_cast<float>(k + 1), pause.size,
                                 colour(static_cast<int>(k) == g.row), Align::Left});
            return look;
        }
        // A page of the port's: its title and rows in the game's rows' place.
        look.hideGame = true;
        const std::vector<Choice> rows = pageRows(g.mode);
        const float pitch = pause.pitch, size = pause.size;
        const float height = pitch * 1.5f + pitch * static_cast<float>(rows.size());
        const float top = std::max(24.0f, 224.0f - height * 0.5f);
        lines.push_back({pageTitle(g.mode), 320.0f, top, size * 1.2f, rgb | 0x80000000u, Align::Centre});
        const bool quit = g.mode == Mode::Quit;
        for (size_t k = 0; k < rows.size(); ++k)
        {
            const Choice &c = rows[k];
            const bool selected = static_cast<int>(k) == g.row;
            const float y = top + pitch * 1.5f + pitch * static_cast<float>(k);
            if (quit || c.values.empty())
            {
                lines.push_back({c.label, quit ? 320.0f : 140.0f, y, size, colour(selected), quit ? Align::Centre : Align::Left});
                continue;
            }
            lines.push_back({c.label, 140.0f, y, size, colour(selected), Align::Left});
            const std::string &value = c.values[static_cast<size_t>(c.value)];
            lines.push_back({selected && c.values.size() > 1 ? "< " + value + " >" : value, 420.0f, y, size,
                             colour(selected), Align::Centre});
        }
        return look;
    }
} // namespace sbc::menu
