// Steambot Chronicles on BozoEngine: the headless runner (sbc-headless) and the window (steambot).
// The headless runner prints what is not native yet: the end reason, unknown device accesses by site, library calls by
// name (SBC_CALL_STATS=1), unanswered calls. Each stop is the next thing to name or answer.
// From Amplitude_Recomp's amp_main.cpp and Onimusha_Recomp's oni_main.cpp (the overlay modules).
#include "bozo/app/frame_pacer.h"
#include "bozo/audio/wav.h"
#include "bozo/ee/dispatcher.h"
#include "bozo/host/free_host.h"
#include "bozo/port.h"
#include "bozo/render/renderer.h"
#include "sbc_cheats.h"
#include "sbc_music.h"
#include "sbc_options.h"
#include "sbc_functions.h"
#include "sbc_port.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <string>
#include <vector>
#ifdef SBC_WITH_WINDOW
#include "bozo/app/app.h"
#include "bozo/app/audio_device.h"
#include "bozo/app/device_pad.h"
#include "bozo/app/video_settings.h"
#include "bozo/app/window.h"
#endif
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <ctime>
#endif

namespace
{
    // The game thread's own time on a processor, in milliseconds.
    double threadCpuMs()
    {
#ifdef _WIN32
        FILETIME made, ended, kernel, user;
        if (!GetThreadTimes(GetCurrentThread(), &made, &ended, &kernel, &user))
            return 0.0;
        const auto ticks = [](const FILETIME &t) { return static_cast<double>((uint64_t(t.dwHighDateTime) << 32) | t.dwLowDateTime); };
        return (ticks(kernel) + ticks(user)) / 1e4;
#else
        timespec t{};
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
        return static_cast<double>(t.tv_sec) * 1e3 + static_cast<double>(t.tv_nsec) / 1e6;
#endif
    }

    // A line in the log for a frame that took the game more than 150 ms (SBC_LONG_FRAME_MS; the wait for its next frame
    // left out): how long, how much of it on the processor and in the disc image, and where the game was. A player's
    // report then says what a pause was. One a second at most, the first 1000 of a run.
    class LongFrames
    {
    public:
        // At a frame's end, before its wait. `fields`: the frame on the game's own clock.
        void ended(uint64_t frame, double fields, const uint8_t *ram)
        {
            const double ms = std::chrono::duration<double, std::milli>(Clock::now() - from_).count();
            static const char *e = std::getenv("SBC_LONG_FRAME_MS");
            static const double least = e ? std::atof(e) : 150.0;
            if (!started_ || ms < least || told_ >= 1000 || (told_ && !e && Clock::now() - toldAt_ < std::chrono::seconds(1)))
                return;
            ++told_;
            toldAt_ = Clock::now();
            uint32_t area, map;
            std::memcpy(&area, ram + 0x57c170, 4);
            std::memcpy(&map, ram + 0x57c178, 4);
            std::fprintf(stderr, "[long frame] %llu: %.0f ms (processor %.0f, disc %.0f; %.0f fields of the game's clock), area %u, map %u\n",
                         static_cast<unsigned long long>(frame), ms, threadCpuMs() - cpu_, files() - files_, fields, area, map);
        }
        // After the wait: the next frame starts.
        void next()
        {
            started_ = true;
            from_ = Clock::now();
            cpu_ = threadCpuMs();
            files_ = files();
        }

    private:
        using Clock = std::chrono::steady_clock;
        static double files() { return bozo::app::FrameWait::totals()[bozo::app::FrameWait::Files]; }
        bool started_ = false;
        int told_ = 0;
        Clock::time_point from_{}, toldAt_{};
        double cpu_ = 0.0, files_ = 0.0;
    };

    // The folder of this executable ("" when unknown).
    std::filesystem::path executableFolder()
    {
#ifdef _WIN32
        std::wstring buffer(32768, L'\0');
        const DWORD n = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (n == 0 || n >= buffer.size())
            return {};
        buffer.resize(n);
        return std::filesystem::path(buffer).parent_path();
#else
        std::error_code ec;
        const std::filesystem::path self = std::filesystem::read_symlink("/proc/self/exe", ec);
        return ec ? std::filesystem::path() : self.parent_path();
#endif
    }

    // A game folder staged by tools/sbc_build.py (the release's launcher builds it on the player's PC) holds what the
    // build's absolute paths name in a developer's tree: the prepared ELF (sbc.elf), the symbol map (sbc_symbols.txt)
    // and the disc image (disc.iso) beside the executable. Each is taken from there when present, so the folder can be
    // moved; --elf, --iso and --symbols still come first. Only a folder the stage step made (it writes sbc_build.json):
    // a developer's build folder is left as it is. (Shinobido_WOTN_Recomp's and Onimusha_Recomp's scheme.)
    void useStagedFolder(bozo::host::FreeOptions &options)
    {
        const std::filesystem::path here = executableFolder();
        std::error_code ec;
        if (here.empty() || !std::filesystem::exists(here / "sbc_build.json", ec))
            return;
        if (std::filesystem::exists(here / "sbc.elf", ec))
            options.elf = (here / "sbc.elf").string();
        if (std::filesystem::exists(here / "disc.iso", ec))
            options.iso = (here / "disc.iso").string();
        if (std::filesystem::exists(here / "sbc_symbols.txt", ec))
            options.symbolMap = (here / "sbc_symbols.txt").string();
    }
} // namespace

int main(int argc, char **argv)
{
    bozo::host::FreeOptions options;
    options.framePeriodCycles = 294912000 / 60; // NTSC (VMODE = NTSC in SYSTEM.CNF)
    bool window = false;
    bool mute = false; // --mute: no sound through the speakers (hidden runs, tests, captures)
#ifdef SBC_WITH_WINDOW
    window = true;
    bozo::app::setIdentity({"Steambot Chronicles", "Steambot_Chronicles_Recomp", "steambot-recomp", "SLUS_213.44"});
    // As Amplitude_Recomp's window does: everything printed also goes to <user folder>/logs (the last 3 runs kept;
    // PS2X_LOG_FILE), and a crash writes <user folder>/crashes/crash-<time>.txt (the stack, the last log lines) and
    // names it in a message box: a bug report's only record when the game runs without a console.
    bozo::app::startLogging();
    std::atexit([] { bozo::app::flushLog(); });
    bozo::app::installCrashHandler();
    bozo::app::WindowOptions windowOptions;
    windowOptions.title = "Steambot Chronicles - BozoEngine";
    windowOptions.width = 960;
    windowOptions.height = 720;
    // SBC_CAPTURE_FRAMES=<item>[,<item>...], each <frame> or <first>:<last>:<step>: the window's picture at those game
    // frames, as frame_<n>.png in PS2X_CAPTURE_WINDOW_DIR.
    if (const char *e = std::getenv("SBC_CAPTURE_FRAMES"))
        for (const char *p = e; p && *p;)
        {
            unsigned long long first, last, step;
            if (std::sscanf(p, "%llu:%llu:%llu", &first, &last, &step) == 3 && step > 0)
                for (unsigned long long f = first; f <= last; f += step)
                    windowOptions.captureFrames.push_back(f);
            else if (std::sscanf(p, "%llu", &first) == 1)
                windowOptions.captureFrames.push_back(first);
            p = std::strchr(p, ',');
            if (p)
                ++p;
        }
#endif
    options.elf = SBC_DEFAULT_ELF;
    options.iso = SBC_DEFAULT_ISO;
    // SLUS_213.44 is stripped: the symbol map (recomp/sbc_symbols.txt) names the functions the engine answers.
    options.symbolMap = SBC_SYMBOL_MAP;
    useStagedFolder(options); // (a release's game folder: sbc.elf, disc.iso and sbc_symbols.txt beside it)
    // The boot waits for the IOP modules' RPC servers before any frame ends: they advance while it waits.
    options.advanceLibrariesWhileStalled = true;
    options.frames = window ? 0 : 600;
    options.printGameOutput = true;
    std::string wav, dumpRam;
    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (a == "--frames" && i + 1 < argc)
            options.frames = std::stoul(argv[++i]);
        else if (a == "--pad-script" && i + 1 < argc)
            options.padScript = argv[++i];
        else if (a == "--card-dir" && i + 1 < argc)
            options.cardDir = argv[++i];
        else if (a == "--out" && i + 1 < argc)
            options.out = argv[++i];
        else if (a == "--elf" && i + 1 < argc)
            options.elf = argv[++i];
        else if (a == "--iso" && i + 1 < argc)
            options.iso = argv[++i];
        else if (a == "--symbols" && i + 1 < argc)
            options.symbolMap = argv[++i];
        else if (a == "--wav" && i + 1 < argc)
            wav = argv[++i];
        else if (a == "--headless")
            window = false;
        else if (a == "--profile-io")
            options.profileIo = true;
        else if (a == "--mute")
            mute = true;
        else if (a == "--quiet")
            options.printGameOutput = false;
        else if (a == "--dump-ram" && i + 1 < argc)
            dumpRam = argv[++i];
        else if (a == "--load-state" && i + 1 < argc)
            options.loadState = argv[++i];
        else if (a == "--save-state" && i + 1 < argc)
            options.saveState = argv[++i];
        else if (a == "--save-state-at" && i + 1 < argc)
            options.saveStateFrame = std::stoul(argv[++i]);
#ifdef SBC_WITH_WINDOW
        else if (a == "--no-vsync")
            windowOptions.vsync = false;
        else if (a == "--fullscreen")
            windowOptions.fullscreen = true;
        else if (a == "--hidden") // no visible window: it presents offscreen (screenshots and captures still work)
            windowOptions.hidden = true;
#endif
        else
        {
            std::fprintf(stderr, "Usage: steambot [--frames N] [--headless] [--elf FILE] [--iso FILE] [--symbols FILE]\n"
                                 "                [--card-dir DIR] [--pad-script FILE] [--wav FILE] [--out FILE]\n"
                                 "                [--profile-io] [--quiet] [--mute]\n"
                                 "                [--dump-ram FILE] [--load-state FILE] [--save-state FILE --save-state-at N]\n"
                                 "                [--fullscreen] [--no-vsync] [--hidden]\n");
            return a == "--help" ? 0 : 2;
        }
    }
    bool played = false; // a game played (a window shown, no pad script), not a test
#ifdef SBC_WITH_WINDOW
    // An unattended run (a hidden window, a pad script) writes a crash's report without the message box, which would
    // wait for a click nobody gives.
    if ((windowOptions.hidden || !options.padScript.empty()) && !std::getenv("PS2X_NO_DIALOGS"))
    {
#ifdef _WIN32
        _putenv_s("PS2X_NO_DIALOGS", "1");
#else
        setenv("PS2X_NO_DIALOGS", "1", 1);
#endif
    }
    // The memory cards of a played game live in the user folder (%APPDATA%\Steambot_Chronicles_Recomp: mc0, mc1, or
    // PS2X_USER_DIR), so a save outlives the session without --card-dir. Headless and scripted runs (a pad script, a
    // hidden window's captures) keep fresh cards in memory unless given --card-dir, so a test never touches the
    // player's saves; SBC_MEMORY_CARDS=1 keeps them in memory for a played game too (Shinobido_WOTN_Recomp's rule).
    played = window && !windowOptions.hidden && options.padScript.empty();
    if (played && options.cardDir.empty() && !std::getenv("SBC_MEMORY_CARDS") && !bozo::app::userDirectory().empty())
    {
        options.cardDir = bozo::app::userDirectory().string();
        std::printf("[sbc] memory cards in %s\n", options.cardDir.c_str());
    }
#endif
    options.realTime = window;
    // The sound is made on the game's clock: that clock keeps the PC's time where the game runs below its rate (a slow
    // PC, a load). Without it each such moment left the sound card short by as much, until it ran dry: cuts, most of all
    // on slow PCs. SBC_NO_HOST_CLOCK=1: as before.
    options.hostTimeClock = window && !std::getenv("SBC_NO_HOST_CLOCK");
    // The GS's colour arithmetic (Renderer::setGsArithmetic): texel x colour / 128 truncated, as the GS computes it, and
    // the image passes' results stored as truncated bytes. M_24_01's light beam (eight faint additive layers, a texel of
    // 48 under a colour of 8 is 3 on the GS): 1.6 levels darker with it, closer to PCSX2, and every map of the sweep a
    // level closer (docs/RECOMP_NOTES.md). And the additive blend (ALPHA 0x48) a layer at a time in bytes
    // (Renderer::setGsAdditiveArithmetic: floor(Cs x As / 128)): Cs 3 x As 38 adds nothing, as on the GS, where the
    // GPU's blender rounded it up a level; the beam's eight layers then match PCSX2's. SBC_GS_ARITHMETIC=0: both exact.
    {
        const char *e = std::getenv("SBC_GS_ARITHMETIC");
        const bool gs = !(e && *e == '0');
        bozo::render::Renderer::instance().setGsArithmetic(gs);
        bozo::render::Renderer::instance().setGsAdditiveArithmetic(gs);
    }
    options.gameTag = "SLUS-21344"; // a save state loads only into Steambot Chronicles
    bozo::host::FreeHost host(options);
    bozo::ee::Dispatcher d(host);
    sbc::setLibraries(&host.libraries());
    // libmpeg: the SDK's own layout, not Twisted Metal: Black's fixed addresses (the engine's default reference layout).
    // The player (0x2711b0 reads with sceCdStRead and demuxes, 0x273390 decodes) is Sony's sample, as Shinobido's: each
    // stream packet's callback runs inside the demux (its locks around the IPU input ring), pictures as decoded.
    // Its callbacks take the IPU input ring's lock: they run on the calling thread, as the SDK makes them
    // (callbacksOnCaller), and its Nodata callback is the SDK's (it returns 1 while there is input).
    // The console's clock (sceCdReadClock, kept at 0x5617a0; it seeds the game's randomness, M_24_01's corridor among
    // what it picks): the PC's in a played game, as a PS2's real-time clock is; tests keep the engine's fixed
    // 2001-06-18 12:00:00, so scripted runs and PCSX2 comparisons stay the same. SBC_CLOCK=host / fixed overrides.
    {
        const char *clock = std::getenv("SBC_CLOCK");
        host.libraries().cd.hostClock = clock ? std::string(clock) == "host" : played;
    }
    host.libraries().mpegOptions = {.referenceLayout = false, .paced = false, .sdkNodata = true, .picturesAhead = 32,
                                    .sdkDemux = true, .callbacksOnCaller = true};
    d.setFunctions(sbc_function_table, sbc_function_count, sbc_resume_table, sbc_resume_count);
    bozo::port::Registry registry;
    sbc::installAudio(host.libraries(), registry);
    sbc::installState(*host.stateSections());
    sbc::install(d.runtime(), registry);
    std::string error;
    if (!host.setUp(d, sbc_external_table, sbc_external_count, &registry, error))
    {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 2;
    }
    const size_t modules = sbc::registerModules(d.runtime());
    std::printf("[sbc] %zu overlay modules registered\n", modules);

    bozo::app::FramePacer pacer;
    pacer.setPaced(window && !std::getenv("SBC_UNPACED"));
    // The game's frame waits for two fields (its vblank handler's target): 30 frames a second on the console, its logic a
    // step per frame. Held to 60 a second the port played twice as fast. The cap follows the fields the frame took on
    // the PS2's clock (60 / n): two in play, one in a movie (no kick: a frame each field, held to 30 a second the
    // movie and its sound ran at half speed and the sound queue ran dry, issue #137), three in a frame that ran late.
    // Real time then keeps the PS2's, and the sound made on its clock fills the device at its rate. PS2X_FRAME_CAP,
    // when set, is kept as the player's choice.
    const bool capChosen = std::getenv("PS2X_FRAME_CAP") && *std::getenv("PS2X_FRAME_CAP");
    constexpr double kCyclesPerField = 294912000.0 * 1001.0 / 60000.0; // the EE clock over NTSC's 59.94 fields
    uint64_t lastFrameCycles = 0, lastPaid = 0;
    double chargedBefore = 0.0;
    uint32_t usualFields = 2;
    LongFrames longFrames;
    // SBC_THREADS_AT=<frame>: every thread's state and pc at that frame (where a loop spins).
    const uint64_t threadsAt = std::getenv("SBC_THREADS_AT") ? std::strtoull(std::getenv("SBC_THREADS_AT"), nullptr, 0) : 0;
    host.onFrame = [&](uint64_t f, const R5900Context *ctx)
    {
        sbc::music::frame(d.runtime().memory.ram());
        if (threadsAt && f == threadsAt)
            for (const auto &[id, t] : d.kernel().threads())
                std::printf("[sbc:threads] %d state=%u wait=%u object=%u entry=%x pc=%x %s\n", id, unsigned(t->state),
                            t->waitReason, t->waitObject, t->entry, t->frames.empty() ? 0 : t->frames.front()->ctx.pc,
                            host.functionAt(t->frames.empty() ? 0 : t->frames.front()->ctx.pc).c_str());
        // SBC_WATCH=<address>[,<address>...]: a word of RAM printed at each frame end where it changed.
        if (static const char *watch = std::getenv("SBC_WATCH"); watch)
        {
            static std::vector<std::pair<uint32_t, uint32_t>> words;
            if (words.empty())
                for (const char *p = watch; p && *p;)
                {
                    words.emplace_back(static_cast<uint32_t>(std::strtoul(p, nullptr, 16)), 0xDEADBEEFu);
                    p = std::strchr(p, ',');
                    if (p)
                        ++p;
                }
            for (auto &[address, last] : words)
            {
                uint32_t v;
                std::memcpy(&v, d.runtime().memory.ram() + (address & 0x1FFFFFFu), 4);
                if (v != last)
                    std::printf("[sbc:watch] frame %llu: %08x = %08x (was %08x)\n", (unsigned long long)f, address, v, last);
                last = v;
            }
        }
        sbc::cheats::apply(d.runtime().memory.ram(), f); // the frame boundary: the game thread
        {
            const uint64_t cycles = d.now(), paid = host.hostTimePaid();
            const double all = cycles > lastFrameCycles ? (cycles - lastFrameCycles) / kCyclesPerField : 1.0;
            const double charged = (paid - lastPaid) / kCyclesPerField, own = std::max(0.0, all - charged);
            longFrames.ended(f, own, d.runtime().memory.ram());
            // The fields the game waited for. What the frame end before charged for a slow PC (hostTimeClock) counts
            // in its wait; what this one charged doesn't. Around a charge a frame counts as many fields as the last one
            // without (usualFields) at most: the time is made up, not waited for again.
            uint32_t fields = static_cast<uint32_t>(std::clamp(std::lround(own + chargedBefore), 1l, 4l));
            if (charged > 0.0 || chargedBefore > 0.0)
                fields = std::min(fields, usualFields);
            else
                usualFields = fields;
            chargedBefore = charged;
            lastFrameCycles = cycles;
            lastPaid = paid;
            if (!capChosen)
                pacer.setCap(60u / fields);
        }
        pacer.frameEnd();
        longFrames.next();
        if (f % 60 == 0)
            std::printf("[sbc] frame=%llu kick=%llu pc=%x cycles=%llu\n", (unsigned long long)f,
                        (unsigned long long)sbc::render::frames(), ctx->pc, (unsigned long long)d.now());
    };
    bozo::audio::WavWriter recording;
    if (!wav.empty() && !recording.open(wav))
    {
        std::fprintf(stderr, "cannot open WAV %s\n", wav.c_str());
        return 2;
    }
#ifdef SBC_WITH_WINDOW
    sbc::options::registerMenu();
    sbc::cheats::registerMenu();
    if (played || std::getenv("PS2X_USER_DIR")) // the player's own options, kept (a test gives its own folder)
        sbc::options::useFile();
    bozo::app::DevicePad devices;
    // SBC_AUDIO_STATS=1: the sound device's queue, underruns and drops every 2 s on stderr.
    bozo::app::AudioOptions audioOptions;
    audioOptions.stats = std::getenv("SBC_AUDIO_STATS") != nullptr;
    bozo::app::AudioDevice audio(audioOptions);
    if (window && options.padScript.empty())
        host.libraries().pad.input = &devices;
#endif
    // A walk or a drive (SBC_CHEAT_WALK_AT, SBC_CHEAT_DRIVE_AT): player 1's sticks taken from it while one is under
    // way, the rest of the input (the script's or the devices') as it was.
    struct WalkInput final : bozo::libs::PadInput
    {
        bozo::libs::PadInput *inner = nullptr;
        void read(uint32_t frame, int player, bozo::libs::PadInputState &out) override
        {
            if (inner)
                inner->read(frame, player, out);
            else
                out.connected = player == 0;
            if (player == 0 && sbc::cheats::walkStick(out.lx, out.ly, out.rx, out.ry, out.buttons))
                for (size_t k = 0; k < out.pressure.size(); ++k)
                    if (out.buttons & bozo::libs::kPadPressureOrder[k])
                        out.pressure[k] = 255;
        }
        void rumble(int player, bool small, uint8_t large) override
        {
            if (inner)
                inner->rumble(player, small, large);
        }
    } walkInput;
    if (std::getenv("SBC_CHEAT_WALK_AT") || std::getenv("SBC_CHEAT_DRIVE_AT"))
    {
        walkInput.inner = host.libraries().pad.input;
        host.libraries().pad.input = &walkInput;
    }
    // The port's rows in the game's pause menu (runtime/sbc_menu.cpp): Video Settings, Cheats, Quit Game.
    sbc::menu::Host menuHost;
    menuHost.quit = [&] { host.requestStop(); };
    menuHost.video = window;
    sbc::menu::install(menuHost);
    sbc::menu::installPad(host.libraries().pad);
    host.onAudio = [&](uint64_t, const int16_t *pcm, size_t count)
    {
        if (recording.isOpen())
            recording.write(pcm, count);
#ifdef SBC_WITH_WINDOW
        // SBC_AUDIO_SILENT=1 (tests): silence to the sound device, as much of it as there is sound: the queue's figures
        // on a real device's clock, nothing heard.
        static const bool silent = std::getenv("SBC_AUDIO_SILENT") != nullptr;
        if (silent)
        {
            static std::vector<int16_t> zeros;
            zeros.assign(2u * count, 0);
            pcm = zeros.data();
        }
        if (window && !mute)
            audio.push(pcm, count);
#endif
    };
    auto run = [&]()
    {
#ifdef SBC_WITH_WINDOW
        if (window && !mute)
            audio.open();
#endif
        uint64_t frames = 0;
        try
        {
            frames = host.run();
        }
        catch (const std::exception &e)
        {
            std::fprintf(stderr, "[sbc] native failure: %s\n", e.what());
            return 1;
        }
        if (!dumpRam.empty())
            if (FILE *f = std::fopen(dumpRam.c_str(), "wb"))
            {
                std::fwrite(d.runtime().memory.ram(), 1, 0x2000000u, f);
                std::fclose(f);
            }
        std::printf("[sbc] frames=%llu end=%s\n", (unsigned long long)frames, host.endReason().c_str());
        sbc::probe::report();
        // SBC_THREADS_END=1: every thread at the end, each of its contexts (pc, ra, sp): where a deadlock waits.
        if (std::getenv("SBC_THREADS_END"))
            for (const auto &[id, t] : d.kernel().threads())
            {
                std::printf("[sbc:threads] %d state=%u wait=%u object=%u entry=%x\n", id, unsigned(t->state), t->waitReason,
                            t->waitObject, t->entry);
                for (const auto &f : t->frames)
                    std::printf("[sbc:threads]   pc=%x ra=%x sp=%x (%s)\n", f->ctx.pc, f->ctx.r[31].uw[0], f->ctx.r[29].uw[0],
                                host.functionAt(f->ctx.pc).c_str());
            }
        const auto &stats = host.stats();
        std::printf("[sbc] compatibility: %llu register accesses, %llu unknown; %llu native VU0 calls\n",
                    (unsigned long long)stats.ioAccesses, (unsigned long long)stats.ioUnknown,
                    (unsigned long long)stats.vu0Calls);
        std::printf("[sbc] calls: %llu kernel, %llu library, %llu port overrides\n", (unsigned long long)stats.kernelCalls,
                    (unsigned long long)stats.libraryCalls, (unsigned long long)stats.overrideCalls);
        for (const auto &[name, count] : stats.unanswered)
            std::printf("[sbc:unanswered] %10llu %s\n", (unsigned long long)count, name.c_str());
        if (std::getenv("SBC_CALL_STATS"))
        {
            std::vector<std::pair<uint64_t, std::string>> byName;
            for (const auto &[name, count] : stats.libraryByName)
                byName.emplace_back(count, name);
            std::sort(byName.rbegin(), byName.rend());
            for (const auto &[count, name] : byName)
                std::printf("[sbc:lib] %10llu %s\n", (unsigned long long)count, name.c_str());
        }
        for (const auto &[site, counts] : stats.ioSites)
            std::printf("[sbc:io] pc=%08x address=%08x reads=%llu writes=%llu %s\n", site.first, site.second,
                        (unsigned long long)counts[0], (unsigned long long)counts[1], host.functionAt(site.first).c_str());
        return host.endReason().rfind("FAULT:", 0) == 0 ? 1 : 0;
    };
    int result;
#ifdef SBC_WITH_WINDOW
    if (window)
    {
        // A hidden window (a scripted run, captures) reads and writes no player's file: a test's own one in build/.
        if (windowOptions.hidden && !std::getenv("PS2X_VIDEO_CONFIG"))
        {
            const std::string none = (std::filesystem::current_path() / "build" / "sbc_test_video.ini").string();
#ifdef _WIN32
            _putenv_s("PS2X_VIDEO_CONFIG", none.c_str());
#else
            setenv("PS2X_VIDEO_CONFIG", none.c_str(), 1);
#endif
        }
        bozo::app::video::offerWidescreen(true); // the Video tab's Widescreen (runtime/sbc_wide.cpp)
        bozo::app::video::loadAtStartup(windowOptions.width, windowOptions.height);
        sbc::wide::setSource([] { return bozo::app::video::shared().applied.widescreen; },
                             [](bool wide) { bozo::app::setPictureAspect(wide ? 16.0f / 9.0f : 0.0f); });
        windowOptions.videoSettings = true;
        bozo::app::Game game;
        game.run = run;
        game.stop = [&] { host.requestStop(); };
        game.framesEnded = [&] { return host.framesEnded(); };
        game.saveState = [&](int slot) { host.requestSave(bozo::app::stateSlotPath(slot)); };
        game.loadState = [&](int slot) { host.requestLoad(bozo::app::stateSlotPath(slot)); };
        host.onStateMessage = [](bool, const std::string &message)
        {
            std::fprintf(stderr, "[state] %s\n", message.c_str());
            bozo::app::notify(message);
        };
        result = bozo::app::runWindow(windowOptions, game, &devices);
    }
    else
#endif
        result = run();
    recording.close();
    return result;
}
