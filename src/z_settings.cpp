// The PC settings file (docs/QOL.md, section 1). settings.ini sits in the folder that holds the game folder (beside
// Packs/; MKSM_SETTINGS=<file> names another). It is read when the program starts, before main(): each setting whose
// value differs from its default sets the environment variable the port already reads (MKSM_ASPECT, PS2X_GS_SSAA...),
// unless that variable is set already, so the environment still wins for tests and the code that reads the options
// is unchanged. The settings menu changes values and writes the file again (save()).
#include "settings_file.h"
#include "settings_ini.h"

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
        std::filesystem::path g_path;
        std::map<std::string, std::string> g_values;   // from the file or changed since
        std::map<std::string, bool> g_fromEnvironment; // the variable was set before start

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

        // Classic mode (game.classic, MKSM_CLASSIC=1): the switches of the port's changes to the menus and text, each
        // left as it is when its own variable is set
        void applyClassicMode()
        {
            const char *classic = std::getenv("MKSM_CLASSIC");
            if (!classic || *classic != '1')
                return;
            static const char *const kOriginal[][2] = {{"MKSM_PC_TEXT", "0"},    {"MKSM_CONTINUE", "0"},
                                                       {"MKSM_FONT_LABELS", "0"}, {"MKSM_PC_OPTIONS", "0"},
                                                       {"MKSM_BOOT_MESSAGES", "1"}};
            for (const auto &setting : kOriginal)
                if (!std::getenv(setting[0]))
                    _putenv_s(setting[0], setting[1]);
            std::fprintf(stderr, "[mksm] settings: Classic mode, the game's menus and text as they were made\n");
        }

        void load()
        {
            g_path = findPath();
            for (const Setting &setting : kSettings)
                g_fromEnvironment[setting.key] = *setting.environment && std::getenv(setting.environment) != nullptr;

            FILE *file = _wfopen(g_path.wstring().c_str(), L"rb");
            if (!file)
            {
                applyClassicMode(); // no file yet: every setting at its default (MKSM_CLASSIC may still be set)
                return;
            }
            std::string content;
            char buffer[4096];
            for (size_t n; (n = std::fread(buffer, 1, sizeof(buffer), file)) > 0;)
                content.append(buffer, n);
            std::fclose(file);

            const Parsed parsed = parseText(content);
            for (const std::string &key : parsed.unknown)
                std::fprintf(stderr, "[mksm] settings: unknown setting %s, skipped\n", key.c_str());
            unsigned applied = 0;
            for (const auto &[key, value] : parsed.values)
            {
                g_values[key] = value;
                const Setting *setting = findSetting(key);
                if (*setting->environment && value != setting->defaultValue && !value.empty() && !g_fromEnvironment[key])
                {
                    _putenv_s(setting->environment, value.c_str());
                    ++applied;
                }
            }
            std::fprintf(stderr, "[mksm] settings: %s (%u changed from their defaults)\n", g_path.string().c_str(), applied);
            applyClassicMode();
        }

        struct Loader
        {
            Loader() { load(); }
        } g_loader; // before main(): the environment is ready before anything reads it
    }

    const std::filesystem::path &path() { return g_path; }

    std::string value(const std::string &key)
    {
        const Setting *setting = findSetting(key);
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
        if (!findSetting(key))
            return false;
        g_values[key] = value;
        return true;
    }

    bool overriddenByEnvironment(const std::string &key) { return g_fromEnvironment[key]; }

    bool save()
    {
        const std::string text = renderText(g_values);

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
