// Standalone test of src/settings_ini.h (the settings file's table and text format, shared by the game and the
// launcher). Plain C++17, no dependencies:
//   g++ -std=c++17 -I src tools/tests/settings_ini_test.cpp -o /tmp/settings_ini_test && /tmp/settings_ini_test
// Cases marked QUIRK pin down today's behavior, which docs/research/2026-12-12-settings-review.md lists as a
// finding: changing it is a decision, not a fix.
#include "settings_ini.h"

#include <cstdio>

using namespace mksm_settings;

static int g_failures = 0, g_checks = 0;
#define CHECK(cond)                                                             \
    do                                                                          \
    {                                                                           \
        ++g_checks;                                                             \
        if (!(cond))                                                            \
        {                                                                       \
            ++g_failures;                                                       \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
        }                                                                       \
    } while (0)

int main()
{
    // the table: unique keys, "section.name" form, defaults that are not the environment's "unset"
    for (size_t i = 0; i < sizeof(kSettings) / sizeof(kSettings[0]); ++i)
    {
        const std::string key = kSettings[i].key;
        CHECK(key.find('.') != std::string::npos && key.find('.') == key.rfind('.'));
        CHECK(findSetting(key) == &kSettings[i]); // the first match is itself: no duplicate key
        CHECK(*kSettings[i].comment != 0);
    }
    CHECK(findSetting("display.aspect") && std::string(findSetting("display.aspect")->defaultValue) == "4:3");
    CHECK(!findSetting("display.nope"));
    CHECK(!findSetting(""));

    // trimmed
    CHECK(trimmed("  a b \t\r") == "a b");
    CHECK(trimmed(" \t\r").empty());
    CHECK(trimmed("").empty());

    // an empty file and a file of comments: nothing read
    CHECK(parseText("").values.empty());
    CHECK(parseText("# c\n; c\n\n   \n").values.empty());

    // a value, with spaces around the equals sign and inside the value kept inside
    {
        Parsed p = parseText("[game]\nlanguage =  fr  \niso = C:\\My Games\\disc image.iso\n");
        CHECK(p.values["game.language"] == "fr");
        CHECK(p.values["game.iso"] == "C:\\My Games\\disc image.iso");
        CHECK(p.unknown.empty());
    }
    // CRLF, and a BOM
    {
        Parsed p = parseText("\xEF\xBB\xBF[display]\r\naspect=16:9\r\n[game]\r\nclassic=1\r\n");
        CHECK(p.values.size() == 2);
        CHECK(p.values["display.aspect"] == "16:9");
        CHECK(p.values["game.classic"] == "1");
    }
    // a line without a final newline
    CHECK(parseText("[display]\naspect=window").values["display.aspect"] == "window");
    // unknown keys are listed with their section, unknown sections too; known keys around them are kept
    {
        Parsed p = parseText("[display]\nbogus=1\naspect=16:9\n[nowhere]\nx=y\n");
        CHECK(p.values.size() == 1);
        CHECK(p.unknown.size() == 2 && p.unknown[0] == "display.bogus" && p.unknown[1] == "nowhere.x");
    }
    // the same key twice: the last wins
    CHECK(parseText("[display]\naspect=1:1\naspect=16:9\n").values["display.aspect"] == "16:9");
    // a section name is trimmed, and is case sensitive
    CHECK(parseText("[ display ]\naspect=16:9\n").values.count("display.aspect") == 1);
    CHECK(parseText("[Display]\naspect=16:9\n").values.empty()); // QUIRK: reported as unknown
    // comment lines are dropped, also an indented one; a '#' after a value is part of the value
    CHECK(parseText("[game]\n  # language=fr\nlanguage=de # note\n").values["game.language"] == "de # note"); // QUIRK
    // a line with no '=' and a key before any section
    CHECK(parseText("[game]\nlanguage\n").values.empty());
    {
        Parsed p = parseText("aspect=16:9\n"); // no section: the key is ".aspect"
        CHECK(p.values.empty() && p.unknown.size() == 1 && p.unknown[0] == ".aspect");
    }
    // a value holding '=' keeps what follows the first one
    CHECK(parseText("[game]\niso=a=b\n").values["game.iso"] == "a=b");
    // an empty value is read as empty, and valueOr falls back to the default
    {
        Parsed p = parseText("[display]\naspect=\n");
        CHECK(p.values.count("display.aspect") == 1 && p.values["display.aspect"].empty());
        CHECK(valueOr(p.values, *findSetting("display.aspect")) == "4:3");
        CHECK(valueOr({}, *findSetting("display.filter")) == "bilinear");
        CHECK(valueOr({{"display.filter", "nearest"}}, *findSetting("display.filter")) == "nearest");
    }
    // a line holding only "[" or "]" is not a section
    CHECK(parseText("[\n]\n").values.empty());
    CHECK(parseText("[]\nx=1\n").unknown.size() == 1);

    // renderText: every setting once, comments, sections, the environment variable named, defaults for missing keys
    {
        const std::string text = renderText({});
        CHECK(text.rfind("# Wu Shi Recomp settings.", 0) == 0);
        for (const Setting &setting : kSettings)
        {
            const std::string key = setting.key;
            const std::string name = key.substr(key.find('.') + 1u);
            CHECK(text.find("\n" + name + " = " + setting.defaultValue + "\n") != std::string::npos);
            if (*setting.environment)
                CHECK(text.find(std::string("(") + setting.environment + ")") != std::string::npos);
        }
        CHECK(text.find("\n[display]\n") != std::string::npos);
        CHECK(text.find("\n[game]\n") != std::string::npos);
        CHECK(text.find("\n[launcher]\n") != std::string::npos);
        CHECK(text.find("\r") == std::string::npos); // written with LF only
    }
    // a round trip keeps every value; unknown values in the map are not written (QUIRK: dropped on the next save)
    {
        std::map<std::string, std::string> values{{"display.aspect", "21:9"}, {"game.language", "pt"},
                                                  {"game.iso", "D:\\a b\\c.iso"}, {"nothing.here", "x"}};
        const std::string text = renderText(values);
        CHECK(text.find("nothing") == std::string::npos);
        Parsed again = parseText(text);
        CHECK(again.unknown.empty());
        CHECK(again.values["display.aspect"] == "21:9");
        CHECK(again.values["game.language"] == "pt");
        CHECK(again.values["game.iso"] == "D:\\a b\\c.iso");
        CHECK(again.values["display.filter"] == "bilinear"); // a default written out
        CHECK(renderText(again.values) == text);             // stable: a second save changes nothing
    }
    // a comment of the setting contains no '=' that could be misread, and the file parses without unknown keys
    CHECK(parseText(renderText({})).unknown.empty());

    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
