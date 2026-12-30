// kff-recomp: Kung Fu Fighting on BozoEngine's free host. Built with KFF_APP it opens a window (the PC's keyboard and
// gamepads as the controller, the sound played, the movies shown; the game's own drawing is not rendered yet), else
// and with --headless it runs as fast as it can with no window, no sound output and no input but a pad script.
//
//   kff-recomp [--disc-dir DIR] [--iso FILE] [--frames N] [--pad-script FILE] [--card-dir DIR] [--printf] [--quiet]
//              [--headless] [--fullscreen] [--no-launcher]
//
// In a window the launcher comes first (src/launcher.cpp: controls, display, disc check, debug options, PLAY), unless
// --no-launcher, KFF_NO_LAUNCHER=1, or RecompLauncher started the game (RECOMPLAUNCHER=1).
//
// Defaults come from the environment, then from the build: KFF_DISC_DIR (the folder scripts/disc.py wrote: game.iso,
// SLUS_200.00), KFF_ISO, KFF_FRAMES, KFF_PAD_SCRIPT, KFF_CARD_DIR, KFF_PRINTF=1 (the game's printf), KFF_HEADLESS=1.
// See README.
#include "bozo/ee/dispatcher.h"
#include "bozo/host/free_host.h"
#include "bozo/port.h"

#include "display.h"
#include "widescreen.h"
#include "kff_functions.h"
#include "launcher.h"
#include "gs.h"
#include "sound.h"

#if KFF_APP
#include "bozo/app/app.h"
#include "bozo/app/audio_device.h"
#include "bozo/app/device_pad.h"
#include "bozo/app/recomp_launcher.h"
#include "bozo/app/video_settings.h"
#include "bozo/app/window.h"
#endif

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <algorithm>
#include <vector>

namespace
{
    std::string env(const char *name, const std::string &fallback = {})
    {
        const char *v = std::getenv(name);
        return v && *v ? std::string(v) : fallback;
    }

    int usage()
    {
        std::fprintf(stderr, "usage: kff-recomp [--disc-dir DIR] [--iso FILE] [--frames N] [--pad-script FILE] "
                             "[--card-dir DIR] [--aspect 4:3|16:9|21:9] [--printf] [--quiet] [--headless] [--fullscreen] [--no-launcher]\n");
        return 2;
    }
}

#if KFF_APP
namespace
{
    // The prototype's movie player only stops for Select, so the intro (82 s) seems to ignore the player. While a movie
    // shows, the buttons one would try (Start, Cross, Circle: Enter, X or Space, C or Escape on the keyboard) are Select.
    class MovieSkipPad final : public bozo::libs::PadInput
    {
    public:
        explicit MovieSkipPad(bozo::libs::PadInput &pad) : pad_(pad) {}
        void read(uint32_t frame, int player, bozo::libs::PadInputState &out) override
        {
            pad_.read(frame, player, out);
            constexpr uint16_t kSkip = bozo::libs::kPadStart | bozo::libs::kPadCross | bozo::libs::kPadCircle;
            if ((out.buttons & kSkip) && kff::display::moviePlaying())
                out.buttons = static_cast<uint16_t>((out.buttons & ~kSkip) | bozo::libs::kPadSelect);
        }
        void rumble(int player, bool small, uint8_t large) override { pad_.rumble(player, small, large); }

    private:
        bozo::libs::PadInput &pad_;
    };
}
#endif

int main(int argc, char **argv)
{
    std::string discDir = env("KFF_DISC_DIR", KFF_DEFAULT_DISC_DIR);
    std::string iso = env("KFF_ISO");
    bozo::host::FreeOptions opt;
    opt.frames = static_cast<uint32_t>(std::strtoul(env("KFF_FRAMES", "0").c_str(), nullptr, 0));
    opt.padScript = env("KFF_PAD_SCRIPT");
    opt.cardDir = env("KFF_CARD_DIR");
    opt.printGameOutput = env("KFF_PRINTF") == "1";
    bool headless = !KFF_APP || env("KFF_HEADLESS") == "1";
    bool fullscreen = false;
    bool noLauncher = env("KFF_NO_LAUNCHER") == "1";
    std::string aspect = env("KFF_ASPECT"); // the picture's shape (src/widescreen.h); empty: the launcher's Mods choice
    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        auto value = [&](std::string &out) {
            if (i + 1 >= argc)
                return false;
            out = argv[++i];
            return true;
        };
        std::string v;
        if (a == "--disc-dir" && value(v))
            discDir = v;
        else if (a == "--iso" && value(v))
            iso = v;
        else if (a == "--frames" && value(v))
            opt.frames = static_cast<uint32_t>(std::strtoul(v.c_str(), nullptr, 0));
        else if (a == "--pad-script" && value(v))
            opt.padScript = v;
        else if (a == "--card-dir" && value(v))
            opt.cardDir = v;
        else if (a == "--aspect" && value(v))
            aspect = v;
        else if (a == "--printf")
            opt.printGameOutput = true;
        else if (a == "--quiet")
            opt.quiet = true;
        else if (a == "--headless")
            headless = true;
        else if (a == "--fullscreen")
            fullscreen = true;
        else if (a == "--no-launcher")
            noLauncher = true;
        else
            return usage();
    }
    const std::filesystem::path dir(discDir);
    opt.elf = (dir / "SLUS_200.00").string();
    opt.iso = iso.empty() ? (dir / "game.iso").string() : iso;
    // In a window the game runs on the host's clock: its frames held to 60 a second (src/display.cpp), the EE clock
    // charged when it falls behind (so the sound keeps real time through a slow frame).
    opt.realTime = !headless;
    opt.hostTimeClock = !headless;
    // The game waits for EA's IOP sound driver (SNDDRV) to answer its commands before its first frames end: the
    // native IOP host has to advance while no game frame ends, not only at frame ends.
    opt.advanceLibrariesWhileStalled = true;
    // SNDDRV asks the game for its next 512 samples (10.7 ms) as it plays, and waits for them (src/sound.cpp): the IOP
    // brought up to the EE clock eight times a field (KFF_IOP_STEPS), so it goes on within the frame.
    opt.advanceLibrariesPerField = env("KFF_IOP_STEPS").empty() ? 8u : static_cast<uint32_t>(std::stoul(env("KFF_IOP_STEPS")));
    opt.profileIo = env("KFF_PROFILE_IO") == "1";
    // Debug options: the environment's, and in a window the launcher's (launcher.ini) on top.
    bool statsReport = env("KFF_STATS") == "1";
    bool windowStats = env("KFF_WINDOW_STATS") == "1";
    std::string captures = env("KFF_CAPTURE"), captureDir = env("KFF_CAPTURE_DIR");
#if KFF_APP
    bozo::app::Identity id;
    id.title = "Kung Fu Fighting";
    id.folder = "KungFuFighting_Recomp"; // %APPDATA%\KungFuFighting_Recomp: input.ini, video.ini, launcher.ini, logs
    id.bootElf = "SLUS_200.00";
    if (!headless)
    {
        bozo::app::setIdentity(id);
        bozo::app::startLogging(); // the console's output also in the user folder's logs\KungFuFighting_Recomp.log
        bozo::app::video::loadAtStartup(1280, 960);
        if (fullscreen)
            bozo::app::video::edited().mode = bozo::app::video::WindowMode::Fullscreen;
        kff::launcher::Choices c;
        if (noLauncher || bozo::app::recompLauncher().present)
            c = kff::launcher::saved();
        else if (!kff::launcher::run(discDir, opt.iso, c))
            return 0; // the launcher closed without PLAY
        opt.printGameOutput = opt.printGameOutput || c.gameOutput;
        statsReport = statsReport || c.statsReport;
        windowStats = windowStats || c.windowStats;
        if (captures.empty())
            captures = c.captures;
        if (captureDir.empty())
            captureDir = c.captureDir;
        if (aspect.empty())
            aspect = c.aspect;
    }
#endif
    if (!aspect.empty() && !kff::widescreen::set(aspect))
        std::fprintf(stderr, "kff-recomp: --aspect %s: use 4:3, 16:9, 16:10, 21:9 or 32:9\n", aspect.c_str());
    for (const std::string &f : {opt.elf, opt.iso})
        if (!std::filesystem::exists(f))
        {
            std::fprintf(stderr, "kff-recomp: %s is missing: run scripts/setup.sh with your own disc image\n", f.c_str());
            return 1;
        }

    bozo::host::FreeHost host(opt);
    bozo::ee::Dispatcher d(host);
    d.setFunctions(kff_function_table, kff_function_count, kff_resume_table, kff_resume_count);
    bozo::port::Registry registry;
    if (const bozo::port::Port *p = bozo::port::port(); p && p->install)
        p->install(registry);
    const auto missing = bozo::port::undeclared(registry, kff_external_table, kff_external_count);
    for (uint32_t a : missing)
        std::fprintf(stderr, "kff-recomp: override 0x%x is not an external of the generated code (port/overrides.txt)\n", a);
    if (!missing.empty())
        return 1;
    std::string error;
    if (!host.setUp(d, kff_external_table, kff_external_count, &registry, error))
    {
        std::fprintf(stderr, "kff-recomp: %s\n", error.c_str());
        return 1;
    }
    kff::Sound sound(host.libraries());
    // The game's GS packets: drawn in a window, their state and statistics kept headless (KFF_GS=0: neither).
    if (env("KFF_GS") != "0")
        kff::gs::install(host.libraries(), [&d](uint32_t a, uint32_t n) -> const uint8_t * { return d.runtime().memory.hostPointer(a, n); },
                         !headless);
    // Movies (plaympc): libmpeg used the SDK's way. The Nodata callback (mpegNodata) feeds sceMpegAddBs and returns 1,
    // and runs EA's task loop (SYNCTASK_run) while it waits for the CD stream, so it must run on the calling thread,
    // where the CD thread can take turns with it. The player has no vsync wait of its own: libmpeg paces the pictures.
    // EA's TIMER (T1 at 120 Hz, the game's time step: how far fighters move a frame) sets each next compare from the
    // count its handler reads: the handler has to see the count of the moment it was due, not after the frame's idle
    // step to the vblank (18 ticks a second instead of 120: everything moved slowly).
    host.libraries().timerHandlersOnTime = env("KFF_TIMER_ON_TIME") != "0";
    bozo::libs::MpegOptions &movies = host.libraries().mpegOptions;
    movies.referenceLayout = false;
    movies.sdkNodata = true;
    movies.callbacksOnCaller = true;
    movies.paced = true;
    const auto t0 = std::chrono::steady_clock::now();
    uint64_t frames = 0;
#if KFF_APP
    if (!headless)
    {
        kff::display::start();
        // The PC's keyboard and gamepads as the controllers (input.ini), unless a pad script plays player 1.
        bozo::app::DevicePad pad;
        MovieSkipPad skipPad(pad);
        if (opt.padScript.empty())
            host.libraries().pad.input = &skipPad;
        bozo::app::AudioOptions audioOptions;
        audioOptions.stats = windowStats; // KFF_WINDOW_STATS=1: the sound queue's state every 2 s too
        bozo::app::AudioDevice audio(audioOptions);
        if (!audio.open())
            std::fprintf(stderr, "kff-recomp: no sound device: running without sound\n");
        // KFF_AUDIO_DUMP=file.raw: what goes to the speakers, also written there (48 kHz, stereo, 16-bit; debugging).
        static std::FILE *audioDump = [] { const char *e = std::getenv("KFF_AUDIO_DUMP"); return e && *e ? std::fopen(e, "wb") : nullptr; }();
        host.onAudio = [&audio](uint64_t, const int16_t *samples, size_t count) {
            if (audioDump)
                std::fwrite(samples, sizeof(int16_t), count * 2, audioDump);
            audio.push(samples, count);
        };
        bozo::app::WindowOptions w;
        w.title = id.title;
        w.videoSettings = true; // video.ini (the launcher's Display page, F2's Video tab) and --fullscreen over it
        w.stats = windowStats;
        w.onOpened = kff::launcher::handOver;
        // KFF_CAPTURE=300,900: the window's picture saved as a PNG after those game frames (KFF_CAPTURE_DIR, else the
        // current folder). Captures are pictures of the game: keep them out of the repository.
        for (std::string list = captures; !list.empty();)
        {
            const size_t comma = list.find(',');
            w.captureFrames.push_back(std::strtoull(list.substr(0, comma).c_str(), nullptr, 0));
            list = comma == std::string::npos ? std::string() : list.substr(comma + 1);
        }
        w.captureDir = captureDir;
        bozo::app::Game game;
        game.run = [&] {
            frames = host.run();
            return 0;
        };
        game.stop = [&host] { host.requestStop(); };
        game.framesEnded = [&host] { return host.framesEnded(); };
        if (bozo::app::runWindow(w, game, &pad) == 3)
        {
            std::fprintf(stderr, "kff-recomp: the window could not be opened (OpenGL 3.3 needed); --headless runs without\n");
            return 1;
        }
        host.libraries().pad.input = nullptr;
        audio.close();
    }
    else
#endif
        frames = host.run();
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    // KFF_STACKS=1: each thread's likely call chain at the end (its pc, ra, then the words above its stack pointer that
    // are return addresses: code just after a jal/jalr). A heuristic for finding where a stalled game waits.
    if (env("KFF_STACKS") == "1")
        for (const auto &[id, t] : d.kernel().threads())
        {
            const R5900Context &c = t->frames.back()->ctx;
            const auto word = [&](uint32_t a) -> uint32_t {
                const uint8_t *m = d.runtime().memory.hostPointer(a, 4);
                uint32_t w = 0;
                if (m)
                    std::memcpy(&w, m, 4);
                return w;
            };
            const auto isReturn = [&](uint32_t a) {
                if (a < 0x100008u || a >= 0x200000u || (a & 3u))
                    return false;
                const uint32_t i = word(a - 8);
                return (i >> 26) == 3u || ((i >> 26) == 0u && (i & 0x3Fu) == 9u);
            };
            std::fprintf(stderr, "kff-recomp: thread %d stack: pc %s, ra %s\n", id, host.functionAt(c.pc).c_str(),
                         host.functionAt(c.r[31].uw[0]).c_str());
            const uint32_t sp = c.r[29].uw[0];
            for (uint32_t a = sp, shown = 0; a < sp + 0x2000u && shown < 16; a += 4)
                if (const uint32_t w = word(a); isReturn(w))
                {
                    std::fprintf(stderr, "kff-recomp:   [sp+0x%x] %s\n", a - sp, host.functionAt(w).c_str());
                    ++shown;
                }
        }
    const bozo::host::FreeStats &s = host.stats();
    if (statsReport)
    {
        const bozo::ee::Kernel &k = d.kernel();
        std::fprintf(stderr, "kff-recomp: vblanks %u, next vblank at %llu, next event at %llu, handler queued %d\n",
                     k.vblankCount(), static_cast<unsigned long long>(k.nextVblankStart()),
                     static_cast<unsigned long long>(k.nextEvent()), k.handlerQueued() ? 1 : 0);
        std::vector<std::pair<uint64_t, std::pair<uint32_t, uint32_t>>> sites;
        for (const auto &[site, n] : s.ioSites)
            sites.emplace_back(n[0] + n[1], site);
        std::sort(sites.rbegin(), sites.rend());
        for (size_t i = 0; i < sites.size() && i < 12; ++i)
            std::fprintf(stderr, "kff-recomp: io x%llu at 0x%x (%s) address 0x%x\n", static_cast<unsigned long long>(sites[i].first),
                         sites[i].second.first, host.functionAt(sites[i].second.first).c_str(), sites[i].second.second);
        for (const auto &[id, t] : k.threads())
            std::fprintf(stderr, "kff-recomp: thread %d priority %u depth %u\n", id, t->priority, t->depth());
        const auto &pad = host.libraries().pad;
        std::fprintf(stderr, "kff-recomp: pad reads %llu, multitap %d\n", static_cast<unsigned long long>(pad.reads), pad.multitap ? 1 : 0);
        for (int p = 0; p < 2; ++p)
            for (int sl = 0; sl < 4; ++sl)
                if (pad.socketReads[p][sl] || pad.ports[p][sl].open)
                    std::fprintf(stderr, "kff-recomp: pad port %d slot %d: open %d, reads %llu, analog %d, pressure %d\n", p, sl,
                                 pad.ports[p][sl].open ? 1 : 0, static_cast<unsigned long long>(pad.socketReads[p][sl]),
                                 pad.ports[p][sl].analog ? 1 : 0, pad.ports[p][sl].pressureMode ? 1 : 0);
    }
    if (const std::string gsReport = kff::gs::statsReport(); !gsReport.empty())
        std::fputs(gsReport.c_str(), stderr);
    std::fprintf(stderr, "kff-recomp: %llu frames in %.2f s; end: %s\n", static_cast<unsigned long long>(frames), secs,
                 host.endReason().c_str());
    std::fprintf(stderr, "kff-recomp: calls: library %llu, kernel %llu, override %llu, vu0 %llu; io %llu (unknown %llu)\n",
                 (unsigned long long)s.libraryCalls, (unsigned long long)s.kernelCalls, (unsigned long long)s.overrideCalls,
                 (unsigned long long)s.vu0Calls, (unsigned long long)s.ioAccesses, (unsigned long long)s.ioUnknown);
    if (statsReport)
    {
        std::vector<std::pair<uint64_t, const char *>> byName;
        for (const auto &[name, count] : s.libraryByName)
            byName.emplace_back(count, name);
        std::sort(byName.rbegin(), byName.rend());
        for (const auto &[count, name] : byName)
            std::fprintf(stderr, "kff-recomp: library %-28s x%llu\n", name, static_cast<unsigned long long>(count));
    }
    for (const auto &[name, count] : s.unanswered)
        std::fprintf(stderr, "kff-recomp: UNANSWERED %s x%llu\n", name.c_str(), (unsigned long long)count);
    const bool ok = s.unanswered.empty() && host.endReason().rfind("FAULT", 0) != 0;
    return ok ? 0 : 1;
}
