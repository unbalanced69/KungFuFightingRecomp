// Kung Fu Fighting's launcher: the screen before the game (in the style of psxrecomp's), in its own window. Home (the
// disc's state and PLAY), Controls and Display (the settings window's tabs: input.ini, video.ini), Disc check (the
// extracted files against the known release), Debug options and Mods (the Mods button at the top right: widescreen
// and ultrawide in one click), the last two kept in launcher.ini in the user folder.
#pragma once

#include <string>

struct SDL_Window;

namespace kff::launcher
{
    struct Choices
    {
        // Debug options (launcher.ini).
        bool gameOutput = false;  // the game's printf (--printf)
        bool statsReport = false; // the end-of-run report (KFF_STATS=1)
        bool windowStats = false; // the window's frame timing every 2 s (KFF_WINDOW_STATS=1)
        std::string captures;     // frames whose picture is saved (KFF_CAPTURE)
        std::string captureDir;   // where (KFF_CAPTURE_DIR; empty: the current folder)
        // Mods (launcher.ini): the picture's shape, "4:3" (the original), "16:9", "16:10", "21:9" or "32:9" (widescreen).
        std::string aspect = "4:3";
    };

    // Shows the launcher until PLAY (true) or the window is closed (false). bozo::app::setIdentity and
    // video::loadAtStartup first. `discDir` and `iso` are the files the game will run from.
    bool run(const std::string &discDir, const std::string &iso, Choices &choices);

    // The game's window is open: the launcher's, kept since PLAY so the keyboard stays with this program, hands it the
    // focus and closes. Nothing to do when the launcher did not run.
    void handOver(SDL_Window *game);

    // launcher.ini's debug options, without showing the launcher (a run that skips it).
    Choices saved();

    // A widescreen shape's aspect ("16:9" 16/9, "16:10", "21:9", "32:9"); 0 for "4:3" (off) and anything else.
    float aspectValue(const std::string &aspect);
}
