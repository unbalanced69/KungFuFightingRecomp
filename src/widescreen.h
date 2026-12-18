// Widescreen and ultrawide for Kung Fu Fighting (the launcher's Mods page, launcher.ini's aspect, --aspect, KFF_ASPECT).
//
// The game's 3D camera is set once, by EAGL::ViewPort::SetPerspective(viewport, fov 60, aspect 4/3, near, far), where
// fov is the horizontal view in degrees and aspect scales the vertical. A wider picture keeps the vertical view and
// widens the horizontal one (Hor+): the override passes tan(fov'/2) = tan(fov/2) * k and aspect' = aspect * k, with
// k = the picture's aspect / (4/3). The game's own frustum culling follows, as it is built from the same values.
// The GS picture stays 640 wide, now holding the wider view; the window shows it at the wide shape while the game draws
// 3D (src/gs.cpp: bozo::app::setPictureAspect), and at 4:3 for the menus and movies, which are 2D. In a 3D frame the 2D
// overlays (HUD, fonts) are narrowed by 1/k about the centre, so they keep their shape.
#pragma once

#include <string>

namespace bozo::port
{
    class Registry;
}

namespace kff::widescreen
{
    // "4:3" (off), "16:9", "21:9", or any "W:H" / number (an aspect over 4/3 widens). Returns false for a bad value.
    bool set(const std::string &aspect);
    // The picture's aspect (4/3 when off) and k = aspect / (4/3) (1 when off).
    float aspect();
    float factor();

    // Registers the SetPerspective override (port/overrides.txt) with the port.
    void install(bozo::port::Registry &registry);
}
