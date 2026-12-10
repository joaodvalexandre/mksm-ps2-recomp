// The PC settings menu (docs/QOL.md, section 1): a screen drawn by the port over the picture, in the runtime's overlay
// (patches/0076), on the window's thread. F2 opens and closes it for now; entries in the game's own Options and pause
// menus come next. While it is open the game sees no button pressed (mksm_live::holdGamePad) and Esc does not close
// the window. The display settings and the volume apply at once; the others are saved for the next start. Every
// change goes to settings.ini (z_settings.cpp) when the menu closes.
//
// raylib is reached without raylib.h and without declaring its functions: which files share this file's unity batch
// changes as files are added, and some include <windows.h> (z_discord_presence.cpp), whose names clash with raylib's
// (Rectangle, CloseWindow, DrawText...), others raylib.h itself (main.cpp), with which a declaration here on other
// types clashes. Each function is called through a name of its own that the linker resolves to raylib's
// (/alternatename), behind an inline wrapper in the namespace rl.
#include "ps2_frame_counter.h"
#include "ps2_host_overlay.h"
#include "settings_file.h"
#include "settings_live.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace mksm_settings_menu
{
#ifdef DrawTextEx
#undef DrawTextEx // <windows.h>'s DrawTextExA/W
#endif
#define MKSM_RAYLIB(ret, name, params, args)                                                                           \
    extern "C" ret mksm_raylib_##name params;                                                                          \
    __pragma(comment(linker, "/alternatename:mksm_raylib_" #name "=" #name)) inline ret name params                    \
    {                                                                                                                  \
        return mksm_raylib_##name args;                                                                                \
    }

    namespace rl
    {
        struct Color
        {
            unsigned char r, g, b, a;
        };
        struct Vector2
        {
            float x, y;
        };
        struct Rectangle
        {
            float x, y, width, height;
        };
        struct Texture
        {
            unsigned int id;
            int width, height, mipmaps, format;
        };
        struct Font
        {
            int baseSize, glyphCount, glyphPadding;
            Texture texture;
            Rectangle *recs;
            void *glyphs;
        };

        MKSM_RAYLIB(bool, IsKeyPressed, (int key), (key))
        MKSM_RAYLIB(bool, IsKeyPressedRepeat, (int key), (key))
        MKSM_RAYLIB(bool, IsKeyDown, (int key), (key))
        MKSM_RAYLIB(void, SetExitKey, (int key), (key))
        MKSM_RAYLIB(bool, IsGamepadAvailable, (int gamepad), (gamepad))
        MKSM_RAYLIB(bool, IsGamepadButtonPressed, (int gamepad, int button), (gamepad, button))
        MKSM_RAYLIB(bool, IsGamepadButtonDown, (int gamepad, int button), (gamepad, button))
        MKSM_RAYLIB(float, GetGamepadAxisMovement, (int gamepad, int axis), (gamepad, axis))
        MKSM_RAYLIB(Vector2, GetMousePosition, (void), ())
        MKSM_RAYLIB(bool, IsMouseButtonPressed, (int button), (button))
        MKSM_RAYLIB(float, GetMouseWheelMove, (void), ())
        MKSM_RAYLIB(float, GetFrameTime, (void), ())
        MKSM_RAYLIB(void, DrawRectangleRec, (Rectangle rec, Color color), (rec, color))
        MKSM_RAYLIB(void, DrawRectangleRounded, (Rectangle rec, float roundness, int segments, Color color), (rec, roundness, segments, color))
        MKSM_RAYLIB(void, DrawRectangleRoundedLinesEx, (Rectangle rec, float roundness, int segments, float lineThick, Color color), (rec, roundness, segments, lineThick, color))
        MKSM_RAYLIB(void, DrawLineEx, (Vector2 start, Vector2 end, float thick, Color color), (start, end, thick, color))
        MKSM_RAYLIB(void, DrawTriangle, (Vector2 v1, Vector2 v2, Vector2 v3, Color color), (v1, v2, v3, color))
        MKSM_RAYLIB(Font, LoadFontEx, (const char *fileName, int fontSize, int *codepoints, int codepointCount), (fileName, fontSize, codepoints, codepointCount))
        MKSM_RAYLIB(bool, IsFontValid, (Font font), (font))
        MKSM_RAYLIB(Font, GetFontDefault, (void), ())
        MKSM_RAYLIB(void, SetTextureFilter, (Texture texture, int filter), (texture, filter))
        MKSM_RAYLIB(void, DrawTextEx, (Font font, const char *text, Vector2 position, float fontSize, float spacing, Color tint), (font, text, position, fontSize, spacing, tint))
        MKSM_RAYLIB(Vector2, MeasureTextEx, (Font font, const char *text, float fontSize, float spacing), (font, text, fontSize, spacing))
        MKSM_RAYLIB(void, SetMasterVolume, (float volume), (volume))
        MKSM_RAYLIB(bool, IsAudioDeviceReady, (void), ())

        // raylib's values (raylib.h)
        enum Key
        {
            KEY_NULL = 0,
            KEY_SPACE = 32,
            KEY_A = 65,
            KEY_C = 67,
            KEY_D = 68,
            KEY_E = 69,
            KEY_Q = 81,
            KEY_S = 83,
            KEY_V = 86,
            KEY_W = 87,
            KEY_X = 88,
            KEY_Z = 90,
            KEY_ESCAPE = 256,
            KEY_ENTER = 257,
            KEY_TAB = 258,
            KEY_BACKSPACE = 259,
            KEY_RIGHT = 262,
            KEY_LEFT = 263,
            KEY_DOWN = 264,
            KEY_UP = 265,
            KEY_F2 = 291,
            KEY_F3 = 292,
            KEY_KP_0 = 320,
            KEY_KP_1 = 321,
            KEY_KP_ENTER = 335,
            KEY_LEFT_SHIFT = 340,
            KEY_RIGHT_SHIFT = 344,
        };
        enum GamepadButton
        {
            PAD_UP = 1,
            PAD_RIGHT = 2,
            PAD_DOWN = 3,
            PAD_LEFT = 4,
            PAD_TRIANGLE = 5,
            PAD_CIRCLE = 6,
            PAD_CROSS = 7,
            PAD_SQUARE = 8,
            PAD_START = 15,
            PAD_LAST = 17,
        };
        constexpr int kGamepadAxisLeftX = 0;
        constexpr int kGamepadAxisLeftY = 1;
        constexpr int kMouseLeft = 0;
        constexpr int kTextureFilterBilinear = 1;
    }

    namespace
    {
        constexpr int kGamepad = 0; // the runtime's (ps2_pad.cpp)

        // The game's look: dark lacquer, gold and blood red.
        constexpr rl::Color kShade{0, 0, 0, 150};
        constexpr rl::Color kPanel{20, 14, 11, 238};
        constexpr rl::Color kGold{214, 170, 82, 255};
        constexpr rl::Color kGoldDim{150, 116, 56, 255};
        constexpr rl::Color kText{236, 226, 204, 255};
        constexpr rl::Color kTextDim{160, 148, 128, 255};
        constexpr rl::Color kSelected{122, 22, 16, 225};
        constexpr rl::Color kHover{70, 20, 14, 160};

        struct Choice
        {
            std::string value; // as settings.ini holds it
            std::string label;
        };

        enum class Apply
        {
            Live,
            NextStart,
        };

        struct Row
        {
            const char *key;
            const char *label;
            const char *help;
            Apply apply;
            std::vector<Choice> choices;
            size_t current = 0;
            std::string startValue; // the value in force since the start, for "applies at the next start"
        };

        struct Menu
        {
            bool open = false;
            bool releasing = false; // closed, holding the game's input until the keys are let go
            float releaseTime = 0.0f;
            bool dirty = false;
            size_t selected = 0;
            std::vector<Row> rows;
            bool fontTried = false;
            rl::Font font{};
            bool haveFont = false;
            float stickRepeat = 0.0f;
            int stickDirection = 0;
            std::string status;
            float statusTime = 0.0f;
        };

        Menu &menu()
        {
            static Menu instance;
            return instance;
        }

        std::vector<Choice> languageChoices()
        {
            std::vector<Choice> choices = {{"en", "English"},
                                           {"fr", "Fran\xC3\xA7" "ais"},
                                           {"it", "Italiano"},
                                           {"de", "Deutsch"},
                                           {"es", "Espa\xC3\xB1ol"}};
            // the text packs beside the game (docs/TRANSLATING.md)
            std::filesystem::path folder = mksm_settings::path().parent_path() / "Packs" / "lang";
            if (const char *moved = std::getenv("MKSM_LANG_DIR"); moved && *moved)
                folder = moved;
            std::error_code error;
            for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
            {
                if (it->path().extension() != ".txt")
                    continue;
                const std::string code = it->path().stem().string();
                if (code.size() < 2u || code.find("template") != std::string::npos)
                    continue;
                bool known = false;
                for (const Choice &choice : choices)
                    known = known || choice.value == code;
                if (!known)
                    choices.push_back({code, code + " (text pack)"});
            }
            return choices;
        }

        void buildRows()
        {
            std::vector<Row> &rows = menu().rows;
            rows.clear();
            rows.push_back({"display.aspect", "Aspect ratio",
                            "The shape of the picture. Wider than 4:3 widens the 3D view too.", Apply::Live,
                            {{"4:3", "4:3"}, {"16:10", "16:10"}, {"16:9", "16:9"}, {"21:9", "21:9"}, {"window", "Fill window"}}});
            rows.push_back({"display.filter", "Scaling", "How the picture is scaled to the window.", Apply::Live,
                            {{"bilinear", "Smooth"}, {"nearest", "Sharp"}}});
            rows.push_back({"display.deinterlace", "Deinterlace", "Weaves the two fields of each frame into one picture.",
                            Apply::Live, {{"1", "On"}, {"0", "Off"}}});
            std::vector<Choice> volumes;
            for (int volume = 0; volume <= 100; volume += 5)
                volumes.push_back({std::to_string(volume), std::to_string(volume) + "%"});
            rows.push_back({"audio.volume", "Volume", "The volume of the game's sound.", Apply::Live, volumes});
            rows.push_back({"display.supersampling", "Super-sampling",
                            "Draws the 3D at a higher resolution and scales it down. The GPU's work grows with it.",
                            Apply::Live, {{"1", "Off"}, {"2", "2x"}, {"4", "4x"}, {"8", "8x"}, {"16", "16x"}}});
            rows.push_back({"display.progressive", "Progressive",
                            "A progressive picture at twice the resolution (super-sampling 4x or more).",
                            Apply::Live, {{"0", "Off"}, {"1", "On"}}});
            rows.push_back({"display.monitor", "Monitor", "The monitor the window opens on.", Apply::NextStart,
                            {{"0", "Automatic"}, {"1", "1 (primary)"}, {"2", "2"}, {"3", "3"}, {"4", "4"}}});
            rows.push_back({"game.language", "Language", "The language of the game's text.", Apply::NextStart,
                            languageChoices()});
            rows.push_back({"game.skip_movies", "Skip movies", "Skips the game's movies.", Apply::Live,
                            {{"0", "Off"}, {"1", "On"}}});

            for (Row &row : rows)
            {
                const std::string value = mksm_settings::value(row.key);
                row.startValue = value;
                row.current = 0;
                bool found = false;
                for (size_t i = 0; i < row.choices.size(); ++i)
                    if (row.choices[i].value == value)
                    {
                        row.current = i;
                        found = true;
                    }
                if (!found && !value.empty())
                {
                    row.choices.push_back({value, value}); // a value set by hand keeps its place
                    row.current = row.choices.size() - 1u;
                }
            }
        }

        void applyRow(const Row &row)
        {
            const std::string &value = row.choices[row.current].value;
            mksm_settings::setValue(row.key, value);
            menu().dirty = true;
            const std::string key = row.key;
            if (key == "display.aspect")
                mksm_live::applyAspect(value);
            else if (key == "display.filter")
                mksm_live::applyFilter(value);
            else if (key == "display.deinterlace")
                mksm_live::applyDeinterlace(value);
            else if (key == "display.supersampling" || key == "display.progressive")
                mksm_live::applyPicture();
            else if (key == "game.skip_movies")
                mksm_live::applySkipMovies(value);
            else if (key == "audio.volume" && rl::IsAudioDeviceReady())
                rl::SetMasterVolume(static_cast<float>(std::atoi(value.c_str())) / 100.0f);
        }

        void change(Row &row, int step, bool wrap)
        {
            const int count = static_cast<int>(row.choices.size());
            int next = static_cast<int>(row.current) + step;
            if (wrap)
                next = (next % count + count) % count;
            else
                next = std::clamp(next, 0, count - 1);
            if (next == static_cast<int>(row.current))
                return;
            row.current = static_cast<size_t>(next);
            applyRow(row);
        }

        void setStatus(const std::string &text)
        {
            menu().status = text;
            menu().statusTime = 3.0f;
        }

        void openMenu()
        {
            Menu &m = menu();
            buildRows();
            m.open = true;
            m.releasing = false;
            m.selected = std::min(m.selected, m.rows.size()); // rows.size() is the Close button
            mksm_live::holdGamePad(true);
            rl::SetExitKey(rl::KEY_NULL);
            std::fprintf(stderr, "[mksm] settings menu opened\n");
        }

        void closeMenu()
        {
            Menu &m = menu();
            m.open = false;
            m.releasing = true;
            m.releaseTime = 0.0f;
            if (m.dirty)
            {
                const bool saved = mksm_settings::save();
                std::fprintf(stderr, "[mksm] settings %s %s\n", saved ? "saved to" : "could not be saved to",
                             mksm_settings::path().string().c_str());
                m.dirty = false;
            }
        }

        // The keys and buttons the game reads (ps2_pad.cpp): the game gets its input back once none is held, so that
        // the key that closed the menu is not seen as a press, and Esc does not close the window on the way out.
        bool gameInputHeld()
        {
            static const int keys[] = {rl::KEY_UP,     rl::KEY_DOWN,       rl::KEY_LEFT,        rl::KEY_RIGHT, rl::KEY_W,
                                       rl::KEY_A,      rl::KEY_S,          rl::KEY_D,           rl::KEY_X,     rl::KEY_SPACE,
                                       rl::KEY_C,      rl::KEY_ESCAPE,     rl::KEY_Z,           rl::KEY_KP_0,  rl::KEY_V,
                                       rl::KEY_KP_1,   rl::KEY_Q,          rl::KEY_E,           rl::KEY_ENTER, rl::KEY_TAB,
                                       rl::KEY_LEFT_SHIFT, rl::KEY_RIGHT_SHIFT, rl::KEY_KP_ENTER, rl::KEY_BACKSPACE};
            for (int key : keys)
                if (rl::IsKeyDown(key))
                    return true;
            if (rl::IsGamepadAvailable(kGamepad))
                for (int button = 1; button <= rl::PAD_LAST; ++button)
                    if (rl::IsGamepadButtonDown(kGamepad, button))
                        return true;
            return false;
        }

        const rl::Font &font()
        {
            Menu &m = menu();
            if (!m.fontTried)
            {
                m.fontTried = true;
                std::vector<int> codepoints;
                for (int c = 32; c < 127; ++c)
                    codepoints.push_back(c);
                for (int c = 160; c < 256; ++c)
                    codepoints.push_back(c);
                const char *windows = std::getenv("WINDIR");
                const std::string fonts = std::string(windows ? windows : "C:\\Windows") + "\\Fonts\\";
                for (const char *name : {"georgiab.ttf", "timesbd.ttf", "arialbd.ttf"})
                {
                    const std::string file = fonts + name;
                    if (!std::filesystem::exists(file))
                        continue;
                    m.font = rl::LoadFontEx(file.c_str(), 64, codepoints.data(), static_cast<int>(codepoints.size()));
                    if (rl::IsFontValid(m.font))
                    {
                        rl::SetTextureFilter(m.font.texture, rl::kTextureFilterBilinear);
                        m.haveFont = true;
                        break;
                    }
                }
                if (!m.haveFont)
                    m.font = rl::GetFontDefault();
            }
            return m.font;
        }

        bool inside(const rl::Rectangle &rect, rl::Vector2 point)
        {
            return point.x >= rect.x && point.x < rect.x + rect.width && point.y >= rect.y &&
                   point.y < rect.y + rect.height;
        }

        void text(const char *value, float x, float y, float size, rl::Color color)
        {
            rl::DrawTextEx(font(), value, {std::round(x), std::round(y)}, size, size * 0.04f, color);
        }

        float textWidth(const char *value, float size) { return rl::MeasureTextEx(font(), value, size, size * 0.04f).x; }

        // Frame information for the frame-rate work (docs/QOL.md, section 2), a diagnostic of that phase, removed after
        // it: MKSM_FRAME_INFO=1 shows a small panel over the window (F3 hides and shows it) with the
        // game's displayed frames (its display buffer flips, timed on the host by patches/0079) and the window's
        // presented frames (the panel sits in the top right corner, clear of the game's health bar): their rates over the last second, the worst interval, and a graph of the last intervals
        // (16.7 and 33.3 ms marked).
        namespace frame_info
        {
            constexpr size_t kSamples = 180;
            struct State
            {
                bool enabled = false, shown = true, fontTried = false;
                rl::Font font{};
                float window[kSamples] = {};
                double windowTime[kSamples] = {};
                size_t windowCount = 0;
                double clock = 0.0;
            };

            State &state()
            {
                static State s = [] {
                    State made;
                    const char *flag = std::getenv("MKSM_FRAME_INFO");
                    made.enabled = flag && *flag && *flag != '0';
                    return made;
                }();
                return s;
            }

            const rl::Font &numbers()
            {
                State &s = state();
                if (!s.fontTried)
                {
                    s.fontTried = true;
                    const char *windows = std::getenv("WINDIR");
                    const std::string fonts = std::string(windows ? windows : "C:\\Windows") + "\\Fonts\\";
                    s.font = rl::GetFontDefault();
                    for (const char *name : {"consola.ttf", "arial.ttf"})
                    {
                        const std::string file = fonts + name;
                        if (!std::filesystem::exists(file))
                            continue;
                        rl::Font loaded = rl::LoadFontEx(file.c_str(), 32, nullptr, 0);
                        if (rl::IsFontValid(loaded))
                        {
                            rl::SetTextureFilter(loaded.texture, rl::kTextureFilterBilinear);
                            s.font = loaded;
                            break;
                        }
                    }
                }
                return s.font;
            }

            void label(const char *value, float x, float y, rl::Color color)
            {
                rl::DrawTextEx(numbers(), value, {std::round(x), std::round(y)}, 15.0f, 0.0f, color);
            }

            void draw(float windowWidth)
            {
                State &s = state();
                if (!s.enabled)
                    return;
                if (rl::IsKeyPressed(rl::KEY_F3))
                    s.shown = !s.shown;
                const float dt = rl::GetFrameTime();
                s.clock += dt;
                s.window[s.windowCount % kSamples] = dt * 1000.0f;
                s.windowTime[s.windowCount % kSamples] = s.clock;
                ++s.windowCount;
                if (!s.shown)
                    return;

                // the game's frames: intervals between flips, and how many in the last second
                uint64_t flips[kSamples + 1];
                const size_t n = ps2_frame_counter::recentFlipTimes(flips, kSamples + 1);
                const uint64_t now = ps2_frame_counter::steadyNanoseconds();
                std::vector<float> game;
                int gameLastSecond = 0;
                float gameWorst = 0.0f;
                for (size_t i = 0; i < n; ++i)
                {
                    if (now - flips[i] <= 1000000000ull)
                        ++gameLastSecond;
                    if (i == 0)
                        continue;
                    const float ms = static_cast<float>(flips[i] - flips[i - 1]) / 1.0e6f;
                    game.push_back(ms);
                    if (now - flips[i] <= 1000000000ull)
                        gameWorst = std::max(gameWorst, ms);
                }
                const bool stalled = n == 0 || now - flips[n - 1] > 250000000ull; // no new picture (a load, a pause)

                // the window's frames
                const size_t windowSamples = std::min(s.windowCount, kSamples);
                int windowLastSecond = 0;
                float windowWorst = 0.0f;
                for (size_t i = 0; i < windowSamples; ++i)
                {
                    const size_t at = (s.windowCount - 1 - i) % kSamples;
                    if (s.clock - s.windowTime[at] > 1.0)
                        break;
                    ++windowLastSecond;
                    windowWorst = std::max(windowWorst, s.window[at]);
                }

                const rl::Color ink{235, 235, 235, 255}, faint{150, 150, 150, 255}, grid{255, 255, 255, 50};
                const rl::Color gameColour{86, 156, 255, 255}, windowColour{255, 159, 64, 255};
                const float width = 300.0f, height = 128.0f, x = std::max(8.0f, windowWidth - width - 8.0f), y = 8.0f;
                rl::DrawRectangleRec({x, y, width, height}, {0, 0, 0, 170});
                char line[96];
                rl::DrawRectangleRec({x + 8.0f, y + 12.0f, 10.0f, 3.0f}, gameColour);
                std::snprintf(line, sizeof(line), "Game   %3d fps  worst %5.1f ms%s", gameLastSecond, gameWorst,
                              stalled ? "  (no new frame)" : "");
                label(line, x + 24.0f, y + 6.0f, ink);
                rl::DrawRectangleRec({x + 8.0f, y + 30.0f, 10.0f, 3.0f}, windowColour);
                std::snprintf(line, sizeof(line), "Window %3d fps  worst %5.1f ms", windowLastSecond, windowWorst);
                label(line, x + 24.0f, y + 24.0f, ink);

                // the graph: 0 to 50 ms, newest on the right
                const float gx = x + 30.0f, gy = y + 46.0f, gw = width - 38.0f, gh = height - 54.0f;
                const float top = 50.0f;
                auto toY = [&](float ms) { return gy + gh - std::min(ms, top) / top * gh; };
                for (float mark : {16.7f, 33.3f})
                {
                    rl::DrawLineEx({gx, toY(mark)}, {gx + gw, toY(mark)}, 1.0f, grid);
                    std::snprintf(line, sizeof(line), "%.0f", mark);
                    label(line, x + 6.0f, toY(mark) - 8.0f, faint);
                }
                auto series = [&](const float *values, size_t count, rl::Color colour) {
                    if (count < 2)
                        return;
                    const float step = gw / static_cast<float>(kSamples - 1);
                    const float start = gx + gw - step * static_cast<float>(count - 1);
                    for (size_t i = 1; i < count; ++i)
                        rl::DrawLineEx({start + step * (i - 1), toY(values[i - 1])}, {start + step * i, toY(values[i])},
                                       2.0f, colour);
                };
                std::vector<float> windowOrdered(windowSamples);
                for (size_t i = 0; i < windowSamples; ++i)
                    windowOrdered[i] = s.window[(s.windowCount - windowSamples + i) % kSamples];
                series(windowOrdered.data(), windowOrdered.size(), windowColour);
                series(game.data(), game.size(), gameColour);
            }
        }

        void arrow(float x, float y, float size, bool right, rl::Color color)
        {
            const float h = size * 0.5f;
            if (right) // counter-clockwise for raylib
                rl::DrawTriangle({x, y - h}, {x, y + h}, {x + h, y}, color);
            else
                rl::DrawTriangle({x + h, y - h}, {x, y}, {x + h, y + h}, color);
        }

        // One frame of the open menu: input, then drawing. picture is where the game's picture is in the window.
        void frame(const Ps2HostPictureRect &picture)
        {
            Menu &m = menu();
            const float dt = rl::GetFrameTime();
            const size_t closeIndex = m.rows.size();
            const size_t count = m.rows.size() + 1u;

            // the layout, scaled with the picture (a 480-line design)
            const float s = std::max(picture.height / 480.0f, 0.5f);
            const float panelWidth = std::min(560.0f * s, picture.width * 0.94f);
            const float rowHeight = 30.0f * s;
            const float titleSize = 30.0f * s;
            const float rowSize = 19.0f * s;
            const float smallSize = 14.0f * s;
            const float panelHeight = 64.0f * s + rowHeight * static_cast<float>(m.rows.size()) + 112.0f * s;
            const rl::Rectangle panel{picture.x + (picture.width - panelWidth) * 0.5f,
                                      picture.y + (picture.height - panelHeight) * 0.5f, panelWidth, panelHeight};
            const float rowsTop = panel.y + 64.0f * s;
            const float valueCenter = panel.x + panel.width * 0.72f;
            const float valueHalf = panel.width * 0.17f;
            auto rowRect = [&](size_t i)
            { return rl::Rectangle{panel.x + 12.0f * s, rowsTop + rowHeight * static_cast<float>(i), panel.width - 24.0f * s, rowHeight}; };
            const rl::Rectangle closeButton{panel.x + (panel.width - 140.0f * s) * 0.5f,
                                            rowsTop + rowHeight * static_cast<float>(m.rows.size()) + 52.0f * s, 140.0f * s,
                                            30.0f * s};

            // keyboard and gamepad
            const bool pad = rl::IsGamepadAvailable(kGamepad);
            auto pressed = [&](int key, int alternate, int button)
            {
                return rl::IsKeyPressed(key) || rl::IsKeyPressedRepeat(key) ||
                       (alternate && (rl::IsKeyPressed(alternate) || rl::IsKeyPressedRepeat(alternate))) ||
                       (pad && button && rl::IsGamepadButtonPressed(kGamepad, button));
            };
            int vertical = 0;
            int horizontal = 0;
            if (pressed(rl::KEY_UP, rl::KEY_W, rl::PAD_UP))
                vertical = -1;
            if (pressed(rl::KEY_DOWN, rl::KEY_S, rl::PAD_DOWN))
                vertical = 1;
            if (pressed(rl::KEY_LEFT, rl::KEY_A, rl::PAD_LEFT))
                horizontal = -1;
            if (pressed(rl::KEY_RIGHT, rl::KEY_D, rl::PAD_RIGHT))
                horizontal = 1;
            if (pad) // the left stick, with a repeat
            {
                const float x = rl::GetGamepadAxisMovement(kGamepad, rl::kGamepadAxisLeftX);
                const float y = rl::GetGamepadAxisMovement(kGamepad, rl::kGamepadAxisLeftY);
                int direction = 0;
                if (std::fabs(y) > 0.6f && std::fabs(y) >= std::fabs(x))
                    direction = y < 0.0f ? 1 : 2;
                else if (std::fabs(x) > 0.6f)
                    direction = x < 0.0f ? 3 : 4;
                if (direction != m.stickDirection)
                {
                    m.stickDirection = direction;
                    m.stickRepeat = 0.4f;
                }
                else if (direction != 0 && (m.stickRepeat -= dt) <= 0.0f)
                    m.stickRepeat = 0.12f;
                else
                    direction = 0;
                if (direction == 1)
                    vertical = -1;
                else if (direction == 2)
                    vertical = 1;
                else if (direction == 3)
                    horizontal = -1;
                else if (direction == 4)
                    horizontal = 1;
            }
            const bool confirm = rl::IsKeyPressed(rl::KEY_ENTER) || rl::IsKeyPressed(rl::KEY_KP_ENTER) ||
                                 rl::IsKeyPressed(rl::KEY_SPACE) || rl::IsKeyPressed(rl::KEY_X) ||
                                 (pad && rl::IsGamepadButtonPressed(kGamepad, rl::PAD_CROSS));
            const bool back = rl::IsKeyPressed(rl::KEY_ESCAPE) || rl::IsKeyPressed(rl::KEY_BACKSPACE) ||
                              rl::IsKeyPressed(rl::KEY_F2) || rl::IsKeyPressed(rl::KEY_C) ||
                              (pad && (rl::IsGamepadButtonPressed(kGamepad, rl::PAD_CIRCLE) ||
                                       rl::IsGamepadButtonPressed(kGamepad, rl::PAD_START)));
            if (vertical != 0)
                m.selected = (m.selected + count + static_cast<size_t>(vertical + static_cast<int>(count))) % count;
            if (horizontal != 0 && m.selected < closeIndex)
                change(m.rows[m.selected], horizontal, false);

            // the mouse
            const rl::Vector2 mouse = rl::GetMousePosition();
            const bool click = rl::IsMouseButtonPressed(rl::kMouseLeft);
            int hovered = -1;
            for (size_t i = 0; i < m.rows.size(); ++i)
                if (inside(rowRect(i), mouse))
                    hovered = static_cast<int>(i);
            if (inside(closeButton, mouse))
                hovered = static_cast<int>(closeIndex);
            static rl::Vector2 lastMouse{-1.0f, -1.0f};
            const bool mouseMoved = mouse.x != lastMouse.x || mouse.y != lastMouse.y;
            lastMouse = mouse;
            if (hovered >= 0 && (mouseMoved || click))
                m.selected = static_cast<size_t>(hovered);
            bool closing = back;
            if (hovered >= 0 && static_cast<size_t>(hovered) < closeIndex)
            {
                Row &row = m.rows[static_cast<size_t>(hovered)];
                const float wheel = rl::GetMouseWheelMove();
                if (wheel != 0.0f)
                    change(row, wheel > 0.0f ? 1 : -1, false);
                // the left arrow goes back; anywhere else on the row goes forward, round to the first value
                const bool leftArrow = mouse.x >= valueCenter - valueHalf - 20.0f * s && mouse.x < valueCenter - valueHalf * 0.5f;
                if (click)
                    change(row, leftArrow ? -1 : 1, !leftArrow);
            }
            if (hovered == static_cast<int>(closeIndex) && click)
                closing = true;
            if (confirm)
            {
                if (m.selected == closeIndex)
                    closing = true;
                else
                    change(m.rows[m.selected], 1, true);
            }

            // drawing
            rl::DrawRectangleRec({picture.x, picture.y, picture.width, picture.height}, kShade);
            rl::DrawRectangleRounded(panel, 0.04f, 8, kPanel);
            rl::DrawRectangleRoundedLinesEx(panel, 0.04f, 8, 2.0f * s, kGold);
            const rl::Rectangle inner{panel.x + 5.0f * s, panel.y + 5.0f * s, panel.width - 10.0f * s, panel.height - 10.0f * s};
            rl::DrawRectangleRoundedLinesEx(inner, 0.04f, 8, 1.0f, kGoldDim);
            const char *title = "PC SETTINGS";
            text(title, panel.x + (panel.width - textWidth(title, titleSize)) * 0.5f, panel.y + 16.0f * s, titleSize, kGold);
            rl::DrawRectangleRec({panel.x + panel.width * 0.2f, panel.y + 52.0f * s, panel.width * 0.6f, 1.0f * s}, kGoldDim);

            for (size_t i = 0; i < m.rows.size(); ++i)
            {
                const Row &row = m.rows[i];
                const rl::Rectangle rect = rowRect(i);
                if (i == m.selected)
                {
                    rl::DrawRectangleRec(rect, kSelected);
                    rl::DrawRectangleRec({rect.x, rect.y, 3.0f * s, rect.height}, kGold);
                }
                else if (static_cast<int>(i) == hovered)
                    rl::DrawRectangleRec(rect, kHover);
                const float textY = rect.y + (rect.height - rowSize) * 0.5f;
                text(row.label, rect.x + 14.0f * s, textY, rowSize, i == m.selected ? kText : kTextDim);
                const std::string &label = row.choices[row.current].label;
                const rl::Color valueColor = i == m.selected ? kGold : kText;
                text(label.c_str(), valueCenter - textWidth(label.c_str(), rowSize) * 0.5f, textY, rowSize, valueColor);
                const float arrowY = rect.y + rect.height * 0.5f;
                const rl::Color arrowColor = i == m.selected ? kGold : kGoldDim;
                if (row.current > 0)
                    arrow(valueCenter - valueHalf - 10.0f * s, arrowY, 11.0f * s, false, arrowColor);
                if (row.current + 1u < row.choices.size())
                    arrow(valueCenter + valueHalf + 4.5f * s, arrowY, 11.0f * s, true, arrowColor);
                if (row.apply == Apply::NextStart && row.choices[row.current].value != row.startValue)
                    text("*", rect.x + rect.width - 14.0f * s, textY, rowSize, kGold);
            }

            // the help line for the selected row
            const float helpY = rowsTop + rowHeight * static_cast<float>(m.rows.size()) + 10.0f * s;
            std::string help;
            if (m.selected < closeIndex)
            {
                const Row &row = m.rows[m.selected];
                help = row.help;
                if (mksm_settings::overriddenByEnvironment(row.key))
                    help += " An environment variable sets it at the start.";
                else if (row.apply == Apply::NextStart)
                    help += " Applies at the next start.";
            }
            else
                help = "Saves the settings and returns to the game.";
            if (m.statusTime > 0.0f)
            {
                help = m.status;
                m.statusTime -= dt;
            }
            // in two lines when it is wider than the panel
            std::string lines[2] = {help, {}};
            const float helpWidth = panel.width - 40.0f * s;
            if (textWidth(help.c_str(), smallSize) > helpWidth)
                for (size_t cut = help.rfind(' '); cut != std::string::npos && cut > 0; cut = help.rfind(' ', cut - 1u))
                    if (textWidth(help.substr(0, cut).c_str(), smallSize) <= helpWidth)
                    {
                        lines[0] = help.substr(0, cut);
                        lines[1] = help.substr(cut + 1u);
                        break;
                    }
            for (int line = 0; line < 2; ++line)
                if (!lines[line].empty())
                    text(lines[line].c_str(), panel.x + (panel.width - textWidth(lines[line].c_str(), smallSize)) * 0.5f,
                         helpY + static_cast<float>(line) * 17.0f * s, smallSize, kTextDim);

            const bool closeSelected = m.selected == closeIndex;
            rl::DrawRectangleRounded(closeButton, 0.3f, 6, closeSelected ? kSelected : rl::Color{40, 26, 20, 230});
            rl::DrawRectangleRoundedLinesEx(closeButton, 0.3f, 6, 1.5f * s, closeSelected ? kGold : kGoldDim);
            const char *closeLabel = "Close";
            text(closeLabel, closeButton.x + (closeButton.width - textWidth(closeLabel, rowSize)) * 0.5f,
                 closeButton.y + (closeButton.height - rowSize) * 0.5f, rowSize, closeSelected ? kGold : kText);
            const char *keys = "Arrows: choose     Enter: change     Esc: close";
            text(keys, panel.x + (panel.width - textWidth(keys, smallSize)) * 0.5f, panel.y + panel.height - 22.0f * s,
                 smallSize, kGoldDim);

            if (closing)
                closeMenu();
        }

        void menuOverlay(const Ps2HostPictureRect &picture)
        {
            Menu &m = menu();
            if (m.open)
            {
                frame(picture);
                return;
            }
            if (m.releasing)
            {
                m.releaseTime += rl::GetFrameTime();
                if (!gameInputHeld() || m.releaseTime > 2.0f)
                {
                    m.releasing = false;
                    mksm_live::holdGamePad(false);
                    rl::SetExitKey(rl::KEY_ESCAPE);
                }
                return;
            }
            if (rl::IsKeyPressed(rl::KEY_F2))
                openMenu();
        }

        void overlay(float windowWidth, float, const Ps2HostPictureRect &picture)
        {
            menuOverlay(picture);
            frame_info::draw(windowWidth);
        }
    }
}

void mksmInstallSettingsMenu() { ps2SetHostOverlay(mksm_settings_menu::overlay); }
