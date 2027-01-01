// The port's own options and their file (sbc_options.h).
#include "sbc_options.h"

#ifdef SBC_WITH_WINDOW
#include "bozo/app/app.h"
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

namespace sbc::options
{
    namespace
    {
        struct Entry
        {
            const char *key;
            const char *environment;
            int least, most, usual;
        };
        constexpr std::array<Entry, kCount> kEntries = {{
            {"simple_steering", "SBC_SIMPLE_STEERING", 0, 1, 0},
            {"camera_invert_x", "SBC_CAMERA_INVERT_X", 0, 1, 0},
            {"camera_invert_y", "SBC_CAMERA_INVERT_Y", 0, 1, 0},
            {"music_volume", "SBC_MUSIC_VOLUME", 0, 100, 100},
        }};

        struct Values
        {
            std::array<std::atomic<int>, kCount> used; // what the game runs with
            std::array<int, kCount> kept{};            // what the file holds (an environment's value is not written to it)
            Values()
            {
                for (size_t k = 0; k < kCount; ++k)
                {
                    const Entry &e = kEntries[k];
                    kept[k] = e.usual;
                    const char *given = std::getenv(e.environment);
                    used[k] = given && *given ? std::clamp(std::atoi(given), e.least, e.most) : e.usual;
                }
            }
        };
        Values &values()
        {
            static Values v;
            return v;
        }

        std::mutex g_mutex;
        std::filesystem::path g_file; // empty: nothing kept
    } // namespace

    int get(Option option) { return values().used[option].load(std::memory_order_relaxed); }

    void set(Option option, int value)
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        Values &v = values();
        value = std::clamp(value, kEntries[option].least, kEntries[option].most);
        v.used[option] = value;
        if (v.kept[option] == value)
            return;
        v.kept[option] = value;
        if (g_file.empty())
            return;
        std::ofstream out(g_file, std::ios::trunc);
        out << "# Steambot Chronicles' own options (the pause menu, or the Game tab in F2)\n";
        for (size_t k = 0; k < kCount; ++k)
            out << kEntries[k].key << "=" << v.kept[k] << "\n";
        if (!out.flush())
            std::fprintf(stderr, "[sbc] cannot write %s\n", g_file.string().c_str());
    }

    void useFile()
    {
#ifdef SBC_WITH_WINDOW
        const std::filesystem::path &dir = bozo::app::userDirectory();
        if (dir.empty())
            return;
        std::lock_guard<std::mutex> lock(g_mutex);
        g_file = dir / "steambot.ini";
        std::ifstream in(g_file);
        for (std::string line; std::getline(in, line);)
            for (size_t k = 0; k < kCount; ++k)
            {
                const Entry &e = kEntries[k];
                const std::string key = std::string(e.key) + "=";
                if (line.rfind(key, 0) != 0 || line.size() == key.size())
                    continue;
                values().kept[k] = std::clamp(std::atoi(line.c_str() + key.size()), e.least, e.most);
                const char *given = std::getenv(e.environment);
                if (!given || !*given)
                    values().used[k] = values().kept[k];
            }
#endif
    }
} // namespace sbc::options
