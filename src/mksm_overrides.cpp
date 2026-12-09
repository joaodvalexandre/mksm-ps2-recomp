// Game override module for Mortal Kombat: Shaolin Monks (PAL, SLES-53524), compiled into ps2EntryRunner next to the
// generated code (scripts\build.ps1 copies src\*.cpp into PS2Recomp\ps2xRuntime\src\runner).
//
// The runtime applies it when the booted ELF is named SLES_535.24 and its entry point is 0x0011C038. Everything
// specific to this game (address bindings, replacements, diagnostics) goes here; the runtime itself stays generic.
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <map>
#include <windows.h>
#include <dbghelp.h>
#include <tlhelp32.h>
#pragma comment(lib, "dbghelp.lib")
#endif
#include "game_overrides.h"
#include "ps2_runtime.h"
#include "runtime/ee_scheduler.h"
#include "ps2x/iop/iop_types.h"
#include "runtime/gs/gs_types.h"
#include "ps2_host_aspect.h"
#include "ps2_frame_counter.h"

#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <cwchar>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>
#include <filesystem>
#include <io.h>
#include <cctype>
#include <memory>

namespace ps2_stubs
{
    // The runtime's pad override (Kernel/Stubs/Pad.cpp), used by MKSM_PAD_SCRIPT.
    void setPadOverrideState(uint16_t buttons, uint8_t lx, uint8_t ly, uint8_t rx, uint8_t ry);
    void clearPadOverrideState();
}

// vu1_runtime.cpp: the VU1 programs translated ahead of time in place of the interpreter (MKSM_VU1).
void mksmInstallVu1(PS2Runtime &runtime);
// vu0_runtime.cpp: the VU0 microprograms translated ahead of time in place of the interpreter (MKSM_VU0).
void mksmInstallVu0(PS2Runtime &runtime);
// trace_gs_dump.cpp: records the GIF packets of a range of vertical blanks (MKSM_GS_DUMP).
void mksmInstallGsDump(PS2Runtime &runtime);
// raylib (linked into the runner): the audio device and its master volume, used by MKSM_VOLUME.
extern "C" bool IsAudioDeviceReady(void);
extern "C" void SetMasterVolume(float volume);

namespace
{
    uint32_t readU32(const uint8_t *rdram, uint32_t address)
    {
        uint32_t value = 0;
        std::memcpy(&value, rdram + (address & 0x1FFFFFFFu), sizeof(value));
        return value;
    }

    void writeU32(uint8_t *rdram, uint32_t address, uint32_t value)
    {
        std::memcpy(rdram + (address & 0x1FFFFFFFu), &value, sizeof(value));
    }

    // sbrk (0x4807F0) of the game's C library: one EndOfHeap syscall between DI and EI per call. At boot the game
    // looks for its largest allocatable block by calling malloc with a size that starts at 0x1FF0000 minus the
    // heap start and goes down 4 bytes at a time until a call succeeds. The runtime ends the heap at 0x1F00000
    // (its own guest pools sit above), so the search makes about a quarter of a million failing calls: 18 s of
    // boot through the syscall path. Served natively, with the same break pointer, errno and limit (the game's heap
    // end, EndOfHeap's), it is instant.
    constexpr uint32_t kSbrkAddress = 0x004807F0u;
    constexpr uint32_t kSbrkFirstWord = 0x27BDFFC0u;  // addiu sp, sp, -0x40
    constexpr uint32_t kSbrkStatusWord = 0x40116000u; // mfc0 s1, Status (at +0x14)
    constexpr uint32_t kHeapBreakAddress = 0x00564294u; // the C library's current break
    constexpr uint32_t kImpurePtrAddress = 0x00563A7Cu; // newlib _impure_ptr; errno is its first field
    constexpr uint32_t kErrnoNoMemory = 12u;

    void hostSbrk(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ctx->pc = getRegU32(ctx, 31);
        const uint32_t increment = getRegU32(ctx, 4);
        const uint32_t current = readU32(rdram, kHeapBreakAddress);
        const uint32_t next = current + increment; // 32-bit wrap, as the original
        if (runtime->gameHeapLimit() < next)
        {
            const uint32_t reent = readU32(rdram, kImpurePtrAddress);
            if (reent != 0u)
                writeU32(rdram, reent, kErrnoNoMemory);
            setReturnU32(ctx, 0xFFFFFFFFu);
            return;
        }
        writeU32(rdram, kHeapBreakAddress, next);
        setReturnU32(ctx, current);
    }

    // MKSM_SKIP_MOVIES=1 skips the CRI Sofdec movies (c:/Projects/Ps2/Cri/movie.cpp in the game), which play since
    // patches 0072 and 0073: for test runs whose pad scripts expect the boot without the Midway logo. The player's
    // frame loop (0x270038) leaves when the word at offset 0x1EC of the player object is 1, then tears the movie
    // down as on a normal stop; the per-frame step (0x26FEA8) is wrapped to set that word.
    constexpr uint32_t kMovieStepAddress = 0x0026FEA8u;
    constexpr uint32_t kMovieStepFirstWord = 0x27BDFF20u; // addiu sp, sp, -0xe0
    constexpr uint32_t kMovieStopFlagOffset = 0x1ECu;
    PS2Runtime::RecompiledFunction g_originalMovieStep = nullptr;
    uint32_t g_moviesSkipped = 0;

    void skippingMovieStep(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t player = getRegU32(ctx, 4);
        if (ctx->pc == kMovieStepAddress && player != 0u && (player & 0x1FFFFFFFu) < 0x02000000u - 0x200u)
        {
            if (readU32(rdram, player + kMovieStopFlagOffset) != 1u && g_moviesSkipped < 64u)
                std::fprintf(stderr, "[mksm] movie skipped (player 0x%08X)\n", player);
            ++g_moviesSkipped;
            writeU32(rdram, player + kMovieStopFlagOffset, 1u);
        }
        g_originalMovieStep(rdram, ctx, runtime);
        if (player != 0u && (player & 0x1FFFFFFFu) < 0x02000000u - 0x200u)
            writeU32(rdram, player + kMovieStopFlagOffset, 1u);
    }

    void installMovieSkip(PS2Runtime &runtime)
    {
        const char *flag = std::getenv("MKSM_SKIP_MOVIES");
        if (!flag || *flag != '1')
            return;
        const uint8_t *rdram = runtime.memory().getRDRAM();
        if (readU32(rdram, kMovieStepAddress) != kMovieStepFirstWord)
        {
            std::fprintf(stderr, "[mksm] movie player step not found at 0x%08X, movies are not skipped\n", kMovieStepAddress);
            return;
        }
        g_originalMovieStep = runtime.lookupFunction(kMovieStepAddress);
        if (!g_originalMovieStep || !runtime.replaceFunction(kMovieStepAddress, skippingMovieStep))
        {
            std::fprintf(stderr, "[mksm] movie skip could not be installed\n");
            return;
        }
        std::fprintf(stderr, "[mksm] movies are skipped (MKSM_SKIP_MOVIES=1)\n");
    }

    // The game's text. The disc holds five sets (0 English, 1 French, 2 Italian, 3 German, 4 Spanish), picked by
    // 0x227378 from the system language (sceScfGetLanguage) into 0x4E5C08; upstream's runtime always reports English.
    // A set is two assets loaded at boot, the game text first: the game text (loader 0x1CFDD8; pointer table at
    // *0x5E3A68, count 0x4D7D94; 1751 strings, 0x1E7158(id) returns one) and the system messages (0x1CFFA8; *0x513BFC,
    // 0x4D7D98; 89: the memory card and controller messages). An asset (its data pointer at object+8) is a count,
    // then for each string a key, a length (with the terminating zero) and the bytes; the loader copies each string
    // into an allocation of its own length, then frees the asset. The loaders are wrapped: on entry the data pointer
    // is pointed at a copy rebuilt here (in the runtime's private guest heap, freed when the loader returns) with
    //   - the strings of a text pack: MKSM_LANGUAGE=<code> reads Packs/lang/<code>.txt (docs/TRANSLATING.md);
    //     MKSM_LANGUAGE=en|fr|it|de|es only picks one of the disc's sets;
    //   - on the English set, for the strings the pack does not give, the PC wording below: the strings that name the
    //     PS2's hardware ("memory card (PS2) in MEMORY CARD slot %d", "reset/switch off the console", "DUALSHOCK(R)2
    //     analog controller"), applied when the string still begins with the expected words; MKSM_PC_TEXT=0 keeps the
    //     original;
    //   - the port's own strings (kPortStrings) appended to the game text, after the disc's strings.
    // So the game allocates every string itself, whatever its length. MKSM_TEXT_EXPORT=<file> writes the text as
    // loaded, in the text pack format: the template of a translation.
    struct TextReplacement
    {
        uint32_t index;
        const char *expected; // the first words of the original
        const char *text;
    };

    constexpr TextReplacement kSystemTextReplacements[] = {
        {1, "The DUALSHOCK", "Controller %d has been disconnected. Reconnect it and press = to continue with the game."},
        {2, "The analog controller (DUALSHOCK", "Controller %d has been disconnected. Reconnect it and press = to continue with the game."},
        {5, "The DUALSHOCK", "No controller detected. Please connect a controller and press = to continue."},
        {6, "The analog controller (DUALSHOCK", "No controller detected. Please connect a controller and press = to continue."},
        {7, "memory card (PS2) in MEMORY CARD slot %d is unformatted.", "Save data storage is not set up. Do you want to set it up?"},
        {11, "Are you sure you wish to format", "Are you sure you wish to set up the save data storage?"},
        {15, "Formatting memory card (PS2)", "Setting up save data storage. Do not close the game."},
        {16, "Load failed! Check memory card (PS2)", "Load failed! Check the save data and try again."},
        {20, "Loading data. Do not remove memory card (PS2)", "Loading data. Do not close the game."},
        {21, "A different memory card (PS2)", "Different save data has been found."},
        {23, "Use this card", "Load this save data"},
        {27, "No memory card (PS2) inserted", "Save data storage cannot be used. Saving needs at least %d KB of free disk space. Would you like to continue without saving?"},
        {31, "Insufficient space on memory card (PS2)", "Insufficient disk space for save slot %d. %s requires %d KB of free space to save data."},
        {39, "Saving data. Do not remove memory card (PS2)", "Saving data. Do not close the game."},
        {40, "Autosaving data. Do not remove memory card (PS2)", "Autosaving data. Do not close the game."},
        {41, "Select MEMORY CARD slot", "Select save slot"},
        {42, "MEMORY CARD slot 1", "Save slot 1"},
        {43, "MEMORY CARD slot 2", "Save slot 2"},
        {44, "Format failed!", "Save data setup failed! Please try again."},
        {48, "Checking memory card (PS2)", "Checking save data. Do not close the game."},
        {49, "The memory card (PS2) in MEMORY CARD slot %d has been disconnected.", "The save data storage is no longer available."},
        {51, "No memory card (PS2) in MEMORY CARD slot", "No save data storage found."},
        {55, "No %s save data present on memory card (PS2)", "No %s save data found."},
        {59, "Load game from memory card (PS2)", "Load the saved game? The current game will be lost!"},
        {63, "Insufficient free space on memory card (PS2)", "Insufficient disk space for save slot %d. At least %d KB of free space is needed. Do you want to continue?"},
        {67, "memory card (PS2) in MEMORY CARD slot %d is unformatted.", "Save data storage is not set up."},
        {69, "No %s save data present on memory card (PS2)", "No %s save data found. Do you wish to create save data and save now?"},
        {77, "Data on the memory card (PS2) may be corrupt.", "The save data may be corrupt. Would you like to create new %s save data?"},
        {81, "%s uses an Autosave feature. Insertion of a memory card (PS2)", "%s uses an Autosave feature. Your progress is saved automatically at certain points."},
        {83, "Format Successful", "Setup successful"},
    };

    constexpr TextReplacement kGameTextReplacements[] = {
        {234, "Need 2 analog controllers (DUALSHOCK", "Need 2 controllers"},
        {1464, "Need 2 DUALSHOCK", "Need 2 controllers"},
        {1472, "Save option setting\nto memory card (PS2)?", "Save option settings?"},
    };

    // The port's own strings, appended to the game text in this order (their ids follow the disc's strings). The
    // Load Game footer is game text 1480 ("{ } Select") followed by two spaces and delete_label. In the font, "=" is
    // the Cross glyph, "~" Triangle, "*" Square and "|" Circle.
    struct PortString
    {
        const char *key;
        const char *text;
    };
    constexpr PortString kPortStrings[] = {
        {"delete_title", "Delete saved game?"},
        {"delete_label", "* Delete"},
    };
    constexpr uint32_t kTextFooterSelectId = 1480u;
    constexpr uint32_t kPortKey = 0xFFFFFFFFu; // the key of the appended strings (the disc's keys are hashes)
    enum : uint32_t
    {
        kPortDeleteTitle,
        kPortDeleteFooter,
        kPortTextCount
    };

    constexpr uint32_t kLanguageAddress = 0x004E5C08u;   // the disc set in use
    constexpr uint32_t kPickLanguageAddress = 0x00227378u; // returns the disc set from the system language
    constexpr uint32_t kPickLanguageFirstWords[2] = {0x27BDFFF0u, 0xFFBF0000u};
    constexpr const char *kDiscLanguages[] = {"en", "fr", "it", "de", "es"};
    constexpr const char *kDiscLanguageNames[] = {"English", "French", "Italian", "German", "Spanish"};

    struct TextLoader
    {
        uint32_t address;
        uint32_t firstWords[2];
        uint32_t end; // the next function
        uint32_t tablePointer;
        uint32_t count;
        const TextReplacement *replacements;
        size_t replacementCount;
        const char *name;
        const char *section; // in a text pack
        PS2Runtime::RecompiledFunction original;
    };

    enum : size_t
    {
        kSystemLoader,
        kGameTextLoader
    };

    TextLoader g_textLoaders[] = {
        {0x001CFFA8u, {0x27BDFF50u, 0x3C02004Du}, 0x001D0120u, 0x00513BFCu, 0x004D7D98u, kSystemTextReplacements,
         std::size(kSystemTextReplacements), "system messages", "system", nullptr},
        {0x001CFDD8u, {0x27BDFF50u, 0x24060001u}, 0x001CFFA8u, 0x005E3A68u, 0x004D7D94u, kGameTextReplacements,
         std::size(kGameTextReplacements), "game text", "text", nullptr},
    };

    // A text pack, read from MKSM_LANGUAGE's file. Strings are kept in the game's encoding (one byte a character,
    // Latin-1).
    struct TextPack
    {
        std::string code;
        std::filesystem::path path;
        int base = 0; // the disc set under it
        std::map<uint32_t, std::string> strings[2]; // by loader
        std::map<std::string, std::string> port;
    };
    std::unique_ptr<TextPack> g_textPack;
    int g_forcedLanguage = -1; // the disc set MKSM_LANGUAGE picks, -1 for the game's own choice
    bool g_pcWording = true;
    std::filesystem::path g_textExportPath;
    std::string g_textExport[2];  // the exported sections, by loader
    std::string g_portValues[std::size(kPortStrings)];
    uint32_t g_portTextBase = 0;  // the id of the first port string, 0 until the game text is loaded
    uint32_t g_deleteTitle = 0;   // the strings the save deletion shows, 0 until the game text is loaded
    uint32_t g_deleteFooter = 0;

    int discLanguageIndex(const std::string &code)
    {
        std::string lower;
        for (char c : code)
            lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        for (size_t i = 0; i < std::size(kDiscLanguages); ++i)
            if (lower == kDiscLanguages[i])
                return static_cast<int>(i);
        return -1;
    }

    // A value of a text pack line: UTF-8 with the escapes \n (new line), \t, \s (a space, for the first and last
    // ones), \\ and \xHH (a byte of the game's encoding), into the game's Latin-1. Typographic quotes, dashes and the
    // ellipsis become their ASCII forms; anything else outside Latin-1 becomes "?".
    std::string decodePackValue(const std::string &value, const std::string &where)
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
                if (!warned)
                    std::fprintf(stderr, "[mksm-text] %s: a character outside Latin-1 became \"?\"\n", where.c_str());
                warned = true;
            }
        }
        return out;
    }

    std::string encodePackValue(const std::string &text)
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

    std::string trimmed(const std::string &s)
    {
        const size_t first = s.find_first_not_of(" \t\r");
        if (first == std::string::npos)
            return {};
        return s.substr(first, s.find_last_not_of(" \t\r") - first + 1u);
    }

    bool loadTextPack(const std::filesystem::path &path, const std::string &code)
    {
        FILE *file = _wfopen(path.wstring().c_str(), L"rb");
        if (!file)
            return false;
        std::string content;
        char buffer[4096];
        for (size_t n; (n = std::fread(buffer, 1, sizeof(buffer), file)) > 0;)
            content.append(buffer, n);
        std::fclose(file);
        if (content.compare(0, 3, "\xEF\xBB\xBF") == 0)
            content.erase(0, 3);

        auto pack = std::make_unique<TextPack>();
        pack->code = code;
        pack->path = path;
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
            const std::string where = path.filename().string() + ":" + std::to_string(lineNumber);
            if (line[0] == '[')
            {
                section = line == "[system]" ? 0 : line == "[text]" ? 1 : line == "[port]" ? 2 : -2;
                if (section == -2)
                    std::fprintf(stderr, "[mksm-text] %s: unknown section %s, skipped\n", where.c_str(), line.c_str());
                continue;
            }
            const size_t equals = line.find('=');
            if (equals == std::string::npos)
            {
                std::fprintf(stderr, "[mksm-text] %s: no \"=\", line skipped\n", where.c_str());
                continue;
            }
            const std::string key = trimmed(line.substr(0, equals));
            const std::string value = decodePackValue(trimmed(line.substr(equals + 1u)), where);
            if (section == -1)
            {
                if (key == "base")
                {
                    pack->base = discLanguageIndex(value);
                    if (pack->base < 0)
                    {
                        std::fprintf(stderr, "[mksm-text] %s: base \"%s\" is not en, fr, it, de or es; en used\n",
                                     where.c_str(), value.c_str());
                        pack->base = 0;
                    }
                }
                continue; // language, name, author...: for the reader
            }
            if (section == 2)
            {
                pack->port[key] = value;
                ++strings;
                continue;
            }
            if (section < 0)
                continue;
            char *after = nullptr;
            const unsigned long id = std::strtoul(key.c_str(), &after, 10);
            if (key.empty() || *after != '\0' || id > 0xFFFFu)
            {
                std::fprintf(stderr, "[mksm-text] %s: \"%s\" is not a string number, skipped\n", where.c_str(), key.c_str());
                continue;
            }
            pack->strings[section == 0 ? kSystemLoader : kGameTextLoader][static_cast<uint32_t>(id)] = value;
            ++strings;
        }
        std::fprintf(stderr, "[mksm] text pack %s: %u strings over the %s text (%s)\n", code.c_str(), strings,
                     kDiscLanguageNames[pack->base], path.string().c_str());
        g_textPack = std::move(pack);
        return true;
    }

    std::filesystem::path textPackDirectory()
    {
        if (const char *dir = std::getenv("MKSM_LANG_DIR"); dir && *dir)
            return std::filesystem::path(dir);
        const std::filesystem::path game = PS2Runtime::getIoPaths().elfDirectory;
        std::error_code error;
        for (const std::filesystem::path &candidate : {game / "Packs" / "lang", game.parent_path() / "Packs" / "lang"})
            if (std::filesystem::is_directory(candidate, error))
                return candidate;
        return game.parent_path() / "Packs" / "lang";
    }

    void pickLanguage(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        ctx->pc = getRegU32(ctx, 31);
        setReturnU32(ctx, static_cast<uint32_t>(g_forcedLanguage));
    }

    // Applies the pack, the PC wording and the port's strings to the strings of one loader's asset.
    void editTextStrings(size_t index, uint32_t language, std::vector<std::pair<uint32_t, std::string>> &entries)
    {
        const TextLoader &loader = g_textLoaders[index];
        const std::map<uint32_t, std::string> *pack = g_textPack ? &g_textPack->strings[index] : nullptr;
        unsigned fromPack = 0, reworded = 0;
        for (uint32_t id = 0; id < entries.size(); ++id)
        {
            if (pack)
            {
                if (auto it = pack->find(id); it != pack->end())
                {
                    entries[id].second = it->second;
                    ++fromPack;
                    continue;
                }
            }
            if (!g_pcWording || language != 0u)
                continue;
            for (size_t i = 0; i < loader.replacementCount; ++i)
            {
                const TextReplacement &entry = loader.replacements[i];
                if (entry.index != id)
                    continue;
                if (entries[id].second.compare(0, std::strlen(entry.expected), entry.expected) != 0)
                    std::fprintf(stderr, "[mksm] %s %u: unexpected text, left as it is\n", loader.name, id);
                else
                    entries[id].second = entry.text, ++reworded;
            }
        }
        if (pack)
            for (const auto &[id, text] : *pack)
                if (id >= entries.size())
                    std::fprintf(stderr, "[mksm-text] %s %u: no such string (the %s has %zu), skipped\n", loader.name, id,
                                 loader.name, entries.size());
        std::fprintf(stderr, "[mksm] %s: %u strings from the text pack, %u reworded for the PC\n", loader.name, fromPack,
                     reworded);

        if (index != kGameTextLoader)
            return;
        for (size_t i = 0; i < std::size(kPortStrings); ++i)
        {
            g_portValues[i] = kPortStrings[i].text;
            if (g_textPack)
                if (auto it = g_textPack->port.find(kPortStrings[i].key); it != g_textPack->port.end())
                    g_portValues[i] = it->second;
        }
        g_portTextBase = static_cast<uint32_t>(entries.size());
        const std::string select = kTextFooterSelectId < entries.size() ? entries[kTextFooterSelectId].second : "";
        entries.emplace_back(kPortKey, g_portValues[0]);                       // kPortDeleteTitle
        entries.emplace_back(kPortKey, select + "  " + g_portValues[1]);       // kPortDeleteFooter
    }

    struct RebuiltAsset
    {
        uint32_t copy;    // the rebuilt data in the private guest heap, 0 when the asset is the disc's
        uint32_t ret;     // the caller's return address while the loader runs, 0 otherwise
    };
    RebuiltAsset g_rebuiltAssets[2] = {};

    void rebuildTextAsset(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, size_t index)
    {
        const TextLoader &loader = g_textLoaders[index];
        const uint32_t object = getRegU32(ctx, 4) & 0x1FFFFFFFu;
        if (object == 0u || object + 0x14u > PS2_RAM_SIZE)
            return;
        const uint32_t data = readU32(rdram, object + 8u) & 0x1FFFFFFFu;
        const uint32_t count = data != 0u && data + 4u <= PS2_RAM_SIZE ? readU32(rdram, data) : 0u;
        if (count == 0u || count > 0x10000u)
        {
            std::fprintf(stderr, "[mksm] %s: unexpected asset, text left as it is\n", loader.name);
            return;
        }
        std::vector<std::pair<uint32_t, std::string>> entries;
        entries.reserve(count + kPortTextCount);
        uint32_t p = data + 4u;
        for (uint32_t i = 0; i < count; ++i)
        {
            if (p + 8u > PS2_RAM_SIZE)
                return;
            const uint32_t key = readU32(rdram, p), length = readU32(rdram, p + 4u);
            p += 8u;
            if (length == 0u || length > 0x10000u || p + length > PS2_RAM_SIZE)
            {
                std::fprintf(stderr, "[mksm] %s: unexpected string %u in the asset, text left as it is\n", loader.name, i);
                return;
            }
            const char *text = reinterpret_cast<const char *>(rdram + p);
            entries.emplace_back(key, std::string(text, strnlen(text, length)));
            p += length;
        }

        editTextStrings(index, readU32(rdram, kLanguageAddress), entries);

        size_t size = 4u;
        for (const auto &entry : entries)
            size += 8u + entry.second.size() + 1u;
        const uint32_t copy = runtime->guestMalloc(static_cast<uint32_t>(size), 16u);
        if (copy == 0u || copy + size > PS2_RAM_SIZE)
        {
            std::fprintf(stderr, "[mksm] %s: no guest memory for the rebuilt text (%zu bytes), text left as it is\n",
                         loader.name, size);
            if (index == kGameTextLoader)
                g_portTextBase = 0u;
            return;
        }
        uint32_t q = copy;
        writeU32(rdram, q, static_cast<uint32_t>(entries.size()));
        q += 4u;
        for (const auto &[key, text] : entries)
        {
            writeU32(rdram, q, key);
            writeU32(rdram, q + 4u, static_cast<uint32_t>(text.size() + 1u));
            std::memcpy(rdram + q + 8u, text.c_str(), text.size() + 1u);
            q += 8u + static_cast<uint32_t>(text.size()) + 1u;
        }
        writeU32(rdram, object + 8u, copy); // the loader frees the asset through object+4 and +0x10, not this
        g_rebuiltAssets[index].copy = copy;
    }

    // The text pack format; the game text comes first, the port's strings at the end.
    void exportLoadedText(uint8_t *rdram, size_t index)
    {
        const TextLoader &loader = g_textLoaders[index];
        const uint32_t table = readU32(rdram, loader.tablePointer) & 0x1FFFFFFFu;
        uint32_t count = readU32(rdram, loader.count);
        if (index == kGameTextLoader && g_portTextBase != 0u)
            count = std::min(count, g_portTextBase);
        if (table == 0u || count > 0x10000u || table + count * 4u > PS2_RAM_SIZE)
            return;
        std::string section = std::string("[") + loader.section + "]\n";
        for (uint32_t id = 0; id < count; ++id)
        {
            const uint32_t address = readU32(rdram, table + id * 4u) & 0x1FFFFFFFu;
            const char *text = address != 0u && address < PS2_RAM_SIZE ? reinterpret_cast<const char *>(rdram + address) : "";
            section += std::to_string(id) + " = " + encodePackValue(std::string(text, strnlen(text, PS2_RAM_SIZE - address))) + "\n";
        }
        if (index == kGameTextLoader)
        {
            section += "\n[port]\n";
            for (size_t i = 0; i < std::size(kPortStrings); ++i)
                section += std::string(kPortStrings[i].key) + " = " + encodePackValue(g_portValues[i]) + "\n";
        }
        g_textExport[index] = section;

        const uint32_t language = std::min<uint32_t>(readU32(rdram, kLanguageAddress), 4u);
        std::error_code error;
        if (g_textExportPath.has_parent_path())
            std::filesystem::create_directories(g_textExportPath.parent_path(), error);
        FILE *file = _wfopen(g_textExportPath.wstring().c_str(), L"wb");
        if (!file)
        {
            std::fprintf(stderr, "[mksm] text export: cannot write %s\n", g_textExportPath.string().c_str());
            return;
        }
        std::fprintf(file,
                     "# Mortal Kombat: Shaolin Monks, PC port: text pack (UTF-8). See docs/TRANSLATING.md.\n"
                     "# Exported from the %s text%s. One string a line: <number> = <text>; \\n is a new line, \\s a space\n"
                     "# at either end. In the font \"=\" is the Cross button, \"~\" Triangle, \"*\" Square, \"|\" Circle.\n"
                     "language = %s\n"
                     "base = %s\n\n",
                     kDiscLanguageNames[language], g_textPack ? (" with the pack " + g_textPack->code).c_str() : "",
                     g_textPack ? g_textPack->code.c_str() : kDiscLanguages[language], kDiscLanguages[language]);
        for (size_t i : {kSystemLoader, kGameTextLoader})
            if (!g_textExport[i].empty())
                std::fprintf(file, "%s\n", g_textExport[i].c_str());
        std::fclose(file);
        std::fprintf(stderr, "[mksm] %s exported to %s\n", loader.name, g_textExportPath.string().c_str());
    }

    void textLoaded(uint8_t *rdram, PS2Runtime *runtime, size_t index)
    {
        RebuiltAsset &rebuilt = g_rebuiltAssets[index];
        if (rebuilt.copy != 0u)
        {
            runtime->guestFree(rebuilt.copy);
            rebuilt.copy = 0u;
        }
        const TextLoader &loader = g_textLoaders[index];
        const uint32_t table = readU32(rdram, loader.tablePointer) & 0x1FFFFFFFu;
        if (index == kGameTextLoader && g_portTextBase != 0u && table != 0u &&
            readU32(rdram, loader.count) == g_portTextBase + kPortTextCount)
        {
            g_deleteTitle = readU32(rdram, table + (g_portTextBase + kPortDeleteTitle) * 4u) & 0x1FFFFFFFu;
            g_deleteFooter = readU32(rdram, table + (g_portTextBase + kPortDeleteFooter) * 4u) & 0x1FFFFFFFu;
        }
        if (!g_textExportPath.empty())
            exportLoadedText(rdram, index);
    }

    // A loader can be suspended at a call inside it (a scheduler checkpoint leaves ctx->pc at the callee) and resumed
    // later through its resume entries, which are wrapped too: the work after it is done once the loader returns to
    // the caller that started it.
    template <size_t Index>
    void wrappedTextLoader(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        TextLoader &loader = g_textLoaders[Index];
        RebuiltAsset &rebuilt = g_rebuiltAssets[Index];
        if (ctx->pc == loader.address)
        {
            rebuilt.ret = getRegU32(ctx, 31);
            rebuildTextAsset(rdram, ctx, runtime, Index);
        }
        loader.original(rdram, ctx, runtime);
        if (rebuilt.ret != 0u && ctx->pc == rebuilt.ret)
        {
            rebuilt.ret = 0u;
            textLoaded(rdram, runtime, Index);
        }
    }

    void installGameText(PS2Runtime &runtime)
    {
        if (const char *flag = std::getenv("MKSM_PC_TEXT"); flag && *flag == '0')
            g_pcWording = false;
        if (const char *path = std::getenv("MKSM_TEXT_EXPORT"); path && *path)
            g_textExportPath = std::filesystem::path(path);
        if (const char *code = std::getenv("MKSM_LANGUAGE"); code && *code)
        {
            g_forcedLanguage = discLanguageIndex(code);
            if (g_forcedLanguage < 0)
            {
                const std::filesystem::path path = textPackDirectory() / (std::string(code) + ".txt");
                if (loadTextPack(path, code))
                    g_forcedLanguage = g_textPack->base;
                else
                    std::fprintf(stderr, "[mksm] MKSM_LANGUAGE=%s: no disc language and no text pack %s; the game's text is used\n",
                                 code, path.string().c_str());
            }
        }

        uint8_t *rdram = runtime.memory().getRDRAM();
        if (g_forcedLanguage >= 0)
        {
            if (readU32(rdram, kPickLanguageAddress) == kPickLanguageFirstWords[0] &&
                readU32(rdram, kPickLanguageAddress + 4u) == kPickLanguageFirstWords[1] &&
                runtime.replaceFunction(kPickLanguageAddress, pickLanguage))
                std::fprintf(stderr, "[mksm] the %s text set is used\n", kDiscLanguageNames[g_forcedLanguage]);
            else
                std::fprintf(stderr, "[mksm] the language picker was not found at 0x%08X\n", kPickLanguageAddress);
        }

        const PS2Runtime::RecompiledFunction wrappers[] = {wrappedTextLoader<0>, wrappedTextLoader<1>};
        for (size_t i = 0; i < std::size(g_textLoaders); ++i)
        {
            TextLoader &loader = g_textLoaders[i];
            if (readU32(rdram, loader.address) != loader.firstWords[0] ||
                readU32(rdram, loader.address + 4u) != loader.firstWords[1])
            {
                std::fprintf(stderr, "[mksm] %s loader not found at 0x%08X, text left as it is\n", loader.name, loader.address);
                continue;
            }
            loader.original = runtime.lookupFunction(loader.address);
            if (!loader.original || !runtime.replaceFunction(loader.address, wrappers[i]))
            {
                std::fprintf(stderr, "[mksm] %s loader could not be wrapped, text left as it is\n", loader.name);
                loader.original = nullptr;
                continue;
            }
            // The resume entries inside the loader (the instruction after each call) run the same generated function.
            for (uint32_t address = loader.address + 4u; address < loader.end; address += 4u)
            {
                if (runtime.lookupFunction(address) == loader.original)
                    runtime.replaceFunction(address, wrappers[i]);
            }
        }
    }

    // Deleting a saved game. On a PS2 the console's browser deleted saves; the port has none. The game keeps one save
    // file, BESLES-53524 (198,876 bytes): the save buffer (*0x5D5750) as is, with a CRC-32 of bytes 4 to the end at
    // offset 0 (reflected table, initial value 0, no final xor: the game's 0x20CC20), and 9 saved games of 0x5430
    // bytes from offset 0x1328. An empty one is all zeros with -1 at +0xD8 (0x1A6680 builds them); +0x84 is 1 when used.
    constexpr uint32_t kSaveBufferPointer = 0x005D5750u;
    constexpr uint32_t kSaveFileSize = 0x308DCu;
    constexpr uint32_t kSaveSlotsOffset = 0x1328u;
    constexpr uint32_t kSaveSlotSize = 0x5430u;
    constexpr uint32_t kSaveSlotCount = 9u;
    constexpr uint32_t kSaveSlotUsedOffset = 0x84u;
    constexpr uint32_t kSaveSlotEmptyMarkOffset = 0xD8u;
    constexpr const char *kSaveDirectoryName = "BESLES-53524";

    uint32_t saveDataCrc(const uint8_t *data, size_t size)
    {
        static const auto table = []() {
            std::array<uint32_t, 256> entries{};
            for (uint32_t i = 0; i < 256u; ++i)
            {
                uint32_t value = i;
                for (int bit = 0; bit < 8; ++bit)
                    value = (value & 1u) ? (value >> 1) ^ 0xEDB88320u : value >> 1;
                entries[i] = value;
            }
            return entries;
        }();
        uint32_t crc = 0u;
        for (size_t i = 0; i < size; ++i)
            crc = (crc >> 8) ^ table[(crc ^ data[i]) & 0xFFu];
        return crc;
    }

    void clearSaveSlot(uint8_t *record)
    {
        std::memset(record, 0, kSaveSlotSize);
        const uint32_t emptyMark = 0xFFFFFFFFu;
        std::memcpy(record + kSaveSlotEmptyMarkOffset, &emptyMark, sizeof(emptyMark));
    }

    // Clears saved game `slot` (0-based) in the game's save buffer and in the file on disk (the file keeps everything
    // else as it is; its CRC is recomputed). Returns false and changes nothing if the slot is not in use.
    bool deleteSavedGame(uint8_t *rdram, uint32_t slot)
    {
        const uint32_t buffer = readU32(rdram, kSaveBufferPointer) & 0x1FFFFFFFu;
        if (slot >= kSaveSlotCount || buffer == 0u || buffer + kSaveFileSize > 0x02000000u)
            return false;
        uint8_t *record = rdram + buffer + kSaveSlotsOffset + slot * kSaveSlotSize;
        if (readU32(record, kSaveSlotUsedOffset) != 1u)
            return false;

        const std::filesystem::path path = PS2Runtime::getIoPaths().mcRoot / kSaveDirectoryName / kSaveDirectoryName;
        std::vector<uint8_t> file(kSaveFileSize);
        bool fileWritten = false;
        if (FILE *in = _wfopen(path.c_str(), L"rb"))
        {
            const size_t read = std::fread(file.data(), 1, file.size(), in);
            const bool exact = read == file.size() && std::fgetc(in) == EOF;
            std::fclose(in);
            uint32_t storedCrc = 0u;
            std::memcpy(&storedCrc, file.data(), sizeof(storedCrc));
            if (exact && storedCrc == saveDataCrc(file.data() + 4, file.size() - 4u))
            {
                clearSaveSlot(file.data() + kSaveSlotsOffset + slot * kSaveSlotSize);
                const uint32_t crc = saveDataCrc(file.data() + 4, file.size() - 4u);
                std::memcpy(file.data(), &crc, sizeof(crc));
                std::filesystem::path temporary = path;
                temporary += L".tmp";
                if (FILE *out = _wfopen(temporary.c_str(), L"wb"))
                {
                    bool complete = std::fwrite(file.data(), 1, file.size(), out) == file.size() &&
                                    std::fflush(out) == 0 && _commit(_fileno(out)) == 0;
                    complete = std::fclose(out) == 0 && complete;
                    std::error_code error;
                    if (complete)
                        std::filesystem::rename(temporary, path, error);
                    fileWritten = complete && !error;
                    if (!fileWritten)
                        std::filesystem::remove(temporary, error);
                }
            }
        }
        if (!fileWritten)
        {
            std::fprintf(stderr, "[mksm] saved game %u not deleted: %s could not be rewritten\n", slot + 1u,
                         path.string().c_str());
            return false;
        }
        clearSaveSlot(record);
        std::fprintf(stderr, "[mksm] saved game %u deleted\n", slot + 1u);
        return true;
    }

    // A wrapped game function with its resume entries: the runtime resumes a function suspended at a call through
    // the entry of the instruction after the call, which runs the same generated function. `after` work is done once
    // the call that entered at the start returns to its caller.
    struct GuestHook
    {
        uint32_t address;
        uint32_t end; // the next function
        uint32_t firstWord;
        const char *name;
        PS2Runtime::RecompiledFunction original;
        uint32_t pendingReturn;
    };

    bool installGuestHook(PS2Runtime &runtime, GuestHook &hook, PS2Runtime::RecompiledFunction wrapper)
    {
        if (readU32(runtime.memory().getRDRAM(), hook.address) != hook.firstWord)
        {
            std::fprintf(stderr, "[mksm] %s not found at 0x%08X\n", hook.name, hook.address);
            return false;
        }
        hook.original = runtime.lookupFunction(hook.address);
        if (!hook.original || !runtime.replaceFunction(hook.address, wrapper))
        {
            std::fprintf(stderr, "[mksm] %s could not be wrapped\n", hook.name);
            return false;
        }
        for (uint32_t address = hook.address + 4u; address < hook.end; address += 4u)
        {
            if (runtime.lookupFunction(address) == hook.original)
                runtime.replaceFunction(address, wrapper);
        }
        return true;
    }

    template <void (*Before)(uint8_t *, R5900Context *), void (*After)(uint8_t *, R5900Context *), GuestHook *Hook>
    void hookedCall(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (ctx->pc == Hook->address)
        {
            Hook->pendingReturn = getRegU32(ctx, 31);
            Before(rdram, ctx);
        }
        Hook->original(rdram, ctx, runtime);
        if (Hook->pendingReturn != 0u && ctx->pc == Hook->pendingReturn)
        {
            Hook->pendingReturn = 0u;
            After(rdram, ctx);
        }
    }

    // Square deletes the highlighted saved game on the Load Game screen, after the game's own No/Yes dialog. The front
    // end's screens are C++ objects (virtual table at +0x38; +0x14 next screen, +0x18 transition: 0 idle, 1 back,
    // 2 forward; +0x34 selected row; +0x3C entry delay, 0 when the input is live). Load Game is the object at
    // 0x5CA388 (input handler 0x12F728, called with the screen and the front end's repeat and pressed button words);
    // Cross on a used row opens the dialog 0x5CA3C8 (input 0x1306B0; +0x0C its option list, whose +0x0C is the choice:
    // 0 No, 1 Yes) titled with game text 1438 ("Load Game"). Square is turned into that Cross press (with the row's
    // +0x88 flag cleared, which picks another dialog), the title is swapped for "Delete saved game?" while the dialog
    // is open, and the dialog's Cross and Triangle are answered here: Yes deletes (deleteSavedGame), then both go back
    // to the list as the game's No does. The rows are rebuilt from the save buffer every frame. The footer (0x12E760)
    // shows "Delete" beside "Select" (game text 1480). The title and the footer are port strings appended to the game
    // text (kPortStrings), so a text pack translates them.
    constexpr uint32_t kTextTablePointer = 0x005E3A68u;
    constexpr uint32_t kTextCount = 0x004D7D94u;
    constexpr uint32_t kTextDialogTitle = 1438u;
    constexpr uint32_t kTextFooterSelect = 1480u;
    constexpr uint32_t kLoadGameScreen = 0x005CA388u;
    constexpr uint32_t kConfirmDialog = 0x005CA3C8u;
    constexpr uint32_t kScreenNext = 0x14u;
    constexpr uint32_t kScreenTransition = 0x18u;
    constexpr uint32_t kScreenRow = 0x34u;
    constexpr uint32_t kScreenEntryDelay = 0x3Cu;
    constexpr uint32_t kDialogOptions = 0x0Cu;
    constexpr uint32_t kOptionsChoice = 0x0Cu;
    constexpr uint32_t kSaveSlotDialogFlagOffset = 0x88u;
    constexpr uint32_t kButtonTriangle = 0x10u;
    constexpr uint32_t kButtonCross = 0x40u;
    constexpr uint32_t kButtonSquare = 0x80u;
    int32_t g_deleteRow = -1;     // the row whose deletion the dialog asks about
    uint32_t g_dialogTitleOriginal = 0;
    struct
    {
        uint32_t pressedAddress, pressed, record, dialogFlag;
        bool armed;
    } g_squarePress{};
    struct
    {
        uint32_t pressedAddress, pressed;
        bool active;
    } g_dialogPress{};
    uint32_t g_footerOriginal = 0;

    uint32_t textEntry(uint8_t *rdram, uint32_t id)
    {
        const uint32_t table = readU32(rdram, kTextTablePointer) & 0x1FFFFFFFu;
        if (table == 0u || id >= readU32(rdram, kTextCount))
            return 0u;
        return table + id * 4u;
    }

    void restoreDialogTitle(uint8_t *rdram)
    {
        if (g_dialogTitleOriginal != 0u)
        {
            if (const uint32_t entry = textEntry(rdram, kTextDialogTitle))
                writeU32(rdram, entry, g_dialogTitleOriginal);
            g_dialogTitleOriginal = 0u;
        }
        g_deleteRow = -1;
    }

    uint32_t saveSlotRecord(uint8_t *rdram, uint32_t row)
    {
        const uint32_t buffer = readU32(rdram, kSaveBufferPointer) & 0x1FFFFFFFu;
        if (row >= kSaveSlotCount || buffer == 0u || buffer + kSaveFileSize > 0x02000000u)
            return 0u;
        return buffer + kSaveSlotsOffset + row * kSaveSlotSize;
    }

    void beforeLoadGameInput(uint8_t *rdram, R5900Context *ctx)
    {
        if (g_deleteRow >= 0)
            restoreDialogTitle(rdram); // the list is live again: the dialog closed some other way
        const uint32_t screen = getRegU32(ctx, 4);
        const uint32_t pressedAddress = getRegU32(ctx, 6) & 0x1FFFFFFFu;
        if (screen != kLoadGameScreen || g_deleteTitle == 0u || pressedAddress == 0u || pressedAddress >= 0x02000000u - 4u)
            return;
        const uint32_t pressed = readU32(rdram, pressedAddress);
        if ((pressed & kButtonSquare) == 0u || (pressed & (kButtonCross | kButtonTriangle)) != 0u)
            return;
        const uint32_t row = readU32(rdram, screen + kScreenRow);
        const uint32_t record = saveSlotRecord(rdram, row);
        const uint32_t titleEntry = textEntry(rdram, kTextDialogTitle);
        if (record == 0u || titleEntry == 0u || readU32(rdram, record + kSaveSlotUsedOffset) != 1u)
            return;
        g_squarePress = {pressedAddress, pressed, record, readU32(rdram, record + kSaveSlotDialogFlagOffset), true};
        writeU32(rdram, pressedAddress, (pressed & ~kButtonSquare) | kButtonCross);
        writeU32(rdram, record + kSaveSlotDialogFlagOffset, 0u);
        g_dialogTitleOriginal = readU32(rdram, titleEntry);
        writeU32(rdram, titleEntry, g_deleteTitle);
        g_deleteRow = static_cast<int32_t>(row);
    }

    void afterLoadGameInput(uint8_t *rdram, R5900Context *)
    {
        if (!g_squarePress.armed)
            return;
        g_squarePress.armed = false;
        writeU32(rdram, g_squarePress.pressedAddress, g_squarePress.pressed);
        writeU32(rdram, g_squarePress.record + kSaveSlotDialogFlagOffset, g_squarePress.dialogFlag);
        if (readU32(rdram, kLoadGameScreen + kScreenNext) != kConfirmDialog ||
            readU32(rdram, kLoadGameScreen + kScreenTransition) != 2u)
            restoreDialogTitle(rdram); // the game did not open the dialog
    }

    void beforeConfirmDialogInput(uint8_t *rdram, R5900Context *ctx)
    {
        g_dialogPress.active = false;
        const uint32_t pressedAddress = getRegU32(ctx, 6) & 0x1FFFFFFFu;
        if (g_deleteRow < 0 || getRegU32(ctx, 4) != kConfirmDialog || pressedAddress == 0u ||
            pressedAddress >= 0x02000000u - 4u)
            return;
        const uint32_t pressed = readU32(rdram, pressedAddress);
        g_dialogPress = {pressedAddress, pressed, true};
        // The dialog still moves between No and Yes and draws; its Cross and Triangle are answered after it.
        writeU32(rdram, pressedAddress, pressed & ~(kButtonCross | kButtonTriangle));
    }

    void afterConfirmDialogInput(uint8_t *rdram, R5900Context *)
    {
        if (!g_dialogPress.active)
            return;
        g_dialogPress.active = false;
        writeU32(rdram, g_dialogPress.pressedAddress, g_dialogPress.pressed);
        const uint32_t pressed = g_dialogPress.pressed;
        if ((pressed & (kButtonCross | kButtonTriangle)) == 0u)
            return;
        if ((pressed & kButtonCross) != 0u)
        {
            const uint32_t options = readU32(rdram, kConfirmDialog + kDialogOptions) & 0x1FFFFFFFu;
            if (options != 0u && options < 0x02000000u - 0x10u && readU32(rdram, options + kOptionsChoice) == 1u)
                deleteSavedGame(rdram, static_cast<uint32_t>(g_deleteRow));
        }
        // Back to the list, as the game's No: func_377FD8(dialog, list, 1) and the list's entry delay of 1.
        writeU32(rdram, kConfirmDialog + kScreenNext, kLoadGameScreen);
        writeU32(rdram, kConfirmDialog + kScreenTransition, 1u);
        writeU32(rdram, kLoadGameScreen + kScreenTransition, 0u);
        writeU32(rdram, kLoadGameScreen + kScreenEntryDelay, 1u);
        restoreDialogTitle(rdram);
    }

    void beforeLoadGameFooter(uint8_t *rdram, R5900Context *)
    {
        g_footerOriginal = 0u;
        const uint32_t entry = textEntry(rdram, kTextFooterSelect);
        if (entry == 0u || g_deleteFooter == 0u)
            return;
        g_footerOriginal = readU32(rdram, entry);
        writeU32(rdram, entry, g_deleteFooter);
    }

    void afterLoadGameFooter(uint8_t *rdram, R5900Context *)
    {
        if (g_footerOriginal == 0u)
            return;
        if (const uint32_t entry = textEntry(rdram, kTextFooterSelect))
            writeU32(rdram, entry, g_footerOriginal);
        g_footerOriginal = 0u;
    }

    GuestHook g_loadGameInputHook{0x0012F728u, 0x0012F9D0u, 0x27BDFFA0u, "Load Game input", nullptr, 0u};
    GuestHook g_confirmDialogInputHook{0x001306B0u, 0x00130F70u, 0x27BDFF30u, "Load Game dialog input", nullptr, 0u};
    GuestHook g_loadGameFooterHook{0x0012E760u, 0x0012E970u, 0x3C02004Eu, "Load Game footer", nullptr, 0u};

    void installSaveDeletion(PS2Runtime &runtime)
    {
        installGuestHook(runtime, g_loadGameInputHook,
                         hookedCall<beforeLoadGameInput, afterLoadGameInput, &g_loadGameInputHook>);
        installGuestHook(runtime, g_confirmDialogInputHook,
                         hookedCall<beforeConfirmDialogInput, afterConfirmDialogInput, &g_confirmDialogInputHook>);
        installGuestHook(runtime, g_loadGameFooterHook,
                         hookedCall<beforeLoadGameFooter, afterLoadGameFooter, &g_loadGameFooterHook>);
    }

    void replaceSbrk(PS2Runtime &runtime)
    {
        const uint8_t *rdram = runtime.memory().getRDRAM();
        if (readU32(rdram, kSbrkAddress) != kSbrkFirstWord || readU32(rdram, kSbrkAddress + 0x14u) != kSbrkStatusWord)
        {
            std::fprintf(stderr, "[mksm] sbrk not found at 0x%08X, left to the recompiled code\n", kSbrkAddress);
            return;
        }
        if (!runtime.replaceFunction(kSbrkAddress, hostSbrk))
            std::fprintf(stderr, "[mksm] sbrk replacement refused by the runtime\n");
    }

    // MKSM_TRACE_SYNCV=1: logs the game's vsync wait wrapper (0x24D050: sceGsSyncV(0) and return) to tell a wait
    // that never completes from a game loop that waits every frame. "call" is a fresh entry, "resume" the return
    // from the wait (the runtime dispatches the function again at the instruction after the call).
    constexpr uint32_t kSyncVWrapperAddress = 0x0024D050u;
    PS2Runtime::RecompiledFunction g_originalSyncVWrapper = nullptr;

    void tracedSyncVWrapper(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        static uint32_t count = 0;
        ++count;
        if (count <= 40u || (count % 500u) == 0u)
        {
            std::fprintf(stderr, "[mksm-syncv] %s #%u pc=0x%08X ra=0x%08X vsyncTick=%llu\n",
                         ctx->pc == kSyncVWrapperAddress ? "call" : "resume", count, ctx->pc, getRegU32(ctx, 31),
                         static_cast<unsigned long long>(runtime->eeScheduler().currentVSyncTick()));
        }
        if (count <= 3u || (count % 300u) == 0u)
        {
            const EeKernelSnapshot snapshot = runtime->eeScheduler().snapshot();
            std::fprintf(stderr, "[mksm-syncv] threads at call #%u:", count);
            for (const EeThreadSnapshot &thread : snapshot.threads)
            {
                std::fprintf(stderr, " [id=%d st=%d wait=%d/%d pc=0x%08X entry=0x%08X prio=%d wake=%u]", thread.id,
                             static_cast<int>(thread.status), static_cast<int>(thread.waitReason), thread.waitId,
                             thread.pc, thread.entry, thread.currentPriority, thread.wakeupCount);
            }
            std::fprintf(stderr, " semaphores=%u\n", static_cast<unsigned>(snapshot.semaphores.size()));
        }
        g_originalSyncVWrapper(rdram, ctx, runtime);
    }

    void installSyncVTrace(PS2Runtime &runtime)
    {
        const char *flag = std::getenv("MKSM_TRACE_SYNCV");
        if (!flag || !*flag || *flag == '0')
            return;
        g_originalSyncVWrapper = runtime.lookupFunction(kSyncVWrapperAddress);
        if (!g_originalSyncVWrapper || !runtime.replaceFunction(kSyncVWrapperAddress, tracedSyncVWrapper))
        {
            std::fprintf(stderr, "[mksm-syncv] cannot install the trace at 0x%08X\n", kSyncVWrapperAddress);
            return;
        }
        std::fprintf(stderr, "[mksm-syncv] tracing the vsync wait wrapper at 0x%08X\n", kSyncVWrapperAddress);
    }

    // MKSM_TRACE_THREADS=1: logs the arguments and results of the game's CreateThread (0x47FF20) and StartThread
    // (0x47FF40) syscall wrappers, to see why the worker threads of the streaming system do not appear.
    constexpr uint32_t kCreateThreadWrapper = 0x0047FF20u;
    constexpr uint32_t kStartThreadWrapper = 0x0047FF40u;
    PS2Runtime::RecompiledFunction g_originalCreateThread = nullptr;
    PS2Runtime::RecompiledFunction g_originalStartThread = nullptr;

    void tracedCreateThread(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t param = getRegU32(ctx, 4);
        uint32_t fields[8] = {};
        for (uint32_t i = 0; i < 8; ++i)
            fields[i] = readU32(rdram, param + 4 * i);
        g_originalCreateThread(rdram, ctx, runtime);
        std::fprintf(stderr,
                     "[mksm-threads] CreateThread(param=0x%08X: status=%u func=0x%08X stack=0x%08X size=0x%X gp=0x%08X prio=%d cur=%d attr=0x%X) = %d\n",
                     param, fields[0], fields[1], fields[2], fields[3], fields[4], static_cast<int>(fields[5]),
                     static_cast<int>(fields[6]), fields[7], static_cast<int>(getRegU32(ctx, 2)));
    }

    void tracedStartThread(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t id = getRegU32(ctx, 4);
        const uint32_t arg = getRegU32(ctx, 5);
        g_originalStartThread(rdram, ctx, runtime);
        std::fprintf(stderr, "[mksm-threads] StartThread(id=%d, arg=0x%08X) = %d\n", static_cast<int>(id), arg,
                     static_cast<int>(getRegU32(ctx, 2)));
    }

    void installThreadTrace(PS2Runtime &runtime)
    {
        const char *flag = std::getenv("MKSM_TRACE_THREADS");
        if (!flag || !*flag || *flag == '0')
            return;
        g_originalCreateThread = runtime.lookupFunction(kCreateThreadWrapper);
        g_originalStartThread = runtime.lookupFunction(kStartThreadWrapper);
        if (!g_originalCreateThread || !g_originalStartThread ||
            !runtime.replaceFunction(kCreateThreadWrapper, tracedCreateThread) ||
            !runtime.replaceFunction(kStartThreadWrapper, tracedStartThread))
        {
            std::fprintf(stderr, "[mksm-threads] cannot install the trace\n");
            return;
        }
        std::fprintf(stderr, "[mksm-threads] tracing CreateThread and StartThread\n");
    }

    // MKSM_TRACE_NODE_LOOP=1: sub_0023CB98 climbs a node's parent links (+0x40) up to the root (object + 0x50), writing
    // each node into the array at 0x6637F8. Once in a save load a node's parent was the node itself, and the walk filled
    // all memory above the array. The guard walks the chain first (read only); when it loops it prints the object, the
    // nodes and the caller, and skips the call.
    constexpr uint32_t kParentWalkAddress = 0x0023CB98u;
    constexpr uint32_t kParentWalk2Address = 0x0023CA20u; // the same walk, which also skips objects with +0x1000 == 1
    constexpr uint32_t kParentWalkFirstWord = 0x27BDFFA0u;
    constexpr uint32_t kSceneSlots = 0x00668A20u;
    PS2Runtime::RecompiledFunction g_originalParentWalk = nullptr;
    PS2Runtime::RecompiledFunction g_originalParentWalk2 = nullptr;
    uint32_t g_parentLoopReports = 0;

    bool isRamAddress(uint32_t address)
    {
        return (address & 0x1FFFFFFFu) < 0x02000000u - 0x200u;
    }

    bool parentWalkLoops(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t function)
    {
        const uint32_t self = getRegU32(ctx, 4);
        const uint32_t index = getRegU32(ctx, 5);
        if (isRamAddress(self))
        {
            const uint32_t slot = readU32(rdram, self + 0x68u);
            const uint32_t object = readU32(rdram, kSceneSlots + slot * 0x18u + 8u);
            if (isRamAddress(object) && isRamAddress(readU32(rdram, object + 0x18u)))
            {
                const uint32_t first = readU32(rdram, object + 0x18u) + index * 0x1C0u;
                const uint32_t root = object + 0x50u;
                uint32_t node = first;
                uint32_t steps = 0;
                while (node != 0u && node != root && isRamAddress(node) && steps < 4096u)
                {
                    node = readU32(rdram, node + 0x40u);
                    ++steps;
                }
                if (steps == 4096u)
                {
                    if (g_parentLoopReports++ < 4u)
                    {
                        std::fprintf(stderr,
                                     "[mksm-nodeloop] parent links loop in 0x%08X: self=0x%08X slot=%u object=0x%08X nodes=0x%08X "
                                     "index=%u first=0x%08X loading=%u [0x4F4EE0]=%u [0x4F531C]=%u ra=0x%08X thread=%d\n",
                                     function, self, slot, object, readU32(rdram, object + 0x18u), index, first,
                                     readU32(rdram, object + 0x1000u), readU32(rdram, 0x004F4EE0u),
                                     readU32(rdram, 0x004F531Cu), getRegU32(ctx, 31),
                                     runtime->eeScheduler().currentThreadId());
                        node = first;
                        for (int i = 0; i < 6; ++i)
                        {
                            std::fprintf(stderr, "[mksm-nodeloop]  node 0x%08X:", node);
                            for (uint32_t w = 0; w < 0x1C0u; w += 4u)
                                std::fprintf(stderr, "%s%08X", (w % 32u) == 0u ? "\n[mksm-nodeloop]   " : " ",
                                             readU32(rdram, node + w));
                            std::fprintf(stderr, "\n");
                            const uint32_t parent = readU32(rdram, node + 0x40u);
                            if (parent == node || !isRamAddress(parent))
                                break;
                            node = parent;
                        }
                    }
                    ctx->pc = getRegU32(ctx, 31);
                    return true;
                }
            }
        }
        return false;
    }

    void guardedParentWalk(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (!parentWalkLoops(rdram, ctx, runtime, kParentWalkAddress))
            g_originalParentWalk(rdram, ctx, runtime);
    }

    void guardedParentWalk2(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (!parentWalkLoops(rdram, ctx, runtime, kParentWalk2Address))
            g_originalParentWalk2(rdram, ctx, runtime);
    }

    void installNodeLoopGuard(PS2Runtime &runtime)
    {
        const char *flag = std::getenv("MKSM_TRACE_NODE_LOOP");
        if (!flag || !*flag || *flag == '0')
            return;
        const uint8_t *rdram = runtime.memory().getRDRAM();
        g_originalParentWalk = runtime.lookupFunction(kParentWalkAddress);
        g_originalParentWalk2 = runtime.lookupFunction(kParentWalk2Address);
        if (readU32(rdram, kParentWalkAddress) != kParentWalkFirstWord ||
            readU32(rdram, kParentWalk2Address) != kParentWalkFirstWord || !g_originalParentWalk ||
            !g_originalParentWalk2 || !runtime.replaceFunction(kParentWalkAddress, guardedParentWalk) ||
            !runtime.replaceFunction(kParentWalk2Address, guardedParentWalk2))
        {
            std::fprintf(stderr, "[mksm-nodeloop] cannot install the guard\n");
            return;
        }
        std::fprintf(stderr, "[mksm-nodeloop] guarding the parent walks at 0x%08X and 0x%08X\n", kParentWalkAddress,
                     kParentWalk2Address);
    }

    // MKSM_TRACE_WATCH=0xADDR:words,...: guest memory words printed with every call-count summary.
    struct WatchRange
    {
        uint32_t address = 0;
        uint32_t words = 0;
        bool indirect = false; // "*0xADDR": the address holds a pointer to the words
    };
    WatchRange g_watches[8];
    size_t g_watchCount = 0;

    void parseWatches()
    {
        const char *list = std::getenv("MKSM_TRACE_WATCH");
        if (!list || !*list)
            return;
        const char *cursor = list;
        while (*cursor && g_watchCount < 8)
        {
            bool indirect = false;
            if (*cursor == '*')
            {
                indirect = true;
                ++cursor;
            }
            char *end = nullptr;
            const unsigned long address = std::strtoul(cursor, &end, 16);
            if (end == cursor)
                break;
            unsigned long words = 4;
            if (*end == ':')
                words = std::strtoul(end + 1, &end, 10);
            cursor = (*end == ',') ? end + 1 : end;
            g_watches[g_watchCount++] = WatchRange{static_cast<uint32_t>(address), static_cast<uint32_t>(words > 64 ? 64 : words), indirect};
        }
    }

    void printWatches(const uint8_t *rdram)
    {
        for (size_t i = 0; i < g_watchCount; ++i)
        {
            uint32_t base = g_watches[i].address;
            if (g_watches[i].indirect)
                base = readU32(rdram, base);
            std::fprintf(stderr, "[mksm-watch] %s0x%08X (0x%08X):", g_watches[i].indirect ? "*" : "", g_watches[i].address, base);
            if (base >= 0x02000000u)
                base = 0;
            for (uint32_t w = 0; w < g_watches[i].words; ++w)
                std::fprintf(stderr, " %08X", readU32(rdram, base + 4 * w));
            std::fprintf(stderr, "\n");
        }
    }

    // A heuristic backtrace: the words on the guest stack that point just after a jal or jalr in the game's code.
    void printGuestBacktrace(const uint8_t *rdram, uint32_t ra, uint32_t sp)
    {
        constexpr uint32_t kCodeStart = 0x00100000u;
        constexpr uint32_t kCodeEnd = 0x005B2294u;
        const auto isCallReturn = [&](uint32_t address)
        {
            if (address < kCodeStart + 8u || address >= kCodeEnd || (address & 3u) != 0u)
                return false;
            const uint32_t call = readU32(rdram, address - 8u);
            const bool jal = (call >> 26) == 0x03u;
            const bool jalr = (call >> 26) == 0u && (call & 0x3Fu) == 0x09u;
            return jal || jalr;
        };
        std::fprintf(stderr, "    ra=0x%08X sp=0x%08X frames:", ra, sp);
        uint32_t printed = 0;
        for (uint32_t offset = 0; offset < 0x800u && printed < 12u; offset += 4u)
        {
            const uint32_t address = (sp & 0x1FFFFFFFu) + offset;
            if (address + 4u > 0x02000000u)
                break;
            const uint32_t value = readU32(rdram, address);
            if (isCallReturn(value))
            {
                std::fprintf(stderr, " 0x%08X", value);
                ++printed;
            }
        }
        std::fprintf(stderr, "\n");
    }

    // The display registers, for the call summaries and the thread watch ([mksm-gs]).
    void printGsDisplay(PS2Runtime *runtime)
    {
        const GSRegisters &gs = runtime->memory().gs();
        std::fprintf(stderr,
                     "[mksm-gs] pmode=0x%llX smode2=0x%llX dispfb1=0x%llX display1=0x%llX dispfb2=0x%llX display2=0x%llX bgcolor=0x%llX\n",
                     static_cast<unsigned long long>(gs.pmode), static_cast<unsigned long long>(gs.smode2),
                     static_cast<unsigned long long>(gs.dispfb1), static_cast<unsigned long long>(gs.display1),
                     static_cast<unsigned long long>(gs.dispfb2), static_cast<unsigned long long>(gs.display2),
                     static_cast<unsigned long long>(gs.bgcolor));
    }

    // `unit` says what `stamp` counts: "call" (calls of the first traced function) or "second" (since the start).
    void printThreads(PS2Runtime *runtime, const char *unit, uint32_t stamp)
    {
        const EeKernelSnapshot snapshot = runtime->eeScheduler().snapshot();
        std::fprintf(stderr, "[mksm-threads] at %s %u:", unit, stamp);
        for (const EeThreadSnapshot &thread : snapshot.threads)
        {
            std::fprintf(stderr, " [id=%d st=%d wait=%d/%d pc=0x%08X prio=%d wake=%u]", thread.id,
                         static_cast<int>(thread.status), static_cast<int>(thread.waitReason), thread.waitId,
                         thread.pc, thread.currentPriority, thread.wakeupCount);
        }
        std::fprintf(stderr, "\n");
        const uint8_t *rdram = runtime->memory().getRDRAM();
        for (const EeThreadSnapshot &thread : snapshot.threads)
        {
            if (thread.status == EeThreadStatus::Waiting || thread.status == EeThreadStatus::Ready ||
                thread.status == EeThreadStatus::Running)
            {
                std::fprintf(stderr, "[mksm-threads]   id=%d", thread.id);
                printGuestBacktrace(rdram, thread.ra, thread.sp);
            }
        }
    }

    // MKSM_TRACE_CALLS=0xADDR,0xADDR,...: counts the calls of up to 32 guest functions and logs the first eight of
    // each with the argument registers and the caller; then a summary of the counts every 3000 calls of the first
    // traced function (MKSM_TRACE_SUMMARY=<n>), with the busiest callers of each since the previous summary. A traced
    // function is entered again when it resumes after a blocking stub (pc != address), those entries are counted
    // separately.
    constexpr size_t kMaxTracedCalls = 32;
    struct TracedCall
    {
        uint32_t address = 0;
        PS2Runtime::RecompiledFunction original = nullptr;
        uint32_t calls = 0;
        uint32_t resumes = 0;
        uint64_t nanos = 0; // host time spent inside (inclusive; calls that block do not return and are not timed)
        std::unordered_map<uint32_t, uint32_t> callers; // return addresses since the last summary
    };
    TracedCall g_tracedCalls[kMaxTracedCalls];
    size_t g_tracedCallCount = 0;
    uint32_t g_traceSummaryInterval = 3000; // MKSM_TRACE_SUMMARY=<calls of the first traced function>
    bool g_traceStrings = false;              // MKSM_TRACE_STRINGS=1
    std::chrono::steady_clock::time_point g_traceStart;

    void tracedCallEntry(size_t index, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        TracedCall &entry = g_tracedCalls[index];
        if (ctx->pc != entry.address)
        {
            ++entry.resumes;
        }
        else
        {
            ++entry.calls;
            ++entry.callers[getRegU32(ctx, 31)];
            if (entry.calls <= 8u && g_traceStrings)
            {
                // MKSM_TRACE_STRINGS=1: the bytes at a0, for calls that take a string or a small structure.
                const uint32_t a0 = getRegU32(ctx, 4);
                std::fprintf(stderr, "[mksm-calls] 0x%08X #%u a0 bytes:", entry.address, entry.calls);
                if (a0 != 0u && (a0 & 0x1FFFFFFFu) + 40u < 0x02000000u)
                {
                    for (uint32_t i = 0; i < 40u; ++i)
                    {
                        const uint8_t byte = rdram[(a0 & 0x1FFFFFFFu) + i];
                        std::fprintf(stderr, " %02X", byte);
                    }
                    std::fprintf(stderr, " |");
                    for (uint32_t i = 0; i < 40u; ++i)
                    {
                        const uint8_t byte = rdram[(a0 & 0x1FFFFFFFu) + i];
                        std::fputc((byte >= 32u && byte < 127u) ? static_cast<int>(byte) : '.', stderr);
                    }
                }
                std::fputc(10, stderr);
            }
            if (entry.calls <= 8u)
            {
                std::fprintf(stderr, "[mksm-calls] 0x%08X #%u a0=0x%08X a1=0x%08X a2=0x%08X a3=0x%08X ra=0x%08X\n",
                             entry.address, entry.calls, getRegU32(ctx, 4), getRegU32(ctx, 5), getRegU32(ctx, 6),
                             getRegU32(ctx, 7), getRegU32(ctx, 31));
            }
            if (index == 0 && (entry.calls % g_traceSummaryInterval) == 0u)
            {
                const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_traceStart).count();
                std::fprintf(stderr, "[mksm-calls] t=%.1fs counts:", seconds);
                for (size_t i = 0; i < g_tracedCallCount; ++i)
                {
                    const TracedCall &traced = g_tracedCalls[i];
                    const double averageMicros = traced.calls ? static_cast<double>(traced.nanos) / traced.calls / 1000.0 : 0.0;
                    std::fprintf(stderr, " 0x%X=%u/%u(%.1fus)", traced.address, traced.calls, traced.resumes, averageMicros);
                }
                std::fprintf(stderr, "\n");
                printWatches(rdram);
                // the busiest callers of each traced function since the last summary: the loop that calls it
                for (size_t i = 0; i < g_tracedCallCount; ++i)
                {
                    TracedCall &traced = g_tracedCalls[i];
                    std::vector<std::pair<uint32_t, uint32_t>> ranked(traced.callers.begin(), traced.callers.end());
                    std::sort(ranked.begin(), ranked.end(),
                              [](const auto &a, const auto &b) { return a.second > b.second; });
                    std::fprintf(stderr, "[mksm-calls] callers of 0x%X:", traced.address);
                    for (size_t k = 0; k < ranked.size() && k < 6u; ++k)
                        std::fprintf(stderr, " 0x%08X x%u", ranked[k].first, ranked[k].second);
                    std::fprintf(stderr, "\n");
                    traced.callers.clear();
                }
                printThreads(runtime, "call", entry.calls);
                printGsDisplay(runtime);
            }
        }
        const auto start = std::chrono::steady_clock::now();
        entry.original(rdram, ctx, runtime);
        entry.nanos += static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count());
    }

    template <size_t Index>
    void tracedCallThunk(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        tracedCallEntry(Index, rdram, ctx, runtime);
    }

    template <size_t... Indices>
    constexpr std::array<PS2Runtime::RecompiledFunction, sizeof...(Indices)> makeTracedCallThunks(std::index_sequence<Indices...>)
    {
        return {&tracedCallThunk<Indices>...};
    }

    void installCallTrace(PS2Runtime &runtime)
    {
        const char *list = std::getenv("MKSM_TRACE_CALLS");
        if (!list || !*list)
            return;
        if (const char *strings = std::getenv("MKSM_TRACE_STRINGS"))
            g_traceStrings = *strings && *strings != '0';
        if (const char *interval = std::getenv("MKSM_TRACE_SUMMARY"))
            g_traceSummaryInterval = std::max(1u, static_cast<uint32_t>(std::strtoul(interval, nullptr, 10)));
        g_traceStart = std::chrono::steady_clock::now();
        static const auto thunks = makeTracedCallThunks(std::make_index_sequence<kMaxTracedCalls>{});
        const char *cursor = list;
        while (*cursor && g_tracedCallCount < kMaxTracedCalls)
        {
            char *end = nullptr;
            const unsigned long address = std::strtoul(cursor, &end, 16);
            if (end == cursor)
                break;
            cursor = (*end == ',') ? end + 1 : end;
            TracedCall &entry = g_tracedCalls[g_tracedCallCount];
            entry.address = static_cast<uint32_t>(address);
            entry.original = runtime.lookupFunction(entry.address);
            if (!entry.original || !runtime.replaceFunction(entry.address, thunks[g_tracedCallCount]))
            {
                std::fprintf(stderr, "[mksm-calls] cannot trace 0x%08X\n", entry.address);
                continue;
            }
            ++g_tracedCallCount;
        }
        std::fprintf(stderr, "[mksm-calls] tracing %u functions\n", static_cast<unsigned>(g_tracedCallCount));
    }

    // MKSM_PROFILE=1: a host thread samples the scheduler snapshot every millisecond (running thread and its pc)
    // and prints, every ten seconds, the share of samples per thread and the hottest 64-byte code buckets.
    std::thread g_profilerThread;
    std::atomic<bool> g_profilerStop{false};
    uint64_t g_lastIopInstructions = 0;
    PS2Runtime *g_profiledRuntime = nullptr;

    void profilerLoop(PS2Runtime *runtime)
    {
        std::unordered_map<uint32_t, uint32_t> buckets;
        std::unordered_map<int, uint32_t> threads;
        uint32_t samples = 0;
        auto lastReport = std::chrono::steady_clock::now();
        while (!g_profilerStop.load(std::memory_order_relaxed))
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            const EeKernelSnapshot snapshot = runtime->eeScheduler().snapshot();
            const int running = snapshot.runningThreadId;
            ++samples;
            ++threads[running];
            for (const EeThreadSnapshot &thread : snapshot.threads)
            {
                if (thread.id == running)
                    ++buckets[thread.pc & ~0x3Fu];
            }
            const auto now = std::chrono::steady_clock::now();
            if (now - lastReport < std::chrono::seconds(10))
                continue;
            lastReport = now;
            const ps2x::iop::DebugSnapshot iop = runtime->iopDebugSnapshot();
            std::fprintf(stderr, "[mksm-prof] iop: %.1f M instructions/s, %u threads, %u rpc servers\n",
                         (iop.emulatorInstructions - g_lastIopInstructions) / 10.0e6, iop.emulatorThreads, iop.emulatorRpcServers);
            g_lastIopInstructions = iop.emulatorInstructions;
            std::fprintf(stderr, "[mksm-prof] samples=%u threads:", samples);
            for (const auto &[id, count] : threads)
                std::fprintf(stderr, " %d=%.0f%%", id, 100.0 * count / samples);
            std::vector<std::pair<uint32_t, uint32_t>> sorted(buckets.begin(), buckets.end());
            std::sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
            std::fprintf(stderr, " top:");
            for (size_t i = 0; i < sorted.size() && i < 16; ++i)
                std::fprintf(stderr, " 0x%X=%.1f%%", sorted[i].first, 100.0 * sorted[i].second / samples);
            std::fprintf(stderr, "\n");
            buckets.clear();
            threads.clear();
            samples = 0;
        }
    }

    // MKSM_PROFILE=host: samples the host call stack of the runtime's game thread (the EE executor) every two
    // milliseconds and prints, every ten seconds, the hottest functions by leaf and by inclusive samples, with the
    // names from the build's debug information. Windows only.
#if defined(_WIN32)
    struct HostSample
    {
        uint64_t leaf = 0;
        uint64_t inclusive = 0;
    };

    std::string hostSymbol(HANDLE process, uint64_t address)
    {
        alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 256];
        SYMBOL_INFO *symbol = reinterpret_cast<SYMBOL_INFO *>(buffer);
        symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
        symbol->MaxNameLen = 255;
        DWORD64 displacement = 0;
        if (SymFromAddr(process, address, &displacement, symbol))
        {
            // Outside the runner the name is the nearest export, which can be far from the real function: the
            // module tells where the time really is.
            IMAGEHLP_MODULE64 module{};
            module.SizeOfStruct = sizeof(module);
            if (SymGetModuleInfo64(process, address, &module) && _stricmp(module.ModuleName, "ps2EntryRunner") != 0)
                return std::string(module.ModuleName) + "!" + symbol->Name;
            return std::string(symbol->Name);
        }
        char fallback[32];
        std::snprintf(fallback, sizeof(fallback), "0x%llX", static_cast<unsigned long long>(address));
        return fallback;
    }

    HANDLE findGameThread()
    {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snapshot == INVALID_HANDLE_VALUE)
            return nullptr;
        THREADENTRY32 entry{};
        entry.dwSize = sizeof(entry);
        HANDLE found = nullptr;
        const DWORD self = GetCurrentProcessId();
        for (BOOL ok = Thread32First(snapshot, &entry); ok && !found; ok = Thread32Next(snapshot, &entry))
        {
            if (entry.th32OwnerProcessID != self)
                continue;
            HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, entry.th32ThreadID);
            if (!thread)
                continue;
            PWSTR description = nullptr;
            if (SUCCEEDED(GetThreadDescription(thread, &description)) && description)
            {
                if (std::wcscmp(description, L"GameThread") == 0)
                    found = thread;
                LocalFree(description);
            }
            if (!found)
                CloseHandle(thread);
        }
        CloseHandle(snapshot);
        return found;
    }

    // How many functions a report lists: enough for the leaf list to add up to most of the samples, so that the
    // time can be split by subsystem (the game's code, the IOP, the GS, the scheduler).
    constexpr size_t kHostProfileLeafEntries = 70;
    constexpr size_t kHostProfileInclusiveEntries = 60;

    void hostProfilerLoop()
    {
        HANDLE process = GetCurrentProcess();
        SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
        SymInitialize(process, nullptr, TRUE);
        HANDLE thread = nullptr;
        while (!thread && !g_profilerStop.load(std::memory_order_relaxed))
        {
            thread = findGameThread();
            if (!thread)
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
        std::fprintf(stderr, "[mksm-hostprof] game thread found, sampling every 2 ms\n");
        std::unordered_map<uint64_t, HostSample> samples;
        // For a leaf outside the runner (the C runtime's memcpy, the system's heap), the runner function that
        // called it: the first frame inside the runner.
        std::map<std::pair<uint64_t, uint64_t>, uint64_t> outsideCallers; // the runner frame and its caller
        const DWORD64 runnerBase = SymGetModuleBase64(process, reinterpret_cast<DWORD64>(&hostProfilerLoop));
        uint64_t total = 0;
        auto lastReport = std::chrono::steady_clock::now();
        while (!g_profilerStop.load(std::memory_order_relaxed))
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            if (SuspendThread(thread) == static_cast<DWORD>(-1))
                continue;
            CONTEXT context{};
            context.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
            uint64_t frames[24];
            size_t frameCount = 0;
            if (GetThreadContext(thread, &context))
            {
                STACKFRAME64 frame{};
                frame.AddrPC.Offset = context.Rip;
                frame.AddrPC.Mode = AddrModeFlat;
                frame.AddrFrame.Offset = context.Rbp;
                frame.AddrFrame.Mode = AddrModeFlat;
                frame.AddrStack.Offset = context.Rsp;
                frame.AddrStack.Mode = AddrModeFlat;
                while (frameCount < 24 &&
                       StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, thread, &frame, &context, nullptr,
                                   SymFunctionTableAccess64, SymGetModuleBase64, nullptr) &&
                       frame.AddrPC.Offset != 0)
                {
                    frames[frameCount++] = frame.AddrPC.Offset;
                }
            }
            ResumeThread(thread);
            if (frameCount == 0)
                continue;
            ++total;
            if (SymGetModuleBase64(process, frames[0]) != runnerBase)
            {
                for (size_t i = 1; i < frameCount; ++i)
                {
                    if (SymGetModuleBase64(process, frames[i]) == runnerBase)
                    {
                        ++outsideCallers[{frames[i], i + 1 < frameCount ? frames[i + 1] : 0u}];
                        break;
                    }
                }
            }
            std::unordered_map<uint64_t, bool> seen;
            for (size_t i = 0; i < frameCount; ++i)
            {
                HostSample &sample = samples[frames[i]];
                if (i == 0)
                    ++sample.leaf;
                if (!seen[frames[i]])
                {
                    seen[frames[i]] = true;
                    ++sample.inclusive;
                }
            }
            const auto now = std::chrono::steady_clock::now();
            if (now - lastReport < std::chrono::seconds(10))
                continue;
            lastReport = now;
            if (g_profiledRuntime)
            {
                const ps2x::iop::DebugSnapshot iop = g_profiledRuntime->iopDebugSnapshot();
                std::fprintf(stderr, "[mksm-hostprof] iop: %.1f M instructions/s, %u threads\n",
                             (iop.emulatorInstructions - g_lastIopInstructions) / 10.0e6, iop.emulatorThreads);
                g_lastIopInstructions = iop.emulatorInstructions;
            }
            // Aggregate by symbol so that the many return addresses inside one function add up.
            std::unordered_map<std::string, HostSample> bySymbol;
            for (const auto &[address, sample] : samples)
            {
                HostSample &aggregate = bySymbol[hostSymbol(process, address)];
                aggregate.leaf += sample.leaf;
                aggregate.inclusive += sample.inclusive;
            }
            std::vector<std::pair<std::string, HostSample>> sorted(bySymbol.begin(), bySymbol.end());
            std::sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) { return a.second.leaf > b.second.leaf; });
            std::fprintf(stderr, "[mksm-hostprof] %llu samples, by leaf:", static_cast<unsigned long long>(total));
            for (size_t i = 0; i < sorted.size() && i < kHostProfileLeafEntries; ++i)
                std::fprintf(stderr, " %s=%.1f%%", sorted[i].first.c_str(), 100.0 * sorted[i].second.leaf / total);
            std::sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) { return a.second.inclusive > b.second.inclusive; });
            std::fprintf(stderr, "\n[mksm-hostprof] by inclusive:");
            for (size_t i = 0; i < sorted.size() && i < kHostProfileInclusiveEntries; ++i)
                std::fprintf(stderr, " %s=%.1f%%", sorted[i].first.c_str(), 100.0 * sorted[i].second.inclusive / total);
            std::fprintf(stderr, "\n");
            std::unordered_map<std::string, uint64_t> callersBySymbol;
            for (const auto &[pair, count] : outsideCallers)
                callersBySymbol[hostSymbol(process, pair.first) + " <- " + hostSymbol(process, pair.second)] += count;
            std::vector<std::pair<std::string, uint64_t>> callers(callersBySymbol.begin(), callersBySymbol.end());
            std::sort(callers.begin(), callers.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
            std::fprintf(stderr, "[mksm-hostprof] callers of the leaves outside the runner:");
            for (size_t i = 0; i < callers.size() && i < 25; ++i)
                std::fprintf(stderr, " %s=%.1f%%", callers[i].first.c_str(), 100.0 * callers[i].second / total);
            std::fprintf(stderr, "\n");
            outsideCallers.clear();
            samples.clear();
            total = 0;
        }
        CloseHandle(thread);
    }
#endif

    void startProfiler(PS2Runtime &runtime)
    {
        const char *flag = std::getenv("MKSM_PROFILE");
        if (!flag || !*flag || *flag == '0')
            return;
        g_profiledRuntime = &runtime;
#if defined(_WIN32)
        if (std::strcmp(flag, "host") == 0)
        {
            g_profilerThread = std::thread(hostProfilerLoop);
            g_profilerThread.detach();
            return;
        }
#endif
        g_profilerThread = std::thread(profilerLoop, &runtime);
        g_profilerThread.detach();
        std::fprintf(stderr, "[mksm-prof] sampling the running guest thread every millisecond\n");
    }

    // MKSM_PAD_SCRIPT=<seconds>:<buttons>[:<hold>],... presses pad buttons at the given times after start: a host
    // thread sets the runtime's pad override for the hold time (0.25 s by default), and the keyboard and gamepad work
    // as usual in between. Buttons are joined with '+': cross, circle, square, triangle, start, select, up, down, left,
    // right, l1, l2, r1, r2, l3, r3, and the left stick pushed all the way: lup, ldown, lleft, lright (some dialogs,
    // such as the memory card ones, move their cursor with the stick only). Example: MKSM_PAD_SCRIPT=40:cross,50:start:0.5
    struct PadPress
    {
        double at = 0.0;
        double hold = 0.25;
        uint16_t mask = 0u;
        uint8_t lx = 0x80;
        uint8_t ly = 0x80;
    };

    bool padStickDirection(const std::string &name, PadPress &press)
    {
        if (name == "lup")
            press.ly = 0x00;
        else if (name == "ldown")
            press.ly = 0xFF;
        else if (name == "lleft")
            press.lx = 0x00;
        else if (name == "lright")
            press.lx = 0xFF;
        else
            return false;
        return true;
    }

    uint16_t padButtonMask(const std::string &name)
    {
        static const std::pair<const char *, uint16_t> kButtons[] = {
            {"select", 1u << 0},  {"l3", 1u << 1},        {"r3", 1u << 2},      {"start", 1u << 3},
            {"up", 1u << 4},      {"right", 1u << 5},     {"down", 1u << 6},    {"left", 1u << 7},
            {"l2", 1u << 8},      {"r2", 1u << 9},        {"l1", 1u << 10},     {"r1", 1u << 11},
            {"triangle", 1u << 12}, {"circle", 1u << 13}, {"cross", 1u << 14}, {"square", 1u << 15},
        };
        for (const auto &button : kButtons)
        {
            if (name == button.first)
                return button.second;
        }
        return 0u;
    }

    std::vector<std::string> splitList(const std::string &text, char separator)
    {
        std::vector<std::string> parts;
        size_t start = 0;
        while (start <= text.size())
        {
            const size_t end = text.find(separator, start);
            parts.push_back(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
            if (end == std::string::npos)
                break;
            start = end + 1;
        }
        return parts;
    }

    // MKSM_HOST_PAD=0: the game ignores the real controller and keyboard (a pad script still presses), so that a test
    // run in the background is not driven by a controller used in another program (raylib reads the gamepad even
    // when the window is not focused)
    bool hostPadDisabled()
    {
        static const bool disabled = []
        {
            const char *setting = std::getenv("MKSM_HOST_PAD");
            return setting && std::strcmp(setting, "0") == 0;
        }();
        return disabled;
    }

    void releasePad()
    {
        if (hostPadDisabled())
            ps2_stubs::setPadOverrideState(0xFFFFu, 0x80, 0x80, 0x80, 0x80);
        else
            ps2_stubs::clearPadOverrideState();
    }

    void padScriptLoop(std::vector<PadPress> script)
    {
        const auto start = std::chrono::steady_clock::now();
        const auto elapsed = [&start]
        { return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); };
        double releasedAt = -1.0;
        for (const PadPress &press : script)
        {
            // a tenth of a second released between presses at least, so that each one is a new press
            const double start = std::max(press.at, releasedAt + 0.1);
            while (elapsed() < start)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            const double pressedAt = elapsed();
            ps2_stubs::setPadOverrideState(static_cast<uint16_t>(0xFFFFu & ~press.mask), press.lx, press.ly, 0x80, 0x80);
            std::fprintf(stderr, "[mksm-pad] t=%.1f s: buttons 0x%04X stick %02X,%02X held for %.2f s%s\n", pressedAt,
                         press.mask, press.lx, press.ly, press.hold,
                         start > press.at + 0.05 ? " (late: the press before was still held)" : "");
            while (elapsed() < pressedAt + press.hold)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            releasePad();
            releasedAt = elapsed();
        }
    }

    void startPadScript()
    {
        if (hostPadDisabled())
        {
            releasePad();
            std::fprintf(stderr, "[mksm-pad] the real controller and keyboard are ignored (MKSM_HOST_PAD=0)\n");
        }
        const char *list = std::getenv("MKSM_PAD_SCRIPT");
        if (!list || !*list)
            return;
        std::vector<PadPress> script;
        for (const std::string &item : splitList(list, ','))
        {
            const std::vector<std::string> fields = splitList(item, ':');
            if (fields.size() < 2 || fields.size() > 3)
            {
                if (!item.empty())
                    std::fprintf(stderr, "[mksm-pad] ignored '%s'\n", item.c_str());
                continue;
            }
            PadPress press;
            press.at = std::atof(fields[0].c_str());
            if (fields.size() == 3)
                press.hold = std::atof(fields[2].c_str());
            bool stick = false;
            for (const std::string &name : splitList(fields[1], '+'))
            {
                if (padStickDirection(name, press))
                {
                    stick = true;
                    continue;
                }
                const uint16_t mask = padButtonMask(name);
                if (mask == 0u)
                    std::fprintf(stderr, "[mksm-pad] unknown button '%s'\n", name.c_str());
                press.mask = static_cast<uint16_t>(press.mask | mask);
            }
            if (press.mask != 0u || stick)
                script.push_back(press);
        }
        std::sort(script.begin(), script.end(), [](const PadPress &a, const PadPress &b) { return a.at < b.at; });
        if (script.empty())
            return;
        std::thread(padScriptLoop, script).detach();
        std::fprintf(stderr, "[mksm-pad] %u scripted press(es)\n", static_cast<unsigned>(script.size()));
    }

    // MKSM_DEINTERLACE=0 shows the fields of the game's field rendering one by one instead of weaving them into the
    // full-height picture (patches/0017, 0019). MKSM_FILTER=nearest scales the picture to the window with nearest
    // sampling instead of bilinear filtering (patches/0019). MKSM_ASPECT=<w>:<h> or "window" sets the aspect the window
    // shows the picture at: 4:3, the TV's, by default (patches/0018); "window" follows the window's shape as it is
    // resized. Other than 4:3, the game's 3D view follows: 0x4F4E08 holds the horizontal scale of its projection,
    // (4/3) / aspect, read where the projection is set up (0x236D70, 0x24A178); 1.0 in the ELF, and the game's own
    // setter (0x2268B0) has no caller. A host thread keeps it in step with the aspect in use. The game's test for its
    // 16:9 camera tuning (0x36FB20: the scale, through the getter 0x2268A0, is 0.75 within 0.0005) is replaced so that
    // any picture wider than about 3:2 gets that tuning. The 2D screens are stretched to the aspect.
    constexpr uint32_t kAspectScaleAddress = 0x004F4E08u;

    float parseAspect(const char *setting)
    {
        float w = 0.0f;
        float h = 0.0f;
        char colon = 0;
        if (setting && std::sscanf(setting, "%f%c%f", &w, &colon, &h) == 3 && colon == ':' && w > 0.0f && h > 0.0f)
            return w / h;
        return -1.0f;
    }

    constexpr uint32_t kWidescreenTestAddress = 0x0036FB20u;
    constexpr uint32_t kWidescreenTestFirstWord = 0x27BDFFE0u; // addiu sp, sp, -0x20

    void widescreenTest(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        ctx->pc = getRegU32(ctx, 31);
        float scale = 1.0f;
        std::memcpy(&scale, rdram + kAspectScaleAddress, sizeof(scale));
        setReturnU32(ctx, scale <= 0.9f ? 1u : 0u); // 0.9: an aspect of (4/3) / 0.9, about 1.48
    }

    void aspectLoop(PS2Runtime *runtime)
    {
        uint8_t *rdram = runtime->memory().getRDRAM();
        float reported = 0.0f;
        for (;;)
        {
            const float aspect = std::max(runtime->shownDisplayAspect(), 0.1f);
            const float scale = (4.0f / 3.0f) / aspect;
            float current = 0.0f;
            std::memcpy(&current, rdram + kAspectScaleAddress, sizeof(current));
            if (current != scale)
            {
                std::memcpy(rdram + kAspectScaleAddress, &scale, sizeof(scale));
                const float change = aspect > reported ? aspect - reported : reported - aspect;
                if (change > 0.001f)
                {
                    std::fprintf(stderr, "[mksm-aspect] picture %.3f:1, 3D view scaled by %.4f\n", aspect, scale);
                    reported = aspect;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }

    // MKSM_MONITOR=<n> opens the window on monitor n: 1 is the primary, 2 and up the others from left to right (unset
    // or 0 leaves it where Windows puts it). A host thread waits for the runtime's window (GLFW's window class, in this
    // process) and places it in that monitor's work area, keeping its size, with the console window beside it.
    BOOL CALLBACK collectMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM data)
    {
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (GetMonitorInfoW(monitor, &info))
            reinterpret_cast<std::vector<MONITORINFO> *>(data)->push_back(info);
        return TRUE;
    }

    struct GameWindowSearch
    {
        DWORD process = 0;
        HWND found = nullptr;
    };

    BOOL CALLBACK findGameWindow(HWND window, LPARAM data)
    {
        auto *search = reinterpret_cast<GameWindowSearch *>(data);
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        wchar_t windowClass[16] = {};
        if (process == search->process && IsWindowVisible(window) && GetClassNameW(window, windowClass, 16) > 0 &&
            std::wcscmp(windowClass, L"GLFW30") == 0)
        {
            search->found = window;
            return FALSE;
        }
        return TRUE;
    }

    HWND consoleWindowToMove();

    void placeWindowLoop(unsigned monitor)
    {
        GameWindowSearch search;
        search.process = GetCurrentProcessId();
        for (int attempt = 0; attempt < 600 && !search.found; ++attempt)
        {
            EnumWindows(findGameWindow, reinterpret_cast<LPARAM>(&search));
            if (!search.found)
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        if (!search.found)
        {
            std::fprintf(stderr, "[mksm] MKSM_MONITOR: the game window did not appear\n");
            return;
        }
        std::vector<MONITORINFO> monitors;
        EnumDisplayMonitors(nullptr, nullptr, collectMonitor, reinterpret_cast<LPARAM>(&monitors));
        std::stable_sort(monitors.begin(), monitors.end(), [](const MONITORINFO &a, const MONITORINFO &b) {
            const bool aPrimary = (a.dwFlags & MONITORINFOF_PRIMARY) != 0;
            const bool bPrimary = (b.dwFlags & MONITORINFOF_PRIMARY) != 0;
            if (aPrimary != bPrimary)
                return aPrimary;
            return a.rcMonitor.left < b.rcMonitor.left;
        });
        if (monitor > monitors.size())
        {
            std::fprintf(stderr, "[mksm] MKSM_MONITOR=%u: there are %u monitor(s), the window stays\n", monitor,
                         static_cast<unsigned>(monitors.size()));
            return;
        }
        const RECT area = monitors[monitor - 1u].rcWork;
        RECT window{};
        GetWindowRect(search.found, &window);
        const LONG width = window.right - window.left;
        const LONG height = window.bottom - window.top;
        const HWND console = consoleWindowToMove();
        // With a console window beside it, the game goes to the right edge and the console fills the space on the
        // left; alone, it is centred.
        const LONG x = console ? (std::max)(area.left, area.right - width)
                               : area.left + (std::max)(0L, (area.right - area.left - width) / 2);
        const LONG y = area.top + (std::max)(0L, (area.bottom - area.top - height) / 2);
        SetWindowPos(search.found, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        if (console)
        {
            const LONG consoleWidth = (std::max)(480L, x - area.left);
            SetWindowPos(console, nullptr, area.left, area.top, consoleWidth, area.bottom - area.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
        std::fprintf(stderr, "[mksm] the window is on monitor %u of %u%s\n", monitor,
                     static_cast<unsigned>(monitors.size()), console ? ", the console beside it" : "");
    }

    // The window of the console the game writes to, when it is one the user sees: a classic console window, or the
    // Windows Terminal window that owns the console's pseudo window. Any other host (an editor's terminal, a
    // redirected run) is left alone.
    HWND consoleWindowToMove()
    {
        const HWND console = GetConsoleWindow();
        if (!console)
            return nullptr;
        if (IsWindowVisible(console))
            return console;
        const HWND owner = GetWindow(console, GW_OWNER);
        if (!owner || !IsWindowVisible(owner))
            return nullptr;
        DWORD process = 0;
        GetWindowThreadProcessId(owner, &process);
        HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process);
        if (!handle)
            return nullptr;
        wchar_t path[MAX_PATH] = {};
        DWORD size = MAX_PATH;
        const bool named = QueryFullProcessImageNameW(handle, 0, path, &size) != 0;
        CloseHandle(handle);
        const wchar_t *name = std::wcsrchr(path, L'\\');
        return named && name && _wcsicmp(name + 1, L"WindowsTerminal.exe") == 0 ? owner : nullptr;
    }

    // MKSM_VOLUME=<percent> sets the volume of the game's sound output (raylib's master volume, applied to the SPU2's
    // stream), once the audio device is open.

    void startVolume()
    {
        const char *setting = std::getenv("MKSM_VOLUME");
        if (!setting || !*setting)
            return;
        const float volume = (std::min)(100.0f, (std::max)(0.0f, static_cast<float>(std::atof(setting)))) / 100.0f;
        std::thread([volume]() {
            for (int attempt = 0; attempt < 600 && !IsAudioDeviceReady(); ++attempt)
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            if (!IsAudioDeviceReady())
                return;
            SetMasterVolume(volume);
            std::fprintf(stderr, "[mksm] sound volume %.0f %%\n", volume * 100.0f);
        }).detach();
    }

    void startWindowPlacement()
    {
        const char *setting = std::getenv("MKSM_MONITOR");
        const int monitor = setting ? std::atoi(setting) : 0;
        if (monitor > 0)
            std::thread(placeWindowLoop, static_cast<unsigned>(monitor)).detach();
    }

    void configureDisplay(PS2Runtime &runtime)
    {
        const char *filter = std::getenv("MKSM_FILTER");
        if (filter && std::strcmp(filter, "nearest") == 0)
        {
            ps2SetHostSmoothScaling(false);
            std::fprintf(stderr, "[mksm] nearest scaling (MKSM_FILTER=nearest)\n");
        }
        const char *deinterlace = std::getenv("MKSM_DEINTERLACE");
        if (deinterlace && deinterlace[0] == '0')
        {
            runtime.gs().setFieldBlending(false);
            std::fprintf(stderr, "[mksm] field blending off (MKSM_DEINTERLACE=0)\n");
        }
        const char *setting = std::getenv("MKSM_ASPECT");
        if (!setting || !*setting)
            return;
        float aspect = 0.0f; // "window": the picture fills the window
        if (std::strcmp(setting, "window") != 0)
        {
            aspect = parseAspect(setting);
            if (aspect <= 0.0f)
            {
                std::fprintf(stderr, "[mksm] MKSM_ASPECT=%s is not <w>:<h> or window; the picture stays 4:3\n", setting);
                return;
            }
        }
        runtime.setDisplayAspect(aspect);
        std::fprintf(stderr, "[mksm] display aspect %s\n", setting);
        const float fourThirds = 4.0f / 3.0f;
        if (aspect != 0.0f && aspect < fourThirds + 0.001f && aspect > fourThirds - 0.001f)
            return; // 4:3: the game's own 3D view
        if (readU32(runtime.memory().getRDRAM(), kWidescreenTestAddress) == kWidescreenTestFirstWord &&
            runtime.replaceFunction(kWidescreenTestAddress, widescreenTest))
            std::fprintf(stderr, "[mksm-aspect] the 16:9 camera tuning applies to pictures wider than about 3:2\n");
        std::thread(aspectLoop, &runtime).detach();
    }

    // MKSM_TRACE_AUDIO=1 (with the runtime's own [mksm-audio] line about the output ring): every five seconds, how the
    // sound unit's data side fared ([mksm-audio] spu2): blocks fetched from the drivers' ADMA rings, the blocks that
    // repeated a non-silent block of the same slot (the driver had not refilled it), the holds of the paced IOP and
    // the holds given up, with the frames displayed in those seconds. Repeated blocks with the crackle point at a late
    // feed (docs/research/2026-12-08-sound-crackle.md).
    void spu2TraceLoop(PS2Runtime *runtime)
    {
        static const char *const kNames[] = {"blocks_fetched", "repeated_blocks", "holds", "hold_timeouts",
                                             "input_interrupts"};
        constexpr size_t kCount = sizeof(kNames) / sizeof(kNames[0]);
        uint64_t last[kCount] = {};
        uint64_t lastFrames = ps2_frame_counter::displayedFrames();
        bool primed = false;
        for (;;)
        {
            std::this_thread::sleep_for(std::chrono::seconds(5));
            uint64_t now[kCount] = {};
            const ps2x::iop::DebugSnapshot snapshot = runtime->iopDebugSnapshot();
            for (const ps2x::iop::DebugService &service : snapshot.services)
            {
                if (service.name != "spu2")
                    continue;
                for (const ps2x::iop::DebugMetric &metric : service.metrics)
                    for (size_t i = 0; i < kCount; ++i)
                        if (metric.name == kNames[i])
                            now[i] = metric.value;
            }
            const uint64_t frames = ps2_frame_counter::displayedFrames();
            if (primed)
                std::fprintf(stderr,
                             "[mksm-audio] spu2: fetched=%llu repeated=%llu holds=%llu hold_timeouts=%llu "
                             "interrupts=%llu, %.1f frames a second\n",
                             static_cast<unsigned long long>(now[0] - last[0]),
                             static_cast<unsigned long long>(now[1] - last[1]),
                             static_cast<unsigned long long>(now[2] - last[2]),
                             static_cast<unsigned long long>(now[3] - last[3]),
                             static_cast<unsigned long long>(now[4] - last[4]),
                             static_cast<double>(frames - lastFrames) / 5.0);
            std::memcpy(last, now, sizeof(last));
            lastFrames = frames;
            primed = true;
        }
    }

    void installSpu2Trace(PS2Runtime &runtime)
    {
        const char *flag = std::getenv("MKSM_TRACE_AUDIO");
        if (flag && *flag == '1')
            std::thread(spu2TraceLoop, &runtime).detach();
    }

    // MKSM_ISO=<path>: the disc image for the sector reads the game does outside the files extracted into game\
    // (the runtime serves sceCdRead from the registered files first, then from this image).
    void configureDiscImage()
    {
        const char *iso = std::getenv("MKSM_ISO");
        if (!iso || !*iso)
            return;
        PS2Runtime::IoPaths paths = PS2Runtime::getIoPaths();
        paths.cdImage = std::filesystem::path(iso);
        PS2Runtime::setIoPaths(paths);
        std::fprintf(stderr, "[mksm] disc image: %s\n", iso);
    }

    // The game's own NTSC mode, 60 fields a second, by default; MKSM_VIDEO=pal keeps the disc's PAL mode (50 Hz). The
    // PAL disc keeps the NTSC build's code: its boot function stores 1 into the PAL flag (0x4E5CAC, at 0x2132E0), and
    // some 180 places read the flag (the video mode sceGsResetGraph gets, 3 or 2, the field height and the rest). The
    // flag is cleared right after that store, in the call that follows it (sub_00476C38, an allocation, called from
    // 0x2132E4), so the game starts in NTSC mode; SetGsCrt's mode then gives the 60 Hz vertical blank
    // (patches/0027).
    constexpr uint32_t kPalFlagAddress = 0x004E5CACu;
    constexpr uint32_t kAfterPalFlagFunction = 0x00476C38u;
    constexpr uint32_t kAfterPalFlagReturn = 0x002132ECu; // 0x2132E4 + 8
    constexpr uint32_t kPalFlagStore = 0x002132E0u;
    constexpr uint32_t kPalFlagStoreWord = 0xAFC25CACu; // sw $v0, 0x5CAC($fp)
    PS2Runtime::RecompiledFunction g_originalAfterPalFlag = nullptr;

    void ntscAfterPalFlag(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (getRegU32(ctx, 31) == kAfterPalFlagReturn && readU32(rdram, kPalFlagAddress) != 0u)
        {
            writeU32(rdram, kPalFlagAddress, 0u);
            std::fprintf(stderr, "[mksm] NTSC mode: the PAL flag is cleared\n");
        }
        g_originalAfterPalFlag(rdram, ctx, runtime);
    }

    void configureVideoMode(PS2Runtime &runtime)
    {
        const char *setting = std::getenv("MKSM_VIDEO");
        if (setting && std::strcmp(setting, "pal") == 0)
        {
            std::fprintf(stderr, "[mksm] MKSM_VIDEO=pal: the disc's PAL mode (50 Hz)\n");
            return;
        }
        if (readU32(runtime.memory().getRDRAM(), kPalFlagStore) != kPalFlagStoreWord)
        {
            std::fprintf(stderr, "[mksm] NTSC mode: unexpected code at 0x%06X, the game stays PAL\n", kPalFlagStore);
            return;
        }
        g_originalAfterPalFlag = runtime.lookupFunction(kAfterPalFlagFunction);
        if (!g_originalAfterPalFlag || !runtime.replaceFunction(kAfterPalFlagFunction, ntscAfterPalFlag))
        {
            std::fprintf(stderr, "[mksm] NTSC mode: sub_%08X not found, the game stays PAL\n", kAfterPalFlagFunction);
            return;
        }
        std::fprintf(stderr, "[mksm] the game's NTSC mode (60 Hz; MKSM_VIDEO=pal for the disc's 50 Hz)\n");
    }

    // MKSM_DEBUG_MENU=1: the pause menu's Continue opens the game's own debug menu instead, as the "Debug Menu" option
    // of ermaccer's MKSMHook does on the US release (it rewrites the menu entry at 0x4C6FD8 to text 0x19F, handler
    // 0x1AAE80). On the PAL disc the same table is at 0x4C72C8 (Continue: text 0x1A4, handler 0x1AA9C0, which sets
    // the resume flag) and the code lies 0x2D0 bytes higher: the debug menu's handler is 0x1AB150 (it builds a menu
    // from 0x4C7690). The table is static data, so it is rewritten once, after the ELF is loaded.
    constexpr uint32_t kPauseMenuEntry = 0x004C72C8u;
    constexpr uint32_t kContinueText = 0x1A4u;
    constexpr uint32_t kContinueHandler = 0x001AA9C0u;
    constexpr uint32_t kDebugMenuText = 0x19Fu;
    constexpr uint32_t kDebugMenuHandler = 0x001AB150u;

    void configureDebugMenu(PS2Runtime &runtime)
    {
        const char *setting = std::getenv("MKSM_DEBUG_MENU");
        if (!setting || *setting == '0')
            return;
        uint8_t *rdram = runtime.memory().getRDRAM();
        if (readU32(rdram, kPauseMenuEntry) != kContinueText || readU32(rdram, kPauseMenuEntry + 4u) != kContinueHandler ||
            !runtime.lookupFunction(kDebugMenuHandler))
        {
            std::fprintf(stderr, "[mksm] MKSM_DEBUG_MENU: the pause menu entry at 0x%06X is not the expected one\n",
                         kPauseMenuEntry);
            return;
        }
        writeU32(rdram, kPauseMenuEntry, kDebugMenuText);
        writeU32(rdram, kPauseMenuEntry + 4u, kDebugMenuHandler);
        std::fprintf(stderr, "[mksm] MKSM_DEBUG_MENU: the pause menu's Continue opens the debug menu\n");
    }

    // MKSM_TRACE_ROOM=1: the room being played, every time it changes ([mksm-room]): the map number the room manager
    // (0x5E32C0) holds at +4 and the room's name from the room table (0x4E1260, one record pointer per map number,
    // counted from 0: the record keeps its number at +0x48 and its name at +0x1C), with the time since the start; a host thread polls it every 100 ms. Map Select and the room pass
    // label rooms by their place in a list; this tells which room actually loaded.
    constexpr uint32_t kRoomManager = 0x005E32C0u;
    constexpr uint32_t kRoomTable = 0x004E1260u;

    std::string guestString(const uint8_t *rdram, uint32_t address, size_t limit = 64)
    {
        std::string text;
        if (address < 0x00100000u || address >= 0x02000000u)
            return text;
        for (size_t i = 0; i < limit; ++i)
        {
            const char c = static_cast<char>(rdram[(address + i) & 0x1FFFFFFFu]);
            if (c == 0)
                break;
            text.push_back(c >= 32 && c < 127 ? c : '?');
        }
        return text;
    }

    void roomTraceLoop(PS2Runtime *runtime)
    {
        const auto start = std::chrono::steady_clock::now();
        uint32_t last = 0xFFFFFFFFu;
        while (true)
        {
            const uint8_t *rdram = runtime->memory().getRDRAM();
            const uint32_t map = readU32(rdram, kRoomManager + 4u);
            if (map != last)
            {
                last = map;
                std::string name;
                if (map < 256u)
                {
                    const uint32_t record = readU32(rdram, kRoomTable + 4u * map);
                    if (record >= 0x00100000u && record < 0x02000000u)
                        name = guestString(rdram, readU32(rdram, record + 0x1Cu));
                }
                const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
                std::fprintf(stderr, "[mksm-room] %7.1f s map %u (0x%02X, area %u) %s\n", seconds, map, map, map >> 5,
                             name.empty() ? "-" : name.c_str());
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }

    void startRoomTrace(PS2Runtime &runtime)
    {
        const char *flag = std::getenv("MKSM_TRACE_ROOM");
        if (!flag || std::atoi(flag) == 0)
            return;
        std::thread(roomTraceLoop, &runtime).detach();
        std::fprintf(stderr, "[mksm-room] tracing the room being played\n");
    }

    // MKSM_TRACE_DISPLAY=1: the display registers (PMODE, SMODE1, SMODE2, DISPFB1/2, DISPLAY1/2) every time they
    // change, decoded, with the time since the start ([mksm-display]); a host thread polls them every 2 ms.
    void displayTraceLoop(PS2Runtime *runtime)
    {
        const auto start = std::chrono::steady_clock::now();
        std::array<uint64_t, 7> last{};
        bool first = true;
        while (true)
        {
            const GSRegisters &gs = runtime->memory().gs();
            const std::array<uint64_t, 7> now{gs.pmode, gs.smode1, gs.smode2, gs.dispfb1, gs.display1, gs.dispfb2,
                                              gs.display2};
            if (first || now != last)
            {
                first = false;
                last = now;
                const double seconds =
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
                const auto fb = [](uint64_t v, uint32_t &fbp, uint32_t &fbw, uint32_t &psm)
                { fbp = static_cast<uint32_t>(v & 0x1FFu); fbw = static_cast<uint32_t>((v >> 9) & 0x3Fu);
                  psm = static_cast<uint32_t>((v >> 15) & 0x1Fu); };
                uint32_t fbp1, fbw1, psm1, fbp2, fbw2, psm2;
                fb(now[3], fbp1, fbw1, psm1);
                fb(now[5], fbp2, fbw2, psm2);
                const auto disp = [](uint64_t v, char *out, size_t size)
                {
                    std::snprintf(out, size, "dx=%u dy=%u magh=%u magv=%u dw=%u dh=%u", static_cast<uint32_t>(v & 0xFFFu),
                                  static_cast<uint32_t>((v >> 12) & 0x7FFu), static_cast<uint32_t>((v >> 23) & 0xFu),
                                  static_cast<uint32_t>((v >> 27) & 0x3u), static_cast<uint32_t>((v >> 32) & 0xFFFu),
                                  static_cast<uint32_t>((v >> 44) & 0x7FFu));
                };
                char d1[96], d2[96];
                disp(now[4], d1, sizeof(d1));
                disp(now[6], d2, sizeof(d2));
                std::fprintf(stderr,
                             "[mksm-display] %7.2f s pmode=0x%llX cmod=%u smode2=%u | fb1 fbp=0x%X fbw=%u psm=0x%X %s | "
                             "fb2 fbp=0x%X fbw=%u psm=0x%X %s\n",
                             seconds, static_cast<unsigned long long>(now[0]), static_cast<uint32_t>((now[1] >> 13) & 3u),
                             static_cast<uint32_t>(now[2] & 3u), fbp1, fbw1, psm1, d1, fbp2, fbw2, psm2, d2);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }

    void startDisplayTrace(PS2Runtime &runtime)
    {
        const char *flag = std::getenv("MKSM_TRACE_DISPLAY");
        if (!flag || std::atoi(flag) == 0)
            return;
        std::thread(displayTraceLoop, &runtime).detach();
        std::fprintf(stderr, "[mksm-display] tracing the display registers\n");
    }

    // MKSM_TRACE_THREADS_EVERY=<s>: every <s> seconds, from a host thread, the EE threads ([mksm-threads], as the call
    // summaries print them), the IOP's progress and diagnostics ([mksm-iop]) and the display registers ([mksm-gs]):
    // what every side waits for when the game stops presenting.
    void threadWatchLoop(PS2Runtime *runtime, double every)
    {
        const auto start = std::chrono::steady_clock::now();
        uint64_t lastInstructions = 0;
        size_t lastDiagnostics = 0;
        while (true)
        {
            std::this_thread::sleep_for(std::chrono::duration<double>(every));
            const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            printThreads(runtime, "second", static_cast<uint32_t>(seconds));
            const ps2x::iop::DebugSnapshot iop = runtime->iopDebugSnapshot();
            std::fprintf(stderr, "[mksm-iop] t=%.0fs instructions +%llu, cycles %llu, threads %u, rpc servers %u, modules %u\n",
                         seconds, static_cast<unsigned long long>(iop.emulatorInstructions - lastInstructions),
                         static_cast<unsigned long long>(iop.emulatorCycles), iop.emulatorThreads, iop.emulatorRpcServers,
                         iop.emulatorLoadedModules);
            lastInstructions = iop.emulatorInstructions;
            for (size_t i = lastDiagnostics; i < iop.diagnostics.size(); ++i)
                std::fprintf(stderr, "[mksm-iop]   %s\n", iop.diagnostics[i].c_str());
            lastDiagnostics = iop.diagnostics.size();
            printGsDisplay(runtime);
        }
    }

    void startThreadWatch(PS2Runtime &runtime)
    {
        const char *every = std::getenv("MKSM_TRACE_THREADS_EVERY");
        if (!every || std::atof(every) <= 0.0)
            return;
        std::thread(threadWatchLoop, &runtime, std::atof(every)).detach();
        std::fprintf(stderr, "[mksm-threads] watching the threads every %s s\n", every);
    }

    void applyMksmOverrides(PS2Runtime &runtime)
    {
        // The VU1 programs translated ahead of time (vu1_runtime.cpp, MKSM_VU1).
        mksmInstallVu1(runtime);
        mksmInstallVu0(runtime); // the VU0 microprograms likewise (vu0_runtime.cpp, MKSM_VU0)
        mksmInstallGsDump(runtime);
        // The runtime logs through stdout, which is block-buffered when redirected to a file; without this the end
        // of logs/run.log is lost when scripts/run.cmd stops the game.
        std::setvbuf(stdout, nullptr, _IONBF, 0);
        // The window title: the game's name, the displayed frames and the frame rate (patches/0003, 0023).
        ps2_frame_counter::titleName() = "Mortal Kombat: Shaolin Monks";
        // The runtime's own guest allocations (SIF command packets, GS upload packets...) go below the ELF, which
        // loads at 0x100000: the heap SetupHeap names is the one the game's own malloc manages (patches/0020).
        runtime.setPrivateGuestHeap(0x000A0000u, 0x00100000u);
        // The runtime's guest pools (0x31000 bytes) and the stacks of guest invocations (20 of 16 KB) go below that
        // heap too (patches/0071): at 0x1F00000-0x1FE0000 they cut 960 KB off the heap the game asks for (up to its
        // main stack at 0x1FF0000), and a cutscene's 434 KB stream buffer did not fit (Wasteland Map 10 stayed black).
        // Nothing of the game lives below 0x100000; the first 128 KB stay unused: the runtime's EE kernel words are there
        // (the syscall table mirror at 0x11F80, the probe words at 0x2F0) and a pool on top of them would clobber them.
        if (!runtime.setRuntimeGuestArea(0x00020000u, 0x00054000u, 0x000A0000u))
            std::fprintf(stderr, "[mksm] the runtime guest area was refused\n");
        configureDiscImage();
        configureDisplay(runtime);
        startWindowPlacement();
        startVolume();
        configureVideoMode(runtime);
        configureDebugMenu(runtime);
        replaceSbrk(runtime);
        installMovieSkip(runtime);
        installGameText(runtime);
        installSaveDeletion(runtime);
        installSpu2Trace(runtime);
        installSyncVTrace(runtime);
        installThreadTrace(runtime);
        installNodeLoopGuard(runtime);
        parseWatches();
        installCallTrace(runtime);
        startProfiler(runtime);
        startPadScript();
        startDisplayTrace(runtime);
        startRoomTrace(runtime);
        startThreadWatch(runtime);
        std::fprintf(stderr, "[mksm] overrides applied: Mortal Kombat: Shaolin Monks (SLES-53524)\n");
    }
}

PS2_REGISTER_GAME_OVERRIDE("Mortal Kombat: Shaolin Monks (SLES-53524)", "SLES_535.24", 0x0011C038u, 0u, applyMksmOverrides)
