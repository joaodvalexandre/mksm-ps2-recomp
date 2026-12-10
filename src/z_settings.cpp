// The PC settings file (docs/QOL.md, section 1). settings.ini sits in the folder that holds the game folder (beside
// Packs/; MKSM_SETTINGS=<file> names another). It is read when the program starts, before main(): each setting whose
// value differs from its default sets the environment variable the port already reads (MKSM_ASPECT, PS2X_GS_SSAA...),
// unless that variable is set already, so the environment still wins for tests and the code that reads the options
// is unchanged. The settings menu changes values and writes the file again (save()).
#include "settings_file.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <system_error>
#include <vector>

namespace mksm_settings
{
    namespace
    {
        struct Setting
        {
            const char *key;          // section.name
            const char *environment;  // the variable it stands for
            const char *defaultValue; // the behavior with the variable unset
            const char *comment;
        };

        // The defaults are what the port does with the variable unset; a value equal to its default sets nothing.
        constexpr Setting kSettings[] = {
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
        };

        std::filesystem::path g_path;
        std::map<std::string, std::string> g_values;   // from the file or changed since
        std::map<std::string, bool> g_fromEnvironment; // the variable was set before start

        const Setting *find(const std::string &key)
        {
            for (const Setting &setting : kSettings)
                if (key == setting.key)
                    return &setting;
            return nullptr;
        }

        std::string trimmed(const std::string &text)
        {
            const size_t first = text.find_first_not_of(" \t\r");
            if (first == std::string::npos)
                return {};
            return text.substr(first, text.find_last_not_of(" \t\r") - first + 1u);
        }

        std::filesystem::path findPath()
        {
            if (const char *named = std::getenv("MKSM_SETTINGS"); named && *named)
                return std::filesystem::path(named);
            // The runner's first argument is the game's ELF, in the game folder.
            std::filesystem::path elf;
            if (__wargv && __argc > 1 && __wargv[1])
                elf = std::filesystem::path(__wargv[1]);
            else if (__argv && __argc > 1 && __argv[1])
                elf = std::filesystem::path(__argv[1]);
            if (elf.empty())
                return std::filesystem::path("settings.ini");
            std::error_code error;
            const std::filesystem::path game = std::filesystem::absolute(elf, error).parent_path();
            return game.parent_path() / "settings.ini";
        }

        void load()
        {
            g_path = findPath();
            for (const Setting &setting : kSettings)
                g_fromEnvironment[setting.key] = std::getenv(setting.environment) != nullptr;

            FILE *file = _wfopen(g_path.wstring().c_str(), L"rb");
            if (!file)
                return; // no file yet: every setting at its default
            std::string content;
            char buffer[4096];
            for (size_t n; (n = std::fread(buffer, 1, sizeof(buffer), file)) > 0;)
                content.append(buffer, n);
            std::fclose(file);
            if (content.compare(0, 3, "\xEF\xBB\xBF") == 0)
                content.erase(0, 3);

            std::string section;
            unsigned applied = 0;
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
                const Setting *setting = find(key);
                if (!setting)
                {
                    std::fprintf(stderr, "[mksm] settings: unknown setting %s, skipped\n", key.c_str());
                    continue;
                }
                const std::string value = trimmed(line.substr(equals + 1u));
                g_values[key] = value;
                if (value != setting->defaultValue && !value.empty() && !g_fromEnvironment[key])
                {
                    _putenv_s(setting->environment, value.c_str());
                    ++applied;
                }
            }
            std::fprintf(stderr, "[mksm] settings: %s (%u changed from their defaults)\n", g_path.string().c_str(), applied);
        }

        struct Loader
        {
            Loader() { load(); }
        } g_loader; // before main(): the environment is ready before anything reads it
    }

    const std::filesystem::path &path() { return g_path; }

    std::string value(const std::string &key)
    {
        const Setting *setting = find(key);
        if (!setting)
            return {};
        if (g_fromEnvironment[key])
            if (const char *environment = std::getenv(setting->environment))
                return environment;
        auto it = g_values.find(key);
        return it != g_values.end() && !it->second.empty() ? it->second : setting->defaultValue;
    }

    bool setValue(const std::string &key, const std::string &value)
    {
        if (!find(key))
            return false;
        g_values[key] = value;
        return true;
    }

    bool overriddenByEnvironment(const std::string &key) { return g_fromEnvironment[key]; }

    bool save()
    {
        std::string text = "# Wu Shi Recomp settings. The settings menu writes this file; it can be edited by hand too.\n"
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
            auto it = g_values.find(key);
            const std::string value = it != g_values.end() && !it->second.empty() ? it->second : setting.defaultValue;
            text += std::string("# ") + setting.comment + " (" + setting.environment + ")\n";
            text += key.substr(key.find('.') + 1u) + " = " + value + "\n";
        }

        std::filesystem::path temporary = g_path;
        temporary += L".tmp";
        FILE *file = _wfopen(temporary.wstring().c_str(), L"wb");
        if (!file)
            return false;
        const bool written = std::fwrite(text.data(), 1, text.size(), file) == text.size();
        const bool closed = std::fclose(file) == 0;
        std::error_code error;
        if (!written || !closed)
        {
            std::filesystem::remove(temporary, error);
            return false;
        }
        std::filesystem::rename(temporary, g_path, error); // replaces the old file
        if (error)
        {
            std::filesystem::remove(temporary, error);
            return false;
        }
        return true;
    }
}
