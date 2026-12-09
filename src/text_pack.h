// The text pack format of the override module (docs/TRANSLATING.md): decoding and encoding of a value, and the
// parser of a pack. No Windows and no runtime dependencies, so that tools/tests/text_pack_test.cpp builds it on
// Linux. This header is included by mksm_overrides.cpp (it is not compiled on its own); the code was moved from there
// unchanged, messages included (the caller prints each message to stderr, one a line).
#pragma once

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <string>

namespace mksm_text
{
    constexpr const char *kDiscLanguages[] = {"en", "fr", "it", "de", "es"};
    constexpr const char *kDiscLanguageNames[] = {"English", "French", "Italian", "German", "Spanish"};
    constexpr size_t kDiscLanguageCount = sizeof(kDiscLanguages) / sizeof(kDiscLanguages[0]);

    using Log = std::function<void(const std::string &)>;

    // A text pack. Strings are kept in the game's encoding (one byte a character, Latin-1). strings[0] is the system
    // messages ([system]), strings[1] the game text ([text]).
    struct TextPack
    {
        std::string code;
        int base = 0; // the disc set under it
        std::map<uint32_t, std::string> strings[2];
        std::map<std::string, std::string> port;
        unsigned count = 0; // the strings read, as logged
    };

    inline int discLanguageIndex(const std::string &code)
    {
        std::string lower;
        for (char c : code)
            lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        for (size_t i = 0; i < kDiscLanguageCount; ++i)
            if (lower == kDiscLanguages[i])
                return static_cast<int>(i);
        return -1;
    }

    // A value of a text pack line: UTF-8 with the escapes \n (new line), \t, \s (a space, for the first and last
    // ones), \\ and \xHH (a byte of the game's encoding), into the game's Latin-1. Typographic quotes, dashes and the
    // ellipsis become their ASCII forms; anything else outside Latin-1 becomes "?".
    inline std::string decodePackValue(const std::string &value, const std::string &where, const Log &log)
    {
        std::string out;
        bool warned = false;
        for (size_t i = 0; i < value.size();)
        {
            const unsigned char c = static_cast<unsigned char>(value[i]);
            if (c == '\\' && i + 1 < value.size())
            {
                const char e = value[i + 1];
                i += 2;
                if (e == 'n')
                    out += '\n';
                else if (e == 't')
                    out += '\t';
                else if (e == 's')
                    out += ' ';
                else if (e == '\\')
                    out += '\\';
                else if (e == 'x' && i + 2 <= value.size() && std::isxdigit(static_cast<unsigned char>(value[i])) &&
                         std::isxdigit(static_cast<unsigned char>(value[i + 1])))
                {
                    out += static_cast<char>(std::stoul(value.substr(i, 2), nullptr, 16));
                    i += 2;
                }
                else
                {
                    out += '\\';
                    out += e;
                }
                continue;
            }
            uint32_t codePoint = c;
            size_t length = 1;
            if (c >= 0xF0u && i + 3 < value.size())
                codePoint = ((c & 0x07u) << 18) | ((value[i + 1] & 0x3Fu) << 12) | ((value[i + 2] & 0x3Fu) << 6) |
                            (value[i + 3] & 0x3Fu), length = 4;
            else if (c >= 0xE0u && i + 2 < value.size())
                codePoint = ((c & 0x0Fu) << 12) | ((value[i + 1] & 0x3Fu) << 6) | (value[i + 2] & 0x3Fu), length = 3;
            else if (c >= 0xC0u && i + 1 < value.size())
                codePoint = ((c & 0x1Fu) << 6) | (value[i + 1] & 0x3Fu), length = 2;
            i += length;
            if (codePoint == 0x2018u || codePoint == 0x2019u)
                out += '\'';
            else if (codePoint == 0x201Cu || codePoint == 0x201Du)
                out += '"';
            else if (codePoint == 0x2013u || codePoint == 0x2014u)
                out += '-';
            else if (codePoint == 0x2026u)
                out += "...";
            else if (codePoint <= 0xFFu && codePoint != 0u)
                out += static_cast<char>(codePoint);
            else
            {
                out += '?';
                if (!warned && log)
                    log("[mksm-text] " + where + ": a character outside Latin-1 became \"?\"");
                warned = true;
            }
        }
        return out;
    }

    inline std::string encodePackValue(const std::string &text)
    {
        std::string out;
        for (size_t i = 0; i < text.size(); ++i)
        {
            const unsigned char c = static_cast<unsigned char>(text[i]);
            if (c == '\n')
                out += "\\n";
            else if (c == '\t')
                out += "\\t";
            else if (c == '\\')
                out += "\\\\";
            else if (c == ' ' && (i == 0 || i + 1 == text.size()))
                out += "\\s";
            else if (c < 0x20u)
            {
                char hex[8];
                std::snprintf(hex, sizeof(hex), "\\x%02X", c);
                out += hex;
            }
            else if (c < 0x80u)
                out += static_cast<char>(c);
            else
            {
                out += static_cast<char>(0xC0u | (c >> 6));
                out += static_cast<char>(0x80u | (c & 0x3Fu));
            }
        }
        return out;
    }

    inline std::string trimmed(const std::string &s)
    {
        const size_t first = s.find_first_not_of(" \t\r");
        if (first == std::string::npos)
            return {};
        return s.substr(first, s.find_last_not_of(" \t\r") - first + 1u);
    }

    // Parses the content of a pack file (a leading UTF-8 byte order mark is dropped). `fileName` is only for the
    // messages ("<file>:<line>: ...").
    inline TextPack parseTextPack(std::string content, const std::string &fileName, const std::string &code, const Log &log)
    {
        auto say = [&](const std::string &message)
        {
            if (log)
                log(message);
        };
        if (content.compare(0, 3, "\xEF\xBB\xBF") == 0)
            content.erase(0, 3);

        TextPack pack;
        pack.code = code;
        int section = -1; // -1 the header, 0 system, 1 text, 2 port
        unsigned lineNumber = 0, strings = 0;
        for (size_t start = 0; start < content.size();)
        {
            size_t end = content.find('\n', start);
            if (end == std::string::npos)
                end = content.size();
            const std::string line = trimmed(content.substr(start, end - start));
            start = end + 1u;
            ++lineNumber;
            if (line.empty() || line[0] == '#')
                continue;
            const std::string where = fileName + ":" + std::to_string(lineNumber);
            if (line[0] == '[')
            {
                section = line == "[system]" ? 0 : line == "[text]" ? 1 : line == "[port]" ? 2 : -2;
                if (section == -2)
                    say("[mksm-text] " + where + ": unknown section " + line + ", skipped");
                continue;
            }
            const size_t equals = line.find('=');
            if (equals == std::string::npos)
            {
                say("[mksm-text] " + where + ": no \"=\", line skipped");
                continue;
            }
            const std::string key = trimmed(line.substr(0, equals));
            const std::string value = decodePackValue(trimmed(line.substr(equals + 1u)), where, log);
            if (section == -1)
            {
                if (key == "base")
                {
                    pack.base = discLanguageIndex(value);
                    if (pack.base < 0)
                    {
                        say("[mksm-text] " + where + ": base \"" + value + "\" is not en, fr, it, de or es; en used");
                        pack.base = 0;
                    }
                }
                continue; // language, name, author...: for the reader
            }
            if (section == 2)
            {
                pack.port[key] = value;
                ++strings;
                continue;
            }
            if (section < 0)
                continue;
            char *after = nullptr;
            const unsigned long id = std::strtoul(key.c_str(), &after, 10);
            if (key.empty() || *after != '\0' || id > 0xFFFFu)
            {
                say("[mksm-text] " + where + ": \"" + key + "\" is not a string number, skipped");
                continue;
            }
            pack.strings[section == 0 ? 0 : 1][static_cast<uint32_t>(id)] = value;
            ++strings;
        }
        pack.count = strings;
        return pack;
    }
}
