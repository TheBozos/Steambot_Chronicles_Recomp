// The music's volume alone. The game has no such setting (its options: mono / stereo, vibration), but it keeps its music
// apart from the other sounds all the way down:
// - Sequenced music (most of it: M01 to M91, the songs played on stage): MIDI sequencers 0 and 1, which play on
//   MODHSYN's input ports 0 and 1. The effects and the sounds around the player are on the other ports: the game's own
//   fade of every effect (0x12bed0) goes over ports 1 to 15, its music's fade over port 0. IREMSND keeps a volume for each
//   port (0x72a40, 64 bytes a port: +8 now, +0x10 the target, +0x18 the step a tick, +0x20 the port's scale) and gives
//   MODHSYN their product (0x6d1e8, sceHSyn_VolumeChange 0x4f078).
// - Streamed files (STR.DAT, VOICE\...), one at a time on the SPU2's core 0 block input: the songs with vocals and the
//   radio's, and every voice line too. The stream that plays is an id at 0x63599c (-1: none), whose entry in the table at
//   0x3da050 has its type (8 a song in stereo, 9 one channel) and its file's name. IREMSND sets the input's volume (BVOL)
//   at 0x6c844 (left) and 0x6c89c (right) from the same kind of record (0x72740, three a core: the master's, the
//   input's, the effects').
// The option multiplies what those functions set, after the game's fades, so that the game's own records stay its own.
#include "sbc_music.h"
#include "sbc_options.h"
#include "sbc_port.h"

#include "bozo/native/compiled_libraries.h"

#include <cstdio>
#include <cstring>
#include <string_view>

namespace sbc::music
{
    namespace
    {
        using bozo::native::irx::Env;

        // IREMSND (base 0x6c100) and MODHSYN, at the addresses tools/sbc_bozo_audio.py gives them.
        constexpr uint32_t kSynthVolume = 0x4f078u, kSynthContext = 0x72f50u; // sceHSyn_VolumeChange, IREMSND's context
        constexpr uint32_t kSetLeft = 0x6c844u, kSetRight = 0x6c89cu, kSetParam = 0x6c338u;
        constexpr uint32_t kSequencers = 0x70a0cu, kSequencerContext = 0x8f528u, kSequencerTick = 0x6c46cu; // each tick
        constexpr uint32_t kParamLeft = 0x72650u, kParamRight = 0x72660u, kParamRange = 0x72670u; // tables by kind
        constexpr uint32_t kPortRecords = 0x72a40u, kCoreRecords = 0x72740u;
        constexpr uint32_t kInput = 1u;      // the kind of record: 0 MVOL, 1 BVOL, 2 EVOL
        constexpr uint32_t kMusicPorts = 2u; // ports 0 and 1

        // The game's (EE). From 1232 on the table's entries are in the scene's overlay, its own voice lines (Sn_...).
        constexpr uint32_t kStream = 0x63599cu, kStreamTable = 0x3da050u, kStreams = 5000u;

        bozo::native::irx::CompiledLibraries *g_sound = nullptr;
        const uint8_t *g_iop = nullptr; // the modules' memory, from their first tick on
        bool g_songPlays = false;       // the stream on core 0 is music
        int g_setVolume = -1;           // the option and the kind the volumes were last set with (-1: none yet)
        bool g_setSong = false;

        int percent() { return options::get(options::kMusicVolume); }
        uint32_t scaled(uint32_t volume) { return volume * static_cast<uint32_t>(percent()) / 100u; }

        void done(Env &e, uint32_t result)
        {
            e.cpu.gpr[2] = result;
            e.cpu.pc = e.cpu.gpr[31];
        }

        // sceHSyn_VolumeChange(context, port, volume): the port's volume, in its input buffer's record.
        void synthVolume(Env &e)
        {
            const uint32_t context = e.cpu.gpr[4], port = e.cpu.gpr[5];
            uint32_t volume = e.cpu.gpr[6] & 0xFFFFu;
            e.tick(30);
            if (context == 0)
                return done(e, ~0u);
            const uint32_t group = e.r32(context + 4), index = port * 2 + 1;
            if (index >= e.r32(group))
                return done(e, ~0u);
            if (SBC_ENV("SBC_TRACE_MUSIC"))
                std::printf("[sbc:music] %llu port %u volume %u%s\n", static_cast<unsigned long long>(render::frames()), port,
                            volume, context == kSynthContext && port < kMusicPorts ? " (music)" : "");
            if (context == kSynthContext && port < kMusicPorts)
                volume = scaled(volume);
            e.w16(e.r32(e.r32(group + 4) + index * 8 + 4) + 0x14, static_cast<uint16_t>(volume));
            done(e, 0);
        }

        // (core, kind, record): the record's volume now x its scale, to the SPU2's parameter (a tail call of sceSdSetParam).
        void coreVolume(Env &e, uint32_t now, uint32_t scale, uint32_t parameters)
        {
            auto &r = e.cpu.gpr;
            const uint32_t core = r[4], kind = r[5], record = r[6];
            const int32_t range = static_cast<int32_t>(e.r32(kParamRange + kind * 4));
            const int32_t product = (static_cast<int32_t>(e.r32(record + now)) >> 12) * static_cast<int32_t>(e.r32(record + scale));
            uint32_t volume = static_cast<uint32_t>(product / range) & 0xFFFFu;
            if (SBC_ENV("SBC_TRACE_MUSIC") && kind == kInput)
                std::printf("[sbc:music] %llu core %u input volume %04x%s\n", static_cast<unsigned long long>(render::frames()),
                            core, volume, core == 0 && g_songPlays ? " (music)" : "");
            if (core == 0 && kind == kInput && g_songPlays)
                volume = scaled(volume);
            r[4] = (core | e.r32(parameters + kind * 4)) & 0xFFFFu;
            r[5] = volume;
            e.tick(20);
            e.cpu.pc = kSetParam;
        }

        uint32_t word(const uint8_t *memory, uint32_t address)
        {
            uint32_t v;
            std::memcpy(&v, memory + (address & 0x1FFFFFCu), 4);
            return v;
        }

        // The songs' files: all of type 8, and among the one-channel ones the songs for the radio (BT_02_RD ...), the lines
        // sung on stage (one file a phrase, the song's name first) and the opening's strings.
        bool isMusic(const uint8_t *ram, int32_t stream)
        {
            if (stream < 0 || static_cast<uint32_t>(stream) >= kStreams)
                return false;
            const uint32_t entry = word(ram, kStreamTable + static_cast<uint32_t>(stream) * 4);
            const int type = ram[entry & 0x1FFFFFFu];
            if (type != 9)
                return type == 8;
            const char *text = reinterpret_cast<const char *>(ram + (word(ram, entry + 8) & 0x1FFFFFFu));
            std::string_view name(text, strnlen(text, 64));
            if (const size_t folder = name.find_last_of('\\'); folder != name.npos)
                name.remove_prefix(folder + 1);
            for (const std::string_view song :
                 {"BT_", "InYourVoice_Radio", "LP_Openning", "Vo-", "IYV_", "IMP_", "REV_", "BRC_", "LST_", "CRY_"})
                if (name.starts_with(song))
                    return true;
            return false;
        }

        // A record at rest set again at IREMSND's next tick: a step of 1 from its target ends there at once. One that
        // fades is set at each tick anyway.
        void setAgain(uint32_t record, uint32_t now, uint32_t target, uint32_t step)
        {
            const uint8_t one[4] = {1, 0, 0, 0};
            if (word(g_iop, record + step) == 0 && word(g_iop, record + now) == word(g_iop, record + target))
                g_sound->writeBuffer(record + step, one, sizeof one);
        }
    } // namespace

    void install(bozo::native::irx::CompiledLibraries &sound)
    {
        g_sound = &sound;
        sound.bindNative(kSynthVolume, synthVolume);
        // IREMSND's tick calls its sequencers' (a tail call of MODMIDI's): where the modules' memory is found.
        sound.bindNative(kSequencers, [](Env &e)
                         {
                             g_iop = e.ramBase();
                             e.cpu.gpr[4] = kSequencerContext;
                             e.tick(3);
                             e.cpu.pc = kSequencerTick;
                         });
        sound.bindNative(kSetLeft, [](Env &e) { coreVolume(e, 0x8, 0x20, kParamLeft); });
        sound.bindNative(kSetRight, [](Env &e) { coreVolume(e, 0xc, 0x24, kParamRight); });
    }

    void frame(const uint8_t *ram)
    {
        const int32_t stream = static_cast<int32_t>(word(ram, kStream));
        static int32_t last = -1;
        if (stream != last)
        {
            last = stream;
            g_songPlays = isMusic(ram, stream);
            if (SBC_ENV("SBC_TRACE_MUSIC"))
                std::printf("[sbc:music] %llu stream %d%s\n", static_cast<unsigned long long>(render::frames()), stream,
                            g_songPlays ? " (music)" : "");
        }
        const int volume = percent();
        if (!g_iop || (volume == g_setVolume && g_songPlays == g_setSong))
            return;
        const bool ports = volume != g_setVolume;
        g_setVolume = volume;
        g_setSong = g_songPlays;
        if (ports)
            for (uint32_t port = 0; port < kMusicPorts; ++port)
                setAgain(kPortRecords + port * 64, 0x8, 0x10, 0x18);
        setAgain(kCoreRecords + kInput * 64, 0x8, 0x10, 0x18);
        setAgain(kCoreRecords + kInput * 64, 0xc, 0x14, 0x1c);
    }

    void stateLoaded() { g_setVolume = -1; }
} // namespace sbc::music
