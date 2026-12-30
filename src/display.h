// What Kung Fu Fighting shows in a window (the real-time launcher), at each game frame's end.
#pragma once

#include <cstdint>

namespace kff::display
{
    // Before the game runs, in a window: the movie pictures the decoder hands the game are kept to be shown.
    void start();
    // The game frame ends (the port's frame boundaries, src/port.cpp), in real time only: the frame is held to 60 a
    // second and shown in the window (the movie's picture as its backdrop while a movie plays; black otherwise:
    // the game's own drawing, EA's EAGL, is not rendered yet).
    // The game's frame ends, having spanned `fields` fields (a movie's pictures two each): the window holds it that long.
    void frameEnd(uint32_t fields = 1);
    // A movie's pictures are being shown (the game's thread).
    bool moviePlaying();
}
