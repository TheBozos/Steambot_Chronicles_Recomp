// The music's volume (runtime/sbc_music.cpp): options::kMusicVolume, over the game's own volumes and fades.
#pragma once

#include <cstdint>

namespace bozo::native::irx
{
    class CompiledLibraries;
}

namespace sbc::music
{
    // IREMSND's and MODHSYN's three functions that set a volume, answered natively with the option applied (before the
    // modules start).
    void install(bozo::native::irx::CompiledLibraries &sound);
    // Once a frame: which stream plays, and the volumes set again when the option or the stream's kind changed.
    void frame(const uint8_t *ram);
    // A loaded state holds the volumes of the run that saved it: set them again at the next frame.
    void stateLoaded();
}
