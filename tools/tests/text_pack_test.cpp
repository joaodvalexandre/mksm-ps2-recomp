// Standalone test of src/text_pack.h (the text pack parser of the override module). Plain C++17, no dependencies:
//   g++ -std=c++17 -I src tools/tests/text_pack_test.cpp -o /tmp/text_pack_test && /tmp/text_pack_test
// All packs are written here; no game text. Cases marked QUIRK pin down today's behavior, which the review of
// 2026-12-09 (docs/research/2026-12-09-text-pack-review.md) lists as a finding: changing it is a decision, not a fix.
#include "text_pack.h"

#include <cstdio>
#include <vector>

using namespace mksm_text;

static int g_failures = 0, g_checks = 0;
#define CHECK(cond)                                                                                  \
    do                                                                                               \
    {                                                                                                \
        ++g_checks;                                                                                  \
        if (!(cond))                                                                                 \
        {                                                                                            \
            ++g_failures;                                                                            \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                              \
        }                                                                                            \
    } while (0)

static std::vector<std::string> g_log;
static Log logger() { return [](const std::string &m) { g_log.push_back(m); }; }
static std::string dec(const std::string &v) { g_log.clear(); return decodePackValue(v, "t:1", logger()); }
static TextPack parse(const std::string &content) { g_log.clear(); return parseTextPack(content, "p.txt", "xx", logger()); }

int main()
{
    // escapes
    CHECK(dec("a\\nb\\tc\\\\d") == "a\nb\tc\\d");
    CHECK(dec("\\sx\\s") == " x ");
    CHECK(dec("\\x41\\xe3\\xE3") == std::string("A\xE3\xE3"));
    CHECK(dec("end\\x") == "end\\x");        // \x at the end is kept as written
    CHECK(dec("end\\x4") == "end\\x4");      // one digit only
    CHECK(dec("\\xZZ") == "\\xZZ");
    CHECK(dec("\\q") == "\\q");              // unknown escape kept
    CHECK(dec("tail\\") == "tail\\");        // a lone backslash at the end
    CHECK(dec("100%d %s") == "100%d %s");
    CHECK(g_log.empty());

    // UTF-8 to Latin-1
    CHECK(dec("\xC3\xA3o") == std::string("\xE3o"));                    // a with tilde
    CHECK(dec("\xC2\xAB\xC2\xBB") == std::string("\xAB\xBB"));          // guillemets
    CHECK(dec("\xE2\x80\x99s \xE2\x80\x9Cq\xE2\x80\x9D \xE2\x80\x93 \xE2\x80\xA6") == "'s \"q\" - ...");
    CHECK(dec("\xE2\x82\xAC") == "?");                                  // euro sign: not Latin-1
    CHECK(g_log.size() == 1 && g_log[0] == "[mksm-text] t:1: a character outside Latin-1 became \"?\"");
    CHECK(dec("\xE2\x82\xAC\xE2\x82\xAC") == "??" && g_log.size() == 1); // warned once a value
    CHECK(dec("\xF0\x9F\x98\x80") == "?");                              // 4 bytes
    CHECK(dec("\xC0\x80") == "?");                                      // overlong NUL becomes "?", never a NUL

    // QUIRK: UTF-8 is not validated. A lead byte at the end of the value is kept as a Latin-1 byte, a lead byte
    // followed by an ASCII character swallows that character, and a stray continuation byte is kept as it is.
    CHECK(dec("x\xC3") == std::string("x\xC3"));
    CHECK(dec("\xC3(") == std::string("\xE8"));                         // "(" (0x28) lost: 0xC3 0x28 -> U+00E8
    CHECK(dec("\xA9") == std::string("\xA9"));
    // QUIRK: \x00 puts a NUL in the string (the game reads it with strlen: the string ends there).
    CHECK(dec("a\\x00b") == std::string("a\0b", 3));
    // QUIRK: a backslash before a multi-byte character keeps the backslash and the raw UTF-8 bytes (no conversion).
    CHECK(dec("\\\xC3\xA9") == std::string("\\\xC3\xA9"));

    // encode and round trip
    CHECK(encodePackValue(" a ") == "\\sa\\s");
    CHECK(encodePackValue("a b") == "a b");
    CHECK(encodePackValue("x\ny\tz\\") == "x\\ny\\tz\\\\");
    CHECK(encodePackValue(std::string("\x01\r", 2)) == "\\x01\\x0D");
    CHECK(encodePackValue("\xE3") == "\xC3\xA3");
    {
        std::string all;
        for (int c = 1; c < 256; ++c)
            all += static_cast<char>(c);
        all += " ";
        g_log.clear();
        CHECK(decodePackValue(encodePackValue(all), "t", logger()) == all && g_log.empty());
        CHECK(decodePackValue(encodePackValue("  "), "t", logger()) == "  ");
        CHECK(decodePackValue(encodePackValue(""), "t", logger()).empty());
    }

    // trimmed
    CHECK(trimmed(" \t x y \r") == "x y");
    CHECK(trimmed("  \r").empty());

    // language codes
    CHECK(discLanguageIndex("EN") == 0 && discLanguageIndex("es") == 4 && discLanguageIndex("pt-PT") == -1);

    // a pack: BOM, CRLF, comments, sections, header
    {
        const std::string text = "\xEF\xBB\xBF# comment\r\nlanguage = pt-PT\r\nbase = FR\r\n\r\n[system]\r\n7 = Ol\xC3\xA1\r\n"
                                 "[text]\r\n  12 =  \\sSim\\s  \r\n13 =\r\n[port]\r\ndelete_title = Apagar?\r\nnot_a_key = x\r\n";
        TextPack pack = parse(text);
        CHECK(g_log.empty());
        CHECK(pack.base == 1 && pack.code == "xx");
        CHECK(pack.strings[0].size() == 1 && pack.strings[0][7] == "Ol\xE1");
        CHECK(pack.strings[1].size() == 2 && pack.strings[1][12] == " Sim " && pack.strings[1][13].empty());
        CHECK(pack.port["delete_title"] == "Apagar?");
        // QUIRK: an unknown [port] key is kept and counted without a warning (the game ignores it).
        CHECK(pack.port.count("not_a_key") == 1 && pack.count == 5);
    }
    // a file without a final newline, and a last line with only spaces
    CHECK(parse("[text]\n5 = a\n   ").strings[1][5] == "a");
    // header without base: English; a bad base warns
    CHECK(parse("language = x\n").base == 0 && g_log.empty());
    CHECK(parse("base = pt\n").base == 0 && g_log.size() == 1 &&
          g_log[0] == "[mksm-text] p.txt:1: base \"pt\" is not en, fr, it, de or es; en used");
    // errors
    parse("[text]\nno equals here\n");
    CHECK(g_log.size() == 1 && g_log[0] == "[mksm-text] p.txt:2: no \"=\", line skipped");
    parse("[bogus]\n1 = a\n");
    CHECK(g_log.size() == 1 && g_log[0] == "[mksm-text] p.txt:1: unknown section [bogus], skipped");
    {
        TextPack pack = parse("[text]\nabc = x\n65536 = y\n-1 = z\n0x10 = w\n = v\n65535 = ok\n+5 = plus\n");
        CHECK(g_log.size() == 5);
        CHECK(pack.strings[1].size() == 2 && pack.strings[1].count(65535) == 1 && pack.strings[1].count(5) == 1);
    }
    // QUIRK: a repeated number silently keeps the last one; "[system] # c" is an unknown section.
    CHECK(parse("[text]\n3 = a\n3 = b\n").strings[1][3] == "b" && g_log.empty());
    parse("[system] # c\n1 = a\n");
    CHECK(g_log.size() == 1);
    // QUIRK: a file with old Mac line endings (CR only) is one line: no "=" in the first token pair is found, the
    // whole file is a header line "[text]\r3 = a" -> an unknown section.
    parse("[text]\r3 = a\r");
    CHECK(g_log.size() == 1);
    // QUIRK: a UTF-16 file (Notepad's "Unicode") is not detected: its lines carry NULs and fail as bad lines.
    parse(std::string("\xFF\xFE[\0t\0e\0x\0t\0]\0\n\0", 16));
    CHECK(!g_log.empty());

    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
