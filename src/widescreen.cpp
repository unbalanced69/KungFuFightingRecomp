// Widescreen and ultrawide: see widescreen.h.
#include "widescreen.h"

#include "bozo/port.h"
#include "kff_functions.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace kff::widescreen
{
    namespace
    {
        constexpr uint32_t kSetPerspective = 0x126738u; // EAGL::ViewPort::SetPerspective(this, fov, aspect, near, far)
        constexpr float kOriginal = 4.0f / 3.0f;
        constexpr double kPi = 3.14159265358979323846;
        float g_aspect = kOriginal;

        float bitsToFloat(uint32_t bits)
        {
            float f;
            std::memcpy(&f, &bits, sizeof(f));
            return f;
        }

        uint32_t floatToBits(float f)
        {
            uint32_t bits;
            std::memcpy(&bits, &f, sizeof(bits));
            return bits;
        }

        // SetPerspective with the horizontal view widened by k (f12: fov in degrees, f13: aspect; f14, f15 near and far).
        void setPerspective(uint8_t *rdram, R5900Context *ctx, Runtime *rt)
        {
            const float k = factor();
            if (k != 1.0f)
            {
                const float fov = bitsToFloat(ctx->fu[12]), shape = bitsToFloat(ctx->fu[13]);
                if (fov > 0.0f && fov < 179.0f)
                {
                    const double half = std::atan(std::tan(fov * kPi / 360.0) * k);
                    ctx->fu[12] = floatToBits(static_cast<float>(half * 360.0 / kPi));
                    ctx->fu[13] = floatToBits(shape * k);
                }
            }
            SetPerspective__Q24EAGL8ViewPortffff_0x126738(rdram, ctx, rt);
        }
    }

    bool set(const std::string &text)
    {
        float a = 0.0f;
        if (text.empty() || text == "off" || text == "4:3")
            a = kOriginal;
        else if (const size_t colon = text.find(':'); colon != std::string::npos)
        {
            const float w = std::strtof(text.c_str(), nullptr), h = std::strtof(text.c_str() + colon + 1, nullptr);
            a = h > 0.0f ? w / h : 0.0f;
        }
        else
            a = std::strtof(text.c_str(), nullptr);
        if (!(a >= kOriginal && a <= 4.0f))
            return false;
        g_aspect = a;
        return true;
    }

    float aspect() { return g_aspect; }
    float factor() { return g_aspect / kOriginal; }

    void install(bozo::port::Registry &registry) { registry.registerFunction(kSetPerspective, &setPerspective); }
}
