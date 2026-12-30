// The real-time launcher's picture (src/display.h).
#include "display.h"
#include "gs.h"

#include "bozo/app/frame_pacer.h"
#include <cstdlib>
#include <algorithm>
#include "bozo/render/movie.h"
#include "bozo/render/renderer.h"
#include "bozo/render/texture.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>

namespace kff::display
{
    namespace
    {
        // The NTSC picture in GS primitive coordinates (the window letterboxes it at 4:3).
        bozo::render::Screen screen()
        {
            bozo::render::Screen s;
            s.originX = 2048.0f - 320.0f;
            s.originY = 2048.0f - 224.0f;
            s.width = 640.0f;
            s.height = 448.0f;
            return s;
        }

        std::mutex g_mutex;
        std::shared_ptr<bozo::render::Texture> g_picture; // the newest movie picture not yet shown
        uint64_t g_version = 0;
        uint32_t g_framesWithout = 0; // frames ended since the last movie picture
        bool g_backdrop = false;

        // libmpeg hands each picture over as sceMpegGetPicture returns it to the game (game thread).
        void moviePicture(uint32_t, uint32_t width, uint32_t height, const uint8_t *rgba)
        {
            auto t = std::make_shared<bozo::render::Texture>();
            t->width = width;
            t->height = height;
            t->rgba.resize(static_cast<size_t>(width) * height);
            std::memcpy(t->rgba.data(), rgba, t->rgba.size() * 4);
            for (uint32_t &texel : t->rgba)
                texel = (texel & 0x00FFFFFFu) | 0x80000000u; // opaque, as the GS stores it
            const std::lock_guard<std::mutex> lock(g_mutex);
            t->version = ++g_version;
            g_picture = std::move(t);
        }

        bozo::app::FramePacer &pacer()
        {
            static bozo::app::FramePacer p;
            static const bool paced = (p.setPaced(true), true);
            (void)paced;
            return p;
        }
    }

    void start()
    {
        bozo::render::Renderer::instance().setEnabled(true); // the window presents what the renderer is given
        bozo::render::setMoviePictureHook(&moviePicture);
    }

    bool moviePlaying() { return g_backdrop; }

    void frameEnd(uint32_t fields)
    {
        bozo::render::Renderer &r = bozo::render::Renderer::instance();
        const bozo::render::Screen s = screen();
        std::shared_ptr<bozo::render::Texture> picture;
        {
            const std::lock_guard<std::mutex> lock(g_mutex);
            picture = std::move(g_picture);
        }
        static uint64_t frame = 0;
        ++frame;
        if (picture && !g_backdrop)
            std::fprintf(stderr, "[kff:display] a movie starts at frame %llu (%ux%u)\n", static_cast<unsigned long long>(frame),
                         picture->width, picture->height);
        if (picture)
        {
            r.setBackdrop(picture, s, s.originX, s.originY, s.width, s.height);
            g_backdrop = true;
            g_framesWithout = 0;
        }
        else if (g_backdrop && ++g_framesWithout > 30) // the movie ended (a half second without a picture)
        {
            r.clearBackdrop();
            g_backdrop = false;
            std::fprintf(stderr, "[kff:display] the movie ended by frame %llu\n", static_cast<unsigned long long>(frame));
        }
        // The game's own drawing (src/gs.cpp) is published unless a movie is showing: a frame (its target cleared to
        // opaque) would be drawn over the movie's picture.
        kff::gs::frameEnd(!g_backdrop);
        // While the movie shows, an empty frame (cleared to alpha 0) stands in for the game's: the window draws the
        // newest frame over the backdrop, so the last one drawn before the movie (the black screen) would hide it.
        if (g_backdrop)
        {
            r.beginFrame(s);
            r.endFrame();
        }
        // Held for the fields the frame spanned: a movie picture takes two (29.97 a second); held one period, the intro
        // ran at twice its speed (41 s instead of 82).
        static const uint32_t baseCap = pacer().cap();
        pacer().setCap(baseCap / std::max(fields, 1u));
        pacer().frameEnd();
    }
}
