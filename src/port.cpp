// Kung Fu Fighting's port registration: its overrides of the game's own functions (port/overrides.txt lists their
// addresses for bozo-externals, so the generated code calls them).
//
// The game's frame boundaries. KFF never calls sceGsSyncV in its loops, so BozoEngine cannot see where a frame ends:
//  - 2D screens and movies flip through THRASH's PS2_pageflip, which waits in Screen_WaitVSync;
//  - 3D scenes (the fights, the attract demo) end with EAGL's RenderContext::EndFrame, which waits only for its display
//    lists (done at once here, no DMA runs) and never for the display: on the console the GS's work paced it.
// Each override ends the game's frame there and charges the EE clock to the next vblank, as a display-locked frame;
// in a window the frame is then shown and held to its rate (src/display.cpp).
#include "bozo/port.h"
#include "bozo/ee/kernel.h"

#include "display.h"
#include "gs.h"
#include "widescreen.h"
#include "kff_functions.h"

#include <algorithm>

namespace
{
    constexpr uint32_t kScreenWaitVSync = 0x145e50u; // Screen_WaitVSync
    constexpr uint32_t kEaglEndFrame = 0x121ba0u;    // EAGL::RenderContext::EndFrame
    constexpr uint32_t kGsCsr = 0x12001000u;
    constexpr uint32_t kCsrVsint = 1u << 3;

    // Frames ended by Screen_WaitVSync since EAGL's last EndFrame: a frame that flips both ways ends once.
    uint32_t g_vsyncFrames = 0;

    // The game's frame ends; the EE clock goes on to the next vblank's start, whose interrupts run as the override
    // returns (where a wait loop would have taken them). Returns the FIELD bit after that vblank.
    uint32_t endFrameAtVblank(R5900Context *ctx, Runtime *rt)
    {
        // The fields this frame spanned: the one it ends on, and the vblanks the game waited for during it (a movie
        // picture's first field is waited in libmpeg, its second here). Not the fields frameEnd charges when the PC
        // is behind: those run as this returns, and the next frame starts its count after them.
        static uint64_t startCount = 0; // the vblank count as this frame began (0: unknown)
        const uint64_t before = bozo::port::vblankCount(rt);
        const uint32_t fields = startCount == 0 ? 1u : static_cast<uint32_t>(std::clamp<uint64_t>(before + 1 - startCount, 1u, 4u));
        bozo::port::frameEnd(rt, ctx);
        bozo::ee::Kernel &kernel = bozo::port::kernel(rt);
        const uint64_t now = bozo::port::now(rt), next = kernel.nextVblankStart();
        if (next > now)
            bozo::port::accountCycles(rt, ctx, next - now);
        // The vblanks from the next start to the clock (one, more after a charge) are counted as this returns.
        startCount = bozo::port::vblankCount(rt) + (bozo::port::now(rt) - next) / kernel.field() + 1;
        if (bozo::port::realTime(rt))
            kff::display::frameEnd(fields);
        else
            kff::gs::frameEnd(false);
        return static_cast<uint32_t>((bozo::port::vblankCount(rt) + 1) & 1u);
    }

    // Screen_WaitVSync(): EAGL's vsync wait (it clears CSR's VSINT, polls it until the next vblank sets it, and returns
    // CSR's FIELD bit). VSINT is cleared through the I/O library as the game's store would.
    void screenWaitVSync(uint8_t *, R5900Context *ctx, Runtime *rt)
    {
        const uint32_t ra = ctx->r[31].uw[0];
        bozo::port::ioWrite32(rt, ctx, kGsCsr, kCsrVsint);
        ctx->r[2].sd[0] = endFrameAtVblank(ctx, rt);
        ++g_vsyncFrames;
        ctx->pc = ra;
    }

    // EAGL::RenderContext::EndFrame(this): the game's own, then the frame's end (unless Screen_WaitVSync ended it).
    void eaglEndFrame(uint8_t *rdram, R5900Context *ctx, Runtime *rt)
    {
        const uint32_t ra = ctx->r[31].uw[0];
        EndFrame__Q24EAGL13RenderContext_0x121ba0(rdram, ctx, rt);
        const uint64_t result = ctx->r[2].ud[0];
        if (g_vsyncFrames == 0)
            endFrameAtVblank(ctx, rt);
        g_vsyncFrames = 0;
        ctx->r[2].ud[0] = result;
        ctx->pc = ra;
    }

    void install(bozo::port::Registry &r)
    {
        // EAGL waits for its DMA chains with bc0f loops (Screen_SetDrawEnv). BozoEngine runs no DMA: every transfer the
        // game starts is consumed natively when it starts, so the COP0 condition always reads "done".
        r.transfersAlwaysDone();
        r.registerFunction(kScreenWaitVSync, &screenWaitVSync);
        r.registerFunction(kEaglEndFrame, &eaglEndFrame);
        kff::widescreen::install(r); // the 3D camera's view widened for 16:9 / 21:9 (src/widescreen.cpp)
    }
}

BOZO_PORT("Kung Fu Fighting (USA) (Proto) (2001-04-30)", "SLUS_200.00", 0x100008u, &install)
