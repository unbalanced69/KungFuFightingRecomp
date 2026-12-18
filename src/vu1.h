// Kung Fu Fighting's VIF1 stream and VU1 microprograms, run natively (src/vu1.cpp).
//
// KFF draws its menus' text, their textures and all its 3D with VU1 programs it uploads (MPG) and feeds (UNPACK)
// through VIF1; the programs send their GS packets with XGKICK (PATH1). This reads the VIF1 stream the game's DMA
// sends and runs the programs with an interpreter, their packets going to the GS translator (src/gs.cpp).
//
// Adapted from Shinobido_WOTN_Recomp's runtime/shino_vu.h and runtime/shino_vu1.cpp (MIT licence, copyright (c) 2026
// The Bozos (boubou666, Arzaroth) and Shinobido_WOTN_Recomp contributors; see THIRD_PARTY.md): the interpreter and
// the VIF1 reader, without Shinobido's recompiled programs, native 3D and diagnostics.
#pragma once

#include <cstdint>
#include <string>

namespace kff::vu1
{
    // VIF1's data, in stream order: codes and their data (a transfer's bytes; a DMA tag's upper words with TTE).
    void codes(const uint8_t *data, uint32_t bytes);

    // KFF_VU_DUMP=folder: VU1's memories saved once, with the running program, when something odd is drawn.
    void dump(const char *why);

    // KFF_GS_STATS=1: the programs run, their pairs and kicks, the instructions refused.
    std::string statsReport();
}
