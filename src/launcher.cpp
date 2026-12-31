// The launcher (src/launcher.h).
#include "launcher.h"

#include "bozo/app/app.h"
#include "bozo/app/panel.h"
#include "bozo/app/png.h"
#include "bozo/app/video_settings.h"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <cstdlib>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <cctype>
#include <functional>
#include <map>
#include <mutex>
#include <sstream>
#include <vector>

namespace kff::launcher
{
    namespace
    {
        // The most players the Controls page offers. LaunchBox's games database (gamesdb.launchbox-app.com) lists no
        // player count for this unreleased prototype; it is a one-on-one fighting game, so two.
        constexpr int kMaxPlayers = 2;

        // ---- SHA-1 (the disc check) ----------------------------------------------------------------------------------
        std::string sha1(const std::vector<uint8_t> &data)
        {
            uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
            std::vector<uint8_t> m(data);
            const uint64_t bits = static_cast<uint64_t>(data.size()) * 8u;
            m.push_back(0x80);
            while (m.size() % 64 != 56)
                m.push_back(0);
            for (int i = 7; i >= 0; --i)
                m.push_back(static_cast<uint8_t>(bits >> (i * 8)));
            const auto rol = [](uint32_t x, int n) { return (x << n) | (x >> (32 - n)); };
            for (size_t block = 0; block < m.size(); block += 64)
            {
                uint32_t w[80];
                for (int i = 0; i < 16; ++i)
                    w[i] = (uint32_t(m[block + i * 4]) << 24) | (uint32_t(m[block + i * 4 + 1]) << 16) |
                           (uint32_t(m[block + i * 4 + 2]) << 8) | uint32_t(m[block + i * 4 + 3]);
                for (int i = 16; i < 80; ++i)
                    w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
                uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
                for (int i = 0; i < 80; ++i)
                {
                    uint32_t f, k;
                    if (i < 20)
                        f = (b & c) | (~b & d), k = 0x5A827999u;
                    else if (i < 40)
                        f = b ^ c ^ d, k = 0x6ED9EBA1u;
                    else if (i < 60)
                        f = (b & c) | (b & d) | (c & d), k = 0x8F1BBCDCu;
                    else
                        f = b ^ c ^ d, k = 0xCA62C1D6u;
                    const uint32_t t = rol(a, 5) + f + e + k + w[i];
                    e = d, d = c, c = rol(b, 30), b = a, a = t;
                }
                h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e;
            }
            char out[41];
            for (int i = 0; i < 5; ++i)
                std::snprintf(out + i * 8, 9, "%08x", h[i]);
            return out;
        }

        // ---- Disc check ----------------------------------------------------------------------------------------------
        // The known release's executable (scripts/disc.py KNOWN_SHA1); the modules against what setup recorded.
        constexpr const char *kKnownBoot = "26d115754126e075d58c9490823f29ed62477f92";
        constexpr const char *kModules[] = {"SNDDRV.IRX", "LIBSD.IRX", "SDRDRV.IRX", "PADMAN.IRX",
                                            "MTAPMAN.IRX", "SIO2MAN.IRX", "IOPRP214.IMG"};

        enum class State { Ok, Missing, Mismatch, Unchecked };
        struct FileCheck
        {
            std::string name, against; // against: what the hash is compared with
            uintmax_t bytes = 0;
            std::string sha;
            State state = State::Unchecked;
        };
        struct DiscCheck
        {
            std::vector<FileCheck> files;
            bool ready = false; // everything the game needs is there and matches
        };

        DiscCheck checkDisc(const std::string &discDir, const std::string &iso)
        {
            namespace fs = std::filesystem;
            const fs::path dir(discDir);
            std::map<std::string, std::string> recorded; // disc.txt: "sha1 NAME HASH"
            if (std::ifstream txt(dir / "disc.txt"); txt)
                for (std::string line; std::getline(txt, line);)
                {
                    std::istringstream in(line);
                    std::string kind, name, hash;
                    if (in >> kind >> name >> hash && kind == "sha1")
                        recorded[name] = hash;
                }
            DiscCheck c;
            const auto add = [&](const std::string &name, const fs::path &path, const std::string &expected, const char *against)
            {
                FileCheck f;
                f.name = name;
                f.against = expected.empty() ? "" : against;
                std::error_code ec;
                if (!fs::exists(path, ec))
                    f.state = State::Missing;
                else
                {
                    f.bytes = fs::file_size(path, ec);
                    std::ifstream in(path, std::ios::binary);
                    std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                    f.sha = sha1(data);
                    f.state = expected.empty() ? State::Unchecked : f.sha == expected ? State::Ok : State::Mismatch;
                }
                c.files.push_back(f);
            };
            add("SLUS_200.00", dir / "SLUS_200.00", kKnownBoot, "the known release");
            for (const char *m : kModules)
            {
                const auto it = recorded.find(m);
                add(m, dir / "modules" / m, it == recorded.end() ? "" : it->second, "setup's record");
            }
            FileCheck image;
            image.name = "game.iso";
            std::error_code ec;
            if (fs::exists(iso, ec))
            {
                image.bytes = fs::file_size(iso, ec);
                image.state = State::Unchecked; // the whole image is not hashed (700 MB); its files are, above
            }
            else
                image.state = State::Missing;
            c.files.insert(c.files.begin(), image);
            c.ready = std::none_of(c.files.begin(), c.files.end(),
                                   [](const FileCheck &f) { return f.state == State::Missing || f.state == State::Mismatch; });
            return c;
        }

        // ---- launcher.ini ----------------------------------------------------------------------------------------------
        std::filesystem::path iniPath()
        {
            const std::filesystem::path &user = bozo::app::userDirectory();
            return user.empty() ? std::filesystem::path("launcher.ini") : user / "launcher.ini";
        }

        Choices load()
        {
            Choices c;
            std::ifstream in(iniPath());
            for (std::string line; std::getline(in, line);)
            {
                const size_t eq = line.find('=');
                if (eq == std::string::npos)
                    continue;
                const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
                if (key == "game_output")
                    c.gameOutput = value == "1";
                else if (key == "stats_report")
                    c.statsReport = value == "1";
                else if (key == "window_stats")
                    c.windowStats = value == "1";
                else if (key == "captures")
                    c.captures = value;
                else if (key == "capture_dir")
                    c.captureDir = value;
                else if (key == "aspect" && (value == "4:3" || aspectValue(value) > 0.0f))
                    c.aspect = value;
            }
            return c;
        }

        bool save(const Choices &c)
        {
            std::ofstream out(iniPath());
            out << "# Kung Fu Fighting's launcher: debug options and mods\n"
                << "game_output=" << (c.gameOutput ? 1 : 0) << "\n"
                << "stats_report=" << (c.statsReport ? 1 : 0) << "\n"
                << "window_stats=" << (c.windowStats ? 1 : 0) << "\n"
                << "captures=" << c.captures << "\n"
                << "capture_dir=" << c.captureDir << "\n"
                << "aspect=" << c.aspect << "\n";
            return static_cast<bool>(out);
        }

        // ---- Look: psxrecomp's dark navy and blue ------------------------------------------------------------------
        const ImVec4 kBackground{0.035f, 0.047f, 0.082f, 1.0f};
        const ImVec4 kPanel{0.063f, 0.082f, 0.133f, 1.0f};
        const ImVec4 kPanelHover{0.090f, 0.118f, 0.188f, 1.0f};
        const ImVec4 kBorder{0.165f, 0.204f, 0.290f, 1.0f};
        const ImVec4 kAccent{0.200f, 0.490f, 1.000f, 1.0f};
        const ImVec4 kAccentHover{0.290f, 0.560f, 1.000f, 1.0f};
        const ImVec4 kText{0.890f, 0.910f, 0.950f, 1.0f};
        const ImVec4 kDim{0.560f, 0.600f, 0.680f, 1.0f};
        const ImVec4 kGood{0.340f, 0.800f, 0.470f, 1.0f};
        const ImVec4 kBad{1.000f, 0.420f, 0.420f, 1.0f};

        // After the panel's own set-up, which scaled the sizes to the monitor: these are scaled the same.
        void applyStyle(float scale)
        {
            ImGuiStyle &s = ImGui::GetStyle();
            s.WindowRounding = 0.0f;
            s.ChildRounding = 8.0f;
            s.FrameRounding = 5.0f;
            s.PopupRounding = 6.0f;
            s.GrabRounding = 4.0f;
            s.ChildBorderSize = 1.0f;
            s.FrameBorderSize = 1.0f;
            s.FramePadding = ImVec2(12.0f * scale, 7.0f * scale);
            s.ItemSpacing = ImVec2(12.0f * scale, 10.0f * scale);
            ImVec4 *c = s.Colors;
            c[ImGuiCol_WindowBg] = kBackground;
            c[ImGuiCol_ChildBg] = kPanel;
            c[ImGuiCol_PopupBg] = kPanel;
            c[ImGuiCol_Border] = kBorder;
            c[ImGuiCol_Text] = kText;
            c[ImGuiCol_TextDisabled] = kDim;
            c[ImGuiCol_FrameBg] = kPanelHover;
            c[ImGuiCol_FrameBgHovered] = ImVec4(0.12f, 0.16f, 0.25f, 1.0f);
            c[ImGuiCol_FrameBgActive] = ImVec4(0.14f, 0.19f, 0.30f, 1.0f);
            c[ImGuiCol_Button] = kPanelHover;
            c[ImGuiCol_ButtonHovered] = ImVec4(0.13f, 0.18f, 0.29f, 1.0f);
            c[ImGuiCol_ButtonActive] = ImVec4(0.16f, 0.22f, 0.36f, 1.0f);
            c[ImGuiCol_Header] = ImVec4(0.12f, 0.17f, 0.28f, 1.0f);
            c[ImGuiCol_HeaderHovered] = ImVec4(0.15f, 0.21f, 0.34f, 1.0f);
            c[ImGuiCol_HeaderActive] = ImVec4(0.18f, 0.25f, 0.40f, 1.0f);
            c[ImGuiCol_CheckMark] = kAccent;
            c[ImGuiCol_SliderGrab] = kAccent;
            c[ImGuiCol_SliderGrabActive] = kAccentHover;
            c[ImGuiCol_Separator] = kBorder;
            c[ImGuiCol_Tab] = kPanel;
            c[ImGuiCol_TabHovered] = kPanelHover;
            c[ImGuiCol_TabSelected] = ImVec4(0.12f, 0.17f, 0.28f, 1.0f);
            c[ImGuiCol_TableHeaderBg] = kPanelHover;
            c[ImGuiCol_TableBorderStrong] = kBorder;
            c[ImGuiCol_TableBorderLight] = kBorder;
            c[ImGuiCol_NavCursor] = kAccent;
        }

        // The PlayStation's four shapes, as psxrecomp's header has them.
        void drawShapes(ImVec2 at, float size)
        {
            ImDrawList *d = ImGui::GetWindowDrawList();
            const float h = size * 0.5f, r = size * 0.21f, t = 1.6f;
            const ImU32 pink = IM_COL32(236, 120, 196, 255), green = IM_COL32(80, 205, 170, 255),
                        red = IM_COL32(240, 96, 96, 255), blue = IM_COL32(110, 150, 255, 255);
            const ImVec2 tl(at.x + h * 0.5f, at.y + h * 0.5f), tr(at.x + h * 1.5f, at.y + h * 0.5f),
                bl(at.x + h * 0.5f, at.y + h * 1.5f), br(at.x + h * 1.5f, at.y + h * 1.5f);
            d->AddRect(ImVec2(tl.x - r, tl.y - r), ImVec2(tl.x + r, tl.y + r), pink, 0.0f, 0, t);
            d->AddTriangle(ImVec2(tr.x, tr.y - r), ImVec2(tr.x - r, tr.y + r), ImVec2(tr.x + r, tr.y + r), green, t);
            d->AddLine(ImVec2(bl.x - r, bl.y - r), ImVec2(bl.x + r, bl.y + r), blue, t);
            d->AddLine(ImVec2(bl.x - r, bl.y + r), ImVec2(bl.x + r, bl.y - r), blue, t);
            d->AddCircle(br, r, red, 0, t);
        }

        void accentLine()
        {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float w = ImGui::GetContentRegionAvail().x;
            ImDrawList *d = ImGui::GetWindowDrawList();
            d->AddRectFilled(p, ImVec2(p.x + w, p.y + 2.0f), ImGui::GetColorU32(kBorder));
            d->AddRectFilled(p, ImVec2(p.x + w * 0.5f, p.y + 2.0f), ImGui::GetColorU32(kAccent));
            ImGui::Dummy(ImVec2(w, 4.0f));
        }

        bool bigButton(const char *label, ImVec2 size)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kAccentHover);
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, kAccentHover);
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 1, 1, 1));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f);
            ImGui::PushFont(nullptr, 20.0f);
            const bool pressed = ImGui::Button(label, size);
            ImGui::PopFont();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor(4);
            return pressed;
        }

        // A card that opens a page: its title in the accent, a line of text under it.
        bool card(const char *id, const char *title, const char *text, ImVec2 size)
        {
            ImGui::PushID(id);
            const ImVec2 at = ImGui::GetCursorScreenPos();
            ImGui::PushStyleColor(ImGuiCol_Button, kPanel);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kPanelHover);
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, kPanelHover);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f);
            const bool pressed = ImGui::Button("##card", size);
            ImGui::PopStyleVar();
            ImGui::PopStyleColor(3);
            ImDrawList *d = ImGui::GetWindowDrawList();
            const float u = ImGui::GetStyle().FontScaleDpi; // AddText's sizes are pixels: scaled to the monitor here
            d->AddText(nullptr, 19.0f * u, ImVec2(at.x + 16.0f * u, at.y + 14.0f * u), ImGui::GetColorU32(kAccent), title);
            d->AddText(nullptr, 16.0f * u, ImVec2(at.x + 16.0f * u, at.y + 44.0f * u), ImGui::GetColorU32(kDim), text, nullptr,
                       size.x - 32.0f * u);
            ImGui::PopID();
            return pressed;
        }

        // ---- Mods: texture packs installed in the user folder's mods/ (each a folder of <identity>.png replacements) ----
        struct ModPackage
        {
            std::string name;
            std::filesystem::path folder;
            size_t pictures = 0;
        };

        std::filesystem::path modsFolder() { return bozo::app::userDirectory() / "mods"; }

        std::vector<ModPackage> readPackages()
        {
            std::vector<ModPackage> packages;
            std::error_code ec;
            for (const auto &entry : std::filesystem::directory_iterator(modsFolder(), ec))
            {
                if (!entry.is_directory(ec))
                    continue;
                ModPackage p{entry.path().filename().string(), entry.path(), 0};
                for (auto it = std::filesystem::recursive_directory_iterator(entry.path(), ec);
                     !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
                {
                    std::string ext = it->path().extension().string();
                    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    if (ext == ".png")
                        ++p.pictures;
                }
                packages.push_back(std::move(p));
            }
            std::sort(packages.begin(), packages.end(), [](const ModPackage &a, const ModPackage &b) { return a.name < b.name; });
            return packages;
        }

        // A folder the player picked, copied into mods/ under its own name (an older copy replaced).
        std::string installPackage(const std::filesystem::path &from)
        {
            std::error_code ec;
            if (!std::filesystem::is_directory(from, ec))
                return "Not a folder: " + from.string();
            const std::filesystem::path to = modsFolder() / from.filename();
            if (std::filesystem::equivalent(from, to, ec))
                return "That folder is already installed.";
            std::filesystem::remove_all(to, ec);
            std::filesystem::create_directories(to, ec);
            std::filesystem::copy(from, to, std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing, ec);
            if (ec)
                return "Could not copy it into " + to.string() + ": " + ec.message();
            return "Installed " + from.filename().string() + ".";
        }

        // The folder dialog answers on its own thread: its pick waits here for the launcher's loop.
        std::mutex g_pickMutex;
        std::string g_picked;

        void SDLCALL folderPicked(void *, const char *const *files, int)
        {
            if (files && files[0])
            {
                std::lock_guard<std::mutex> lock(g_pickMutex);
                g_picked = files[0];
            }
        }

        bool containsText(const std::string &text, const std::string &needle)
        {
            if (needle.empty())
                return true;
            const auto lower = [](std::string s) {
                std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                return s;
            };
            return lower(text).find(lower(needle)) != std::string::npos;
        }

        // One optional feature: its group and name, what it does, whether it is on, and its options (if any).
        struct Feature
        {
            const char *group;
            const char *name;
            const char *about;
            std::function<bool()> on;
            std::function<void(bool)> set;
            std::function<bool()> options; // draws the options; true when one changed
        };

        // A row of the details' options: the label, then the control at a fixed column.
        bool optionCombo(const char *label, int &index, const char *const *items, int count, float column, float width)
        {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(label);
            ImGui::SameLine(column);
            ImGui::SetNextItemWidth(std::min(width, ImGui::GetContentRegionAvail().x - ImGui::GetStyle().WindowPadding.x));
            ImGui::PushID(label);
            const bool changed = ImGui::Combo("##option", &index, items, count);
            ImGui::PopID();
            return changed;
        }

        // A round toggle like the PlayStation launcher's: a filled accent dot when chosen.
        bool roundTab(const char *label, bool chosen, float scale)
        {
            ImGui::PushID(label);
            const float r = 13.0f * scale;
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const ImVec2 textSize = ImGui::CalcTextSize(label);
            const bool pressed = ImGui::InvisibleButton("##tab", ImVec2(2.0f * r + 10.0f * scale + textSize.x, 2.0f * r));
            ImDrawList *d = ImGui::GetWindowDrawList();
            const ImVec2 c(at.x + r, at.y + r);
            d->AddCircleFilled(c, r, ImGui::GetColorU32(kPanelHover));
            d->AddCircle(c, r, ImGui::GetColorU32(kBorder), 0, 1.5f);
            if (chosen)
                d->AddCircleFilled(c, r - 4.0f * scale, ImGui::GetColorU32(kAccent));
            d->AddText(ImVec2(at.x + 2.0f * r + 10.0f * scale, c.y - textSize.y * 0.5f), ImGui::GetColorU32(kText), label);
            ImGui::PopID();
            return pressed;
        }

        enum class Page { Home, Controls, Display, Disc, Debug, Mods };

        const char *pageName(Page p)
        {
            switch (p)
            {
            case Page::Controls: return "CONTROLS";
            case Page::Display: return "DISPLAY";
            case Page::Disc: return "DISC CHECK";
            case Page::Debug: return "DEBUG OPTIONS";
            case Page::Mods: return "MODS";
            default: return "";
            }
        }
    }

    Choices saved() { return load(); }

    namespace
    {
        SDL_Window *g_kept = nullptr; // the launcher's window between PLAY and the game's window
    }

    void handOver(SDL_Window *game)
    {
        if (!g_kept)
            return;
        // Not over a program the player went to meanwhile.
        if (SDL_GetWindowFlags(g_kept) & SDL_WINDOW_INPUT_FOCUS)
            SDL_RaiseWindow(game);
        SDL_DestroyWindow(g_kept);
        g_kept = nullptr;
    }

    float aspectValue(const std::string &aspect)
    {
        if (aspect == "16:9")
            return 16.0f / 9.0f;
        if (aspect == "16:10")
            return 16.0f / 10.0f;
        if (aspect == "21:9")
            return 21.0f / 9.0f;
        if (aspect == "32:9")
            return 32.0f / 9.0f;
        return 0.0f;
    }

    bool run(const std::string &discDir, const std::string &iso, Choices &choices)
    {
        if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD))
        {
            std::fprintf(stderr, "kff-recomp: the launcher could not start SDL: %s\n", SDL_GetError());
            return true; // no launcher: straight to the game, which reports its own window error
        }
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        const float scale = std::clamp(SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay()), 1.0f, 4.0f);
        SDL_Window *window = SDL_CreateWindow("Kung Fu Fighting - Launcher", static_cast<int>(1024 * scale),
                                              static_cast<int>(720 * scale),
                                              SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
        SDL_GLContext context = window ? SDL_GL_CreateContext(window) : nullptr;
        if (!window || !context || !SDL_GL_MakeCurrent(window, context))
        {
            std::fprintf(stderr, "kff-recomp: the launcher window could not open: %s\n", SDL_GetError());
            if (context)
                SDL_GL_DestroyContext(context);
            if (window)
                SDL_DestroyWindow(window);
            return true;
        }
        SDL_GL_SetSwapInterval(1);
        // KFF_LAUNCHER_PADS=ps5,xbox: virtual gamepads plugged in, to see the Controls page with them (tests).
        if (const char *list = std::getenv("KFF_LAUNCHER_PADS"); list && *list)
        {
            const std::string names = list;
            for (size_t from = 0; from < names.size();)
            {
                const size_t comma = std::min(names.find(',', from), names.size());
                const bool xbox = names.substr(from, comma - from) == "xbox";
                SDL_VirtualJoystickDesc desc;
                SDL_INIT_INTERFACE(&desc);
                desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
                desc.vendor_id = xbox ? 0x045E : 0x054C;
                desc.product_id = xbox ? 0x02EA : 0x0CE6;
                desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
                desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
                desc.name = xbox ? "Xbox One Controller (test)" : "DualSense Controller (test)";
                desc.Rumble = [](void *, Uint16 low, Uint16 high)
                {
                    std::fprintf(stderr, "kff-recomp: virtual gamepad rumble %u %u at %llu ms\n", low, high,
                                 static_cast<unsigned long long>(SDL_GetTicks()));
                    return true;
                };
                // KFF_LAUNCHER_STICK=x,y: their left stick held there, in percent (tests of the dead zone; in the game too).
                desc.Update = [](void *) {
                    static const std::array<int, 2> held = [] {
                        std::array<int, 2> at{};
                        if (const char *e = std::getenv("KFF_LAUNCHER_STICK"))
                            std::sscanf(e, "%d,%d", &at[0], &at[1]);
                        return at;
                    }();
                    int count = 0;
                    SDL_JoystickID *ids = SDL_GetJoysticks(&count);
                    for (int n = 0; n < count; ++n)
                        if (SDL_Joystick *stick = SDL_IsJoystickVirtual(ids[n]) ? SDL_GetJoystickFromID(ids[n]) : nullptr)
                        {
                            for (int axis = 0; axis < 2; ++axis)
                                SDL_SetJoystickVirtualAxis(stick, axis, static_cast<Sint16>(std::clamp(held[static_cast<size_t>(axis)], -100, 100) * 32767 / 100));
                        }
                    SDL_free(ids);
                };
                if (!SDL_AttachVirtualJoystick(&desc))
                    std::fprintf(stderr, "kff-recomp: no virtual gamepad: %s\n", SDL_GetError());
                from = comma + 1;
            }
        }
        bozo::app::Panel panel;
        if (!panel.init(window, context))
        {
            SDL_GL_DestroyContext(context);
            SDL_DestroyWindow(window);
            return true;
        }
        panel.setPlayers(kMaxPlayers);
        applyStyle(scale);
        // A system font where there is one (Segoe UI on Windows): ImGui's own is a small bitmap font.
        for (const char *font : {"C:/Windows/Fonts/segoeui.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"})
            if (std::error_code ec; std::filesystem::exists(font, ec))
            {
                ImGuiIO &io = ImGui::GetIO();
                if (ImFont *f = io.Fonts->AddFontFromFileTTF(font, 16.0f))
                    io.FontDefault = f;
                break;
            }

        choices = load();
        DiscCheck disc = checkDisc(discDir, iso);
        Page page = Page::Home;
        // KFF_LAUNCHER_PAGE=controls|display|disc|debug|mods: open on that page. KFF_LAUNCHER_SHOT=<file.png>: save the
        // launcher's picture after a few frames, then close it as if the window were closed (tests, documentation).
        if (const char *open = std::getenv("KFF_LAUNCHER_PAGE"); open && *open)
        {
            const std::string name = open;
            page = name == "controls" ? Page::Controls : name == "display" ? Page::Display : name == "disc" ? Page::Disc
                 : name == "debug"    ? Page::Debug    : name == "mods" ? Page::Mods : Page::Home;
        }
        const char *shot = std::getenv("KFF_LAUNCHER_SHOT");
        // KFF_LAUNCHER_AUTOPLAY=1: PLAY pressed after a few frames (tests of the way into the game).
        const bool autoplay = std::getenv("KFF_LAUNCHER_AUTOPLAY") && std::string(std::getenv("KFF_LAUNCHER_AUTOPLAY")) == "1";
        int shotFrames = 0;
        std::vector<std::pair<float, float>> clicks;
        int clickFrame = -40; // the window settles first: its opening focus events can drop a click
        if (const char *text = std::getenv("KFF_LAUNCHER_CLICKS"))
            for (float x = 0, y = 0; text && std::sscanf(text, "%f,%f", &x, &y) == 2; text = (text = std::strchr(text, ';')) ? text + 1 : nullptr)
                clicks.emplace_back(x, y);
        std::string debugStatus;
        bool play = false, quit = false, focusPlay = true;
        std::array<char, 256> captures{}, captureDir{};
        // Mods: the tab, the feature shown, the search, the texture packs installed, the last install's outcome.
        bool modPackagesTab = false;
        std::string modChosen = "Widescreen";
        std::array<char, 96> modSearch{};
        std::vector<ModPackage> packages = readPackages();
        std::string modStatus;
        // KFF_LAUNCHER_MOD=<feature name> or "packages": the Mods page opens on it (tests, documentation).
        if (const char *mod = std::getenv("KFF_LAUNCHER_MOD"); mod && *mod)
            (std::string(mod) == "packages" ? modPackagesTab = true : (modChosen = mod, false));
        std::snprintf(captures.data(), captures.size(), "%s", choices.captures.c_str());
        std::snprintf(captureDir.data(), captureDir.size(), "%s", choices.captureDir.c_str());

        while (!play && !quit)
        {
            SDL_Event e;
            while (SDL_PollEvent(&e))
            {
                panel.handleEvent(e);
                if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
                    quit = true;
                // Escape (or a gamepad's Circle / B through ImGui) goes back from a page.
                if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_ESCAPE && page != Page::Home &&
                    !panel.holdsKeyboard())
                    page = Page::Home, focusPlay = true;
            }
            if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED)
            {
                SDL_Delay(50);
                continue;
            }
            panel.drawPages([&] {
                const ImGuiIO &io = ImGui::GetIO();
                ImGui::SetNextWindowPos(ImVec2(0, 0));
                ImGui::SetNextWindowSize(io.DisplaySize);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(28.0f * scale, 22.0f * scale));
                ImGui::Begin("launcher", nullptr,
                             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                 ImGuiWindowFlags_NoBringToFrontOnFocus);
                ImGui::PopStyleVar();

                // Header: the shapes, the title, the platform; Back on a page.
                const ImVec2 head = ImGui::GetCursorScreenPos();
                drawShapes(head, 34.0f * scale);
                ImGui::SetCursorScreenPos(ImVec2(head.x + 46.0f * scale, head.y - 4.0f * scale));
                ImGui::PushFont(nullptr, 26.0f * scale);
                ImGui::TextUnformatted("Kung Fu Fighting");
                ImGui::PopFont();
                ImGui::SetCursorScreenPos(ImVec2(head.x + 46.0f * scale, ImGui::GetCursorScreenPos().y - 6.0f * scale));
                ImGui::TextDisabled("PLAYSTATION 2  -  USA prototype, 2001-04-30");
                if (page == Page::Home)
                {
                    // Mods, in the top right corner.
                    const float w = 110.0f * scale;
                    ImGui::SetCursorScreenPos(ImVec2(head.x + ImGui::GetContentRegionAvail().x - w, head.y + 4.0f * scale));
                    ImGui::PushStyleColor(ImGuiCol_Button, kPanel);
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kPanelHover);
                    ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
                    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
                    if (ImGui::Button("Mods", ImVec2(w, 0)))
                        page = Page::Mods, packages = readPackages();
                    ImGui::PopStyleVar();
                    ImGui::PopStyleColor(3);
                    ImGui::SetCursorScreenPos(ImVec2(head.x, head.y + 58.0f * scale));
                }
                if (page != Page::Home)
                {
                    const float w = 90.0f * scale;
                    ImGui::SetCursorScreenPos(ImVec2(head.x + ImGui::GetContentRegionAvail().x - w, head.y + 4.0f * scale));
                    if (ImGui::Button("< Back", ImVec2(w, 0)))
                        page = Page::Home, focusPlay = true;
                    ImGui::SetCursorScreenPos(ImVec2(head.x, head.y + 58.0f * scale));
                }
                accentLine();
                if (page != Page::Home)
                {
                    ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
                    ImGui::TextUnformatted(pageName(page));
                    ImGui::PopStyleColor();
                }

                const float footer = 66.0f * scale;
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                                    page == Page::Home ? ImVec2(0.0f, 0.0f) : ImVec2(18.0f * scale, 14.0f * scale));
                ImGui::BeginChild("page", ImVec2(0, -footer), ImGuiChildFlags_AlwaysUseWindowPadding,
                                  page == Page::Home ? ImGuiWindowFlags_NoBackground : ImGuiWindowFlags_None);
                ImGui::PopStyleVar();
                switch (page)
                {
                case Page::Home:
                {
                    // The disc's state.
                    ImGui::BeginChild("disc", ImVec2(0, 92.0f * scale), ImGuiChildFlags_Borders);
                    ImGui::PushStyleColor(ImGuiCol_Text, disc.ready ? kGood : kBad);
                    ImGui::TextUnformatted(disc.ready ? "Disc ready" : "Disc not ready");
                    ImGui::PopStyleColor();
                    ImGui::TextDisabled("%s", discDir.c_str());
                    ImGui::TextUnformatted(disc.ready ? "Your copy's files are all there and match the known release."
                                                      : "Some files are missing or differ: see Disc check.");
                    ImGui::EndChild();
                    ImGui::Spacing();
                    const float gap = ImGui::GetStyle().ItemSpacing.x;
                    const ImVec2 size((ImGui::GetContentRegionAvail().x - gap) * 0.5f, 92.0f * scale);
                    if (card("controls", "Controls", "Keyboard and gamepad buttons for each player.", size))
                        page = Page::Controls;
                    ImGui::SameLine();
                    if (card("display", "Display", "Window or full screen, resolution, frame rate.", size))
                        page = Page::Display;
                    if (card("disc", "Disc check", "Your disc's files against the known release.", size))
                        page = Page::Disc;
                    ImGui::SameLine();
                    if (card("debug", "Debug options", "The game's own log, run statistics, frame captures.", size))
                        page = Page::Debug;
                    ImGui::Spacing();
                    ImGui::PushStyleColor(ImGuiCol_Text, kDim);
                    ImGui::TextWrapped("Work in progress: the movies, the title menu and the first fights play; nothing has been "
                                       "checked past them yet.");
                    ImGui::TextWrapped("Keyboard: arrows or WASD move, X or Space Cross, C Circle, Z Square, V Triangle, Enter Start, "
                                       "Tab Select (as set in Controls). Enter skips the intro.");
                    ImGui::TextWrapped("In the game: F11 or Alt+Enter full screen, F2 settings, F12 screenshot, Pause pauses.");
                    ImGui::PopStyleColor();
                    break;
                }
                case Page::Controls:
                    panel.drawControlsTab();
                    break;
                case Page::Display:
                    panel.drawVideoTab();
                    break;
                case Page::Disc:
                {
                    ImGui::TextWrapped("The files setup extracted from your disc image, each hashed (SHA-1): the executable "
                                       "against the known release, the IOP modules against what setup recorded.");
                    if (ImGui::BeginTable("files", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH |
                                                          ImGuiTableFlags_SizingStretchProp))
                    {
                        ImGui::TableSetupColumn("File", ImGuiTableColumnFlags_WidthFixed, 130.0f * scale);
                        ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, 110.0f * scale);
                        ImGui::TableSetupColumn("SHA-1");
                        ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 200.0f * scale);
                        ImGui::TableHeadersRow();
                        for (const FileCheck &f : disc.files)
                        {
                            ImGui::TableNextRow();
                            ImGui::TableNextColumn();
                            ImGui::TextUnformatted(f.name.c_str());
                            ImGui::TableNextColumn();
                            if (f.state != State::Missing)
                                ImGui::Text("%llu", static_cast<unsigned long long>(f.bytes));
                            ImGui::TableNextColumn();
                            ImGui::TextDisabled("%s", f.sha.empty() ? "-" : f.sha.c_str());
                            ImGui::TableNextColumn();
                            switch (f.state)
                            {
                            case State::Ok: ImGui::TextColored(kGood, "matches %s", f.against.c_str()); break;
                            case State::Missing: ImGui::TextColored(kBad, "missing"); break;
                            case State::Mismatch: ImGui::TextColored(kBad, "differs from %s", f.against.c_str()); break;
                            case State::Unchecked: ImGui::TextDisabled("present"); break;
                            }
                        }
                        ImGui::EndTable();
                    }
                    if (ImGui::Button("Check again"))
                        disc = checkDisc(discDir, iso);
                    ImGui::TextDisabled("To use another copy, run scripts/setup.sh with its .cue, .bin or .iso.");
                    break;
                }
                case Page::Mods:
                {
                    namespace video = bozo::app::video;
                    video::Settings &vs = video::edited();
                    bool videoChanged = false, choicesChanged = false;
                    // A texture pack's video.ini setting: the folder of the package, "" (texture_pack in the user folder) or "off".
                    const auto packOn = [&] { return !video::texturePackFolder(vs.texturePack).empty(); };
                    const std::vector<Feature> features = {
                        {"Visual", "HD Texture Packs",
                         "Replaces the game's textures with your own pictures: a pack is a folder of <identity>.png files. Install one "
                         "with Install texture pack, then choose it here. The F2 settings window can dump the game's textures to make one.",
                         packOn,
                         [&](bool on) {
                             vs.texturePack = !on ? std::string("off") : packages.empty() ? std::string() : packages.front().folder.string();
                             videoChanged = true;
                         },
                         [&] {
                             std::vector<std::string> names{"texture_pack (in the user folder)"};
                             int index = 0;
                             for (size_t i = 0; i < packages.size(); ++i)
                             {
                                 names.push_back(packages[i].name);
                                 if (vs.texturePack == packages[i].folder.string())
                                     index = static_cast<int>(i + 1);
                             }
                             std::vector<const char *> items;
                             for (const std::string &n : names)
                                 items.push_back(n.c_str());
                             ImGui::BeginDisabled(!packOn());
                             const bool changed = optionCombo("Pack", index, items.data(), static_cast<int>(items.size()), 260.0f * scale, 300.0f * scale);
                             ImGui::EndDisabled();
                             if (changed)
                                 vs.texturePack = index == 0 ? std::string() : packages[static_cast<size_t>(index - 1)].folder.string();
                             return changed;
                         }},
                        {"Visual", "Texture Upscaling",
                         "Draws the game's textures from copies made two or four times as large, so they stay crisp at high "
                         "resolutions. Edge keeps hard edges sharp; Smooth is bicubic.",
                         [&] { return vs.textureUpscale.on(); },
                         [&](bool on) { vs.textureUpscale.factor = on ? 2 : 1, videoChanged = true; },
                         [&] {
                             static const char *const sizes[] = {"2x", "4x"}, *const filters[] = {"Edge", "Smooth"};
                             int size = vs.textureUpscale.factor >= 4 ? 1 : 0;
                             int filter = vs.textureUpscale.filter == bozo::render::UpscaleFilter::Smooth ? 1 : 0;
                             ImGui::BeginDisabled(!vs.textureUpscale.on());
                             bool changed = optionCombo("Size", size, sizes, 2, 260.0f * scale, 300.0f * scale);
                             changed |= optionCombo("Filter", filter, filters, 2, 260.0f * scale, 300.0f * scale);
                             ImGui::EndDisabled();
                             if (changed)
                             {
                                 vs.textureUpscale.factor = size ? 4 : 2;
                                 vs.textureUpscale.filter = filter ? bozo::render::UpscaleFilter::Smooth : bozo::render::UpscaleFilter::Edge;
                             }
                             return changed;
                         }},
                        {"Visual", "Texture Smoothing",
                         "Stops distant textures shimmering: trilinear filtering, or anisotropic for floors seen at a low angle. "
                         "Off samples them as the PS2 does.",
                         [&] { return vs.textureSmoothing > 0; },
                         [&](bool on) { vs.textureSmoothing = on ? 1 : 0, videoChanged = true; },
                         [&] {
                             static const char *const levels[] = {"Trilinear", "2x anisotropic", "4x anisotropic", "8x anisotropic", "16x anisotropic"};
                             int level = vs.textureSmoothing >= 16 ? 4 : vs.textureSmoothing >= 8 ? 3 : vs.textureSmoothing >= 4 ? 2
                                       : vs.textureSmoothing >= 2 ? 1 : 0;
                             ImGui::BeginDisabled(vs.textureSmoothing == 0);
                             const bool changed = optionCombo("Filtering", level, levels, 5, 260.0f * scale, 300.0f * scale);
                             ImGui::EndDisabled();
                             if (changed)
                                 vs.textureSmoothing = level == 0 ? 1 : 1 << level;
                             return changed;
                         }},
                        {"Visual", "Sharp Pixels",
                         "The menus, the HUD and the fonts magnified evenly, every texel the same width, instead of some a pixel "
                         "wider than others when the window is not a whole multiple of the PS2's picture.",
                         [&] { return vs.sharpPixels; }, [&](bool on) { vs.sharpPixels = on, videoChanged = true; }, nullptr},
                        {"Display", "Widescreen",
                         "Shows more of the stage at the sides, for 16:9, 16:10 and ultrawide (21:9, 32:9) screens: the game's "
                         "camera is made wider, not stretched. The HUD keeps its shape in the middle; the menus and movies, "
                         "made for 4:3, stay 4:3 with black bars.",
                         [&] { return aspectValue(choices.aspect) > 0.0f; },
                         [&](bool on) { choices.aspect = on ? "16:9" : "4:3", choicesChanged = true; },
                         [&] {
                             static const char *const shapes[] = {"16:9", "16:10", "21:9 (ultrawide)", "32:9 (super ultrawide)"};
                             static const char *const values[] = {"16:9", "16:10", "21:9", "32:9"};
                             int shape = 0;
                             for (int i = 0; i < 4; ++i)
                                 if (choices.aspect == values[i])
                                     shape = i;
                             ImGui::BeginDisabled(aspectValue(choices.aspect) == 0.0f);
                             const bool changed = optionCombo("Shape", shape, shapes, 4, 260.0f * scale, 300.0f * scale);
                             ImGui::EndDisabled();
                             if (changed)
                                 choices.aspect = values[shape], choicesChanged = true;
                             return false; // not video.ini's
                         }},
                        {"Display", "Anti-aliasing",
                         "Smooths the jagged edges of the 3D with several samples a pixel (MSAA).",
                         [&] { return vs.antiAliasing > 0; },
                         [&](bool on) { vs.antiAliasing = on ? 4 : 0, videoChanged = true; },
                         [&] {
                             static const char *const samples[] = {"2x", "4x", "8x"};
                             int index = vs.antiAliasing >= 8 ? 2 : vs.antiAliasing >= 4 ? 1 : 0;
                             ImGui::BeginDisabled(vs.antiAliasing == 0);
                             const bool changed = optionCombo("Samples", index, samples, 3, 260.0f * scale, 300.0f * scale);
                             ImGui::EndDisabled();
                             if (changed)
                                 vs.antiAliasing = 2 << index;
                             return changed;
                         }},
                        {"Diagnostics", "Game Debug Output",
                         "The game's own debug messages, in the console and the log in the logs folder.",
                         [&] { return choices.gameOutput; }, [&](bool on) { choices.gameOutput = on, choicesChanged = true; }, nullptr},
                        {"Diagnostics", "Frame Timing Log",
                         "The frame rate, the frame times and the sound queue, written to the log every 2 seconds: useful in a "
                         "report about stutter or crackling.",
                         [&] { return choices.windowStats; }, [&](bool on) { choices.windowStats = on, choicesChanged = true; }, nullptr},
                    };

                    // The two tabs, then Install, Disable all and the search.
                    if (roundTab("Features", !modPackagesTab, scale))
                        modPackagesTab = false;
                    ImGui::SameLine(0.0f, 24.0f * scale);
                    if (roundTab("Installed packages", modPackagesTab, scale))
                        modPackagesTab = true, packages = readPackages();
                    ImGui::Spacing();
                    if (ImGui::Button("Install texture pack"))
                    {
                        std::error_code ec;
                        std::filesystem::create_directories(modsFolder(), ec);
                        SDL_ShowOpenFolderDialog(folderPicked, nullptr, window, nullptr, false);
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Disable all"))
                        for (const Feature &f : features)
                            if (f.on())
                                f.set(false);
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(std::min(440.0f * scale, ImGui::GetContentRegionAvail().x));
                    ImGui::InputTextWithHint("##search", "Search features, groups, packages...", modSearch.data(), modSearch.size());
                    const std::string search = modSearch.data();
                    {
                        std::string picked;
                        {
                            std::lock_guard<std::mutex> lock(g_pickMutex);
                            picked.swap(g_picked);
                        }
                        if (!picked.empty())
                        {
                            modStatus = installPackage(std::filesystem::u8path(picked));
                            packages = readPackages();
                            modPackagesTab = true;
                        }
                    }
                    if (!modStatus.empty())
                        ImGui::TextColored(kDim, "%s", modStatus.c_str());
                    ImGui::Spacing();

                    const float gap = 18.0f * scale;
                    const float listWidth = std::max(260.0f * scale, ImGui::GetContentRegionAvail().x * 0.34f);
                    ImGui::PushStyleColor(ImGuiCol_ChildBg, kBackground);
                    if (!modPackagesTab)
                    {
                        ImGui::BeginChild("features", ImVec2(listWidth, 0), ImGuiChildFlags_Borders);
                        const char *group = nullptr;
                        bool open = true;
                        for (const Feature &f : features)
                        {
                            if (!containsText(f.name, search) && !containsText(f.group, search))
                                continue;
                            if (!group || std::strcmp(group, f.group) != 0)
                            {
                                group = f.group;
                                ImGui::SetNextItemOpen(true, ImGuiCond_Once);
                                open = ImGui::CollapsingHeader(group);
                            }
                            if (!open)
                                continue;
                            ImGui::PushID(f.name);
                            bool on = f.on();
                            if (ImGui::Checkbox("##on", &on))
                                f.set(on), modChosen = f.name;
                            ImGui::SameLine();
                            if (ImGui::Selectable(f.name, modChosen == f.name))
                                modChosen = f.name;
                            ImGui::PopID();
                        }
                        ImGui::EndChild();
                        ImGui::SameLine(0.0f, gap);
                        ImGui::BeginChild("details", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
                        for (const Feature &f : features)
                        {
                            if (modChosen != f.name)
                                continue;
                            ImGui::TextColored(kAccent, "%s", f.name);
                            ImGui::SameLine(0.0f, 20.0f * scale);
                            ImGui::TextColored(kDim, "%s", f.group);
                            ImGui::TextColored(kDim, "Built into Kung Fu Fighting Recomp");
                            ImGui::TextColored(f.on() ? kGood : kDim, f.on() ? "On" : "Off");
                            ImGui::TextWrapped("%s", f.about);
                            ImGui::Spacing();
                            ImGui::Separator();
                            ImGui::TextColored(kAccent, "General");
                            ImGui::Separator();
                            if (f.options)
                                videoChanged |= f.options();
                            else
                                ImGui::TextDisabled("Nothing more to set: on or off.");
                        }
                        ImGui::EndChild();
                    }
                    else
                    {
                        ImGui::BeginChild("packages", ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
                        ImGui::TextColored(kDim, "Texture packs in %s", modsFolder().string().c_str());
                        ImGui::Spacing();
                        bool any = false;
                        for (const ModPackage &p : packages)
                        {
                            if (!containsText(p.name, search))
                                continue;
                            any = true;
                            ImGui::PushID(p.name.c_str());
                            const bool used = packOn() && vs.texturePack == p.folder.string();
                            ImGui::AlignTextToFramePadding();
                            ImGui::TextColored(used ? kAccent : kText, "%s", p.name.c_str());
                            ImGui::SameLine(320.0f * scale);
                            ImGui::TextColored(kDim, "%zu pictures", p.pictures);
                            ImGui::SameLine(480.0f * scale);
                            ImGui::BeginDisabled(used);
                            if (ImGui::Button(used ? "In use" : "Use"))
                                vs.texturePack = p.folder.string(), videoChanged = true;
                            ImGui::EndDisabled();
                            ImGui::SameLine();
                            if (ImGui::Button("Open folder"))
                                SDL_OpenURL(("file:///" + p.folder.generic_string()).c_str());
                            ImGui::PopID();
                        }
                        if (!any)
                            ImGui::TextWrapped(packages.empty() ? "No texture packs installed yet. Install texture pack copies a folder of "
                                                                  "<identity>.png replacements here."
                                                                : "No package matches the search.");
                        ImGui::EndChild();
                    }
                    ImGui::PopStyleColor();
                    if (videoChanged && !video::save())
                        modStatus = "Could not write " + video::configPath();
                    if (choicesChanged && !save(choices))
                        modStatus = "Could not write " + iniPath().string();
                    break;
                }
                case Page::Debug:
                {
                    ImGui::Checkbox("Show the game's own debug output (printf)", &choices.gameOutput);
                    ImGui::Checkbox("Print a report when the game ends (library calls, threads)", &choices.statsReport);
                    ImGui::Checkbox("Print the window's frame timing every 2 seconds", &choices.windowStats);
                    ImGui::SeparatorText("Frame captures");
                    ImGui::SetNextItemWidth(320.0f * scale);
                    ImGui::InputTextWithHint("Frames", "300,900", captures.data(), captures.size());
                    ImGui::SetNextItemWidth(320.0f * scale);
                    ImGui::InputTextWithHint("Folder", "the current folder", captureDir.data(), captureDir.size());
                    ImGui::TextDisabled("The window's picture is saved as a PNG after each frame listed. Captures are pictures "
                                        "of your game: keep them out of any repository.");
                    ImGui::TextDisabled("Output goes to the console and to the logs folder in %s.",
                                        bozo::app::userDirectory().string().c_str());
                    choices.captures = captures.data();
                    choices.captureDir = captureDir.data();
                    if (ImGui::Button("Save"))
                        debugStatus = save(choices) ? "saved to " + iniPath().string() : "could not write " + iniPath().string();
                    if (!debugStatus.empty())
                    {
                        ImGui::SameLine();
                        ImGui::TextDisabled("%s", debugStatus.c_str());
                    }
                    break;
                }
                }
                ImGui::EndChild();

                // Footer: the line, then PLAY at the bottom right.
                accentLine();
                const ImVec2 play_size(190.0f * scale, 44.0f * scale);
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - play_size.x);
                ImGui::BeginDisabled(!disc.ready);
                if (focusPlay && page == Page::Home)
                {
                    ImGui::SetKeyboardFocusHere();
                    focusPlay = false;
                }
                if (bigButton(disc.ready ? "PLAY" : "PLAY (disc not ready)", play_size))
                    play = true;
                ImGui::EndDisabled();
                ImGui::End();
            });
            if (autoplay && shotFrames == 0 && disc.ready)
                play = true;
            // KFF_LAUNCHER_CLICKS=x,y;x,y (window units): clicked one after the other before the picture (tests).
            if (shot && *shot && shotFrames == 5 && !clicks.empty())
            {
                const auto [x, y] = clicks.front();
                SDL_Event e{};
                if (x < 0.0f) // -1,<scancode>: that key pressed instead
                {
                    if (clickFrame == 0 || clickFrame == 4)
                    {
                        e.type = clickFrame == 0 ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
                        e.key.windowID = SDL_GetWindowID(window);
                        e.key.scancode = static_cast<SDL_Scancode>(static_cast<int>(y));
                        e.key.key = SDL_GetKeyFromScancode(e.key.scancode, SDL_KMOD_NONE, false);
                        e.key.down = clickFrame == 0;
                        SDL_PushEvent(&e);
                    }
                }
                else
                {
                    e.type = SDL_EVENT_MOUSE_MOTION;
                    e.motion.windowID = SDL_GetWindowID(window);
                    e.motion.x = x;
                    e.motion.y = y;
                    if (clickFrame == 0)
                        SDL_PushEvent(&e);
                    if (clickFrame == 0 || clickFrame == 4)
                    {
                        const bool down = clickFrame == 0;
                        e = {};
                        e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
                        e.button.windowID = SDL_GetWindowID(window);
                        e.button.button = SDL_BUTTON_LEFT;
                        e.button.down = down;
                        e.button.x = x;
                        e.button.y = y;
                        SDL_PushEvent(&e);
                    }
                }
                if (++clickFrame == 10)
                {
                    clicks.erase(clicks.begin());
                    clickFrame = 0;
                }
            }
            else if (shot && *shot && ++shotFrames == 10)
            {
                using ReadPixels = void (*)(int, int, int, int, unsigned, unsigned, void *); // x64: one calling convention
                const auto readPixels = reinterpret_cast<ReadPixels>(SDL_GL_GetProcAddress("glReadPixels"));
                int w = 0, h = 0;
                SDL_GetWindowSizeInPixels(window, &w, &h);
                std::vector<uint8_t> pixels(static_cast<size_t>(w) * h * 4), rows(pixels.size());
                if (readPixels)
                    readPixels(0, 0, w, h, 0x1908 /* GL_RGBA */, 0x1401 /* GL_UNSIGNED_BYTE */, pixels.data());
                for (int y = 0; y < h; ++y) // GL's rows are bottom-up
                    std::memcpy(&rows[static_cast<size_t>(y) * w * 4], &pixels[static_cast<size_t>(h - 1 - y) * w * 4],
                                static_cast<size_t>(w) * 4);
                const bool ok = bozo::app::writePng(shot, rows.data(), static_cast<uint32_t>(w), static_cast<uint32_t>(h));
                std::fprintf(stderr, "kff-recomp: launcher picture %s %s\n", ok ? "saved to" : "could not be saved to", shot);
                quit = true;
            }
            SDL_GL_SwapWindow(window);
        }
        if (play)
            save(choices); // the debug options as last used
        panel.shutdown();
        SDL_GL_DestroyContext(context);
        if (play)
            g_kept = window; // until the game's window opens (handOver)
        else
            SDL_DestroyWindow(window);
        return play;
    }
}
