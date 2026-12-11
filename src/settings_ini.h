// The settings file's table and text format (docs/QOL.md, section 1), shared by the game (z_settings.cpp) and the
// launcher (launcher/). No Windows dependencies: tested by launcher/tests.
#pragma once

#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace mksm_settings
{
    struct Setting
    {
        const char *key;          // section.name
        const char *environment;  // the variable it stands for; empty for a setting only the launcher reads
        const char *defaultValue; // the behavior with the variable unset
        const char *comment;
    };

    // The defaults are what the port does with the variable unset; a value equal to its default sets nothing.
    inline constexpr Setting kSettings[] = {
        {"display.fullscreen", "MKSM_FULLSCREEN", "0", "1: the window fills the monitor, without borders (F11 switches)"},
        {"display.aspect", "MKSM_ASPECT", "4:3", "4:3, 16:9 or any w:h (widens the 3D view too), or window (fills the window)"},
        {"display.filter", "MKSM_FILTER", "bilinear", "bilinear or nearest: how the picture is scaled to the window"},
        {"display.deinterlace", "MKSM_DEINTERLACE", "1", "1 weaves the two fields into one picture, 0 shows them one by one"},
        {"display.supersampling", "PS2X_GS_SSAA", "1", "1, 2, 4, 8 or 16: samples a pixel (the GPU's work grows with it)"},
        {"display.progressive", "PS2X_GS_PROGRESSIVE", "0", "1: a progressive picture at twice the resolution (needs supersampling 4 or more)"},
        {"display.framerate", "MKSM_FRAMERATE", "60", "60 (one window frame per game frame), 120, 240, or monitor (the monitor's refresh rate); the game runs at 60 either way"},
        {"display.monitor", "MKSM_MONITOR", "0", "the monitor the window opens on: 1 the primary, 2 and up the others from left to right; 0 lets Windows choose"},
        {"audio.volume", "MKSM_VOLUME", "100", "0 to 100 (percent)"},
        {"game.language", "MKSM_LANGUAGE", "en", "en, fr, it, de, es, or the name of a text pack in Packs/lang (docs/TRANSLATING.md)"},
        {"game.skip_movies", "MKSM_SKIP_MOVIES", "0", "1 skips the movies"},
        {"game.pc_text", "MKSM_PC_TEXT", "1", "1 rewords the text that names the PS2's hardware (memory card, DUALSHOCK 2) for a PC game, 0 keeps the original"},
        {"game.continue", "MKSM_CONTINUE", "1", "1 adds the main menu's Continue and Quit Game rows, 0 removes them"},
        {"game.iso", "MKSM_ISO", "", "the disc image the game files were installed from (the game reads a few sectors from it)"},
        {"launcher.close_on_play", "", "1", "1 closes the launcher when the game starts"},
    };

    inline const Setting *findSetting(const std::string &key)
    {
        for (const Setting &setting : kSettings)
            if (key == setting.key)
                return &setting;
        return nullptr;
    }

    inline std::string trimmed(const std::string &text)
    {
        const size_t first = text.find_first_not_of(" \t\r");
        if (first == std::string::npos)
            return {};
        return text.substr(first, text.find_last_not_of(" \t\r") - first + 1u);
    }

    // The values a file's text holds, by key ("display.aspect"); unknown keys are listed apart.
    struct Parsed
    {
        std::map<std::string, std::string> values;
        std::vector<std::string> unknown;
    };

    inline Parsed parseText(std::string content)
    {
        Parsed parsed;
        if (content.compare(0, 3, "\xEF\xBB\xBF") == 0)
            content.erase(0, 3);
        std::string section;
        for (size_t start = 0; start < content.size();)
        {
            size_t end = content.find('\n', start);
            if (end == std::string::npos)
                end = content.size();
            const std::string line = trimmed(content.substr(start, end - start));
            start = end + 1u;
            if (line.empty() || line[0] == '#' || line[0] == ';')
                continue;
            if (line.front() == '[' && line.back() == ']')
            {
                section = trimmed(line.substr(1, line.size() - 2u));
                continue;
            }
            const size_t equals = line.find('=');
            if (equals == std::string::npos)
                continue;
            const std::string key = section + "." + trimmed(line.substr(0, equals));
            if (!findSetting(key))
            {
                parsed.unknown.push_back(key);
                continue;
            }
            parsed.values[key] = trimmed(line.substr(equals + 1u));
        }
        return parsed;
    }

    // A value from the map, or the setting's default when it is missing or empty.
    inline std::string valueOr(const std::map<std::string, std::string> &values, const Setting &setting)
    {
        auto it = values.find(setting.key);
        return it != values.end() && !it->second.empty() ? it->second : setting.defaultValue;
    }

    // The whole file's text, every setting with its comment, in the table's order.
    inline std::string renderText(const std::map<std::string, std::string> &values)
    {
        std::string text = "# Wu Shi Recomp settings. The settings menu and the launcher write this file; it can be edited by hand too.\n"
                           "# An environment variable of the same meaning (named beside each setting) wins over it.\n";
        std::string section;
        for (const Setting &setting : kSettings)
        {
            const std::string key = setting.key;
            const std::string thisSection = key.substr(0, key.find('.'));
            if (thisSection != section)
            {
                text += "\n[" + thisSection + "]\n";
                section = thisSection;
            }
            text += std::string("# ") + setting.comment;
            if (*setting.environment)
                text += std::string(" (") + setting.environment + ")";
            text += "\n" + key.substr(key.find('.') + 1u) + " = " + valueOr(values, setting) + "\n";
        }
        return text;
    }
}
