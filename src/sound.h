// EA's IOP sound driver (SNDDRV.IRX) on BozoEngine's native IOP host. See sound.cpp.
#pragma once

#include <memory>

namespace bozo::libs
{
    class Libraries;
}

namespace kff
{
    class Sound
    {
    public:
        // Wires the native IOP host into the libraries: module loading, IOP memory and heap, SIF commands both ways,
        // the IOP's clock and mixer. Before the game runs.
        explicit Sound(bozo::libs::Libraries &libraries);
        ~Sound();

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}
