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
        {"display.supersampling", "PS2X_GS_SSAA", "1", "1, 2, 4, 8 or 16: samples a pixel (the GPU's work grows with it)"},
        {"display.resolution", "PS2X_GS_RESOLUTION", "1", "1 or 2: the picture's resolution; 2 is twice as wide and sharp, still woven from the two fields (super-sampling 4 or more is used)"},
        {"display.framerate", "MKSM_FRAMERATE", "60", "60 (one window frame per game frame), 120, 240, or monitor (the monitor's refresh rate); the game runs at 60 either way"},
        {"display.monitor", "MKSM_MONITOR", "0", "the monitor the window opens on: 1 the primary, 2 and up the others from left to right; 0 lets Windows choose"},
        {"game.language", "MKSM_LANGUAGE", "en", "en, fr, it, de, es, or the name of a text pack in Packs/lang (docs/TRANSLATING.md)"},
        {"game.classic", "MKSM_CLASSIC", "0", "1: Classic mode, the game as it was made, without the port's changes to its menus and text (no Continue or Quit Game rows, no PC settings rows, the original wording, label pictures and boot messages)"},
        {"game.iso", "MKSM_ISO", "", "the disc image the game files were installed from (the game reads a few sectors from it)"},
        {"launcher.close_on_play", "", "1", "1 closes the launcher when the game starts"},
        {"launcher.reopen_after_game", "", "1", "1: a launcher closed for the game (or the game started by Steam) opens again when the game closes"},
        {"launcher.update_reminders", "", "1", "1: when the launcher starts and a new release is out, it asks to update (0 after Never remind me)"},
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
