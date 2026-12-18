// EA's IOP sound driver on BozoEngine's native IOP host (BozoEngine docs/native-irx.md).
//
// Kung Fu Fighting's EE side (SNDPLATFORM_init) loads LIBSD, SDRDRV and SNDDRV from the disc, allocates IOP memory,
// registers a SIF command handler (SNDDRV_iopinterrupt) and talks to SNDDRV with SIF commands, sending the PCM it mixes
// itself (MIX_audioslice) with sceSifSetDma. Here:
//  - SNDDRV.IRX is the disc's module translated at build time (kffSnddrvImage, CMakeLists.txt), started when the game
//    loads it; LIBSD is BozoEngine's native libsd (the driver's libsd imports reach it); SDRDRV (the sound remote
//    the EE side never calls) and the pad modules (answered on the EE side) are accepted without running anything.
//  - EE -> IOP: sceSifSetDma and sceSifSendCmd's extra data go to IOP memory, its commands to the driver's handlers.
//  - IOP -> EE: the driver's commands reach the game's handlers (BozoEngine's default receiver).
#include "sound.h"

#include "bozo/ee/dispatcher.h"
#include "bozo/libs/libraries.h"
#include "bozo/native/compiled_libraries.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <string>

bozo::native::irx::Image kffSnddrvImage();

namespace kff
{
    namespace
    {
        constexpr uint32_t kHeapStart = KFF_SNDDRV_BASE + 0x10000u; // above SNDDRV's 0xdd00 bytes

        std::string upper(std::string s)
        {
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            return s;
        }
    }

    struct Sound::Impl
    {
        bozo::libs::Libraries &libraries;
        bozo::native::irx::CompiledLibraries iop;
        std::string driverName;
        int32_t moduleIds = 0;

        explicit Impl(bozo::libs::Libraries &l) : libraries(l), iop(l, kHeapStart)
        {
            bozo::native::irx::Image image = kffSnddrvImage();
            driverName = image.name;
            iop.addImage(std::move(image));
            // SNDDRV starts a libsd transfer (sceSdVoiceTrans) and polls its completion flag between
            // CpuSuspendIntr/CpuResumeIntr: the transfer's completion callback has to arrive as those imports return.
            iop.useReadyAudioCompletionsAfterImports();

            auto &sif = l.sif;
            sif.moduleLoader = [this](const std::string &path) -> int32_t {
                const std::string name = upper(path);
                if (name.find("SNDDRV.IRX") != std::string::npos)
                {
                    const int32_t result = iop.startImage(driverName);
                    std::fprintf(stderr, "[kff:sound] SNDDRV.IRX started natively (%d)\n", result);
                    if (result < 0)
                        return result;
                }
                return ++moduleIds;
            };
            sif.resetProvider = [this] {
                iop.reset();
                moduleIds = 0;
            };
            sif.transfer = [this](uint32_t address, const uint8_t *data, uint32_t bytes) {
                iop.writeBuffer(address, data, bytes);
                // The game's answer to the driver's request: the IOP goes on at once (setAwaitEeAnswers), up to the EE's
                // clock, not at the next sync.
                if (auto *d = libraries.dispatcher())
                    iop.advanceTo(d->now());
            };
            sif.allocateBuffer = [this](uint32_t bytes) { return iop.allocateBuffer(bytes); };
            sif.freeBuffer = [this](uint32_t address) { return iop.freeBuffer(address); };
            sif.sendCommand = [this](uint32_t command, std::span<const uint8_t> packet) {
                return iop.submitCommand(command & 0x7FFFFFFFu, packet);
            };
            l.audioProvider = [this](uint64_t eeCycle) { return iop.advanceTo(eeCycle); };
            // SNDDRV plays its PCM from a 1024-sample ring, asking the game for each next 512 samples (10.7 ms) as it
            // starts a half, and the game sends them (sceSifSetDma) from the thread the request wakes: the IOP waits for
            // that answer, at most 4 ms of the EE's time (KFF_IOP_AWAIT_US; 0: off), so no half is played unrefilled.
            const char *await = std::getenv("KFF_IOP_AWAIT_US");
            iop.setAwaitEeAnswers(static_cast<uint64_t>((await ? std::atof(await) : 4000.0) * 294.912));
        }
    };

    Sound::Sound(bozo::libs::Libraries &libraries) : impl_(std::make_unique<Impl>(libraries)) {}
    Sound::~Sound() = default;
}
