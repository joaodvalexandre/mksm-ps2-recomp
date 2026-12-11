// Game override module for MKSM (PAL, SLES-53524), compiled into ps2EntryRunner next to the
// generated code (scripts\build.ps1 copies src\*.cpp into PS2Recomp\ps2xRuntime\src\runner).
//
// The runtime applies it when the booted ELF is named SLES_535.24 and its entry point is 0x0011C038. Everything
// specific to this game (address bindings, replacements, diagnostics) goes here; the runtime itself stays generic.
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <cmath>
#include <map>
#include <set>
#include <atomic>
#include <mutex>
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
#include "ps2_host_pacing.h"
#include "text_pack.h"
#include "settings_live.h"
#include "settings_file.h"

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
    // patches/0081: an override of one port only
    void setPadPortOverrideState(int port, uint16_t buttons, uint8_t lx, uint8_t ly, uint8_t rx, uint8_t ry);
    void clearPadPortOverrideState(int port);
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
    std::atomic<bool> g_skipMovies{false}; // the PC settings change it while the game runs (mksm_live)

    void skippingMovieStep(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (!g_skipMovies.load(std::memory_order_relaxed))
        {
            g_originalMovieStep(rdram, ctx, runtime);
            return;
        }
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
        // installed in any case, so that the PC settings can turn the skip on and off while the game runs
        const char *flag = std::getenv("MKSM_SKIP_MOVIES");
        g_skipMovies = flag && *flag == '1';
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
        if (g_skipMovies)
            std::fprintf(stderr, "[mksm] movies are skipped (MKSM_SKIP_MOVIES=1)\n");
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
        // with its resume entries (patches/0075)
        if (runtime.replaceFunctionWithResumes(hook.address, hook.end, wrapper, &hook.original) == 0u)
        {
            std::fprintf(stderr, "[mksm] %s could not be wrapped\n", hook.name);
            return false;
        }
        return true;
    }

    // The save data is checked without message boxes (the user's request): the checks run as before, only their
    // dialogs are not built. The memory card start-up 0x218EA0 calls 0x216EE0, which only builds the autosave notice ("... uses
    // an Autosave feature ... Press X to continue", system message 81; 0x2F9808) and returns, and the boot's checks
    // call 0x217508 ("Checking save data", message 48) and 0x2171E0 ("Loading data", message 20, its one caller
    // 0x219A88 and 0x219EA4's). No caller uses what they return. A box is built again every frame while it is up
    // (the boot: about 240 frames of checking, 180 of loading). None of the three is shown, at boot or on Load Game.
    // MKSM_BOOT_MESSAGES=1 keeps them (the older pad scripts press Cross on the notice).
    // On the first start there is no save: the game asks "No MKSM save data found. Do you wish to create save data
    // and save now?" (system message 69, built by 0x218220 every frame while it is up; it returns 0x3F4 once Yes is
    // chosen, and its five callers 0x21F37C .. 0x21FCB4 then go on to create the save). The question is answered Yes
    // at once without the box, so the game makes its save file itself on its first start (the user's request).
    // The checks are also paced for the console's card: before each card step they wait 10 vertical blanks
    // (`for 10: 0x24D050`, 20 before the second read) and they keep their box up for at least 60 frames, building it
    // and presenting a frame (0x319CB8, the front end's frame) in a loop. The card answers at once here and the boxes
    // are not shown, so those waits (by their call sites) and the frames of those loops are skipped: Load Game's
    // check took about 0.75 s with the main menu standing still.
    struct BootDialog
    {
        uint32_t address;
        uint32_t end; // the next function
        const char *name;
        PS2Runtime::RecompiledFunction original;
        uint32_t answer; // what the builder returns instead (0: nothing chosen; 0x3F4: Yes)
    };
    constexpr uint32_t kBootDialogFirstWords[2] = {0x27BDFDF0u, 0x3C02004Fu}; // addiu sp, sp, -0x210; lui v0, 0x4f
    BootDialog g_bootDialogs[4] = {
        {0x00216EE0u, 0x00217068u, "autosave notice", nullptr, 0u},
        {0x00217508u, 0x002176A8u, "checking save data", nullptr, 0u},
        {0x002171E0u, 0x00217380u, "loading data", nullptr, 0u},
        {0x00218220u, 0x002183A4u, "create save data question", nullptr, 0x3F4u},
    };
    GuestHook g_dialogFrameHook{0x00319CB8u, 0x00319F38u, 0x27BDFF70u, "the message box frame", nullptr, 0u};
    // the calls of 0x319CB8 in the checks' box loops, and of the vsync wait in their card waits
    constexpr uint32_t kBoxFrameCalls[] = {0x00218578u, 0x002185D0u, 0x00218654u, 0x002186A4u, 0x00218804u, 0x0021887Cu,
                                           0x002188CCu, 0x00218B54u, 0x00218E24u, 0x0021E874u, 0x0021EBA4u};
    constexpr uint32_t kCardWaitCalls[] = {0x00218AB8u, 0x00219B30u, 0x0021A028u, 0x0021A0B8u,
                                           0x0021A418u, 0x0021A4A4u, 0x0021A850u, 0x0021B2C8u};
    constexpr uint32_t kVsyncWait = 0x0024D050u;
    PS2Runtime::RecompiledFunction g_originalCardVsyncWait = nullptr;

    template <size_t N>
    bool calledFrom(const uint32_t (&calls)[N], uint32_t returnAddress)
    {
        for (uint32_t call : calls)
            if (returnAddress == call + 8u)
                return true;
        return false;
    }

    void dialogFrame(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (ctx->pc == g_dialogFrameHook.address && calledFrom(kBoxFrameCalls, getRegU32(ctx, 31)))
        {
            ctx->pc = getRegU32(ctx, 31);
            return;
        }
        g_dialogFrameHook.original(rdram, ctx, runtime);
    }

    void cardVsyncWait(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (ctx->pc == kVsyncWait && calledFrom(kCardWaitCalls, getRegU32(ctx, 31)))
        {
            ctx->pc = getRegU32(ctx, 31);
            return;
        }
        g_originalCardVsyncWait(rdram, ctx, runtime);
    }

    template <size_t Index>
    void bootDialog(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        BootDialog &dialog = g_bootDialogs[Index];
        if (ctx->pc != dialog.address) // a resume inside the builder
        {
            dialog.original(rdram, ctx, runtime);
            return;
        }
        ctx->pc = getRegU32(ctx, 31);
        setReturnU32(ctx, dialog.answer);
        if (dialog.answer != 0u)
            std::fprintf(stderr, "[mksm] no save data: the game creates it (the question is answered Yes)\n");

    }

    void installBootMessageSkip(PS2Runtime &runtime)
    {
        const char *keep = std::getenv("MKSM_BOOT_MESSAGES");
        if (keep && *keep == '1')
            return;
        const PS2Runtime::RecompiledFunction wrappers[4] = {bootDialog<0>, bootDialog<1>, bootDialog<2>, bootDialog<3>};
        const uint8_t *rdram = runtime.memory().getRDRAM();
        for (size_t i = 0; i < std::size(g_bootDialogs); ++i)
        {
            BootDialog &dialog = g_bootDialogs[i];
            if (readU32(rdram, dialog.address) != kBootDialogFirstWords[0] ||
                readU32(rdram, dialog.address + 4u) != kBootDialogFirstWords[1] ||
                runtime.replaceFunctionWithResumes(dialog.address, dialog.end, wrappers[i], &dialog.original) == 0u)
                std::fprintf(stderr, "[mksm] %s dialog not found at 0x%08X, it is shown\n", dialog.name, dialog.address);
        }
        installGuestHook(runtime, g_dialogFrameHook, dialogFrame);
        g_originalCardVsyncWait = runtime.lookupFunction(kVsyncWait);
        if (!g_originalCardVsyncWait || !runtime.replaceFunction(kVsyncWait, cardVsyncWait))
            std::fprintf(stderr, "[mksm] the card checks' waits could not be skipped\n");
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
        // the PC rows of the pause menu's Game Options (installPcOptionRows)
        {"pc_aspect", "Aspect Ratio"},
        {"pc_scaling", "Scaling"},
        {"pc_deinterlace", "Deinterlace"},
        {"pc_supersampling", "Super-sampling"},
        {"pc_progressive", "Resolution"},
        {"pc_skip_movies", "Skip Movies"},
        {"pc_language", "Language"},
        {"pc_fill_window", "Fill Window"},
        {"pc_smooth", "Smooth"},
        {"pc_sharp", "Sharp"},
        {"pc_next_start", "%s (next start)"},
        {"pc_framerate", "Frame Rate Limit"},
        {"pc_monitor_rate", "Monitor"},
        // the front end's menu labels, drawn in the font in place of their pictures (installFontLabels)
        {"label_versus", "Versus Mode"},
        {"label_controller", "Controller"},
        {"label_audio", "Audio"},
        {"label_gameplay", "Gameplay"},
        {"label_mode", "Mode"},
        {"label_match_time", "Vs Match Time"},
        {"label_rounds", "Vs Rounds"},
        {"label_concept_art", "Concept Art"},
        {"label_character_select", "Character Select"},
        {"label_level_select", "Level Select"},
        {"label_pc_settings", "PC Settings"},
        {"pc_save", "Save"},
        {"pc_change", "Change"},
        {"label_quit_game", "Quit Game"},
        {"quit_title", "Quit the game?"},
        {"delete_screen_title", "Delete Game"},
        {"pc_volume", "Volume"},
    };
    constexpr uint32_t kTextFooterSelectId = 1480u;
    constexpr uint32_t kPortKey = 0xFFFFFFFFu; // the key of the appended strings (the disc's keys are hashes)
    enum : uint32_t
    {
        kPortDeleteTitle,
        kPortDeleteFooter,
        kPortPcAspect,
        kPortPcScaling,
        kPortPcDeinterlace,
        kPortPcSupersampling,
        kPortPcProgressive,
        kPortPcSkipMovies,
        kPortPcLanguage,
        kPortPcFillWindow,
        kPortPcSmooth,
        kPortPcSharp,
        kPortPcNextStart,
        kPortPcFramerate,
        kPortPcMonitorRate,
        kPortLabelVersus,
        kPortLabelController,
        kPortLabelAudio,
        kPortLabelGameplay,
        kPortLabelMode,
        kPortLabelMatchTime,
        kPortLabelRounds,
        kPortLabelConceptArt,
        kPortLabelCharacterSelect,
        kPortLabelLevelSelect,
        kPortLabelPcSettings,
        kPortPcSave,
        kPortPcChange,
        kPortLabelQuitGame,
        kPortQuitTitle,
        kPortDeleteScreenTitle,
        kPortPcVolume,
        kPortTextCount
    };
    static_assert(kPortTextCount == std::size(kPortStrings), "one id per port string");
    void pcOptionRowsTextLoaded(uint8_t *rdram); // the Game Options rows take the port strings' ids

    // The language: the game always runs its English set (the splash, the menu pictures, the voices and the layouts
    // stay English) and a chosen language changes only the words. The boot's text queue (0x1CFB98, single caller
    // 0x1D41F0) is the only reader of the language word for the text: it is wrapped to see the chosen set while it
    // runs, so the two text assets come from that set (docs/research/2026-12-11-sound-options-and-language.md, B).
    constexpr uint32_t kLanguageAddress = 0x004E5C08u;   // the disc set in use (0 English: everything but the text)
    constexpr uint32_t kPickLanguageAddress = 0x00227378u; // returns the disc set from the system language
    constexpr uint32_t kPickLanguageFirstWords[2] = {0x27BDFFF0u, 0xFFBF0000u};
    constexpr uint32_t kTextQueueAddress = 0x001CFB98u;   // queues the game text and system messages of the set
    constexpr uint32_t kTextQueueEnd = 0x001CFDD8u;
    constexpr uint32_t kTextQueueFirstWords[2] = {0x27BDFFE0u, 0x0000202Du};
    using mksm_text::decodePackValue;
    using mksm_text::discLanguageIndex;
    using mksm_text::encodePackValue;
    using mksm_text::kDiscLanguageNames;
    using mksm_text::kDiscLanguages;
    using mksm_text::TextPack;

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

    std::unique_ptr<TextPack> g_textPack;
    uint32_t g_textLanguage = 0; // the disc set the text comes from (MKSM_LANGUAGE, or a text pack's base)
    PS2Runtime::RecompiledFunction g_textQueueOriginal = nullptr;
    bool g_pcWording = true;
    std::filesystem::path g_textExportPath;
    std::string g_textExport[2];  // the exported sections, by loader
    std::string g_portValues[std::size(kPortStrings)];
    uint32_t g_portTextBase = 0;  // the id of the first port string, 0 until the game text is loaded
    PS2Runtime *g_displayRuntime = nullptr; // for the settings menu's live changes (mksm_live), guest calls and Quit Game
    uint32_t g_deleteTitle = 0;   // the strings the save deletion shows, 0 until the game text is loaded
    uint32_t g_quitTitle = 0;     // the title of Quit Game's dialog
    uint32_t g_deleteFooter = 0;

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

        auto pack = std::make_unique<TextPack>(mksm_text::parseTextPack(
            std::move(content), path.filename().string(), code,
            [](const std::string &message) { std::fprintf(stderr, "%s\n", message.c_str()); }));
        std::fprintf(stderr, "[mksm] text pack %s: %u strings over the %s text (%s)\n", code.c_str(), pack->count,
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
        setReturnU32(ctx, 0u); // English, whatever the language of the text
    }

    // The text queue and its resume entries: the language word reads as the text's set while a piece of it runs.
    void wrappedTextQueue(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t word = readU32(rdram, kLanguageAddress);
        writeU32(rdram, kLanguageAddress, g_textLanguage);
        g_textQueueOriginal(rdram, ctx, runtime);
        writeU32(rdram, kLanguageAddress, word);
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
        for (size_t i = kPortPcAspect; i < std::size(kPortStrings); ++i)          // the others as they are
            entries.emplace_back(kPortKey, g_portValues[i]);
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

        editTextStrings(index, g_textLanguage, entries);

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

        const uint32_t language = std::min<uint32_t>(g_textLanguage, 4u);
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
                     "# MKSM, PC port: text pack (UTF-8). See docs/TRANSLATING.md.\n"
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
            g_quitTitle = readU32(rdram, table + (g_portTextBase + kPortQuitTitle) * 4u) & 0x1FFFFFFFu;
            pcOptionRowsTextLoaded(rdram);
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
            const int disc = discLanguageIndex(code);
            if (disc >= 0)
                g_textLanguage = static_cast<uint32_t>(disc);
            else
            {
                const std::filesystem::path path = textPackDirectory() / (std::string(code) + ".txt");
                if (loadTextPack(path, code))
                    g_textLanguage = static_cast<uint32_t>(g_textPack->base);
                else
                    std::fprintf(stderr, "[mksm] MKSM_LANGUAGE=%s: no disc language and no text pack %s; the game's text is used\n",
                                 code, path.string().c_str());
            }
        }

        // the game runs in English (whatever the system language says); the text queue alone sees another set
        uint8_t *rdram = runtime.memory().getRDRAM();
        if (readU32(rdram, kPickLanguageAddress) == kPickLanguageFirstWords[0] &&
            readU32(rdram, kPickLanguageAddress + 4u) == kPickLanguageFirstWords[1] &&
            runtime.replaceFunction(kPickLanguageAddress, pickLanguage))
        {
            if (g_textLanguage != 0u)
            {
                if (readU32(rdram, kTextQueueAddress) == kTextQueueFirstWords[0] &&
                    readU32(rdram, kTextQueueAddress + 4u) == kTextQueueFirstWords[1] &&
                    runtime.replaceFunctionWithResumes(kTextQueueAddress, kTextQueueEnd, wrappedTextQueue, &g_textQueueOriginal) != 0u)
                    std::fprintf(stderr, "[mksm] the game runs in English with the %s text\n", kDiscLanguageNames[g_textLanguage]);
                else
                {
                    g_textQueueOriginal = nullptr;
                    std::fprintf(stderr, "[mksm] the text queue was not found at 0x%08X; the text stays English\n", kTextQueueAddress);
                }
            }
        }
        else
            std::fprintf(stderr, "[mksm] the language picker was not found at 0x%08X\n", kPickLanguageAddress);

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
            // The resume entries inside the loader (the instruction after each call) run the same generated function
            // and are wrapped too (patches/0075, which does not log the addresses that have no function of their own).
            if (runtime.replaceFunctionWithResumes(loader.address, loader.end, wrappers[i], &loader.original) == 0u)
            {
                std::fprintf(stderr, "[mksm] %s loader could not be wrapped, text left as it is\n", loader.name);
                loader.original = nullptr;
                continue;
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
    constexpr uint32_t kMainMenuScreen = 0x005CA578u;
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
    // Quit Game's box: the same dialog with its own title, put in place of Load Game's text only while the dialog
    // draws (screenRenderBefore), so the menu's Load Game row and the dialog's close animation keep the right words
    bool g_quitDialog = false;    // the dialog is up for Quit Game (the main menu's rows are hidden behind it)
    bool g_quitAnswer = false;    // its Cross and Triangle are still answered here
    bool g_quitDialogRendered = false;
    uint32_t g_quitTitleSaved = 0;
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

    // After the last saved game is deleted the list is empty: the game is given a Triangle on it (the user's request),
    // so it goes back to the main menu its own way (sound, animation, the save buffer freed; Continue is then greyed).
    bool g_backToMainMenu = false;
    bool g_mainHighlightAgain = false; // the main menu highlights its cursor row again once it takes input
    struct
    {
        uint32_t pressedAddress, pressed;
        bool armed;
    } g_backPress{};

    bool anySavedGame(uint8_t *rdram)
    {
        for (uint32_t row = 0; row < kSaveSlotCount; ++row)
            if (const uint32_t record = saveSlotRecord(rdram, row))
                if (readU32(rdram, record + kSaveSlotUsedOffset) == 1u)
                    return true;
        return false;
    }

    void beforeLoadGameInput(uint8_t *rdram, R5900Context *ctx)
    {
        if (g_deleteRow >= 0)
            restoreDialogTitle(rdram); // the list is live again: the dialog closed some other way
        const uint32_t screen = getRegU32(ctx, 4);
        const uint32_t pressedAddress = getRegU32(ctx, 6) & 0x1FFFFFFFu;
        if (g_backToMainMenu && screen == kLoadGameScreen && pressedAddress != 0u && pressedAddress < 0x02000000u - 4u)
        {
            g_backPress = {pressedAddress, readU32(rdram, pressedAddress), true};
            writeU32(rdram, pressedAddress, kButtonTriangle);
            return;
        }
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
        if (g_backPress.armed)
        {
            g_backPress.armed = false;
            writeU32(rdram, g_backPress.pressedAddress, g_backPress.pressed);
            if (readU32(rdram, kLoadGameScreen + kScreenNext) == kMainMenuScreen &&
                readU32(rdram, kLoadGameScreen + kScreenTransition) == 1u)
            {
                g_backToMainMenu = false;
                writeU32(rdram, kMainMenuScreen + 0x34u, 0u); // its cursor off Load Game, greyed now: Single Player
                g_mainHighlightAgain = true;
                std::fprintf(stderr, "[mksm] no saved game left: back to the main menu\n");
            }
        }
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
        if ((g_deleteRow < 0 && !g_quitAnswer) || getRegU32(ctx, 4) != kConfirmDialog || pressedAddress == 0u ||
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
        const uint32_t options = readU32(rdram, kConfirmDialog + kDialogOptions) & 0x1FFFFFFFu;
        const bool yes = (pressed & kButtonCross) != 0u && options != 0u && options < 0x02000000u - 0x10u &&
                         readU32(rdram, options + kOptionsChoice) == 1u;
        if (g_quitAnswer)
        {
            if (yes)
            {
                std::fprintf(stderr, "[mksm] Quit Game: the game closes\n");
                if (g_displayRuntime)
                    g_displayRuntime->requestStop();
                return;
            }
            // No or Triangle: back to the main menu, its cursor on Quit Game
            writeU32(rdram, kConfirmDialog + kScreenNext, kMainMenuScreen);
            writeU32(rdram, kConfirmDialog + kScreenTransition, 1u);
            writeU32(rdram, kMainMenuScreen + kScreenTransition, 0u);
            writeU32(rdram, kMainMenuScreen + kScreenEntryDelay, 1u);
            g_quitAnswer = false; // the box closes with its own animation, still titled for Quit Game
            return;
        }
        if ((pressed & kButtonCross) != 0u)
        {
            if (yes && deleteSavedGame(rdram, static_cast<uint32_t>(g_deleteRow)) && !anySavedGame(rdram))
                g_backToMainMenu = true;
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
        if (const char *classic = std::getenv("MKSM_CLASSIC"); classic && *classic == '1')
            return; // Classic mode: Load Game as the game made it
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

    // MKSM_STALL=<start>:<length>[:<every>] (seconds): a test for the sound when the game slows down. From <start>
    // for <length> seconds, repeated every <every> seconds if given, the game thread sleeps 40 ms at each vsync wait
    // (0x24D050), which drops the game to about 20 frames a second; outside the windows it runs normally.
    PS2Runtime::RecompiledFunction g_originalStallSyncV = nullptr;
    double g_stallStart = 0.0, g_stallLength = 0.0, g_stallEvery = 0.0;
    std::chrono::steady_clock::time_point g_stallEpoch;

    void stallingSyncVWrapper(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (ctx->pc == kSyncVWrapperAddress)
        {
            double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_stallEpoch).count() - g_stallStart;
            if (t >= 0.0 && g_stallEvery > 0.0)
                t = std::fmod(t, g_stallEvery);
            if (t >= 0.0 && t < g_stallLength)
                std::this_thread::sleep_for(std::chrono::milliseconds(40));
        }
        g_originalStallSyncV(rdram, ctx, runtime);
    }

    void installStall(PS2Runtime &runtime)
    {
        const char *setting = std::getenv("MKSM_STALL");
        if (!setting || !*setting)
            return;
        if (std::sscanf(setting, "%lf:%lf:%lf", &g_stallStart, &g_stallLength, &g_stallEvery) < 2 || g_stallLength <= 0.0)
        {
            std::fprintf(stderr, "[mksm-stall] MKSM_STALL=<start>:<length>[:<every>] (seconds), not '%s'\n", setting);
            return;
        }
        g_originalStallSyncV = runtime.lookupFunction(kSyncVWrapperAddress);
        if (!g_originalStallSyncV || !runtime.replaceFunction(kSyncVWrapperAddress, stallingSyncVWrapper))
        {
            std::fprintf(stderr, "[mksm-stall] cannot hook the vsync wait at 0x%08X\n", kSyncVWrapperAddress);
            return;
        }
        g_stallEpoch = std::chrono::steady_clock::now();
        std::fprintf(stderr, "[mksm-stall] the game slows to about 20 fps from %.1f s for %.1f s%s\n", g_stallStart,
                     g_stallLength, g_stallEvery > 0.0 ? ", repeated" : "");
    }

    // The music's right channel slipping a ring lap behind the left (the crackle, docs/MKSM.md 2026-12-10). The EE
    // decodes the ADX into two PCM rings and DMAs them to CRI_ADXI's two IOP rings; each frame CRI's server step
    // (EE 0x431DE8) and the driver's per-vblank thread (IOP +0x88) exchange a mailbox (IOP 0x125440) in which the
    // driver lists the played part of each ring and the EE answers with the transfers that refill them. The driver's
    // refill (IOP +0x5298, thread +0x5530 at priority 39) hands those parts back left then right without a lock, while
    // the mailbox is built under the driver's interrupt lock (+0x6558 / +0x65A4). When the vblank woke the mailbox
    // thread between the two handbacks, the EE saw the left one only and refilled the left ring alone; the right
    // ring's accounting then left the 0x200 grid until playback overtook its writes, and every refill clicked. The
    // refill's two call sites (+0x5474, +0x55BC) are pointed at a stub that runs it under the same lock, so the
    // mailbox sees both handbacks or neither. Installed at the first server step, once the driver is loaded.
    // MKSM_ADX_REFILL_LOCK=0 leaves the driver as it is.
    constexpr uint32_t kAdxServerAddress = 0x00431DE8u;
    constexpr uint32_t kAdxiDefaultBase = 0x00051E00u;
    constexpr uint32_t kAdxiRefill = 0x5298u, kAdxiLock = 0x6558u, kAdxiUnlock = 0x65A4u;
    constexpr uint32_t kAdxiRefillCalls[2] = {0x5474u, 0x55BCu};
    PS2Runtime::RecompiledFunction g_originalAdxServer = nullptr;
    std::atomic<bool> g_adxRefillLockDone{false};

    uint32_t mipsJal(uint32_t target) { return 0x0C000000u | ((target >> 2) & 0x03FFFFFFu); }

    bool adxiBaseMatches(PS2Runtime &runtime, uint32_t base)
    {
        auto word = [&](uint32_t offset, uint32_t &value) { return runtime.readIopMemory(base + offset, &value, 4); };
        uint32_t value = 0;
        if (!word(kAdxiRefill, value) || value != 0x27BDFFD0u) // addiu sp, sp, -0x30
            return false;
        if (!word(kAdxiLock + 8u, value) || value != 0x27BDFFE8u || !word(kAdxiUnlock + 0x20u, value) ||
            value != 0x27BDFFE8u) // the lock routines' addiu sp, sp, -0x18
            return false;
        for (uint32_t call : kAdxiRefillCalls)
            if (!word(call, value) || value != mipsJal(base + kAdxiRefill))
                return false;
        return true;
    }

    void installAdxRefillLock(PS2Runtime &runtime)
    {
        uint32_t base = kAdxiDefaultBase;
        if (!adxiBaseMatches(runtime, base))
        {
            base = 0;
            for (uint32_t candidate = 0x10000u; candidate < 0x1F0000u && !base; candidate += 0x100u)
                if (adxiBaseMatches(runtime, candidate))
                    base = candidate;
        }
        if (!base)
        {
            std::fprintf(stderr, "[mksm-adx] CRI_ADXI's refill not found: the music refill keeps no lock\n");
            return;
        }
        const uint32_t stub = runtime.allocateIopMemory(0x40u, 16u);
        if (!stub)
        {
            std::fprintf(stderr, "[mksm-adx] no IOP memory for the music refill lock\n");
            return;
        }
        const uint32_t code[] = {
            0x27BDFFE8u,                 // addiu sp, sp, -0x18
            0xAFBF0010u,                 // sw    ra, 0x10(sp)
            mipsJal(base + kAdxiLock),   // jal   lock
            0xAFA40014u,                 //  sw   a0, 0x14(sp)
            mipsJal(base + kAdxiRefill), // jal   refill
            0x8FA40014u,                 //  lw   a0, 0x14(sp)
            mipsJal(base + kAdxiUnlock), // jal   unlock
            0x00000000u,                 //  nop
            0x8FBF0010u,                 // lw    ra, 0x10(sp)
            0x00000000u,                 // nop
            0x03E00008u,                 // jr    ra
            0x27BD0018u,                 //  addiu sp, sp, 0x18
        };
        if (!runtime.writeIopMemory(stub, code, sizeof(code)))
            return;
        const uint32_t call = mipsJal(stub);
        for (uint32_t site : kAdxiRefillCalls)
            runtime.writeIopMemory(base + site, &call, 4);
        std::fprintf(stderr, "[mksm-adx] CRI_ADXI at IOP 0x%05X: its music refill runs under the driver's lock\n", base);
    }

    void adxServerWithRefillLock(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (ctx->pc == kAdxServerAddress && !g_adxRefillLockDone.exchange(true))
            installAdxRefillLock(*runtime);
        g_originalAdxServer(rdram, ctx, runtime);
    }

    void installAdxRefillLockHook(PS2Runtime &runtime)
    {
        const char *flag = std::getenv("MKSM_ADX_REFILL_LOCK");
        if (flag && *flag == '0')
            return;
        g_originalAdxServer = runtime.lookupFunction(kAdxServerAddress);
        if (!g_originalAdxServer || !runtime.replaceFunction(kAdxServerAddress, adxServerWithRefillLock))
            std::fprintf(stderr, "[mksm-adx] the ADX server step 0x%08X was not found\n", kAdxServerAddress);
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
    // thread sets the runtime's pad override for the hold time (0.08 s by default: a longer hold repeats in the menus), and the keyboard and gamepad work
    // as usual in between. Buttons are joined with '+': cross, circle, square, triangle, start, select, up, down, left,
    // right, l1, l2, r1, r2, l3, r3, and the left stick pushed all the way: lup, ldown, lleft, lright (some dialogs,
    // such as the memory card ones, move their cursor with the stick only). Example: MKSM_PAD_SCRIPT=40:cross,50:start:0.5
    // A press ending in @2 is made on the second pad port only (the second player of Ko-op, patches/0081); the others
    // reach both ports, as the keyboard does.
    struct PadPress
    {
        double at = 0.0;
        int port = -1; // -1: every port
        double hold = 0.08;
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
            if (press.port >= 0)
                ps2_stubs::setPadPortOverrideState(press.port, static_cast<uint16_t>(0xFFFFu & ~press.mask), press.lx,
                                                   press.ly, 0x80, 0x80);
            else
                ps2_stubs::setPadOverrideState(static_cast<uint16_t>(0xFFFFu & ~press.mask), press.lx, press.ly, 0x80, 0x80);
            std::fprintf(stderr, "[mksm-pad] t=%.1f s: buttons 0x%04X stick %02X,%02X held for %.2f s%s%s\n", pressedAt,
                         press.mask, press.lx, press.ly, press.hold, press.port >= 0 ? " on port 2" : "",
                         start > press.at + 0.05 ? " (late: the press before was still held)" : "");
            while (elapsed() < pressedAt + press.hold)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            if (press.port >= 0)
                ps2_stubs::clearPadPortOverrideState(press.port);
            else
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
            std::string buttons = fields[1];
            if (const size_t at = buttons.find("@2"); at != std::string::npos)
            {
                press.port = 1;
                buttons.erase(at);
            }
            if (fields.size() == 3)
                press.hold = std::atof(fields[2].c_str());
            bool stick = false;
            for (const std::string &name : splitList(buttons, '+'))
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

    // The front end's Flash clips keep their 4:3 shape on a wider picture: each clip shape is drawn with the matrix at
    // 0x4F45D0 (x' = m0 x + m1 y + m2, in twips of the 640-wide screen; set per element by 0x230D90), and the shape hook
    // (shapeDrawBefore) squeezes its x by the 3D view's scale k = (4/3) / aspect for the game's draw of that shape. A
    // shape keeps its distance from the screen's edge on its side (the main menu's rows and logo on the left, as on a
    // 4:3 screen); one near the centre, or nearly as wide as the screen (a background), stays centred. Text the port
    // draws in a shape's place follows the same anchor. MKSM_WIDE_2D=stretch keeps the clips stretched to the picture.
    // The default for now (the user, 2026-12-11) is MKSM_WIDE_2D=center: every 2D piece, backgrounds too, is squeezed
    // into a 4:3 box in the middle of the picture, while the 3D view is as wide as the aspect; MKSM_WIDE_2D=anchor is
    // the anchored layout above (the HUD at the picture's edges, the Start screen's stretched frame), still in work.
    constexpr uint32_t kScreenWidthAddress = 0x004F500Cu; // 640
    bool g_wide2d = true;
    bool g_wideCenter = true; // MKSM_WIDE_2D=center
    float g_wideA = 1.0f, g_wideB = 0.0f; // the anchor of the shape being drawn (wideAnchor)

    // x' = a x + b (frame pixels) for a box from left to right: a background (nearly the screen's width) stays as it
    // is, stretched over the picture
    std::pair<float, float> wideAnchor(const uint8_t *rdram, float left, float right, float frameWidth = 0.0f)
    {
        float k = 1.0f;
        std::memcpy(&k, rdram + kAspectScaleAddress, sizeof(k));
        if (!g_wide2d || !(k > 0.05f && k < 0.999f))
            return {1.0f, 0.0f};
        const float width = frameWidth > 0.0f ? frameWidth
                                              : static_cast<float>(static_cast<int32_t>(readU32(rdram, kScreenWidthAddress)));
        const float centre = width * 0.5f, middle = (left + right) * 0.5f;
        if (g_wideCenter)
            return {k, centre * (1.0f - k)};
        if (right - left >= width * 0.95f)
            return {1.0f, 0.0f};
        if (std::fabs(middle - centre) <= width * 0.08f)
            return {k, centre * (1.0f - k)};
        return {k, middle < centre ? 0.0f : width * (1.0f - k)};
    }

    // A clip element (0x373BA8 draws its shapes with the element in s2) is anchored as a whole, by the box of all its
    // shapes in its last draw: a background made of tiles stays whole, a row keeps its picture and its text together.
    struct WideElement
    {
        float left = INFINITY, right = -INFINITY;         // this draw so far
        float lastLeft = INFINITY, lastRight = -INFINITY; // the last whole draw
        std::chrono::steady_clock::time_point at{};       // its last shape
    };
    std::unordered_map<uint32_t, WideElement> g_wideElements, g_wideClips;
    uint32_t g_wideLastElement = 0, g_wideLastClip = 0;
    std::set<uint32_t> g_wideFullClips; // clips with an element across the screen

    // The boxes of the dialogs and panels drawn lately, with their anchors: text and rectangles drawn inside one (its
    // rows, its button hints) take its anchor, so that they stay in it.
    struct WideRegion
    {
        float left, right, top, bottom;
        std::pair<float, float> anchor;
        std::chrono::steady_clock::time_point at;
    };
    std::vector<WideRegion> g_wideRegions;
    // the strings the port queued lately (their centre and top): they keep their own anchor, not a dialog's they lie in
    // (the main menu's rows behind the Quit box)
    struct WidePortText
    {
        float centre, top;
        std::chrono::steady_clock::time_point at;
    };
    std::vector<WidePortText> g_widePortTexts;

    void noteWidePortText(float centre, float top)
    {
        const auto now = std::chrono::steady_clock::now();
        g_widePortTexts.erase(std::remove_if(g_widePortTexts.begin(), g_widePortTexts.end(),
                                             [&](const WidePortText &t) { return now - t.at > std::chrono::milliseconds(100); }),
                              g_widePortTexts.end());
        if (g_widePortTexts.size() < 256u)
            g_widePortTexts.push_back({centre, top, now});
    }

    bool isWidePortText(float left, float right, float top, float bottom)
    {
        const float centre = (left + right) * 0.5f;
        for (const WidePortText &t : g_widePortTexts)
            if (std::fabs(t.centre - centre) < 4.0f && t.top >= top - 12.0f && t.top <= bottom)
                return true;
        return false;
    }

    void noteWideRegion(float left, float right, float top, float bottom, std::pair<float, float> anchor)
    {
        const auto now = std::chrono::steady_clock::now();
        for (WideRegion &region : g_wideRegions)
            if (std::fabs(region.left - left) < 1.0f && std::fabs(region.right - right) < 1.0f &&
                std::fabs(region.top - top) < 1.0f && std::fabs(region.bottom - bottom) < 1.0f)
            {
                region.anchor = anchor, region.at = now;
                return;
            }
        g_wideRegions.erase(std::remove_if(g_wideRegions.begin(), g_wideRegions.end(),
                                           [&](const WideRegion &r) { return now - r.at > std::chrono::milliseconds(200); }),
                            g_wideRegions.end());
        if (g_wideRegions.size() < 64u)
            g_wideRegions.push_back({left, right, top, bottom, anchor, now});
    }

    const WideRegion *wideRegionOf(float left, float right, float top, float bottom)
    {
        const auto now = std::chrono::steady_clock::now();
        const WideRegion *best = nullptr;
        for (const WideRegion &region : g_wideRegions)
            if (now - region.at <= std::chrono::milliseconds(200) && left >= region.left - 4.0f &&
                right <= region.right + 4.0f && top >= region.top - 4.0f && bottom <= region.bottom + 4.0f &&
                (!best || region.right - region.left < best->right - best->left))
                best = &region;
        return best;
    }
    std::unordered_map<uint32_t, WideElement> g_wideDialogs; // their other shapes
    uint32_t g_wideLastDialog = 0;
    std::unordered_map<uint32_t, WideElement> g_wideDialogYs; // their tops and bottoms (as left and right)
    uint32_t g_wideLastDialogY = 0;

    // the box of a clip's or an element's shapes, this draw and the last
    std::pair<float, float> wideBox(std::unordered_map<uint32_t, WideElement> &boxes, uint32_t &lastKey, uint32_t key,
                                    float left, float right)
    {
        if (boxes.size() > 4096u)
            boxes.clear();
        WideElement &e = boxes[key];
        // a new draw: another key since, or a frame later (a clip draws its shapes within a millisecond or two)
        const auto now = std::chrono::steady_clock::now();
        const bool stale = now - e.at > std::chrono::milliseconds(4);
        e.at = now;
        if (key != lastKey || stale)
        {
            if (e.right >= e.left)
                e.lastLeft = e.left, e.lastRight = e.right;
            e.left = INFINITY, e.right = -INFINITY;
            lastKey = key;
        }
        e.left = std::min(e.left, left), e.right = std::max(e.right, right);
        const bool last = e.lastRight >= e.lastLeft;
        return {last ? std::min(e.lastLeft, e.left) : e.left, last ? std::max(e.lastRight, e.right) : e.right};
    }

    // A clip that spans the screen from edge to edge is a layer of a background (the menus' scenery, made of tiles, in
    // several clips) or a full-screen fade: it stays as it is. Otherwise each element has its anchor.
    std::pair<float, float> wideElementAnchor(const uint8_t *rdram, uint32_t player, uint32_t clip, uint32_t element,
                                              float left, float right, float top, float bottom)
    {
        const float width = static_cast<float>(static_cast<int32_t>(readU32(rdram, kScreenWidthAddress)));
        // a clip with one element across the screen (a dialog's dimming layer) is not a background of tiles
        if (right - left >= width * 0.95f)
            g_wideFullClips.insert(player);
        const std::pair<float, float> clipBox = wideBox(g_wideClips, g_wideLastClip, player, left, right);
        const std::pair<float, float> elementBox = wideBox(g_wideElements, g_wideLastElement, element, left, right);
        const std::pair<float, float> anchor = wideAnchor(rdram, 0.0f, 1.0f); // (k, centre (1 - k)), or none
        if (anchor.first == 1.0f || g_wideCenter)
            return anchor;
        (void)clip;
        const bool dialog = g_wideFullClips.count(player) != 0u;
        if (clipBox.first <= width * 0.02f && clipBox.second >= width * 0.98f && !dialog)
            return {1.0f, 0.0f};
        if (dialog && right - left < width * 0.95f)
        {
            // a dialog over a dimming layer: its box and contents keep together. The dimming is drawn as pieces around
            // the box (strips across the screen above and below it, and at the left and right edges): a piece at an
            // edge keeps the edge and reaches the squeezed box.
            const bool atLeft = left <= width * 0.02f, atRight = right >= width * 0.98f;
            if (atLeft || atRight)
            {
                const WideElement &d = g_wideDialogs[player];
                if (!(d.lastRight > d.lastLeft) || right <= left)
                    return {1.0f, 0.0f};
                const std::pair<float, float> a = wideAnchor(rdram, d.lastLeft, d.lastRight);
                const float to = atLeft ? right * a.first + a.second : left * a.first + a.second; // the moved end
                const float s = atLeft ? (to - left) / (right - left) : (right - to) / (right - left);
                return {s, atLeft ? left - s * left : to - s * left};
            }
            const std::pair<float, float> box = wideBox(g_wideDialogs, g_wideLastDialog, player, left, right);
            const std::pair<float, float> y = wideBox(g_wideDialogYs, g_wideLastDialogY, player, top, bottom);
            const std::pair<float, float> anchor = wideAnchor(rdram, box.first, box.second);
            noteWideRegion(box.first, box.second, y.first, y.second, anchor);
            return anchor;
        }
        return wideAnchor(rdram, elementBox.first, elementBox.second);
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


    // The aspect a setting names: <w>:<h>, or 0 for "window" (the picture fills the window); -1 when it is neither.
    float aspectOfSetting(const char *setting)
    {
        if (!setting || !*setting)
            return 4.0f / 3.0f;
        if (std::strcmp(setting, "window") == 0)
            return 0.0f;
        return parseAspect(setting);
    }

    void configureDisplay(PS2Runtime &runtime)
    {
        g_displayRuntime = &runtime;
        // The 3D view follows the aspect in use from the start, 4:3 included (a scale of 1.0, the ELF's own, and the
        // replaced test then answers as the game's), so that the settings menu can change the aspect while the game
        // runs.
        if (readU32(runtime.memory().getRDRAM(), kWidescreenTestAddress) == kWidescreenTestFirstWord &&
            runtime.replaceFunction(kWidescreenTestAddress, widescreenTest))
            std::fprintf(stderr, "[mksm-aspect] the 16:9 camera tuning applies to pictures wider than about 3:2\n");
        std::thread(aspectLoop, &runtime).detach();
        {
            const char *wide2d = std::getenv("MKSM_WIDE_2D");
            g_wide2d = !(wide2d && std::string(wide2d) == "stretch");
            g_wideCenter = g_wide2d && !(wide2d && std::string(wide2d) == "anchor");
        }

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
        const float aspect = aspectOfSetting(setting);
        if (aspect < 0.0f)
        {
            std::fprintf(stderr, "[mksm] MKSM_ASPECT=%s is not <w>:<h> or window; the picture stays 4:3\n", setting);
            return;
        }
        runtime.setDisplayAspect(aspect);
        std::fprintf(stderr, "[mksm] display aspect %s\n", setting);
    }

    // PC settings as rows of the pause menu's Game Options (Select in a level, then Options; docs/QOL.md section 1,
    // docs/research/2026-12-10-options-menu.md section 6). That list is the game's generic text menu: its descriptor
    // (0x4C7F28) points at a row table of {text id, 0} ended by 0xFFFFFFFF (+0x54), a draw callback (+0x58) and an
    // event callback (+0x60), and keeps the cursor at +0x6C. The six rows of the game are followed here by the PC rows
    // (labels are port strings, so a text pack translates them): the row table is rebuilt in guest memory, the event
    // callback is wrapped to change a PC row's value on Left/Right (events 2 and 3), keep it on Accept (4: written to
    // settings.ini) and restore it on Back (6), and the draw callback to draw the selected PC row's value as the game
    // draws the camera row's. The game's callbacks do nothing for rows past the sixth. The description box shows game
    // text 0x593 + cursor (the row's own label for the first five): while it is drawn for a PC row, that entry of the
    // text table points at the row's label. The display rows apply at once; the others at the next start.
    // The engine's list drawing (0x1981A8: manager, descriptor) measures the rows (0x198EE0) and draws them (0x1988D8)
    // from the descriptor's table, every row from the first: the game's lists never had more than fit. While it draws
    // this list, the descriptor points at a table of the six rows of a window that follows the cursor, and the cursor
    // is the one within the window.
    constexpr uint32_t kOptionListDescriptor = 0x004C7F28u;
    constexpr uint32_t kOptionListRows = kOptionListDescriptor + 0x54u;
    constexpr uint32_t kOptionListCursor = kOptionListDescriptor + 0x6Cu;
    constexpr uint32_t kOptionGameRowTable = 0x004C7EF0u;
    constexpr uint32_t kOptionGameRows = 6u;
    constexpr uint32_t kOptionDescriptionText = 0x593u;
    constexpr uint32_t kDrawCenteredText = 0x002F53A0u; // (x, y, alpha, 1, text), as the camera row's value
    constexpr uint32_t kTextOn = 1481u;
    constexpr uint32_t kTextOff = 1482u;
    enum : uint32_t
    {
        kOptionEventLeft = 2u,
        kOptionEventRight = 3u,
        kOptionEventAccept = 4u,
        kOptionEventBack = 6u
    };

    struct PcChoice
    {
        const char *value; // as settings.ini holds it
        const char *text;  // shown as it is (Latin-1), when no id below
        uint32_t port;     // a port string, or kTextOn / kTextOff + 0x80000000 for the game's On and Off
    };
    constexpr uint32_t kGameText = 0x80000000u;
    constexpr uint32_t kNoText = 0xFFFFFFFFu;

    struct PcRow
    {
        const char *key;
        uint32_t label; // port string
        bool live;      // applies at once; otherwise at the next start
        std::vector<PcChoice> choices;
        size_t current = 0;
        size_t kept = 0;  // the value of the last Accept (or of the start)
        size_t start = 0; // the value in force since the start
    };

    std::vector<PcRow> g_pcRows;
    uint32_t g_pcRowTable = 0;   // the rebuilt row table in guest memory
    uint32_t g_pcValueText = 0;  // a guest buffer for the value drawn
    GuestHook g_optionEventHook{0x001A91F0u, 0x001A9748u, 0x27BDFF60u, "the Game Options events", nullptr, 0u};
    GuestHook g_optionDrawHook{0x001A8D20u, 0x001A9048u, 0x27BDFFA0u, "the Game Options drawing", nullptr, 0u};
    GuestHook g_optionDescriptionHook{0x001A9048u, 0x001A91F0u, 0x27BDFF70u, "the Game Options description", nullptr,
                                      0u};
    GuestHook g_listDrawHook{0x001981A8u, 0x001985C0u, 0x27BDFF40u, "the menu list drawing", nullptr, 0u};
    constexpr uint32_t kOptionVisibleRows = 6u; // as many as the game's list, which its box fits
    uint32_t g_windowTable = 0;   // the rows of the window, in guest memory
    uint32_t g_windowStart = 0;   // the first row of the window
    bool g_windowDrawn = false;   // the descriptor points at the window
    uint32_t g_windowSavedCursor = 0;
    uint32_t g_windowSavedVisible = 0;
    constexpr uint32_t kOptionListVisible = kOptionListDescriptor + 0x64u; // the rows the drawing places
    uint32_t g_descriptionSwap = 0;     // the text table entry pointed at a PC row's label, 0 when none
    uint32_t g_descriptionOriginal = 0; // its value before

    void buildPcRows()
    {
        g_pcRows = {
            {"display.aspect", kPortPcAspect, true,
             {{"4:3", "4:3", kNoText}, {"16:10", "16:10", kNoText}, {"16:9", "16:9", kNoText}, {"21:9", "21:9", kNoText},
              {"window", nullptr, kPortPcFillWindow}}},
            {"display.filter", kPortPcScaling, true, {{"bilinear", nullptr, kPortPcSmooth}, {"nearest", nullptr, kPortPcSharp}}},
            {"display.framerate", kPortPcFramerate, true,
             {{"60", "60", kNoText}, {"120", "120", kNoText}, {"240", "240", kNoText}, {"monitor", nullptr, kPortPcMonitorRate}}},
            {"display.supersampling", kPortPcSupersampling, true,
             {{"1", nullptr, kGameText | kTextOff}, {"2", "2x", kNoText}, {"4", "4x", kNoText}, {"8", "8x", kNoText}, {"16", "16x", kNoText}}},
            {"display.resolution", kPortPcProgressive, true, {{"1", "1x", kNoText}, {"2", "2x", kNoText}}},
            {"game.language", kPortPcLanguage, false,
             {{"en", "English", kNoText}, {"fr", "Fran\xE7" "ais", kNoText}, {"it", "Italiano", kNoText},
              {"de", "Deutsch", kNoText}, {"es", "Espa\xF1ol", kNoText}}},
        };
        for (PcRow &row : g_pcRows)
        {
            const std::string value = mksm_settings::value(row.key);
            bool found = false;
            for (size_t i = 0; i < row.choices.size() && !found; ++i)
                if (value == row.choices[i].value)
                    row.current = i, found = true;
            if (!found && !value.empty())
            {
                // a value set by hand (another aspect, a text pack) keeps its place; its text must outlive the rows
                static std::vector<std::unique_ptr<std::string>> kept;
                kept.push_back(std::make_unique<std::string>(value));
                row.choices.push_back({kept.back()->c_str(), kept.back()->c_str(), kNoText});
                row.current = row.choices.size() - 1u;
            }
            row.kept = row.start = row.current;
        }
    }

    // The text of a game or port string id, as loaded (Latin-1)
    std::string gameText(uint8_t *rdram, uint32_t id)
    {
        const uint32_t table = readU32(rdram, kTextTablePointer) & 0x1FFFFFFFu;
        if (table == 0u || id >= readU32(rdram, kTextCount))
            return {};
        const uint32_t text = readU32(rdram, table + id * 4u) & 0x1FFFFFFFu;
        if (text == 0u || text >= PS2_RAM_SIZE)
            return {};
        const char *start = reinterpret_cast<const char *>(rdram + text);
        return std::string(start, strnlen(start, PS2_RAM_SIZE - text));
    }

    std::string pcValueText(uint8_t *rdram, const PcRow &row)
    {
        const PcChoice &choice = row.choices[row.current];
        std::string text;
        if (choice.port == kNoText)
            text = choice.text;
        else if (choice.port & kGameText)
            text = gameText(rdram, choice.port & ~kGameText);
        else if (g_portTextBase != 0u)
            text = gameText(rdram, g_portTextBase + choice.port);
        if (!row.live && row.current != row.start && g_portTextBase != 0u)
        {
            const std::string format = gameText(rdram, g_portTextBase + kPortPcNextStart);
            const size_t at = format.find("%s");
            if (at != std::string::npos)
                text = format.substr(0, at) + text + format.substr(at + 2u);
        }
        return text;
    }

    void applyPcRow(const PcRow &row)
    {
        const std::string value = row.choices[row.current].value;
        mksm_settings::setValue(row.key, value);
        if (!row.live)
            return;
        const std::string key = row.key;
        if (key == "display.aspect")
            mksm_live::applyAspect(value);
        else if (key == "display.filter")
            mksm_live::applyFilter(value);
        else if (key == "display.framerate")
            mksm_live::applyFramerate(value);
        else if (key == "display.supersampling" || key == "display.resolution")
            mksm_live::applyPicture();
    }

    void pcOptionRowsTextLoaded(uint8_t *rdram)
    {
        if (g_pcRowTable == 0u)
            return;
        for (size_t i = 0; i < g_pcRows.size(); ++i)
            writeU32(rdram, g_pcRowTable + (kOptionGameRows + i) * 8u, g_portTextBase + g_pcRows[i].label);
    }

    PcRow *selectedPcRow(uint8_t *rdram)
    {
        const uint32_t cursor = readU32(rdram, kOptionListCursor);
        if (cursor < kOptionGameRows || cursor - kOptionGameRows >= g_pcRows.size())
            return nullptr;
        return &g_pcRows[cursor - kOptionGameRows];
    }

    void stepPcRow(PcRow &row, bool forward)
    {
        const size_t count = row.choices.size();
        row.current = forward ? (row.current + 1u) % count : (row.current + count - 1u) % count;
        applyPcRow(row);
    }

    void acceptPcRows()
    {
        bool changed = false;
        for (PcRow &row : g_pcRows)
        {
            changed = changed || row.current != row.kept;
            row.kept = row.current;
        }
        if (changed)
            std::fprintf(stderr, "[mksm] PC settings %s %s\n", mksm_settings::save() ? "saved to" : "could not be saved to",
                         mksm_settings::path().string().c_str());
    }

    void revertPcRows()
    {
        for (PcRow &row : g_pcRows)
            if (row.current != row.kept)
            {
                row.current = row.kept;
                applyPcRow(row);
            }
    }

    void optionEventBefore(uint8_t *rdram, R5900Context *ctx)
    {
        const uint32_t event = getRegU32(ctx, 5);
        if (event == kOptionEventLeft || event == kOptionEventRight)
        {
            if (PcRow *row = selectedPcRow(rdram))
                stepPcRow(*row, event == kOptionEventRight);
        }
        else if (event == kOptionEventAccept)
            acceptPcRows();
        else if (event == kOptionEventBack)
            revertPcRows();
    }

    void optionEventAfter(uint8_t *, R5900Context *) {}

    // Calls a game function from host code at a point where the game's state is that of a call (after a wrapped
    // function returned): arguments in a0-a3 and t0, the return address a word no code is at; the registers are restored
    // afterwards. For short leaf-like work (drawing a string), which does not reach a scheduler checkpoint.
    void callGameFunction(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t address,
                          std::initializer_list<uint32_t> arguments)
    {
        const PS2Runtime::RecompiledFunction function = runtime->lookupFunction(address);
        if (!function)
            return;
        const R5900Context saved = *ctx;
        static const int kArgumentRegisters[] = {4, 5, 6, 7, 8, 9, 10};
        size_t i = 0;
        for (uint32_t argument : arguments)
            if (i < std::size(kArgumentRegisters))
                ctx->r[kArgumentRegisters[i++]] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(argument)));
        constexpr uint32_t kReturnMark = 0x00000008u; // inside the kernel's first words: no game code returns there
        ctx->r[31] = _mm_set_epi64x(0, kReturnMark);
        ctx->pc = address;
        function(rdram, ctx, runtime);
        if (ctx->pc != kReturnMark)
            std::fprintf(stderr, "[mksm] a call to 0x%08X from host code stopped at 0x%08X\n", address, ctx->pc);
        *ctx = saved;
    }

    uint32_t callGameFunctionF(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t address,
                               std::initializer_list<uint32_t> arguments, float f12 = 0.0f, float f13 = 0.0f)
    {
        const PS2Runtime::RecompiledFunction function = runtime ? runtime->lookupFunction(address) : nullptr;
        if (!function)
            return 0u;
        const R5900Context saved = *ctx;
        static const int kArgumentRegisters[] = {4, 5, 6, 7, 8, 9, 10};
        size_t i = 0;
        for (uint32_t argument : arguments)
            if (i < std::size(kArgumentRegisters))
                ctx->r[kArgumentRegisters[i++]] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(argument)));
        ctx->f[12] = f12;
        ctx->f[13] = f13;
        constexpr uint32_t kReturnMark = 0x00000008u;
        ctx->r[31] = _mm_set_epi64x(0, kReturnMark);
        ctx->pc = address;
        function(rdram, ctx, runtime);
        // the generated code can return to the dispatcher before the function is done (at a call it does not make
        // directly, or at a loop's branch back: the save file's checksum, a pass per byte): resume it where it stopped,
        // as the runtime's own loop does
        for (int resumes = 0; ctx->pc != kReturnMark && resumes < (1 << 24); ++resumes)
        {
            const PS2Runtime::RecompiledFunction next = runtime->lookupFunction(ctx->pc);
            if (!next)
                break;
            next(rdram, ctx, runtime);
        }
        if (ctx->pc != kReturnMark)
            std::fprintf(stderr, "[mksm] a call to 0x%08X from host code stopped at 0x%08X\n", address, ctx->pc);
        const uint32_t result = getRegU32(ctx, 2);
        *ctx = saved;
        return result;
    }

    void optionDrawBefore(uint8_t *, R5900Context *) {}

    void listDrawBefore(uint8_t *rdram, R5900Context *ctx)
    {
        const uint32_t descriptor = getRegU32(ctx, 5) & 0x1FFFFFFFu;
        if (descriptor != kOptionListDescriptor || g_pcRowTable == 0u || g_windowTable == 0u ||
            readU32(rdram, kOptionListRows) != g_pcRowTable)
            return;
        const uint32_t rows = kOptionGameRows + static_cast<uint32_t>(g_pcRows.size());
        const uint32_t cursor = std::min(readU32(rdram, kOptionListCursor), rows - 1u);
        if (cursor < g_windowStart)
            g_windowStart = cursor;
        else if (cursor >= g_windowStart + kOptionVisibleRows)
            g_windowStart = cursor + 1u - kOptionVisibleRows;
        g_windowStart = std::min(g_windowStart, rows - kOptionVisibleRows);
        std::memcpy(rdram + g_windowTable, rdram + g_pcRowTable + g_windowStart * 8u, kOptionVisibleRows * 8u);
        writeU32(rdram, g_windowTable + kOptionVisibleRows * 8u, 0xFFFFFFFFu);
        writeU32(rdram, g_windowTable + kOptionVisibleRows * 8u + 4u, 0u);
        writeU32(rdram, kOptionListRows, g_windowTable);
        g_windowSavedCursor = readU32(rdram, kOptionListCursor);
        writeU32(rdram, kOptionListCursor, cursor - g_windowStart);
        g_windowSavedVisible = readU32(rdram, kOptionListVisible);
        writeU32(rdram, kOptionListVisible, kOptionVisibleRows); // the window's rows, from its first
        g_windowDrawn = true;
    }

    void listDrawAfter(uint8_t *rdram, R5900Context *)
    {
        if (g_windowDrawn)
        {
            writeU32(rdram, kOptionListRows, g_pcRowTable);
            writeU32(rdram, kOptionListCursor, g_windowSavedCursor);
            writeU32(rdram, kOptionListVisible, g_windowSavedVisible);
            g_windowDrawn = false;
        }
    }

    void optionDrawAfter(uint8_t *rdram, R5900Context *ctx)
    {
        const PcRow *row = selectedPcRow(rdram);
        if (!row || g_pcValueText == 0u)
            return;
        std::string text = pcValueText(rdram, *row);
        text.resize(std::min<size_t>(text.size(), 63u));
        std::memcpy(rdram + g_pcValueText, text.c_str(), text.size() + 1u);
        callGameFunction(rdram, ctx, g_displayRuntime, kDrawCenteredText, {0x140u, 0x12Cu, 0x7Fu, 1u, g_pcValueText});
    }

    void optionDescriptionBefore(uint8_t *rdram, R5900Context *)
    {
        const PcRow *row = selectedPcRow(rdram);
        const uint32_t table = readU32(rdram, kTextTablePointer) & 0x1FFFFFFFu;
        if (!row || table == 0u || g_portTextBase == 0u)
            return;
        const uint32_t cursor = readU32(rdram, kOptionListCursor);
        const uint32_t id = kOptionDescriptionText + cursor;
        if (id >= readU32(rdram, kTextCount))
            return;
        g_descriptionSwap = table + id * 4u;
        g_descriptionOriginal = readU32(rdram, g_descriptionSwap);
        writeU32(rdram, g_descriptionSwap, readU32(rdram, table + (g_portTextBase + row->label) * 4u));
    }

    void optionDescriptionAfter(uint8_t *rdram, R5900Context *)
    {
        if (g_descriptionSwap != 0u)
        {
            writeU32(rdram, g_descriptionSwap, g_descriptionOriginal);
            g_descriptionSwap = 0u;
        }
    }

    void installPcOptionRows(PS2Runtime &runtime)
    {
        if (const char *setting = std::getenv("MKSM_PC_OPTIONS"); setting && std::strcmp(setting, "0") == 0)
            return;
        uint8_t *rdram = runtime.memory().getRDRAM();
        if (readU32(rdram, kOptionListRows) != kOptionGameRowTable || readU32(rdram, kOptionGameRowTable) != 0x593u ||
            readU32(rdram, kOptionGameRowTable + kOptionGameRows * 8u) != 0xFFFFFFFFu)
        {
            std::fprintf(stderr, "[mksm] the Game Options list is not as expected; no PC rows\n");
            return;
        }
        buildPcRows();
        const uint32_t rows = kOptionGameRows + static_cast<uint32_t>(g_pcRows.size());
        g_pcRowTable = runtime.guestMalloc(rows * 8u + 8u, 16u);
        g_pcValueText = runtime.guestMalloc(64u, 16u);
        g_windowTable = runtime.guestMalloc(kOptionVisibleRows * 8u + 8u, 16u);
        if (g_pcRowTable == 0u || g_pcValueText == 0u || g_windowTable == 0u)
        {
            std::fprintf(stderr, "[mksm] no guest memory for the PC rows of the Game Options\n");
            return;
        }
        std::memcpy(rdram + g_pcRowTable, rdram + kOptionGameRowTable, kOptionGameRows * 8u);
        for (uint32_t i = kOptionGameRows; i < rows; ++i)
        {
            writeU32(rdram, g_pcRowTable + i * 8u, 0x593u); // until the port strings have ids
            writeU32(rdram, g_pcRowTable + i * 8u + 4u, 0u);
        }
        writeU32(rdram, g_pcRowTable + rows * 8u, 0xFFFFFFFFu);
        writeU32(rdram, g_pcRowTable + rows * 8u + 4u, 0u);
        if (!installGuestHook(runtime, g_optionEventHook,
                              hookedCall<optionEventBefore, optionEventAfter, &g_optionEventHook>) ||
            !installGuestHook(runtime, g_optionDrawHook, hookedCall<optionDrawBefore, optionDrawAfter, &g_optionDrawHook>) ||
            !installGuestHook(runtime, g_optionDescriptionHook,
                              hookedCall<optionDescriptionBefore, optionDescriptionAfter, &g_optionDescriptionHook>) ||
            !installGuestHook(runtime, g_listDrawHook, hookedCall<listDrawBefore, listDrawAfter, &g_listDrawHook>))
            return;
        writeU32(rdram, kOptionListRows, g_pcRowTable);
        std::fprintf(stderr, "[mksm] Game Options: %zu PC rows after the game's six\n", g_pcRows.size());
    }

    // MKSM_TRACE_LABELS=1: the front end's Flash clips draw every shape through 0x22F510 (one bitmap, n triangles,
    // straight into the GIF packet; see docs/research/2026-12-10-frontend-labels.md). Logs each bitmap the first time
    // it is drawn, and again the first time it is drawn fully opaque: the clip id, the bitmap id, the bitmap's CRC
    // (the game's texture-cache key, from the clip's CRC section), the box in frame pixels and the colour.
    constexpr uint32_t kShapeDraw = 0x0022F510u;
    constexpr uint32_t kShapeMatrix = 0x004F45D0u;     // 6 floats: element matrix x stage fit
    constexpr uint32_t kShapeColourMul = 0x004F45E8u;  // {mulR, addR, mulG, addG, mulB, addB, mulA, addA}
    float g_labelScale = 1.17f, g_labelTitleScale = 1.8f, g_labelNudgeY = -6.5f, g_labelTitleNudgeY = -12.0f; // MKSM_LABEL_TUNE
    GuestHook g_shapeDrawHook{kShapeDraw, 0x0022FF50u, 0x27BDFF00u, "the clip shape drawing", nullptr, 0u};

    float readF32(const uint8_t *rdram, uint32_t address)
    {
        const uint32_t bits = readU32(rdram, address);
        float value;
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    }

    struct ClipShape
    {
        uint32_t clip = 0, bitmap = 0, crc = 0;
        bool valid = false;
        float left = 0, top = 0, right = 0, bottom = 0;
        unsigned alpha = 0; // 0..255 after the colour transform
        uint32_t rgba = 0;
    };

    ClipShape readClipShape(const uint8_t *rdram, const R5900Context *ctx)
    {
        ClipShape shape;
        const uint32_t player = getRegU32(ctx, 16);
        const uint32_t vertices = getRegU32(ctx, 4);
        const uint32_t uv = getRegU32(ctx, 7);
        const int32_t triangles = static_cast<int32_t>(getRegU32(ctx, 8));
        if (triangles <= 0 || triangles > 4096 || player < 0x100000u || player >= 0x2000000u || uv < 0x100004u ||
            uv >= 0x2000000u)
            return shape;
        shape.clip = readU32(rdram, player + 0x1Cu);
        shape.bitmap = readU32(rdram, uv - 4u);
        const uint32_t library = readU32(rdram, player + 0x2E8u);
        if (library >= 0x100000u && library < 0x2000000u)
        {
            const uint32_t count = readU32(rdram, library + 8u);
            const uint32_t entries = readU32(rdram, library + 0xCu);
            const uint32_t entry = shape.bitmap + 4u;
            if (entry >= 4u && entry < count && entries >= 0x100000u && entries < 0x2000000u)
                shape.crc = readU32(rdram, entries + entry * 16u + 0xCu);
        }
        float m[6];
        for (int i = 0; i < 6; ++i)
            m[i] = readF32(rdram, kShapeMatrix + i * 4u);
        float left = INFINITY, top = INFINITY, right = -INFINITY, bottom = -INFINITY;
        for (int32_t v = 0; v < triangles * 3; ++v)
        {
            const float x = static_cast<float>(static_cast<int32_t>(readU32(rdram, vertices + v * 8u)));
            const float y = static_cast<float>(static_cast<int32_t>(readU32(rdram, vertices + v * 8u + 4u)));
            const float X = (m[0] * x + m[1] * y + m[2]) / 20.0f, Y = (m[3] * x + m[4] * y + m[5]) / 20.0f;
            left = std::min(left, X), right = std::max(right, X), top = std::min(top, Y), bottom = std::max(bottom, Y);
        }
        if (!std::isfinite(left + top + right + bottom))
            return shape;
        shape.left = left, shape.top = top, shape.right = right, shape.bottom = bottom;
        shape.rgba = readU32(rdram, getRegU32(ctx, 5));
        const float a = static_cast<float>(shape.rgba >> 24) * readF32(rdram, kShapeColourMul + 24u) +
                        readF32(rdram, kShapeColourMul + 28u);
        shape.alpha = static_cast<unsigned>(std::clamp(a, 0.0f, 255.0f));
        shape.valid = true;
        return shape;
    }

    // The menu labels in the font: each label picture of the front end's clips is recognised by its bitmap's CRC (one
    // per language: the clips are localized), not drawn, and its word is queued in the game's font instead, at the
    // picture's box and with its fade, with a soft red halo and a shadow as the pictures have; titles are gold. The
    // words are the disc's own strings where it has the same word (the main menu's rows, the Audio rows, ...) and port
    // strings (label_*) for the others, so a text pack translates them all; with a disc set other than English and no
    // pack the pictures stay (they are translated already). The CRCs are the same as those of the game's Xbox release, which OpenShao (an Xbox recompilation
    // of the game) catalogued for all five languages; the English ones were checked here with MKSM_TRACE_LABELS.
    // MKSM_FONT_LABELS=0 keeps the pictures.
    struct MenuLabel
    {
        uint32_t crc;
        uint32_t text; // the word: a disc text id, or a port string
        bool game;     // text is a disc text id
        bool title;    // gold, larger
    };
    constexpr MenuLabel kMenuLabels[] = {
        {0xD760EEC1u, 1436u, true, false},
        {0x7402188Au, 1436u, true, false},
        {0x8066004Fu, 1436u, true, false},
        {0x68ECE04Eu, 1436u, true, false},
        {0x37F34776u, 1436u, true, false},
        {0x1C583DCEu, 1437u, true, false},
        {0x43219FDFu, 1437u, true, false},
        {0xFA996EADu, kPortLabelVersus, false, false},
        {0x391182DCu, kPortLabelVersus, false, false},
        {0x01F330A4u, kPortLabelVersus, false, false},
        {0x970C4DC2u, kPortLabelVersus, false, false},
        {0x7BDAED3Du, kPortLabelVersus, false, false},
        {0xAF16F1ABu, 1438u, true, false},
        {0x89C36E5Fu, 1438u, true, false},
        {0x4E014705u, 1438u, true, false},
        {0x94DAB74Cu, 1438u, true, false},
        {0x5EC71291u, 1438u, true, false},
        {0x6D70E55Eu, 1439u, true, false},
        {0x4238BA41u, 1439u, true, false},
        {0x3B242351u, 1439u, true, false},
        {0x4FA3AF02u, 1439u, true, false},
        {0xF063C950u, 1440u, true, false},
        {0xCED20CEDu, 1440u, true, false},
        {0x02BDA339u, 1440u, true, false},
        {0x875951BEu, 1440u, true, false},
        {0xCA9D96F6u, 1440u, true, false},
        {0x2CC0BFA5u, 1431u, true, false},
        {0xD2FE5024u, 1431u, true, false},
        {0xC9E8E609u, 1431u, true, false},
        {0xC8163E1Eu, 1431u, true, false},
        {0xEC4946DBu, 1431u, true, false},
        {0x6DB17E79u, kPortLabelController, false, false},
        {0x3F7E1B8Bu, kPortLabelController, false, false},
        {0xE2D47A9Cu, kPortLabelController, false, false},
        {0xD78B2BAFu, kPortLabelAudio, false, false},
        {0xB341BB40u, kPortLabelGameplay, false, false},
        {0x6ECB1645u, kPortLabelGameplay, false, false},
        {0xC70C96CEu, kPortLabelGameplay, false, false},
        {0x000FFAE9u, kPortLabelGameplay, false, false},
        {0xFB75A7ECu, kPortLabelGameplay, false, false},
        {0xC7AE190Cu, 1439u, true, true},
        {0x9A215138u, 1439u, true, true},
        {0x4B5C6182u, 1439u, true, true},
        {0x3229F592u, 1439u, true, true},
        {0x8D55F342u, kPortLabelMode, false, false},
        {0xF34F6A1Eu, kPortLabelMode, false, false},
        {0xACD8D248u, kPortLabelMode, false, false},
        {0xE205E22Fu, kPortLabelMode, false, false},
        {0x64E46E7Eu, kPortLabelAudio, false, true},
        {0x29B6A038u, 1429u, true, false},
        {0xAD3CB06Bu, 1429u, true, false},
        {0x5C05B98Fu, 1429u, true, false},
        {0x0CD2F8DAu, 1429u, true, false},
        {0x514024F7u, 1429u, true, false},
        {0x3973BDEDu, 1428u, true, false},
        {0x5DDC7818u, 1428u, true, false},
        {0x28AE1EC7u, 1428u, true, false},
        {0x2F665D59u, 1428u, true, false},
        {0xF7F057F3u, 1428u, true, false},
        {0xF7900E18u, 1427u, true, false},
        {0x6FF01755u, 1427u, true, false},
        {0x36925D79u, 1427u, true, false},
        {0xB3DB17D3u, 1427u, true, false},
        {0xC3BE01F7u, 1427u, true, false},
        {0xDA6ACBC4u, kPortLabelGameplay, false, true},
        {0xF0E02B7Eu, kPortLabelGameplay, false, true},
        {0x149F33AFu, kPortLabelGameplay, false, true},
        {0xEA3522ADu, kPortLabelGameplay, false, true},
        {0x25875423u, kPortLabelGameplay, false, true},
        {0x1768A9E3u, 1492u, true, false},
        {0x74A8115Fu, 1492u, true, false},
        {0x271C51DAu, 1492u, true, false},
        {0xA2A2CD19u, 1492u, true, false},
        {0x2FB14607u, 1492u, true, false},
        {0x30F2B293u, kPortLabelMatchTime, false, false},
        {0x849643CDu, kPortLabelMatchTime, false, false},
        {0x362E6F2Du, kPortLabelMatchTime, false, false},
        {0xFD603CBAu, kPortLabelMatchTime, false, false},
        {0xAAB38482u, kPortLabelMatchTime, false, false},
        {0xA8F464B5u, kPortLabelRounds, false, false},
        {0x3E05E04Eu, kPortLabelRounds, false, false},
        {0x3E07543Eu, kPortLabelRounds, false, false},
        {0xBD345FC0u, kPortLabelRounds, false, false},
        {0xF6A84A88u, kPortLabelRounds, false, false},
        {0x71A6F7C9u, 1512u, true, false},
        {0xC8429457u, 1512u, true, false},
        {0x20738434u, 1512u, true, false},
        {0x67CA72CFu, 1512u, true, false},
        {0xE9D0E703u, 1512u, true, false},
        {0x521BAF35u, 1510u, true, false},
        {0xA1909599u, 1510u, true, false},
        {0x860C2580u, 1510u, true, false},
        {0x87FEDFB2u, 1510u, true, false},
        {0x86B4BBACu, 1509u, true, false},
        {0x90F0948Fu, 1509u, true, false},
        {0x26E44BCAu, 1509u, true, false},
        {0x87CBF81Du, 1509u, true, false},
        {0x7E6E7624u, 1509u, true, false},
        {0x534AAC71u, kPortLabelConceptArt, false, false},
        {0x3C5EFE0Eu, kPortLabelConceptArt, false, false},
        {0x04B878F5u, kPortLabelConceptArt, false, false},
        {0x80B1D0C8u, kPortLabelConceptArt, false, false},
        {0xA7BF0582u, kPortLabelConceptArt, false, false},
        {0xC093E14Au, 1507u, true, false},
        {0x21547B3Du, 1507u, true, false},
        {0xDD1CC55Bu, 1507u, true, false},
        {0x4678F5BFu, 1507u, true, false},
        {0xA7BE574Au, 1440u, true, true},
        {0xCB309BAFu, 1440u, true, true},
        {0x61294267u, 1440u, true, true},
        {0x589B23B0u, 1440u, true, true},
        {0x841D66DDu, 1440u, true, true},
        {0x36C56E9Du, kPortLabelCharacterSelect, false, true},
        {0xB93C5700u, kPortLabelCharacterSelect, false, true},
        {0x01B10FB6u, kPortLabelCharacterSelect, false, true},
        {0xF69EA3C7u, kPortLabelCharacterSelect, false, true},
        {0x109641AAu, kPortLabelCharacterSelect, false, true},
        {0x86ABCE30u, kPortLabelLevelSelect, false, true},
        {0x18CCA08Du, kPortLabelLevelSelect, false, true},
        {0xD68317BDu, kPortLabelLevelSelect, false, true},
        {0xF0B9B9A1u, kPortLabelLevelSelect, false, true},
        {0xB447C0FBu, kPortLabelLevelSelect, false, true},
        {0x0D41E9C5u, 1438u, true, true},
        {0xDD2C827Du, 1438u, true, true},
        {0x4F74CB0Eu, 1438u, true, true},
        {0xAAEA16E1u, 1438u, true, true},
        {0xC8BCDE15u, 1438u, true, true},
    };
    constexpr uint32_t kFontDraw = 0x002F5778u;    // (x, y, colour, flags, t0 text, f12 scale x, f13 scale y), queued
    constexpr uint32_t kFontMeasure = 0x002F5F90u; // (text, flags): width in pixels at scale 1
    constexpr uint32_t kFontFlags = 2u;            // the font of the front end's values (Options overlay)
    bool g_fontLabels = false;
    bool g_traceLabels = false;
    uint32_t g_labelText = 0;       // a guest ring of string slots for the font queue
    uint32_t g_labelTextSlot = 0;
    constexpr uint32_t kLabelTextSlots = 256u, kLabelTextSlotSize = 96u;

    std::mutex g_labelTraceMutex;
    std::map<uint64_t, unsigned> g_labelTraceSeen; // key (clip, bitmap, crc) -> 1 seen, 2 seen opaque

    const MenuLabel *findMenuLabel(uint32_t crc)
    {
        for (const MenuLabel &label : kMenuLabels)
            if (label.crc == crc)
                return &label;
        return nullptr;
    }

    uint32_t labelString(uint8_t *rdram, const std::string &text)
    {
        if (g_labelText == 0u || text.empty())
            return 0u;
        const uint32_t slot = g_labelText + (g_labelTextSlot++ % kLabelTextSlots) * kLabelTextSlotSize;
        const size_t length = std::min<size_t>(text.size(), kLabelTextSlotSize - 1u);
        std::memcpy(rdram + slot, text.data(), length);
        rdram[slot + length] = 0;
        return slot;
    }

    // One string in the font at (left, top) in frame pixels: the font centres on x, so x is moved by half the width.
    void fontText(uint8_t *rdram, R5900Context *ctx, const std::string &text, float left, float top, float scale,
                  uint32_t rgb, unsigned alpha)
    {
        if (alpha == 0u)
            return;
        const uint32_t string = labelString(rdram, text);
        if (string == 0u)
            return;
        const uint32_t width = callGameFunctionF(rdram, ctx, g_displayRuntime, kFontMeasure, {string, kFontFlags});
        const float centre = left + static_cast<float>(static_cast<int32_t>(width)) * scale * 0.5f;
        noteWidePortText(centre, top);
        const uint32_t colour = (std::min(alpha, 128u) << 24) | (rgb & 0xFFFFFFu);
        callGameFunctionF(rdram, ctx, g_displayRuntime, kFontDraw,
                          {static_cast<uint32_t>(std::lround(centre)), static_cast<uint32_t>(std::lround(top)),
                           static_cast<uint32_t>(-static_cast<int32_t>(colour)), kFontFlags, string},
                          scale, scale);
    }

    // A word in the style of the label pictures, for a picture box (left, top, height) in frame pixels.
    void drawLabelText(uint8_t *rdram, R5900Context *ctx, std::string text, float boxLeft, float boxTop, float boxHeight,
                       bool title, unsigned alpha)
    {
        while (!text.empty() && text.back() == ' ')
            text.pop_back();
        const float k = boxHeight / 60.0f; // the label bitmaps are 60 pixels high
        // the pictures' words: rows from 4.5 px in, capitals 20 px high from 8 px down; titles 26 px from 5 px down
        const float left = boxLeft + (title ? 5.0f : 4.5f) * k;
        const float top = boxTop + (title ? 5.0f + g_labelTitleNudgeY : 8.0f + g_labelNudgeY) * k;
        const float scale = (title ? g_labelTitleScale : g_labelScale) * k;
        const unsigned a = std::min(alpha, 128u);
        // the pictures' glow: dark red-brown, wide and faint outside, denser near the letters (font colours: 0x80 is
        // full intensity, the glyphs are modulated by them)
        for (const auto &offset : {std::pair{-2.0f, -2.0f}, std::pair{2.0f, -2.0f}, std::pair{-2.0f, 2.0f},
                                   std::pair{2.0f, 2.0f}})
            fontText(rdram, ctx, text, left + offset.first * k, top + offset.second * k, scale, 0x100806u, a / 5u);
        for (const auto &offset : {std::pair{-1.0f, 0.0f}, std::pair{1.0f, 0.0f}, std::pair{0.0f, -1.0f},
                                   std::pair{0.0f, 1.0f}})
            fontText(rdram, ctx, text, left + offset.first * k, top + offset.second * k, scale, 0x2A1814u,
                     a * 45u / 100u);
        fontText(rdram, ctx, text, left, top, scale, title ? 0x766624u : 0x7C7C7Du, a * 9u / 10u);
    }

    std::string menuLabelText(uint8_t *rdram, const MenuLabel &label)
    {
        if (g_portTextBase == 0u)
            return {};
        return gameText(rdram, label.game ? label.text : g_portTextBase + label.text);
    }

    // PC Settings in the front end's Options (the screen object 0x5CA5B8, update 0x136560, page 3 = its top page with
    // Brightness, Audio and Gameplay; docs/research/2026-12-10-options-menu.md): a fourth row "PC Settings" under
    // Gameplay, drawn in the font one row step below it, with the clip's star and highlight moved onto it and the other
    // rows dimmed as the game dims them. Cross on it opens the game's own Gameplay page (page 7, with the clip's
    // animation) and makes it the PC Settings page: its title reads "PC Settings", its three row labels are hidden
    // and the PC rows (those of the pause list) are drawn in the font from where they are, following their slide and
    // fade, the star following the cursor. Left, Right and Cross change a value (applied at once where it can be),
    // Square keeps the values (settings.ini), Triangle restores them; both close the page with the clip's own close
    // animation (state 0xC) back to the PC Settings row. The page's footer says so (the Options overlay 0x135F88,
    // which draws the Gameplay values and footer, is skipped meanwhile). The game's update sees no input while the
    // row or the page has it (its pad words are cleared for the call), and is given the press that puts its own
    // cursor back on Gameplay or Brightness when the row is left, or that opens its Gameplay page.
    constexpr uint32_t kOptionsScreen = 0x005CA5B8u;
    constexpr uint32_t kOptionsTopPage = 3u, kOptionsGameplayPage = 7u;
    constexpr uint32_t kStateCloseGameplay = 0xCu, kStateGameplayRow = 0x14u; // + row 0..2: the page's highlights
    constexpr uint32_t kPlayState = 0x00374B28u; // (player, &state)
    constexpr uint32_t kSoundMove = 0x0052AD00u, kSoundAccept = 0x0052ACF8u, kSoundBack = 0x0052ACFCu;
    constexpr uint32_t kPadUp = 0x1000u, kPadRight = 0x2000u, kPadDown = 0x4000u, kPadLeft = 0x8000u;
    constexpr uint32_t kPadTriangle = 0x10u, kPadCross = 0x40u, kPadSquare = 0x80u;
    constexpr uint32_t kFooterGlyph = 0x002F5188u; // (x, y, grey, flags, t0 text): a button glyph of the footer
    constexpr uint32_t kFooterText = 0x002F6638u;  // (x, y, grey, flags, t0 text, f12, f13): its word, from x
    constexpr uint32_t kPalFlag = 0x004E5CACu;
    GuestHook g_screenRenderHook{0x00377EB8u, 0x00377F80u, 0x27BDFFC0u, "the front-end screen render", nullptr, 0u};
    GuestHook g_optionsUpdateHook{0x00136560u, 0x001374B0u, 0x27BDFEF0u, "the front-end Options update", nullptr, 0u};
    GuestHook g_optionsOverlayHook{0x00135F88u, 0x00136560u, 0x27BDFF60u, "the front-end Options overlay", nullptr, 0u};
    constexpr uint32_t kStarCrcs[] = {0x54811410u, 0x00017E4Au}; // the highlight's star and its sparkle

    enum FeRole
    {
        kFeBrightness, // the top page's rows
        kFeAudio,
        kFeGameplay,
        kFeTitle, // "Options"
        kFeRounds, // the Gameplay page's rows
        kFeTime,
        kFeCamera,
        kFePageTitle, // "Gameplay"
        kFeRoles,
        kFeStar = kFeRoles,
        kFeNone
    };
    struct FeBox
    {
        bool seen = false;
        float left = 0, top = 0, height = 60;
        unsigned alpha = 0; // as the clip draws it, before any dimming
    };
    bool g_fePc = false;          // the PC Settings row and page are installed
    bool g_renderingOptions = false;
    FeBox g_feBoxes[kFeRoles];    // the boxes of this render of the Options screen
    FeBox g_feLast[kFeRoles];     // those of the previous one
    bool g_fePcRow = false;       // the top page's cursor is on the PC Settings row
    bool g_fePcPage = false;      // the Gameplay page is the PC Settings page
    bool g_fePcClosing = false;   // its close animation is playing (its labels still to hide)
    size_t g_fePcCursor = 0;
    uint32_t g_feHighlight = 0;   // the top page row the clip highlights while the PC row is selected
    uint32_t g_fePageHighlight = 0; // the Gameplay page row the clip highlights (0..2)
    uint32_t g_feStateWord = 0;   // a guest word for the state requested
    uint32_t g_fePadAddress[2] = {}, g_fePadSaved[2] = {};
    bool g_fePadSwapped = false;
    struct ShapeWord
    {
        uint32_t address, value;
    };
    ShapeWord g_shapeRestore[12]; // matrix or colour words changed for one shape, restored after it
    size_t g_shapeRestoreCount = 0;
    uint32_t g_feDumpPage = 0xFFFFFFFFu, g_feDumpFrames = 0; // MKSM_TRACE_LABELS: one dump of each settled page
    bool g_feDumping = false;

    FeRole feRoleOf(const MenuLabel &label, uint32_t crc)
    {
        for (uint32_t star : kStarCrcs)
            if (crc == star)
                return kFeStar;
        if (label.title)
        {
            if (label.game && label.text == 1439u)
                return kFeTitle;
            return !label.game && label.text == kPortLabelGameplay ? kFePageTitle : kFeNone;
        }
        if (label.game && label.text == 1431u)
            return kFeBrightness;
        if (label.game && label.text == 1492u)
            return kFeCamera;
        if (label.game)
            return kFeNone;
        switch (label.text)
        {
        case kPortLabelAudio: return kFeAudio;
        case kPortLabelGameplay: return kFeGameplay;
        case kPortLabelRounds: return kFeRounds;
        case kPortLabelMatchTime: return kFeTime;
        default: return kFeNone;
        }
    }

    const FeBox *feBox(FeRole role)
    {
        if (g_feBoxes[role].seen)
            return &g_feBoxes[role];
        return g_feLast[role].seen ? &g_feLast[role] : nullptr;
    }

    unsigned feAlpha(std::initializer_list<FeRole> roles, const FeBox *boxes)
    {
        unsigned top = 0;
        for (FeRole role : roles)
            if (boxes[role].seen)
                top = std::max(top, boxes[role].alpha);
        return top;
    }

    // The clip draws its idle rows at alpha 38 and ramps the highlighted one from 38 to 127 (six steps in twelve
    // frames; the row left drops at once), all scaled by the page's own fade. The least alpha of the rows is an idle
    // one's, so it gives the fade without the highlight's ramp (with the brightest, every row dipped at each move).
    constexpr float kFeIdleAlpha = 38.0f, kFeLevelStep = 1.0f / 12.0f;
    constexpr uint32_t kTopHighlightStates[3] = {1u, 3u, 4u}; // the top page's highlights of its rows 0..2

    float feFade(std::initializer_list<FeRole> roles, const FeBox *boxes)
    {
        unsigned least = 0xFFFFFFFFu;
        for (FeRole role : roles)
            if (boxes[role].seen)
                least = std::min(least, boxes[role].alpha);
        return least == 0xFFFFFFFFu ? 0.0f : std::min(1.0f, static_cast<float>(least) / kFeIdleAlpha);
    }

    unsigned feRowAlpha(float level, float fade)
    {
        return static_cast<unsigned>(std::lround((kFeIdleAlpha + (127.0f - kFeIdleAlpha) * level) * fade));
    }

    float g_fePcRowLevel = 0.0f;       // the PC row's highlight, 0 idle to 1 highlighted, ramped as the clip's
    std::vector<float> g_fePageLevels; // the page rows' highlights

    // The page's layout is the game's: rows of the Gameplay page's size and step, four at a time as on the Audio page
    // (the window scrolls with the cursor; arrows show the rows above and below), the side bar stretched by one row as
    // on the top page, the values centred in the page's value boxes (a fourth box is the third one drawn again).
    constexpr size_t kPageRows = 4u;
    size_t g_fePcFirst = 0; // the first row of the window
    struct FeValueBox
    {
        bool seen = false;
        float left = 0, top = 0, right = 0, bottom = 0;
    };
    FeValueBox g_feValueBoxes[3]; // the Gameplay page's value boxes, by row
    struct ShapeCall
    {
        bool pending = false;
        uint32_t args[7] = {};
        float depth = 0, dy = 0;
    };
    ShapeCall g_feRedraw;     // a shape to draw again, lower (the fourth value box)
    bool g_feInRedraw = false;

    // The box of the PC Settings row (row < 0: one step below Gameplay on the top page) or of the page's row i (from
    // the Gameplay page's first row)
    bool fePcRowBox(int row, FeBox &box)
    {
        const FeRole a = row < 0 ? kFeAudio : kFeRounds, b = row < 0 ? kFeGameplay : kFeTime;
        const FeBox *first = feBox(a), *second = feBox(b), *third = feBox(row < 0 ? kFeGameplay : kFeCamera);
        if (!first || !second || !third)
            return false;
        const float step = second->top - first->top;
        box = *first;
        if (row < 0)
            box.top = third->top + step;
        else
            box.top = first->top + row * step; // row: the window's slot
        return true;
    }

    void setShapeWord(uint8_t *rdram, uint32_t address, float value);

    // The side bar (two hooks, a medallion on each and a bar of two segments between them; its pictures by CRC) fits
    // the game's three rows: it is stretched for the PC Settings row on the top page and for the seven rows of the
    // page. The top part is moved up by `up`, the bottom part down by `down`, the bar segments scaled between.
    constexpr uint32_t kSideHook = 0x4599E8C7u, kSideBar = 0x71960991u, kSideBottomGem = 0x49B7A657u;
    constexpr uint32_t kSideMarker = 0x59FB5186u; // the curl on the bar by the selected row: moves as the star

    void feSideBar(uint8_t *rdram, const ClipShape &shape, uint32_t page)
    {
        const uint32_t crc = shape.crc;
        if (crc != kSideHook && crc != kSideBar && crc != kSideBottomGem)
            return;
        const bool pcPage = (g_fePcPage && page == kOptionsGameplayPage) || g_fePcClosing;
        if (page != kOptionsTopPage && !pcPage)
            return;
        const FeBox *first = feBox(pcPage ? kFeRounds : kFeBrightness), *middle = feBox(pcPage ? kFeTime : kFeAudio);
        if (!first || !middle)
            return;
        const float step = middle->top - first->top;
        const float up = 0.0f;
        // the top page: one more row; the page (whose bar is shorter than the top page's): its rows past the second,
        // which leaves room for the down arrow under the last
        const float down = pcPage ? step * (std::min(kPageRows, g_pcRows.size()) - 2.0f) : step;
        const bool lower = (shape.top + shape.bottom) * 0.5f > middle->top + middle->height * 0.5f;
        float m[6];
        for (int i = 0; i < 6; ++i)
            m[i] = readF32(rdram, kShapeMatrix + i * 4u);
        if (crc == kSideBar)
        {
            // Y' = newTop + (Y - top) * scale, the segments' top P = the upper one's top
            const float height = shape.bottom - shape.top;
            const float pivot = lower ? shape.top - height : shape.top;
            const float scale = (2.0f * height + up + down) / (2.0f * height);
            const float target = pivot - up;
            setShapeWord(rdram, kShapeMatrix + 12u, m[3] * scale);
            setShapeWord(rdram, kShapeMatrix + 16u, m[4] * scale);
            setShapeWord(rdram, kShapeMatrix + 20u, m[5] * scale + (target - pivot * scale) * 20.0f);
        }
        else
        {
            const bool bottom = crc == kSideBottomGem || (crc == kSideHook && lower);
            setShapeWord(rdram, kShapeMatrix + 20u, m[5] + (bottom ? down : -up) * 20.0f);
        }
    }

    void playMenuSound(uint8_t *rdram, R5900Context *ctx, uint32_t pointer)
    {
        const uint32_t function = readU32(rdram, pointer);
        if (function >= 0x100000u && function < 0x2000000u)
            callGameFunctionF(rdram, ctx, g_displayRuntime, function, {});
    }

    uint32_t optionsPage(uint8_t *rdram)
    {
        const uint32_t player = readU32(rdram, kOptionsScreen + 8u);
        return player >= 0x100000u && player < 0x2000000u ? readU32(rdram, player + 0x2E4u) : 0xFFFFFFFFu;
    }

    void playOptionsState(uint8_t *rdram, R5900Context *ctx, uint32_t state)
    {
        const uint32_t player = readU32(rdram, kOptionsScreen + 8u);
        if (g_feStateWord == 0u || player < 0x100000u || player >= 0x2000000u)
            return;
        writeU32(rdram, g_feStateWord, state);
        callGameFunctionF(rdram, ctx, g_displayRuntime, kPlayState, {player, g_feStateWord});
    }

    void setShapeWord(uint8_t *rdram, uint32_t address, float value)
    {
        if (g_shapeRestoreCount < std::size(g_shapeRestore))
            g_shapeRestore[g_shapeRestoreCount++] = {address, readU32(rdram, address)};
        uint32_t bits;
        std::memcpy(&bits, &value, sizeof(bits));
        writeU32(rdram, address, bits);
    }

    // the Continue row of the main menu (below)
    bool mainShape(uint8_t *rdram, R5900Context *ctx, const ClipShape &shape, const MenuLabel *known, bool star,
                   bool replace);
    void mainRenderBegin(uint32_t screen);
    void mainRenderEnd(uint8_t *rdram, R5900Context *ctx);
    bool mainContinueOn();

    void shapeDrawBefore(uint8_t *rdram, R5900Context *ctx)
    {
        if (g_feInRedraw)
            return;
        const ClipShape shape = readClipShape(rdram, ctx);
        if (!shape.valid)
            return;
        // a wide picture: the shape keeps its 4:3 shape, at its anchor (wideAnchor); the boxes below stay 4:3
        std::tie(g_wideA, g_wideB) = wideElementAnchor(rdram, getRegU32(ctx, 16), shape.clip, getRegU32(ctx, 18), shape.left, shape.right,
                                                        shape.top, shape.bottom);
        // the character select's characters (pictures, one clip player each: 0x5C0798 + slot * 0x348, 8 slots, set up
        // by 0x13B4C8) keep their 4:3 places about the middle, as one group, instead of each going to its side
        if (const uint32_t slot = getRegU32(ctx, 16) - 0x005C0798u; slot < 8u * 0x348u && slot % 0x348u == 0u)
        {
            const float width = static_cast<float>(static_cast<int32_t>(readU32(rdram, kScreenWidthAddress)));
            if (const auto centre = wideAnchor(rdram, width * 0.5f - 1.0f, width * 0.5f + 1.0f); centre.first != 1.0f)
                std::tie(g_wideA, g_wideB) = centre;
        }
        if (g_wideA != 1.0f)
        {
            setShapeWord(rdram, kShapeMatrix, readF32(rdram, kShapeMatrix) * g_wideA);
            setShapeWord(rdram, kShapeMatrix + 4u, readF32(rdram, kShapeMatrix + 4u) * g_wideA);
            setShapeWord(rdram, kShapeMatrix + 8u, readF32(rdram, kShapeMatrix + 8u) * g_wideA + g_wideB * 20.0f);
        }
        static const bool dumpAll = [] { const char *t = std::getenv("MKSM_TRACE_LABELS"); return t && std::atoi(t) >= 2; }();
        if (g_feDumping || (dumpAll && (g_fePcRow || g_fePcPage)))
            std::fprintf(stderr, "[mksm-labels] page %u%s: crc %08X bmp %u box %.1f,%.1f-%.1f,%.1f alpha %u\n", g_feDumpPage,
                         g_renderingOptions ? "" : " outside",
                         shape.crc, shape.bitmap, shape.left, shape.top, shape.right, shape.bottom, shape.alpha);
        const bool english = g_textLanguage == 0u || g_textPack; // the words of the port's labels
        const uint32_t crc = shape.crc;
        const MenuLabel *known = findMenuLabel(crc);
        bool star = false;
        for (uint32_t s : kStarCrcs)
            star = star || crc == s;
        static const MenuLabel kNoLabel{0u, 0u, false, false};
        if (known && known->title && known->game && known->text == kTextDialogTitle && g_deleteRow >= 0 && g_fontLabels &&
            english && g_portTextBase != 0u)
        {
            // the delete box is up: the screen's title reads "Delete Game" (the box's own reads "Delete saved game?")
            ctx->r[8] = _mm_setzero_si128();
            drawLabelText(rdram, ctx, gameText(rdram, g_portTextBase + kPortDeleteScreenTitle), shape.left, shape.top,
                          shape.bottom - shape.top, true, shape.alpha);
            return;
        }
        // the star's sparkle is a clip of its own, drawn outside the Options screen's render
        const FeRole role = g_fePc && (g_renderingOptions || (star && (g_fePcRow || g_fePcPage)))
                                && (known || star)
                                ? feRoleOf(known ? *known : kNoLabel, crc)
                                : kFeNone;
        if (role < kFeRoles)
            g_feBoxes[role] = {true, shape.left, shape.top, shape.bottom - shape.top, shape.alpha};
        const bool topRow = role == kFeBrightness || role == kFeAudio || role == kFeGameplay;
        const bool pageRow = role == kFeRounds || role == kFeTime || role == kFeCamera;
        const bool replace = g_fontLabels && english && known;
        if (mainContinueOn() && !g_renderingOptions && mainShape(rdram, ctx, shape, known, star, replace))
            return;
        const uint32_t page = optionsPage(rdram);
        const bool onPage = page == kOptionsGameplayPage;
        if (g_fePc && g_renderingOptions)
            feSideBar(rdram, shape, page);
        const bool shown = g_fePcPage || g_fePcClosing;
        if (shown && g_renderingOptions && crc == 0u && shape.bitmap == 0xFFFFFFFFu && shape.left >= 300.0f &&
            shape.right - shape.left < 300.0f)
        {
            // a value box of the Gameplay page: which row, by the nearest row label
            const float centre = (shape.top + shape.bottom) * 0.5f;
            int row = -1;
            float best = 1e9f;
            for (int r = 0; r < 3; ++r)
                if (const FeBox *b = feBox(static_cast<FeRole>(kFeRounds + r)))
                {
                    const float d = std::fabs(b->top + b->height * 0.5f - centre);
                    if (d < best)
                        best = d, row = r;
                }
            if (row >= 0)
            {
                g_feValueBoxes[row] = {true, shape.left, shape.top, shape.right, shape.bottom};
                const FeBox *first = feBox(kFeRounds), *second = feBox(kFeTime);
                if (row == 2 && first && second && std::min(kPageRows, g_pcRows.size()) > 3u)
                {
                    g_feRedraw.pending = true;
                    for (int i = 0; i < 7; ++i)
                        g_feRedraw.args[i] = getRegU32(ctx, 4 + i);
                    g_feRedraw.depth = ctx->f[12];
                    g_feRedraw.dy = second->top - first->top;
                }
            }
        }
        if (shown && (pageRow || role == kFePageTitle))
        {
            ctx->r[8] = _mm_setzero_si128(); // the page draws its own rows; its title becomes "PC Settings"
            if (role == kFePageTitle && g_portTextBase != 0u)
                drawLabelText(rdram, ctx, gameText(rdram, g_portTextBase + kPortLabelPcSettings), shape.left, shape.top,
                              shape.bottom - shape.top, true, shape.alpha);
        }
        else
        {
            unsigned alpha = shape.alpha;
            if (g_fePcRow && topRow)
            {
                // the PC row has the highlight: the row the clip highlights is drawn as the others
                const unsigned idle = feRowAlpha(0.0f, feFade({kFeBrightness, kFeAudio, kFeGameplay}, g_feLast));
                alpha = std::min(alpha, std::max(idle, 1u));
                if (!replace && shape.alpha > 0u) // a picture: scale the colour transform's alpha for this shape
                    setShapeWord(rdram, kShapeColourMul + 24u,
                                 readF32(rdram, kShapeColourMul + 24u) * static_cast<float>(alpha) /
                                     static_cast<float>(shape.alpha));
            }
            if ((role == kFeStar || (crc == kSideMarker && g_renderingOptions)) && (g_fePcPage ? onPage : g_fePcRow))
            {
                // the star moves to the PC row or the page's selected row: shift the element's matrix (twips)
                FeBox target;
                const FeRole base = g_fePcPage ? kFeRounds : kFeBrightness;
                const FeBox *from = feBox(static_cast<FeRole>(base + std::min(g_fePcPage ? g_fePageHighlight
                                                                                         : g_feHighlight, 2u)));
                if (!g_renderingOptions)
                {
                    // the sparkle clip (drawn after the screen) stays by the row where it was when the page opened:
                    // from the row it is by
                    float best = 1e9f;
                    for (int r = 0; r < 3; ++r)
                        if (const FeBox *b = feBox(static_cast<FeRole>(base + r)))
                            if (std::fabs(b->top - shape.top) < best)
                                best = std::fabs(b->top - shape.top), from = b;
                }
                if (from && fePcRowBox(g_fePcPage ? static_cast<int>(g_fePcCursor - g_fePcFirst) : -1, target))
                {
                    const float dy = (target.top + target.height * 0.5f) - (from->top + from->height * 0.5f);
                    if (dy != 0.0f)
                        setShapeWord(rdram, kShapeMatrix + 20u, readF32(rdram, kShapeMatrix + 20u) + dy * 20.0f);
                }
            }
            if (replace)
            {
                ctx->r[8] = _mm_setzero_si128(); // no triangles: the shape draws nothing
                drawLabelText(rdram, ctx, menuLabelText(rdram, *known), shape.left, shape.top, shape.bottom - shape.top,
                              known->title, alpha);
            }
        }
        if (!g_traceLabels)
            return;
        const uint64_t key = (static_cast<uint64_t>(shape.clip & 0xFFFFu) << 48) ^
                             (static_cast<uint64_t>(shape.bitmap & 0xFFFFu) << 32) ^ shape.crc;
        const unsigned level = shape.alpha >= 120u ? 2u : 1u;
        {
            std::lock_guard<std::mutex> lock(g_labelTraceMutex);
            unsigned &seen = g_labelTraceSeen[key];
            if (seen >= level)
                return;
            seen = level;
        }
        std::fprintf(stderr,
                     "[mksm-labels] clip 0x%X bitmap %u crc %08X box %.1f,%.1f-%.1f,%.1f (%.0fx%.0f) rgba %08X "
                     "alpha %u%s%s\n",
                     shape.clip, shape.bitmap, shape.crc, shape.left, shape.top, shape.right, shape.bottom,
                     shape.right - shape.left, shape.bottom - shape.top, shape.rgba, shape.alpha,
                     level == 2u ? " opaque" : "", replace ? " (font label)" : "");
    }

    void shapeDrawAfter(uint8_t *rdram, R5900Context *ctx)
    {
        if (g_feInRedraw)
            return;
        while (g_shapeRestoreCount > 0u)
        {
            --g_shapeRestoreCount;
            writeU32(rdram, g_shapeRestore[g_shapeRestoreCount].address, g_shapeRestore[g_shapeRestoreCount].value);
        }
        if (g_feRedraw.pending)
        {
            // the same shape again, one row lower (the element's matrix moved for the call)
            g_feRedraw.pending = false;
            g_feInRedraw = true;
            const uint32_t saved = readU32(rdram, kShapeMatrix + 20u);
            const float m5 = readF32(rdram, kShapeMatrix + 20u) + g_feRedraw.dy * 20.0f;
            uint32_t bits;
            std::memcpy(&bits, &m5, sizeof(bits));
            writeU32(rdram, kShapeMatrix + 20u, bits);
            const uint32_t *a = g_feRedraw.args;
            uint32_t savedX[3];
            for (uint32_t i = 0; i < 3u; ++i)
                savedX[i] = readU32(rdram, kShapeMatrix + i * 4u);
            if (g_wideA != 1.0f)
                for (uint32_t i = 0; i < 3u; ++i)
                {
                    const float v = readF32(rdram, kShapeMatrix + i * 4u) * g_wideA + (i == 2u ? g_wideB * 20.0f : 0.0f);
                    uint32_t word;
                    std::memcpy(&word, &v, sizeof(word));
                    writeU32(rdram, kShapeMatrix + i * 4u, word);
                }
            callGameFunctionF(rdram, ctx, g_displayRuntime, kShapeDraw, {a[0], a[1], a[2], a[3], a[4], a[5], a[6]},
                              g_feRedraw.depth);
            for (uint32_t i = 0; i < 3u; ++i)
                writeU32(rdram, kShapeMatrix + i * 4u, savedX[i]);
            writeU32(rdram, kShapeMatrix + 20u, saved);
            g_feInRedraw = false;
        }
    }

    void screenRenderBefore(uint8_t *rdram, R5900Context *ctx)
    {
        if ((getRegU32(ctx, 4) & 0x1FFFFFFFu) == kConfirmDialog && g_quitDialog && g_quitTitle != 0u)
            if (const uint32_t entry = textEntry(rdram, kTextDialogTitle))
            {
                g_quitDialogRendered = true;
                g_quitTitleSaved = readU32(rdram, entry);
                writeU32(rdram, entry, g_quitTitle); // Quit Game's box, for this draw only
            }
        mainRenderBegin(getRegU32(ctx, 4) & 0x1FFFFFFFu);
        g_renderingOptions = g_fePc && (getRegU32(ctx, 4) & 0x1FFFFFFFu) == kOptionsScreen;
        if (!g_renderingOptions)
            return;
        for (FeBox &box : g_feBoxes)
            box.seen = false;
        if (g_traceLabels)
        {
            // one dump of every shape of each page, two seconds after it is reached
            const uint32_t page = optionsPage(rdram);
            static uint32_t current = 0xFFFFFFFFu;
            static std::set<uint32_t> dumped;
            if (page != current)
                current = page, g_feDumpFrames = 0;
            const uint32_t key = page | (g_fePcPage ? 0x100u : 0u);
            static const bool everyFrame = [] { const char *t = std::getenv("MKSM_TRACE_LABELS"); return t && std::atoi(t) >= 2; }();
            g_feDumping = (++g_feDumpFrames == 120u && dumped.insert(key).second) || everyFrame;
            if (everyFrame)
                std::fprintf(stderr, "[mksm-labels] frame %u page %u pc %d%d%d cursor %zu\n", g_feDumpFrames, page,
                             g_fePcRow, g_fePcPage, g_fePcClosing, g_fePcCursor);
            g_feDumpPage = key;
        }
    }

    void drawPcPageFooter(uint8_t *rdram, R5900Context *ctx);

    void screenRenderAfter(uint8_t *rdram, R5900Context *ctx)
    {
        if (g_quitTitleSaved != 0u)
        {
            if (const uint32_t entry = textEntry(rdram, kTextDialogTitle))
                writeU32(rdram, entry, g_quitTitleSaved);
            g_quitTitleSaved = 0u;
        }
        mainRenderEnd(rdram, ctx);
        if (!g_renderingOptions)
            return;
        g_renderingOptions = false;
        g_feDumping = false;
        const uint32_t page = optionsPage(rdram);
        if (page != kOptionsTopPage && page != kOptionsGameplayPage)
            g_fePcRow = g_fePcPage = g_fePcClosing = false;
        FeBox box;
        // the PC Settings row, with the top page's rows (also while they come and go)
        const unsigned topAlpha = feAlpha({kFeBrightness, kFeAudio, kFeGameplay}, g_feBoxes);
        g_fePcRowLevel = g_fePcRow ? std::min(1.0f, g_fePcRowLevel + kFeLevelStep) : 0.0f;
        if (g_fePc && topAlpha != 0u && g_portTextBase != 0u && g_feBoxes[kFeGameplay].seen && fePcRowBox(-1, box))
            drawLabelText(rdram, ctx, gameText(rdram, g_portTextBase + kPortLabelPcSettings), box.left, box.top,
                          box.height, false,
                          std::max(feRowAlpha(g_fePcRowLevel, feFade({kFeBrightness, kFeAudio, kFeGameplay}, g_feBoxes)),
                                   1u));
        // the page's rows, from the Gameplay page's
        const unsigned pageAlpha = feAlpha({kFeRounds, kFeTime, kFeCamera}, g_feBoxes);
        if (g_fePcClosing && !g_feBoxes[kFeRounds].seen && !g_feBoxes[kFeTime].seen && !g_feBoxes[kFeCamera].seen)
            g_fePcClosing = false; // the close animation is over
        if (((g_fePcPage && page == kOptionsGameplayPage) || g_fePcClosing) && pageAlpha != 0u)
        {
            const size_t visible = std::min(kPageRows, g_pcRows.size());
            const float fade = feFade({kFeRounds, kFeTime, kFeCamera}, g_feBoxes);
            const unsigned scale = std::min(feRowAlpha(1.0f, fade), 127u);
            g_fePageLevels.resize(g_pcRows.size(), 0.0f);
            for (size_t i = 0; i < g_fePageLevels.size(); ++i)
                g_fePageLevels[i] = i == g_fePcCursor ? std::min(1.0f, g_fePageLevels[i] + kFeLevelStep) : 0.0f;
            for (size_t slot = 0; slot < visible; ++slot)
            {
                const size_t i = g_fePcFirst + slot;
                if (i >= g_pcRows.size() || !fePcRowBox(static_cast<int>(slot), box))
                    break;
                const float level = g_fePageLevels[i];
                drawLabelText(rdram, ctx, gameText(rdram, g_portTextBase + g_pcRows[i].label), box.left, box.top,
                              box.height, false, std::max(feRowAlpha(level, fade), 1u));
                // as the Gameplay page's values (0x135F88): grey 0x7F selected, 0x50 the others, scale 0.9, centred
                // in the row's value box (x 0x184 without one), 8.5 pixels below the row's top
                const FeValueBox &valueBox = g_feValueBoxes[std::min<size_t>(slot, 2u)];
                const float centre = valueBox.seen ? (valueBox.left + valueBox.right) * 0.5f : 388.0f;
                const uint32_t string = labelString(rdram, pcValueText(rdram, g_pcRows[i]));
                const uint32_t grey = static_cast<uint32_t>((0x50 + (0x7F - 0x50) * level) * scale / 127.0f);
                if (string != 0u && grey != 0u)
                {
                    // a value wider than its box ("On (next start)") is scaled down to fit, on the same baseline
                    float valueScale = 0.9f;
                    if (valueBox.seen)
                    {
                        const float room = valueBox.right - valueBox.left - 8.0f;
                        const float width = static_cast<float>(static_cast<int32_t>(callGameFunctionF(
                                                rdram, ctx, g_displayRuntime, kFontMeasure, {string, kFontFlags}))) *
                                            valueScale;
                        if (room > 0.0f && width > room)
                            valueScale *= room / width;
                    }
                    callGameFunctionF(rdram, ctx, g_displayRuntime, kFontDraw,
                                      {static_cast<uint32_t>(std::lround(centre)),
                                       static_cast<uint32_t>(std::lround(box.top + 8.5f + (0.9f - valueScale) * 12.0f)),
                                       grey, kFontFlags, string},
                                      valueScale, valueScale);
                }
            }
            // the rows above and below the window: the font's up and down arrows ("{" and "}") by the labels
            FeBox top, bottom;
            const uint32_t arrowGrey = 0x60u * scale / 127u;
            if (arrowGrey != 0u && fePcRowBox(0, top) && fePcRowBox(static_cast<int>(visible) - 1, bottom))
            {
                const float step = visible > 1u ? (bottom.top - top.top) / (visible - 1u) : 28.0f;
                const float x = top.left + 24.0f;
                if (g_fePcFirst > 0u)
                    if (const uint32_t up = labelString(rdram, "{"))
                        callGameFunctionF(rdram, ctx, g_displayRuntime, kFontDraw,
                                          {static_cast<uint32_t>(std::lround(x)),
                                           static_cast<uint32_t>(std::lround(top.top - step * 0.45f)), arrowGrey,
                                           kFontFlags, up},
                                          0.7f, 0.7f);
                if (g_fePcFirst + visible < g_pcRows.size())
                    if (const uint32_t down = labelString(rdram, "}"))
                        callGameFunctionF(rdram, ctx, g_displayRuntime, kFontDraw,
                                          {static_cast<uint32_t>(std::lround(x)),
                                           static_cast<uint32_t>(std::lround(bottom.top + step * 1.15f)), arrowGrey,
                                           kFontFlags, down},
                                          0.7f, 0.7f);
            }
            drawPcPageFooter(rdram, ctx);
        }
        std::memcpy(g_feLast, g_feBoxes, sizeof(g_feLast));
    }

    // The page's footer as the game draws its own (0x135F88): "~ Cancel" (the game's word) on the left, "= Change" in
    // the middle and "* Save" ending at the right margin ("~" is the Triangle glyph, "=" Cross, "*" Square)
    void drawPcPageFooter(uint8_t *rdram, R5900Context *ctx)
    {
        if (g_portTextBase == 0u)
            return;
        const uint32_t y = readU32(rdram, kPalFlag) != 0u ? 0x1B8u : 0x19Au;
        constexpr float kScale = 0.9f;
        const auto pair = [&](uint32_t x, const char *glyph, uint32_t id)
        {
            const uint32_t g = labelString(rdram, glyph);
            const uint32_t t = labelString(rdram, gameText(rdram, id));
            if (g == 0u || t == 0u)
                return;
            callGameFunctionF(rdram, ctx, g_displayRuntime, kFooterGlyph, {x, y, 0x60u, 2u, g});
            callGameFunctionF(rdram, ctx, g_displayRuntime, kFooterText, {x + 0x16u, y, 0x60u, 2u, t}, kScale, kScale);
        };
        const auto width = [&](uint32_t id)
        {
            const uint32_t measured = labelString(rdram, gameText(rdram, id));
            return measured != 0u ? static_cast<int32_t>(
                                        callGameFunctionF(rdram, ctx, g_displayRuntime, kFontMeasure, {measured, 2u}) *
                                        kScale)
                                  : 0;
        };
        constexpr uint32_t kTextCancel = 1454u;
        pair(0x5Fu, "~", kTextCancel);
        const uint32_t change = g_portTextBase + kPortPcChange;
        pair(static_cast<uint32_t>(std::max(0xC8, 0x13A - (width(change) + 0x16) / 2)), "=", change);
        const uint32_t save = g_portTextBase + kPortPcSave;
        const int32_t right = 0x24A; // the right margin of the game's footer (586)
        pair(static_cast<uint32_t>(std::max(0x180, right - width(save) - 0x16)), "*", save);
    }

    // The Options overlay draws nothing while the PC page is open (the Gameplay page's values and footer)
    void optionsOverlayWrapper(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (ctx->pc == g_optionsOverlayHook.address && (g_fePcPage || g_fePcClosing))
        {
            ctx->pc = getRegU32(ctx, 31);
            return;
        }
        g_optionsOverlayHook.original(rdram, ctx, runtime);
    }

    void feSetPad(uint8_t *rdram, uint32_t repeat, uint32_t pressed)
    {
        if (!g_fePadSwapped)
        {
            g_fePadSaved[0] = readU32(rdram, g_fePadAddress[0]);
            g_fePadSaved[1] = readU32(rdram, g_fePadAddress[1]);
            g_fePadSwapped = true;
        }
        writeU32(rdram, g_fePadAddress[0], repeat);
        writeU32(rdram, g_fePadAddress[1], pressed);
    }

    void closePcPage(uint8_t *rdram, R5900Context *ctx, bool keep)
    {
        if (keep)
            acceptPcRows();
        else
            revertPcRows();
        playMenuSound(rdram, ctx, keep ? kSoundAccept : kSoundBack);
        playOptionsState(rdram, ctx, kStateCloseGameplay); // the clip's close animation, back to the top page
        writeU32(rdram, kOptionsScreen + 0x34u, 2u);       // the game's cursor on Gameplay, as its own close leaves it
        g_fePcPage = false;
        g_fePcClosing = true;
        g_fePcRow = true;
        g_feHighlight = 2u;
        g_fePcRowLevel = 1.0f;
    }

    void optionsUpdateBefore(uint8_t *rdram, R5900Context *ctx)
    {
        const uint32_t self = getRegU32(ctx, 4) & 0x1FFFFFFFu;
        g_fePadAddress[0] = getRegU32(ctx, 5) & 0x1FFFFFFFu;
        g_fePadAddress[1] = getRegU32(ctx, 6) & 0x1FFFFFFFu;
        g_fePadSwapped = false;
        if (self != kOptionsScreen || g_fePadAddress[0] >= PS2_RAM_SIZE || g_fePadAddress[1] >= PS2_RAM_SIZE)
            return;
        const uint32_t page = optionsPage(rdram);
        if (g_pcRows.empty() ||
            (page != kOptionsTopPage && !((g_fePcPage || g_fePcClosing) && page == kOptionsGameplayPage)))
        {
            g_fePcRow = g_fePcPage = g_fePcClosing = false;
            return;
        }
        if (g_fePcClosing && page == kOptionsGameplayPage)
        {
            feSetPad(rdram, 0u, 0u); // the close animation is starting
            return;
        }
        const uint32_t repeat = readU32(rdram, g_fePadAddress[0]);
        const uint32_t pressed = readU32(rdram, g_fePadAddress[1]);
        const uint32_t cursor = readU32(rdram, self + 0x34u);
        if (g_fePcPage)
        {
            feSetPad(rdram, 0u, 0u);
            const size_t count = g_pcRows.size();
            if (repeat & (kPadUp | kPadDown))
            {
                g_fePcCursor = (repeat & kPadDown) ? (g_fePcCursor + 1u) % count : (g_fePcCursor + count - 1u) % count;
                const size_t visible = std::min(kPageRows, count);
                if (g_fePcCursor < g_fePcFirst)
                    g_fePcFirst = g_fePcCursor;
                else if (g_fePcCursor >= g_fePcFirst + visible)
                    g_fePcFirst = g_fePcCursor + 1u - visible;
                playMenuSound(rdram, ctx, kSoundMove);
                const uint32_t highlight = static_cast<uint32_t>(std::min<size_t>(g_fePcCursor - g_fePcFirst, 2u));
                // the clip's own highlight of the first three window rows, played again for the fourth (and when
                // the window scrolls): its streak and sparkle animate on the row the star is moved to
                g_fePageHighlight = highlight;
                playOptionsState(rdram, ctx, kStateGameplayRow + highlight);
            }
            else if ((repeat & (kPadLeft | kPadRight)) || (pressed & kPadCross))
            {
                // Right and Cross step the value forward, Left back
                stepPcRow(g_pcRows[std::min(g_fePcCursor, count - 1u)], (repeat & kPadLeft) == 0u);
                playMenuSound(rdram, ctx, kSoundMove);
            }
            else if (pressed & kPadSquare)
                closePcPage(rdram, ctx, true);
            else if (pressed & kPadTriangle)
                closePcPage(rdram, ctx, false);
        }
        else if (g_fePcRow)
        {
            if (repeat & kPadUp)
            {
                g_fePcRow = false; // the game's Up from Brightness wraps to Gameplay
                writeU32(rdram, self + 0x34u, 0u);
                feSetPad(rdram, kPadUp, 0u);
            }
            else if (repeat & kPadDown)
            {
                g_fePcRow = false; // the game's Down from Gameplay wraps to Brightness
                writeU32(rdram, self + 0x34u, 2u);
                feSetPad(rdram, kPadDown, 0u);
            }
            else if (pressed & kPadTriangle)
                g_fePcRow = false; // the game leaves Options
            else if (pressed & kPadCross)
            {
                // the game's Cross on Gameplay opens its page, with the clip's animation and sound
                writeU32(rdram, self + 0x34u, 2u);
                feSetPad(rdram, 0u, kPadCross);
                g_fePcPage = true;
                g_fePcCursor = 0u;
                g_fePcFirst = 0u;
                g_fePageHighlight = 0u;
                g_fePageLevels.assign(g_pcRows.size(), 0.0f);
                for (FeValueBox &valueBox : g_feValueBoxes)
                    valueBox.seen = false;
            }
            else
                feSetPad(rdram, 0u, 0u);
        }
        else if (((repeat & kPadDown) && cursor == 2u) || ((repeat & kPadUp) && cursor == 0u))
        {
            g_fePcRow = true;
            g_feHighlight = cursor;
            feSetPad(rdram, 0u, 0u);
            playMenuSound(rdram, ctx, kSoundMove);
            // the clip's highlight of that row played again: its streak and sparkle animate on the PC row
            playOptionsState(rdram, ctx, kTopHighlightStates[std::min(cursor, 2u)]);
        }
    }

    void optionsUpdateAfter(uint8_t *rdram, R5900Context *)
    {
        if (g_fePadSwapped)
        {
            writeU32(rdram, g_fePadAddress[0], g_fePadSaved[0]);
            writeU32(rdram, g_fePadAddress[1], g_fePadSaved[1]);
            g_fePadSwapped = false;
        }
    }

    // Continue on the main menu (the user's request, docs/QOL.md section 4; docs/research/2026-12-10-main-menu-continue.md).
    // The main menu (screen 0x5CA578, update 0x135528, row at +0x34: Single Player, Ko-op, Versus Mode, Load Game,
    // Options, Kontent) gets a first row "Continue" (game text 420, the pause menu's word): the six rows, the star,
    // its streak and the curl move down one row step, the side bar's lower half with them (as on the Options page),
    // and Continue is drawn where Single Player was, following that row's animations. It is greyed out when no saved
    // game can be continued (as the game greys Load Game without save data) and the cursor then passes it by.
    // Up from Single Player and Down from Kontent reach it; while it has the cursor the game's update sees no input and
    // its own cursor stays on Single Player (drawn as an idle row). Cross gives the game a Cross on its Load Game row,
    // which reads the card, rebuilds its unlock lists and asks for the Load Game screen (0x377FD8(this, 0x5CA388, 2));
    // right after the update that request becomes the front end's exit with the load callback 0x130470 (what
    // 0x377FF0(screen, 0x130470) does from the Load Game dialog's Yes), with the slot's row at 0x5CA3BC and port 0 at
    // 0x5CA3F4. The slot is the last one loaded (0x1DAA18, slot in a1) or saved (0x1D2618, slot in a1 or -1 for the
    // first free), kept in continue.txt beside settings.ini; without it, the used one-player slot with the most play
    // time (+0, in frames). Ko-op slots are left out (they ask the second player to press Start). MKSM_CONTINUE=0
    // leaves the main menu as it is.
    constexpr uint32_t kLoadGameRow = 0x005CA3BCu, kLoadGamePort = 0x005CA3F4u;
    constexpr uint32_t kLoadCallback = 0x00130470u;
    constexpr uint32_t kTextContinue = 420u;
    constexpr uint32_t kMainRows = 6u;
    constexpr uint32_t kSaveSlotCoopOffset = 0x88u;
    constexpr uint32_t kSaveSlotMapOffset = 0xC8u;      // the map the saved game is in
    constexpr uint32_t kSaveSlotPlayerOffset = 0xCCu;   // the character (game text kCharacterNames + it)
    constexpr uint32_t kSaveSlotProgressOffset = 0xDCu; // percent
    constexpr uint32_t kCharacterNames = 0x67Cu;        // 0x1E7130, as the Load Game list names a saved game's player
    GuestHook g_mainUpdateHook{0x00135528u, 0x00135C68u, 0x27BDFF40u, "the main menu update", nullptr, 0u};
    GuestHook g_slotLoadHook{0x001DAA18u, 0x001DAAF0u, 0x27BDFFC0u, "the saved game load", nullptr, 0u};
    GuestHook g_slotSaveHook{0x001D2618u, 0x001D2B20u, 0x27BDFF00u, "the game save", nullptr, 0u};
    bool g_mmOn = false;            // the Continue row is installed
    bool g_renderingMain = false;   // the main menu screen is being rendered
    uint32_t g_lastScreen = 0;      // the screen rendered last (the star's sparkle is drawn after it)
    bool g_mmOnContinue = false;    // Continue has the cursor
    bool g_mmOnQuit = false;        // Quit Game (a last row under Kontent) has it
    bool g_mmQuitAsking = false;    // Cross on Quit Game: its dialog opens after this update
    bool g_mmBackOnQuit = false;    // the main menu comes back from that dialog: the cursor on Quit Game again
    bool g_mmFromChild = false;     // the main menu went forward to one of its screens (it keeps its cursor on return)
    float g_mmQuitLevel = 0.0f;     // its highlight
    bool g_mmEnabled = false;       // a saved game can be continued
    bool g_mmLaunching = false;     // Cross on Continue: Continue starts after this update
    bool g_mmClosing = false;       // the menu closes for Continue
    bool g_mmLoadEnabled = true;    // a slot is used: Load Game can be chosen (greyed and skipped otherwise)
    uint32_t g_mmPlayer = 0;        // the saved game Continue loads: its character and progress
    uint32_t g_mmProgress = 0;
    uint32_t g_mmMap = 0xFFFFFFFFu;

    // the game text naming the area of a map, as the Load Game list's Level column does (0x12E528); 0 for none
    uint32_t mapAreaText(uint32_t map)
    {
        struct Range { uint32_t first, count, text; };
        static constexpr Range kRanges[] = {{0x00u, 0x1Fu, 0x172u}, {0x20u, 0x11u, 0x39u}, {0x40u, 0x0Bu, 0x3Bu},
                                            {0x60u, 0x07u, 0x34u},  {0x67u, 0x0Du, 0x175u}, {0x80u, 0x14u, 0x176u},
                                            {0xA0u, 0x09u, 0x38u},  {0xC0u, 0x08u, 0x36u}};
        for (const Range &range : kRanges)
            if (map - range.first < range.count)
                return range.text;
        return 0u;
    }
    float g_mmLevel = 0.0f;         // Continue's highlight, 0 idle to 1
    std::chrono::steady_clock::time_point g_mmLastUpdate;
    FeBox g_mmBoxes[kMainRows];     // the rows of this render
    FeBox g_mmLast[kMainRows];      // those of the previous one
    uint32_t g_saveUsedBefore = 0;  // the used slots before a save (bit per slot)

    int mainRowOf(const MenuLabel &label)
    {
        if (label.title)
            return -1;
        if (!label.game)
            return label.text == kPortLabelVersus ? 2 : -1;
        switch (label.text)
        {
        case 1436u: return 0;
        case 1437u: return 1;
        case 1438u: return 3;
        case 1439u: return 4;
        case 1440u: return 5;
        default: return -1;
        }
    }

    // the row step and the fade of the six rows (from the previous render, which has them all)
    float mainStep()
    {
        if (!g_mmLast[0].seen || !g_mmLast[1].seen)
            return 0.0f;
        const float step = g_mmLast[1].top - g_mmLast[0].top;
        return step > 10.0f && step < 60.0f ? step : 0.0f;
    }

    float mainFade(const FeBox *boxes)
    {
        unsigned least = 0xFFFFFFFFu;
        for (uint32_t r = 0; r < kMainRows; ++r)
            if (boxes[r].seen)
                least = std::min(least, boxes[r].alpha);
        return least == 0xFFFFFFFFu ? 0.0f : std::min(1.0f, static_cast<float>(least) / kFeIdleAlpha);
    }

    std::filesystem::path continueFilePath()
    {
        return mksm_settings::path().parent_path() / "continue.txt";
    }

    int storedContinueSlot()
    {
        int slot = 0;
        if (FILE *in = _wfopen(continueFilePath().c_str(), L"rb"))
        {
            if (std::fscanf(in, "slot=%d", &slot) != 1)
                slot = 0;
            std::fclose(in);
        }
        return slot >= 1 && slot <= static_cast<int>(kSaveSlotCount) ? slot : 0;
    }

    void storeContinueSlot(int slot)
    {
        if (slot < 1 || slot > static_cast<int>(kSaveSlotCount))
            return;
        if (FILE *out = _wfopen(continueFilePath().c_str(), L"wb"))
        {
            std::fprintf(out, "slot=%d\n", slot);
            std::fclose(out);
        }
    }

    // the slot (1-based) Continue loads from a save file image (header and nine slots), 0 if none
    int pickContinueSlot(const uint8_t *save)
    {
        auto usable = [&](int slot) {
            const uint8_t *record = save + kSaveSlotsOffset + (slot - 1) * kSaveSlotSize;
            return readU32(record, kSaveSlotUsedOffset) == 1u && readU32(record, kSaveSlotCoopOffset) != 1u;
        };
        const int stored = storedContinueSlot();
        if (stored != 0 && usable(stored))
            return stored;
        int best = 0;
        uint32_t bestTime = 0;
        for (int slot = 1; slot <= static_cast<int>(kSaveSlotCount); ++slot)
            if (usable(slot))
            {
                const uint32_t time = readU32(save + kSaveSlotsOffset + (slot - 1) * kSaveSlotSize, 0u);
                if (best == 0 || time > bestTime)
                    best = slot, bestTime = time;
            }
        return best;
    }

    // whether the save file on disk holds a saved game to continue
    bool continueAvailable()
    {
        const std::filesystem::path path = PS2Runtime::getIoPaths().mcRoot / kSaveDirectoryName / kSaveDirectoryName;
        std::vector<uint8_t> file(kSaveFileSize);
        bool complete = false;
        if (FILE *in = _wfopen(path.c_str(), L"rb"))
        {
            complete = std::fread(file.data(), 1, file.size(), in) == file.size();
            std::fclose(in);
        }
        g_mmLoadEnabled = false;
        for (uint32_t i = 0; complete && i < kSaveSlotCount; ++i)
            g_mmLoadEnabled |= readU32(file.data() + kSaveSlotsOffset + i * kSaveSlotSize, kSaveSlotUsedOffset) == 1u;
        const int slot = complete ? pickContinueSlot(file.data()) : 0;
        if (slot == 0)
            return false;
        const uint8_t *record = file.data() + kSaveSlotsOffset + (slot - 1) * kSaveSlotSize;
        g_mmPlayer = readU32(record, kSaveSlotPlayerOffset);
        g_mmProgress = readU32(record, kSaveSlotProgressOffset);
        g_mmMap = readU32(record, kSaveSlotMapOffset);
        return true;
    }

    void playScreenState(uint8_t *rdram, R5900Context *ctx, uint32_t screen, uint32_t state)
    {
        const uint32_t player = readU32(rdram, screen + 8u);
        if (g_feStateWord == 0u || player < 0x100000u || player >= 0x2000000u)
            return;
        writeU32(rdram, g_feStateWord, state);
        callGameFunctionF(rdram, ctx, g_displayRuntime, kPlayState, {player, g_feStateWord});
    }

    uint32_t screenPage(uint8_t *rdram, uint32_t screen)
    {
        const uint32_t player = readU32(rdram, screen + 8u);
        return player >= 0x100000u && player < 0x2000000u ? readU32(rdram, player + 0x2E4u) : 0xFFFFFFFFu;
    }

    // the side bar of the main menu: its lower half moves down two row steps (Continue above, Quit Game below), the bar
    // segments stretched between
    void mainSideBar(uint8_t *rdram, const ClipShape &shape, float step)
    {
        const uint32_t crc = shape.crc;
        if ((crc != kSideHook && crc != kSideBar && crc != kSideBottomGem) || !g_mmLast[2].seen || !g_mmLast[3].seen)
            return;
        const float middle = (g_mmLast[2].top + g_mmLast[3].top + g_mmLast[3].height) * 0.5f;
        const bool lower = (shape.top + shape.bottom) * 0.5f > middle;
        float m[6];
        for (int i = 0; i < 6; ++i)
            m[i] = readF32(rdram, kShapeMatrix + i * 4u);
        if (crc == kSideBar)
        {
            const float height = shape.bottom - shape.top;
            const float pivot = lower ? shape.top - height : shape.top;
            const float scale = (2.0f * height + step) / (2.0f * height);
            setShapeWord(rdram, kShapeMatrix + 12u, m[3] * scale);
            setShapeWord(rdram, kShapeMatrix + 16u, m[4] * scale);
            setShapeWord(rdram, kShapeMatrix + 20u, m[5] * scale + (pivot - pivot * scale) * 20.0f);
        }
        else if (crc == kSideBottomGem || lower)
            setShapeWord(rdram, kShapeMatrix + 20u, m[5] + step * 20.0f);
    }

    void drawContinueRow(uint8_t *rdram, R5900Context *ctx);
    void drawQuitRow(uint8_t *rdram, R5900Context *ctx);

    // a shape of the main menu (or the star's sparkle drawn after it): returns true when the label was drawn here
    bool mainShape(uint8_t *rdram, R5900Context *ctx, const ClipShape &shape, const MenuLabel *known, bool star,
                   bool replace)
    {
        const float step = mainStep();
        // the star, its streak and the curl move with the rows, but stay where the clip puts them for Single Player
        // (the game's row) while Continue has the cursor: that is where Continue is drawn; one more step down from
        // Kontent (the game's row) for Quit Game
        const float starDy = g_mmOnContinue ? 0.0f : g_mmOnQuit ? 2.0f * step : step;
        const int row = known ? mainRowOf(*known) : -1;
        // while Quit Game's box is up the game draws the main menu's clip under it outside the menu's render
        const bool underBox = g_quitDialog && !g_renderingMain;
        if (!g_renderingMain && !underBox)
        {
            // the sparkle clip, after the main menu's render
            if (star && g_lastScreen == kMainMenuScreen && step != 0.0f && starDy != 0.0f)
                setShapeWord(rdram, kShapeMatrix + 20u, readF32(rdram, kShapeMatrix + 20u) + starDy * 20.0f);
            return false;
        }
        if (row >= 0)
            g_mmBoxes[row] = {true, shape.left, shape.top, shape.bottom - shape.top, shape.alpha};
        if (row == 0 && g_mmClosing)
        {
            // the select animation of row 0, where Continue is: it shows Continue
            if (replace)
            {
                ctx->r[8] = _mm_setzero_si128();
                drawLabelText(rdram, ctx, gameText(rdram, kTextContinue), shape.left, shape.top, shape.bottom - shape.top,
                              false, shape.alpha);
            }
            return true;
        }
        if (step == 0.0f)
            return false;
        mainSideBar(rdram, shape, 2.0f * step);
        if ((star || shape.crc == kSideMarker) && starDy != 0.0f)
            setShapeWord(rdram, kShapeMatrix + 20u, readF32(rdram, kShapeMatrix + 20u) + starDy * 20.0f);
        if (row < 0)
            return false;
        unsigned alpha = shape.alpha;
        if ((g_mmOnContinue && row == 0) || (g_mmOnQuit && row == 5)) // the game's row while a PC row has the cursor: idle
            alpha = std::min(alpha, std::max(feRowAlpha(0.0f, mainFade(g_mmLast)), 1u));
        if (row == 3 && !g_mmLoadEnabled) // Load Game with no saved game: greyed as Continue
            alpha = std::max(1u, std::min(alpha, feRowAlpha(0.0f, mainFade(g_mmLast))) * 2u / 5u);
        if (replace)
        {
            ctx->r[8] = _mm_setzero_si128();
            drawLabelText(rdram, ctx, menuLabelText(rdram, *known), shape.left, shape.top + step,
                          shape.bottom - shape.top, false, alpha);
        }
        else
        {
            setShapeWord(rdram, kShapeMatrix + 20u, readF32(rdram, kShapeMatrix + 20u) + step * 20.0f);
            if (alpha != shape.alpha && shape.alpha > 0u)
                setShapeWord(rdram, kShapeColourMul + 24u, readF32(rdram, kShapeColourMul + 24u) *
                                                               static_cast<float>(alpha) / static_cast<float>(shape.alpha));
        }
        if (underBox && row == static_cast<int>(kMainRows) - 1)
        {
            // under Quit Game's box: Continue and Quit Game with the rows, before the box is drawn over them
            drawContinueRow(rdram, ctx);
            drawQuitRow(rdram, ctx);
        }
        return true;
    }

    // Continue itself, after the main menu's render: where Single Player is drawn by the clip
    void drawContinueRow(uint8_t *rdram, R5900Context *ctx)
    {
        const FeBox &first = g_mmBoxes[0];
        g_mmLevel = g_mmOnContinue ? std::min(1.0f, g_mmLevel + kFeLevelStep) : 0.0f;
        const float fade = mainFade(g_mmBoxes);
        if (!first.seen || fade <= 0.0f || mainStep() == 0.0f || g_mmClosing)
            return;
        unsigned alpha = feRowAlpha(g_mmEnabled ? g_mmLevel : 0.0f, fade);
        if (!g_mmEnabled)
            alpha = std::max(1u, alpha * 2u / 5u); // greyed out
        const std::string label = gameText(rdram, kTextContinue);
        drawLabelText(rdram, ctx, label, first.left, first.top, first.height, false, alpha);
        if (!g_mmEnabled || !g_mmOnContinue || g_mmPlayer > 0x100u || g_mmProgress > 100u)
            return;
        // in front of it while it has the cursor, smaller, as the Load Game list shows the saved game: its character,
        // where it is and its progress
        const std::string name = gameText(rdram, kCharacterNames + g_mmPlayer);
        if (name.empty())
            return;
        const uint32_t string = labelString(rdram, label);
        const float k = first.height / 60.0f;
        const float width = string ? static_cast<float>(static_cast<int32_t>(callGameFunctionF(
                                         rdram, ctx, g_displayRuntime, kFontMeasure, {string, kFontFlags}))) *
                                         g_labelScale * k
                                   : 0.0f;
        // three quarters of the size, on the same line as Continue's capitals (8 to 28 px down a 60 px picture)
        const float small = first.height * 0.75f;
        std::string details = name;
        if (const uint32_t area = mapAreaText(g_mmMap))
            details += "  " + gameText(rdram, area);
        details += "  " + std::to_string(g_mmProgress) + "%";
        drawLabelText(rdram, ctx, details, first.left + width + 20.0f * k,
                      first.top + 28.0f * (k - small / 60.0f), small, false, alpha);
    }

    // Quit Game, after the main menu's render: one row step under Kontent
    void drawQuitRow(uint8_t *rdram, R5900Context *ctx)
    {
        const FeBox &last = g_mmBoxes[kMainRows - 1u];
        g_mmQuitLevel = g_mmOnQuit ? std::min(1.0f, g_mmQuitLevel + kFeLevelStep) : 0.0f;
        const float fade = mainFade(g_mmBoxes);
        const float step = mainStep();
        if (!last.seen || fade <= 0.0f || step == 0.0f || g_mmClosing || g_portTextBase == 0u)
            return;
        drawLabelText(rdram, ctx, gameText(rdram, g_portTextBase + kPortLabelQuitGame), last.left, last.top + 2.0f * step,
                      last.height, false, feRowAlpha(g_mmQuitLevel, fade));
    }

    void mainUpdateBefore(uint8_t *rdram, R5900Context *ctx)
    {
        if (!g_mmOn)
            return;
        const uint32_t self = getRegU32(ctx, 4) & 0x1FFFFFFFu;
        g_fePadAddress[0] = getRegU32(ctx, 5) & 0x1FFFFFFFu;
        g_fePadAddress[1] = getRegU32(ctx, 6) & 0x1FFFFFFFu;
        g_fePadSwapped = false;
        if (self != kMainMenuScreen || g_fePadAddress[0] >= PS2_RAM_SIZE || g_fePadAddress[1] >= PS2_RAM_SIZE)
            return;
        // back on the main menu after another screen (or at the first update): look at the save file again
        const auto now = std::chrono::steady_clock::now();
        if (now - g_mmLastUpdate > std::chrono::milliseconds(500))
        {
            g_mmEnabled = continueAvailable();
            g_mmOnContinue = false;
            g_mmOnQuit = g_mmBackOnQuit;
            g_mmClosing = false;
            // a fresh main menu (the boot, the title screen, the end of a game) starts on Continue; back from one of its
            // own screens it keeps the row it left
            if (!g_mmOnQuit && g_mmEnabled && !g_mmFromChild)
            {
                g_mmOnContinue = true;
                g_mmLevel = 1.0f;
                if (readU32(rdram, self + 0x34u) != 0u)
                {
                    writeU32(rdram, self + 0x34u, 0u);
                    g_mainHighlightAgain = true;
                }
            }
            g_mmBackOnQuit = false;
            g_mmFromChild = false;
        }
        g_mmLastUpdate = now;
        const uint32_t page = screenPage(rdram, self);
        if (page != 0u && page != 2u)
            return; // the game reads no input during its select and leave animations
        if (g_mmOnContinue && !g_mmEnabled)
            g_mmOnContinue = false;
        if (!g_mmLoadEnabled && readU32(rdram, self + 0x34u) == 3u)
        {
            writeU32(rdram, self + 0x34u, 0u); // on Load Game with nothing to load: Single Player
            g_mainHighlightAgain = true;
        }
        if (g_mainHighlightAgain)
        {
            // the clip came back with the highlight where the cursor was: on the cursor's row now
            g_mainHighlightAgain = false;
            playScreenState(rdram, ctx, self, readU32(rdram, self + 0x34u) + 1u);
        }
        const uint32_t repeat = readU32(rdram, g_fePadAddress[0]);
        const uint32_t pressed = readU32(rdram, g_fePadAddress[1]);
        const uint32_t cursor = readU32(rdram, self + 0x34u);
        auto toContinue = [&] {
            g_mmOnContinue = true;
            g_mmOnQuit = false;
            g_mmLevel = 0.0f;
            writeU32(rdram, self + 0x34u, 0u);
            feSetPad(rdram, 0u, 0u);
            playMenuSound(rdram, ctx, kSoundMove);
            playScreenState(rdram, ctx, self, 1u); // the clip's highlight of Single Player, its star moved to Continue
        };
        auto toQuit = [&] {
            g_mmOnQuit = true;
            g_mmOnContinue = false;
            g_mmQuitLevel = 0.0f;
            writeU32(rdram, self + 0x34u, kMainRows - 1u);
            feSetPad(rdram, 0u, 0u);
            playMenuSound(rdram, ctx, kSoundMove);
            playScreenState(rdram, ctx, self, kMainRows); // the clip's highlight of Kontent, its star moved to Quit Game
        };
        if (g_mmOnQuit)
        {
            if (repeat & kPadUp)
            {
                g_mmOnQuit = false; // the game's cursor is already on Kontent
                feSetPad(rdram, 0u, 0u);
                playMenuSound(rdram, ctx, kSoundMove);
                playScreenState(rdram, ctx, self, kMainRows);
            }
            else if (repeat & kPadDown)
            {
                if (g_mmEnabled)
                    toContinue();
                else
                {
                    g_mmOnQuit = false; // the game's Down from Kontent wraps to Single Player
                    feSetPad(rdram, kPadDown, 0u);
                }
            }
            else if (pressed & kPadCross)
            {
                feSetPad(rdram, 0u, 0u); // the game sees no input this update; the dialog opens after it
                g_mmQuitAsking = true;
            }
            else
                feSetPad(rdram, 0u, 0u);
        }
        else if (g_mmOnContinue)
        {
            if (repeat & kPadDown)
            {
                g_mmOnContinue = false; // the game's cursor is already on Single Player
                feSetPad(rdram, 0u, 0u);
                playMenuSound(rdram, ctx, kSoundMove);
                playScreenState(rdram, ctx, self, 1u); // Single Player's highlight
            }
            else if (repeat & kPadUp)
                toQuit();
            else if (pressed & kPadCross)
            {
                // the game sees no input this update; Continue starts after it (the cursor stays on row 0)
                feSetPad(rdram, 0u, 0u);
                g_mmLaunching = true;
            }
            else
                feSetPad(rdram, 0u, 0u);
        }
        else if (!g_mmLoadEnabled && (((repeat & kPadDown) && cursor == 2u) || ((repeat & kPadUp) && cursor == 4u)))
            writeU32(rdram, self + 0x34u, 3u); // the game's step then goes past Load Game
        else if ((repeat & kPadDown) && cursor == kMainRows - 1u)
            toQuit();
        else if ((repeat & kPadUp) && cursor == 0u)
        {
            if (g_mmEnabled)
                toContinue();
            else
                toQuit();
        }
    }

    // Continue: what the game's Cross does on Load Game (the Cross prologue at 0x135828, then the row at 0x135A34:
    // the card read, the unlock lists, the select animation, the Load background and its sound), without moving the
    // cursor to Load Game nor opening its screen: the front end ends and loads the slot (0x377FF0(self, 0x130470))
    void continueLaunch(uint8_t *rdram, R5900Context *ctx)
    {
        PS2Runtime *runtime = g_displayRuntime;
        auto call = [&](uint32_t address, std::initializer_list<uint32_t> arguments) {
            return callGameFunctionF(rdram, ctx, runtime, address, arguments);
        };
        const uint32_t self = kMainMenuScreen;
        call(0x0012ADD0u, {});            // stops the error sound
        call(0x00374D40u, {0x005C2520u});
        writeU32(rdram, 0x004AEF00u, 0u);
        playMenuSound(rdram, ctx, kSoundAccept);
        call(0x001A72E8u, {});            // the card read
        const uint32_t read = call(0x001A7B78u, {});
        writeU32(rdram, 0x004AFE8Cu, read);
        const uint32_t buffer = readU32(rdram, kSaveBufferPointer) & 0x1FFFFFFFu;
        const bool bufferOk = buffer != 0u && buffer + kSaveFileSize <= PS2_RAM_SIZE;
        if (read != 1u || !bufferOk)
        {
            call(0x001A7408u, {call(0x001A72D8u, {})});
            call(0x0012ACB0u, {});        // the error sound
            std::fprintf(stderr, "[mksm] Continue: the card read failed, the main menu stays\n");
            return;
        }
        const int slot = pickContinueSlot(rdram + buffer);
        if (slot == 0)
        {
            g_mmEnabled = false;
            g_mmOnContinue = false;
            playScreenState(rdram, ctx, self, 1u);
            std::fprintf(stderr, "[mksm] Continue: no saved game to continue\n");
            return;
        }
        call(0x0013AB20u, {});            // the unlock lists
        call(0x0013ABF0u, {});
        call(0x0013ACC8u, {});
        call(0x0013AD88u, {});
        playScreenState(rdram, ctx, self, 7u); // the select animation of row 0, where Continue is
        call(0x00374D40u, {0x005C2520u});
        call(0x0012A9D0u, {0x34u, 0x85u, 0x1Au}); // the Load background
        writeU32(rdram, kLoadGameRow, static_cast<uint32_t>(slot - 1));
        writeU32(rdram, kLoadGamePort, 0u);
        call(0x0012ABA8u, {});            // its sound
        writeU32(rdram, self + 4u, kLoadCallback);
        writeU32(rdram, self + 0x18u, 3u);
        g_mmClosing = true;
        std::fprintf(stderr, "[mksm] Continue: loading saved game %d\n", slot);
    }

    // Quit Game asks first, with the No/Yes dialog of Load Game (0x5CA3C8) opened as Load Game opens it (0x12F858:
    // the accept sound, its entry delay -1, 0x377FD8(this, dialog, 2), 0x131148(dialog) builds the No/Yes list with No
    // chosen), titled "Quit the game?"; its Cross and Triangle are answered in afterConfirmDialogInput
    void quitAsk(uint8_t *rdram, R5900Context *ctx)
    {
        const uint32_t self = kMainMenuScreen;
        const uint32_t titleEntry = textEntry(rdram, kTextDialogTitle);
        if (titleEntry == 0u || g_quitTitle == 0u || g_deleteRow >= 0)
            return;
        playMenuSound(rdram, ctx, kSoundAccept);
        writeU32(rdram, self + kScreenEntryDelay, 0xFFFFFFFFu);
        callGameFunctionF(rdram, ctx, g_displayRuntime, 0x00374D40u, {0x005C2520u});
        callGameFunctionF(rdram, ctx, g_displayRuntime, 0x00377FD8u, {self, kConfirmDialog, 2u});
        callGameFunctionF(rdram, ctx, g_displayRuntime, 0x00131148u, {kConfirmDialog});
        g_quitDialog = true;
        g_quitAnswer = true;
        g_mmBackOnQuit = true;
    }

    void mainUpdateAfter(uint8_t *rdram, R5900Context *ctx)
    {
        optionsUpdateAfter(rdram, ctx); // the pad words back
        if (g_mmQuitAsking)
        {
            g_mmQuitAsking = false;
            quitAsk(rdram, ctx);
        }
        if (g_mmLaunching)
        {
            g_mmLaunching = false;
            continueLaunch(rdram, ctx);
        }
        const uint32_t transition = readU32(rdram, kMainMenuScreen + kScreenTransition);
        if (transition == 2u)
            g_mmFromChild = true; // forward to one of its screens
        else if (transition == 1u || transition == 3u)
            g_mmFromChild = false; // back to the title screen, or into the game
    }

    uint32_t usedSlots(uint8_t *rdram)
    {
        const uint32_t buffer = readU32(rdram, kSaveBufferPointer) & 0x1FFFFFFFu;
        if (buffer == 0u || buffer + kSaveFileSize > PS2_RAM_SIZE)
            return 0u;
        uint32_t used = 0u;
        for (uint32_t i = 0; i < kSaveSlotCount; ++i)
            if (readU32(rdram + buffer + kSaveSlotsOffset + i * kSaveSlotSize, kSaveSlotUsedOffset) == 1u)
                used |= 1u << i;
        return used;
    }

    void slotLoadBefore(uint8_t *, R5900Context *ctx)
    {
        const int32_t slot = static_cast<int32_t>(getRegU32(ctx, 5));
        storeContinueSlot(slot);
    }

    void slotLoadAfter(uint8_t *, R5900Context *) {}

    int32_t g_saveSlotArgument = 0;

    void slotSaveBefore(uint8_t *rdram, R5900Context *ctx)
    {
        g_saveSlotArgument = static_cast<int32_t>(getRegU32(ctx, 5));
        g_saveUsedBefore = usedSlots(rdram);
    }

    void slotSaveAfter(uint8_t *rdram, R5900Context *)
    {
        int slot = g_saveSlotArgument;
        if (slot < 1 || slot > static_cast<int>(kSaveSlotCount))
        {
            const uint32_t added = usedSlots(rdram) & ~g_saveUsedBefore;
            slot = 0;
            for (uint32_t i = 0; i < kSaveSlotCount && slot == 0; ++i)
                if (added & (1u << i))
                    slot = static_cast<int>(i) + 1;
        }
        storeContinueSlot(slot);
    }

    bool mainContinueOn() { return g_mmOn; }

    void mainRenderBegin(uint32_t screen)
    {
        g_lastScreen = screen;
        g_renderingMain = g_mmOn && screen == kMainMenuScreen;
        if (g_renderingMain)
            for (FeBox &box : g_mmBoxes)
                box.seen = false;
    }

    void mainRenderEnd(uint8_t *rdram, R5900Context *ctx)
    {
        if (!g_renderingMain)
            return;
        // Quit Game's box answered and no longer drawn: the main menu draws itself again
        if (g_quitDialog && !g_quitAnswer && !g_quitDialogRendered)
            g_quitDialog = false;
        g_quitDialogRendered = false;
        drawContinueRow(rdram, ctx);
        drawQuitRow(rdram, ctx);
        std::copy(std::begin(g_mmBoxes), std::end(g_mmBoxes), std::begin(g_mmLast));
        g_renderingMain = false;
    }

    void installContinue(PS2Runtime &runtime)
    {
        const char *flag = std::getenv("MKSM_CONTINUE");
        if (flag && *flag == '0')
            return;
        g_mmOn = installGuestHook(runtime, g_mainUpdateHook,
                                  hookedCall<mainUpdateBefore, mainUpdateAfter, &g_mainUpdateHook>) &&
                 installGuestHook(runtime, g_slotLoadHook, hookedCall<slotLoadBefore, slotLoadAfter, &g_slotLoadHook>) &&
                 installGuestHook(runtime, g_slotSaveHook, hookedCall<slotSaveBefore, slotSaveAfter, &g_slotSaveHook>);
        if (g_mmOn)
            std::fprintf(stderr, "[mksm] main menu: a Continue row\n");
    }

    // The game's other 2D keeps its 4:3 shape on a wide picture too, each piece at its anchor (wideAnchor), from its own
    // box (docs/research/2026-12-10-widescreen-2d.md): every string of the font (0x37E4B8 draws one: a1 its glyphs, 4
    // vertices of 0x30 bytes each, x a float in frame pixels at +0; a3 the glyph count), the sprite objects (0x265F50
    // appends 4 vertices [ST, RGBAQ, XYZ2] to the packet at a0: u32 base, u32 qword count; x in GS 12.4 fixed point
    // around 2048 - W / 2), and the filled rectangles (0x24BC60, 0x2FA260: a0 = x0, a2 = x1, frame pixels).
    GuestHook g_glyphHook{0x0037E4B8u, 0x0037E878u, 0x27BDFED0u, "the font's glyph drawing", nullptr, 0u};
    GuestHook g_spriteHook{0x00265F50u, 0x00266B10u, 0x27BDFF20u, "the sprite drawing", nullptr, 0u};
    GuestHook g_rectHook{0x0024BC60u, 0x0024BF60u, 0x44842000u, "the rectangle drawing", nullptr, 0u};
    // the immediate sprite (a0..a3: x0, y0, x1, y1 about the screen's centre, t0: its colours), with which the loading
    // screen's bar is drawn (by 0x24BA10, on the 512-wide frame the game sets while loading)
    GuestHook g_centreSpriteHook{0x0022E6B8u, 0x0022E988u, 0x27BDFF50u, "the immediate sprite drawing", nullptr, 0u};
    GuestHook g_boxRectHook{0x002FA260u, 0x002FA428u, 0x27BDFFA0u, "the message box rectangle drawing", nullptr, 0u};
    uint32_t g_spritePacket = 0, g_spriteCount = 0, g_spriteObj = 0;
    // the sprite list being drawn (0x266B10: a1 its nodes; 0x266FD0: a1 the layer): a narrow list in the middle (a
    // panel of pieces, the pause menu's) is anchored as a whole, in the middle
    GuestHook g_spriteListHook{0x00266B10u, 0x00266FD0u, 0x27BDFF90u, "the sprite list drawing", nullptr, 0u};
    GuestHook g_spriteLayerHook{0x00266FD0u, 0x00267358u, 0x27BDFF60u, "the sprite layer drawing", nullptr, 0u};
    uint32_t g_spriteList = 0, g_wideLastList = 0;
    std::unordered_map<uint32_t, WideElement> g_wideLists;
    // the in-level Start screen (map, stats, moves) draws its lists from these, and no other screen does
    std::chrono::steady_clock::time_point g_startScreenSeen{};
    bool startScreenOpen()
    {
        return !g_wideCenter && std::chrono::steady_clock::now() - g_startScreenSeen < std::chrono::milliseconds(100);
    }
    bool isStartScreenList(uint32_t list)
    {
        list &= ~1u;
        return list == 0x00669200u || list == 0x00669110u || list == 0x00669068u || list == 0x00669050u;
    }
    // x' of the Start screen (a 640-wide frame): its frame's corners and side edges (43..84 and 556..598, both pages)
    // keep their shape at the frame's outer edges, the sections between are stretched to meet them
    float startScreenX(float k, float x)
    {
        constexpr float outerLeft = 43.0f, innerLeft = 84.0f, innerRight = 556.0f, outerRight = 598.0f;
        const float left = outerLeft + (innerLeft - outerLeft) * k, right = outerRight - (outerRight - innerRight) * k;
        if (x <= innerLeft)
            return outerLeft + (x - outerLeft) * k;
        if (x >= innerRight)
            return outerRight - (outerRight - x) * k;
        return left + (x - innerLeft) * (right - left) / (innerRight - innerLeft);
    }
    // the box of a piece of the Start screen's frame (x0, x1 in 4:3 pixels, y0, y1 in field lines), told by its box
    // as the game draws it (the Moves page's is half a field line lower and its left side a pixel to the right): the
    // corners a quarter of a field line lower (chosen by eye); the
    // side edges and bars end where the corners and joints begin, without the overlaps (darker shadows) and the gaps
    // (the map showing through) the game leaves; the Moves page takes the map page's boxes. False for another piece
    constexpr float kMovesMiddleLeft = 297.5f; // the left edge of the Moves page's middle joints and divider, placed
    // how far the bars beside the Moves page's middle joints run on under the joints' edges: the left ones a pixel, the
    // right ones not at all (chosen by eye)
    constexpr float kMovesBarReachLeft = 1.0f, kMovesBarReachRight = 0.0f;
    bool startFrameBox(float left, float right, float top, float bottom, std::array<float, 4> &box)
    {
        const float w = right - left, h = bottom - top;
        const bool atLeft = left < 100.0f, atRight = right > 540.0f;
        if (w >= 37.0f && w <= 41.0f && h >= 18.0f && h <= 21.0f && (top < 1980.0f || top > 2120.0f) && (atLeft || atRight))
            box = {atLeft ? 43.0f : 560.0f, atLeft ? 81.0f : 598.0f, top < 1980.0f ? 1958.75f : 2125.25f, top < 1980.0f ? 1977.75f : 2144.25f};
        else if (w >= 37.0f && w <= 41.0f && h >= 18.0f && h <= 21.0f && top > 2050.0f && top < 2075.0f && (atLeft || atRight))
            box = atLeft ? std::array<float, 4>{43.5f, 82.5f, 2066.25f, 2085.75f} : std::array<float, 4>{558.5f, 597.5f, 2065.75f, 2085.25f};
        else if (left > 298.0f && left < 302.0f && right > 337.0f && right < 341.0f && h >= 18.0f)
        {
            // the Moves page's middle joints (299.5..338.5) and the divider between them (a pixel to their right): the
            // joints on the rows of the corners and of the middle bar, centred alike, the divider from one to the other
            // and a pixel to their right as the game has it (its line meets theirs there), the column two pixels to
            // the left (chosen by eye)
            box = h > 30.0f ? std::array<float, 4>{kMovesMiddleLeft + 1.0f, kMovesMiddleLeft + 40.0f, 1978.0f, 2066.5f}
                  : top < 2000.0f ? std::array<float, 4>{kMovesMiddleLeft, kMovesMiddleLeft + 39.0f, 1958.5f, 1978.0f}
                                  : std::array<float, 4>{kMovesMiddleLeft, kMovesMiddleLeft + 39.0f, 2066.5f, 2086.0f};
        }
        else if (w >= 18.0f && w <= 21.0f && h >= 30.0f && (atLeft || atRight))
        {
            const bool upper = top < 2000.0f;
            box = {atLeft ? 52.5f : 569.5f, atLeft ? 71.5f : 588.5f, upper ? 1977.75f : (atLeft ? 2085.75f : 2085.25f),
                   upper ? (atLeft ? 2066.25f : 2065.75f) : 2125.25f};
        }
        else if (w >= 100.0f && (atLeft || atRight || std::fabs(left - 338.0f) < 2.0f || std::fabs(right - 300.0f) < 2.0f) &&
                 ((std::fabs(h - 9.5f) < 0.3f && ((top > 1962.0f && top < 1965.0f) || (top > 2129.0f && top < 2132.0f))) ||
                  (std::fabs(h - 19.5f) < 0.3f && top > 2065.0f && top < 2068.0f)))
        {
            // a bar (the top and bottom ones 9.5 field lines tall, the middle one 19.5, in their bands: not a room of
            // the map), or a Moves page bar's half, ending at the middle joints' edges
            const bool topBar = top < 1970.0f, bottomBar = top > 2120.0f;
            const float outerLeft = topBar || bottomBar ? 81.0f : 82.5f, outerRight = topBar || bottomBar ? 560.0f : 558.5f;
            box = {atLeft ? outerLeft : kMovesMiddleLeft + 39.0f - kMovesBarReachRight, atRight ? outerRight : kMovesMiddleLeft + kMovesBarReachLeft, topBar ? 1963.25f : bottomBar ? 2130.25f : 2065.75f,
                   topBar ? 1972.75f : bottomBar ? 2139.75f : 2085.25f};
        }
        else
            return false;
        return true;
    }
    constexpr float kStartTabLeft = 56.0f; // the left edge of the Start screen's first tab
    // the anchor of a string of the Start screen (640 units): a tab's keeps the frame's corner; another keeps its shape
    // at the edge it shares with another string (a column of labels or of right-aligned values), or at the side of the
    // screen it is on, placed where the stretched screen puts that edge; a lone glyph (the cursor of a list) keeps its
    // right edge, beside the text it points at
    std::pair<float, float> startScreenTextAnchor(float k, float left, float right, float top, int32_t glyphs)
    {
        if (top < 70.0f && right <= 400.0f)
            return {k, startScreenX(k, kStartTabLeft) - kStartTabLeft * k};
        struct Text { float left, right, top; std::chrono::steady_clock::time_point seen; };
        static std::vector<Text> texts;
        const auto now = std::chrono::steady_clock::now();
        std::erase_if(texts, [&](const Text &t) { return now - t.seen > std::chrono::milliseconds(300); });
        bool sharesLeft = false, sharesRight = false, known = false;
        for (Text &t : texts)
        {
            const bool sameLeft = std::fabs(t.left - left) <= 1.0f, sameRight = std::fabs(t.right - right) <= 1.0f;
            if (sameLeft && sameRight && t.top == top)
                t.seen = now, known = true;
            else
                sharesLeft |= sameLeft, sharesRight |= sameRight && !sameLeft;
        }
        if (!known && texts.size() < 256u)
            texts.push_back({left, right, top, now});
        const float mid = (left + right) * 0.5f;
        const float at = glyphs == 1 ? right
                         : sharesLeft ? left
                         : sharesRight ? right
                         : mid < 640.0f * 0.4f ? left
                         : mid > 640.0f * 0.6f ? right
                                               : mid;
        return {k, startScreenX(k, at) - at * k};
    }
    void spriteListBefore(uint8_t *, R5900Context *ctx)
    {
        const uint32_t list = getRegU32(ctx, 5);
        g_spriteList = list | 1u;
        if (list == 0x00669200u || list == 0x00669110u || list == 0x00669068u || list == 0x00669050u)
            g_startScreenSeen = std::chrono::steady_clock::now();
    }
    // the pieces of a framed panel (0x192040(menu, sprite, x0, x1, ...), the pause menu's), allocated by 0x30F948 during
    // the call, take the anchor of the whole panel
    GuestHook g_panelHook{0x00192040u, 0x00193758u, 0x27BDFF10u, "the panel building", nullptr, 0u};
    GuestHook g_spriteAllocHook{0x0030F948u, 0x0030FA58u, 0x27BDFFD0u, "the sprite allocation", nullptr, 0u};
    bool g_inPanel = false;
    float g_panelLeft = 0.0f, g_panelRight = 0.0f;
    std::unordered_map<uint32_t, std::pair<float, float>> g_panelObjects; // object -> its panel's box
    void panelBefore(uint8_t *, R5900Context *ctx)
    {
        g_inPanel = true;
        g_panelLeft = static_cast<float>(static_cast<int32_t>(getRegU32(ctx, 6)));
        g_panelRight = static_cast<float>(static_cast<int32_t>(getRegU32(ctx, 7)));
        const float y0 = static_cast<float>(static_cast<int32_t>(getRegU32(ctx, 8)));
        const float y1 = static_cast<float>(static_cast<int32_t>(getRegU32(ctx, 9)));
        const float l = std::min(g_panelLeft, g_panelRight), r = std::max(g_panelLeft, g_panelRight);
        noteWideRegion(l, r, std::min(y0, y1), std::max(y0, y1), wideAnchor(g_displayRuntime->memory().getRDRAM(), l, r));
    }
    void panelAfter(uint8_t *, R5900Context *) { g_inPanel = false; }
    void spriteAllocBefore(uint8_t *, R5900Context *) {}
    void spriteAllocAfter(uint8_t *, R5900Context *ctx)
    {
        const uint32_t object = getRegU32(ctx, 2);
        if (g_inPanel)
            g_panelObjects[object] = {std::min(g_panelLeft, g_panelRight), std::max(g_panelLeft, g_panelRight)};
        else
            g_panelObjects.erase(object);
    }
    void spriteListAfter(uint8_t *, R5900Context *) { g_spriteList = 0u; }

    // guest memory a packet may live in: RDRAM or the scratchpad
    uint8_t *wideGuestBytes(uint32_t address, uint32_t size)
    {
        if (address >= 0x70000000u && address < 0x70004000u && address + size <= 0x70004000u)
            return g_displayRuntime->memory().getScratchpad() + (address - 0x70000000u);
        address &= 0x1FFFFFFFu;
        if (address + size <= PS2_RAM_SIZE)
            return g_displayRuntime->memory().getRDRAM() + address;
        return nullptr;
    }

    void glyphBefore(uint8_t *rdram, R5900Context *ctx)
    {
        const int32_t glyphs = static_cast<int32_t>(getRegU32(ctx, 7));
        if (glyphs <= 0 || glyphs > 4096)
            return;
        uint8_t *v = wideGuestBytes(getRegU32(ctx, 5), static_cast<uint32_t>(glyphs) * 0xC0u);
        if (!v)
            return;
        float left = INFINITY, right = -INFINITY, top = INFINITY, bottom = -INFINITY;
        for (int32_t i = 0; i < glyphs * 4; ++i)
        {
            float x, y;
            std::memcpy(&x, v + i * 0x30, sizeof(x));
            std::memcpy(&y, v + i * 0x30 + 4, sizeof(y));
            left = std::min(left, x), right = std::max(right, x), top = std::min(top, y), bottom = std::max(bottom, y);
        }
        const WideRegion *region = isWidePortText(left, right, top, bottom) ? nullptr : wideRegionOf(left, right, top, bottom);
        // the font's vertices are in a 640-wide frame, also while loading (when the game's frame is 512 wide)
        const std::pair<float, float> anchor =
            startScreenOpen() ? startScreenTextAnchor(wideAnchor(rdram, 0.0f, 1.0f).first, left, right, top, glyphs)
            : region          ? region->anchor
                              : wideAnchor(rdram, left, right, 640.0f);
        if (anchor.first == 1.0f)
            return;
        for (int32_t i = 0; i < glyphs * 4; ++i)
        {
            float x;
            std::memcpy(&x, v + i * 0x30, sizeof(x));
            x = x * anchor.first + anchor.second;
            std::memcpy(v + i * 0x30, &x, sizeof(x));
        }
    }
    void glyphAfter(uint8_t *, R5900Context *) {}

    void spriteBefore(uint8_t *, R5900Context *ctx)
    {
        g_spritePacket = getRegU32(ctx, 4);
        g_spriteObj = getRegU32(ctx, 5);
        const uint8_t *packet = wideGuestBytes(g_spritePacket, 8u);
        g_spriteCount = packet ? readU32(packet, 4u) : 0u;
        if (!packet)
            g_spritePacket = 0u;
    }
    void spriteAfter(uint8_t *rdram, R5900Context *)
    {
        const uint8_t *packet = g_spritePacket ? wideGuestBytes(g_spritePacket, 8u) : nullptr;
        if (!packet)
            return;
        const uint32_t count = readU32(packet, 4u);
        if (count < g_spriteCount + 12u)
            return;
        uint8_t *v = wideGuestBytes(readU32(packet, 0u) + (count - 12u) * 16u, 12u * 16u);
        if (!v)
            return;
        const float width = static_cast<float>(static_cast<int32_t>(readU32(rdram, kScreenWidthAddress)));
        const float origin = 2048.0f - width * 0.5f; // GS x of the frame's left edge
        float left = INFINITY, right = -INFINITY;
        for (int i = 0; i < 4; ++i)
        {
            const float px = static_cast<float>(static_cast<int32_t>(readU32(v, (3u * i + 2u) * 16u))) / 16.0f - origin;
            left = std::min(left, px), right = std::max(right, px);
        }
        std::pair<float, float> anchor = wideAnchor(rdram, left, right);
        bool twoSided = false; // the two players' HUD of Ko-op: stretched to fit, see below
        bool startFrame = false; // the Start screen's frame and sections, see startScreenX
        // the Start screen's frame: a piece placed on its box (startFrameBox), the Moves page's other pieces moved
        // onto the map page's (half a field line up)
        std::array<float, 4> frameBox{}; // x0, x1 (4:3 pixels), y0, y1 (field lines)
        bool hasFrameBox = false, startTab = false;
        float movesDy = 0.0f, movesDyFoot = 0.0f; // the Moves page's pieces: their top's and their foot's move
        float top = INFINITY, bottom = -INFINITY; // field lines (GS y)
        for (int i = 0; i < 4; ++i)
        {
            const float y = static_cast<float>(static_cast<int32_t>(readU32(v, (3u * i + 2u) * 16u + 4u))) / 16.0f;
            top = std::min(top, y), bottom = std::max(bottom, y);
        }
        if (isStartScreenList(g_spriteList))
        {
            // the Start screen's frame and panels are stretched to fit; its tabs (the top row) keep the frame's corner
            const float k = wideAnchor(rdram, 0.0f, 1.0f).first;
            const uint32_t list = g_spriteList & ~1u;
            // each page draws its frame through two lists: the map page 0x669200 and 0x669110, the Moves page
            // 0x669068 and 0x669050
            const bool mapPage = list == 0x00669200u || list == 0x00669110u, movesPage = list == 0x00669068u || list == 0x00669050u;
            if (k != 1.0f && (mapPage || movesPage) && bottom >= 2048.0f - 82.0f)
            {
                hasFrameBox = startFrameBox(left, right, top, bottom, frameBox);
                // the Moves page's other pieces (its panels) move with its frame
                if (!hasFrameBox && movesPage)
                    movesDy = movesDyFoot = -0.5f;
            }
            if (bottom < 2048.0f - 82.0f)
                anchor = {k, startScreenX(k, kStartTabLeft) - kStartTabLeft * k}, startTab = k != 1.0f;
            else
                startFrame = k != 1.0f;
        }
        else if (const auto panel = g_panelObjects.find(g_spriteObj); panel != g_panelObjects.end())
            anchor = wideAnchor(rdram, panel->second.first, panel->second.second);
        else if (right - left >= width * 0.95f)
        {
            // across the screen: a picture (the boot screen's legal text) is shown at 4:3 in the middle, a fill (a
            // fade) stays across; told apart by the texture's S over the sprite
            float s0 = 0.0f, s1 = 0.0f;
            std::memcpy(&s0, v, sizeof(s0));
            std::memcpy(&s1, v + 3u * 3u * 16u, sizeof(s1));
            if (std::fabs(s1 - s0) > 0.25f)
                anchor = wideAnchor(rdram, width * 0.5f - 1.0f, width * 0.5f + 1.0f);
        }
        else if (g_spriteList != 0u)
        {
            // a list's pieces are grouped by the band of the screen they lie in (top, middle, bottom third): the HUD at
            // the top and a boss's bar at the bottom share a list, and each is anchored as a group of its own
            const float height = static_cast<float>(static_cast<int32_t>(readU32(rdram, kScreenWidthAddress + 4u)));
            float y = 0.0f;
            for (int i = 0; i < 4; ++i)
                y += static_cast<float>(static_cast<int32_t>(readU32(v, (3u * i + 2u) * 16u + 4u))) / 64.0f;
            const float third = (height > 0.0f ? height : 448.0f) / 6.0f;
            const uint32_t band = y - 2048.0f < -third ? 1u : y - 2048.0f > third ? 3u : 2u;
            const uint32_t group = (g_spriteList & 0x3FFFFFFFu) | (band << 30);
            const std::pair<float, float> list = wideBox(g_wideLists, g_wideLastList, group, left, right);
            // a list from one edge to the other: one player's HUD on each side. In Ko-op the two bars meet in the middle
            // (a piece crosses it): stretched to fit, each side's outer part (the orb and the name) keeps the 4:3 scale
            // at its edge, the bars stretch from there to the middle. In Versus they stay apart (the timer between):
            // each piece keeps its 4:3 shape at the edge of its side.
            static std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> crossed;
            const auto now = std::chrono::steady_clock::now();
            if (left < width * 0.5f - 2.0f && right > width * 0.5f + 2.0f)
                crossed[group] = now;
            const bool edgeToEdge = list.first <= width * 0.05f && list.second >= width * 0.95f;
            const auto seen = crossed.find(group);
            twoSided = !g_wideCenter && edgeToEdge && seen != crossed.end() && now - seen->second < std::chrono::milliseconds(250);
            if (edgeToEdge && !twoSided)
                anchor = (left + right) * 0.5f < width * 0.5f ? wideAnchor(rdram, 0.0f, 1.0f)
                                                              : wideAnchor(rdram, width - 1.0f, width);
            // a narrow list is anchored as a whole: in the middle (the pause menu's panel), or at the side it keeps to
            // (the HUD's bars, whose end pieces reach near the middle)
            if (list.second - list.first < width * 0.6f)
            {
                if (std::fabs((list.first + list.second) * 0.5f - width * 0.5f) <= width * 0.08f)
                    anchor = wideAnchor(rdram, width * 0.5f - 1.0f, width * 0.5f + 1.0f);
                else if (list.second <= width * 0.6f)
                    anchor = wideAnchor(rdram, 0.0f, 1.0f);
                else if (list.first >= width * 0.4f)
                    anchor = wideAnchor(rdram, width - 1.0f, width);
            }
        }
        const float k = wideAnchor(rdram, 0.0f, 1.0f).first;
        if (twoSided && k != 1.0f)
            anchor = {k, 0.0f};
        if (anchor.first == 1.0f && !startFrame)
            return;
        const auto place = [&](float px) // x' in frame pixels (the frame is 512 wide while loading)
        {
            if (startFrame)
                return startScreenX(k, px);
            if (!twoSided)
                return px * anchor.first + anchor.second;
            const float half = width * 0.5f, outer = width * 0.16f;
            const auto side = [&](float x) // the left side; the right one mirrors it
            { return x <= outer ? x * k : outer * k + (x - outer) * (half - outer * k) / (half - outer); };
            return px <= half ? side(px) : width - side(width - px);
        };
        for (int i = 0; i < 4; ++i)
        {
            uint8_t *word = v + (3u * i + 2u) * 16u;
            float px = static_cast<float>(static_cast<int32_t>(readU32(word, 0u))) / 16.0f - origin;
            const float py = static_cast<float>(static_cast<int32_t>(readU32(word, 4u))) / 16.0f;
            float dy = py < (top + bottom) * 0.5f ? movesDy : movesDyFoot;
            if (hasFrameBox)
            {
                // each vertex is at a corner of the piece's box: moved to the same corner of the new box
                const bool atLeft = px < (left + right) * 0.5f, atTop = py < (top + bottom) * 0.5f;
                px = atLeft ? frameBox[0] : frameBox[1];
                dy = (atTop ? frameBox[2] : frameBox[3]) - py;
            }
            // a tab's pieces (its ends and middle) meet on whole pixels: on a fraction of a pixel (16:9 puts the tabs'
            // joints a quarter in) both pieces' textures fade at the joint and a gap shows; so do the Moves page's middle
            // joints, its divider and the bars' ends at the joints (the middle column of the frame)
            const bool wholePixel = startTab || (hasFrameBox && px > kMovesMiddleLeft - 1.0f && px < kMovesMiddleLeft + 41.0f);
            const float x = ((wholePixel ? std::round(place(px)) : place(px)) + origin) * 16.0f;
            if (dy != 0.0f)
            {
                const int32_t y = static_cast<int32_t>(readU32(word, 4u)) + static_cast<int32_t>(std::lround(dy * 16.0f));
                std::memcpy(word + 4, &y, sizeof(y));
            }
            const uint32_t fixed = static_cast<uint32_t>(std::lround(x));
            std::memcpy(word, &fixed, sizeof(fixed));
        }
    }

    void rectBefore(uint8_t *rdram, R5900Context *ctx)
    {
        const float x0 = static_cast<float>(static_cast<int32_t>(getRegU32(ctx, 4)));
        const float x1 = static_cast<float>(static_cast<int32_t>(getRegU32(ctx, 6)));
        const float y0 = static_cast<float>(static_cast<int32_t>(getRegU32(ctx, 5)));
        const float y1 = static_cast<float>(static_cast<int32_t>(getRegU32(ctx, 7)));
        // centred 2D: a solid rectangle across the screen (a clear, a fade) keeps the whole picture's width, so the
        // margins beside the 4:3 box are cleared too (squeezed, they kept old pictures beside the main menu)
        const float screenWidth = static_cast<float>(static_cast<int32_t>(readU32(rdram, kScreenWidthAddress)));
        if (g_wideCenter && std::fabs(x1 - x0) >= screenWidth * 0.95f)
            return;
        const WideRegion *region = wideRegionOf(std::min(x0, x1), std::max(x0, x1), std::min(y0, y1), std::max(y0, y1));
        const std::pair<float, float> anchor = region ? region->anchor : wideAnchor(rdram, std::min(x0, x1), std::max(x0, x1));
        if (anchor.first == 1.0f)
            return;
        ctx->r[4] = _mm_set_epi64x(0, static_cast<int64_t>(std::lround(x0 * anchor.first + anchor.second)));
        ctx->r[6] = _mm_set_epi64x(0, static_cast<int64_t>(std::lround(x1 * anchor.first + anchor.second)));
    }
    void rectAfter(uint8_t *, R5900Context *) {}

    // the loading screen's bar, drawn about the centre of the screen on the 4:3 picture: squeezed with it (only the
    // bar's calls: the sprite is the immediate drawing's, which other code may use)
    void centreSpriteBefore(uint8_t *rdram, R5900Context *ctx)
    {
        const uint32_t caller = getRegU32(ctx, 31);
        if (caller < 0x0024BA10u || caller >= 0x0024BC60u)
            return;
        const float k = wideAnchor(rdram, 0.0f, 1.0f).first;
        if (k == 1.0f)
            return;
        const int32_t x0 = static_cast<int32_t>(getRegU32(ctx, 4)), x1 = static_cast<int32_t>(getRegU32(ctx, 6));
        ctx->r[4] = _mm_set_epi64x(0, static_cast<int64_t>(std::lround(x0 * k)));
        ctx->r[6] = _mm_set_epi64x(0, static_cast<int64_t>(std::lround(x1 * k)));
    }

    // MKSM_UNLOCK_ALL=1 (for tests, such as the widescreen pass of the Versus screen): every character of the character
    // select is unlocked. The select's setup (0x13B4C8) reads, for each of its 8 slots (table 0x4B0A10: state, name
    // text, character id), the character's bit in the unlock words at 0x5D8580 (masks at 0x4D9B18, 1 << (id & 31));
    // the bits are set just before it. They stay in memory, so a save made afterwards keeps them.
    GuestHook g_selectSetupHook{0x0013B4C8u, 0x0013BA80u, 0x27BDFF30u, "the character select setup", nullptr, 0u};
    void selectSetupBefore(uint8_t *rdram, R5900Context *)
    {
        for (uint32_t slot = 0; slot < 8u; ++slot)
        {
            const uint32_t id = readU32(rdram, 0x004B0A10u + slot * 12u + 8u);
            if (id >= 256u)
                continue;
            uint8_t *word = rdram + 0x005D8580u + (id / 32u) * 4u;
            const uint32_t value = readU32(rdram, 0x005D8580u + (id / 32u) * 4u) | (1u << (id & 31u));
            std::memcpy(word, &value, sizeof(value));
        }
    }

    void installUnlockAll(PS2Runtime &runtime)
    {
        const char *unlock = std::getenv("MKSM_UNLOCK_ALL");
        if (!unlock || std::strcmp(unlock, "1") != 0)
            return;
        installGuestHook(runtime, g_selectSetupHook, hookedCall<selectSetupBefore, rectAfter, &g_selectSetupHook>);
        std::fprintf(stderr, "[mksm] every character of the character select is unlocked (MKSM_UNLOCK_ALL=1)\n");
    }

    void installWide2d(PS2Runtime &runtime)
    {
        if (!g_wide2d)
            return;
        installGuestHook(runtime, g_glyphHook, hookedCall<glyphBefore, glyphAfter, &g_glyphHook>);
        installGuestHook(runtime, g_spriteHook, hookedCall<spriteBefore, spriteAfter, &g_spriteHook>);
        installGuestHook(runtime, g_panelHook, hookedCall<panelBefore, panelAfter, &g_panelHook>);
        installGuestHook(runtime, g_spriteAllocHook, hookedCall<spriteAllocBefore, spriteAllocAfter, &g_spriteAllocHook>);
        installGuestHook(runtime, g_spriteListHook, hookedCall<spriteListBefore, spriteListAfter, &g_spriteListHook>);
        installGuestHook(runtime, g_spriteLayerHook, hookedCall<spriteListBefore, spriteListAfter, &g_spriteLayerHook>);
        installGuestHook(runtime, g_rectHook, hookedCall<rectBefore, rectAfter, &g_rectHook>);
        installGuestHook(runtime, g_boxRectHook, hookedCall<rectBefore, rectAfter, &g_boxRectHook>);
        installGuestHook(runtime, g_centreSpriteHook, hookedCall<centreSpriteBefore, rectAfter, &g_centreSpriteHook>);
    }

    void installFontLabels(PS2Runtime &runtime)
    {
        const char *trace = std::getenv("MKSM_TRACE_LABELS");
        g_traceLabels = trace && std::atoi(trace) != 0;
        const char *labels = std::getenv("MKSM_FONT_LABELS");
        g_fontLabels = !(labels && std::strcmp(labels, "0") == 0);
        const char *pc = std::getenv("MKSM_PC_OPTIONS");
        g_fePc = !(pc && std::strcmp(pc, "0") == 0);
        if (const char *tune = std::getenv("MKSM_LABEL_TUNE")) // scale,title scale,row y,title y (calibration)
            std::sscanf(tune, "%f,%f,%f,%f", &g_labelScale, &g_labelTitleScale, &g_labelNudgeY, &g_labelTitleNudgeY);
        const char *continueFlag = std::getenv("MKSM_CONTINUE");
        const bool wantContinue = !(continueFlag && std::strcmp(continueFlag, "0") == 0);
        if (!g_traceLabels && !g_fontLabels && !g_fePc && !wantContinue && !g_wide2d)
            return;
        g_labelText = runtime.guestMalloc(kLabelTextSlots * kLabelTextSlotSize, 16u);
        g_feStateWord = runtime.guestMalloc(16u, 16u);
        if (g_labelText == 0u || g_feStateWord == 0u)
            g_fontLabels = g_fePc = false;
        if (!installGuestHook(runtime, g_shapeDrawHook, hookedCall<shapeDrawBefore, shapeDrawAfter, &g_shapeDrawHook>))
            return;
        if (wantContinue && g_labelText != 0u && g_feStateWord != 0u)
            installContinue(runtime);
        if ((g_fePc || g_mmOn) && !installGuestHook(runtime, g_screenRenderHook,
                                                    hookedCall<screenRenderBefore, screenRenderAfter, &g_screenRenderHook>))
            g_fePc = g_mmOn = false;
        if (g_fePc && (!installGuestHook(runtime, g_optionsUpdateHook,
                                         hookedCall<optionsUpdateBefore, optionsUpdateAfter, &g_optionsUpdateHook>) ||
                       !installGuestHook(runtime, g_optionsOverlayHook, optionsOverlayWrapper)))
            g_fePc = false;
        if (g_traceLabels)
            std::fprintf(stderr, "[mksm-labels] tracing the front end's clip bitmaps\n");
        if (g_fontLabels)
            std::fprintf(stderr, "[mksm] menu labels drawn in the font (%zu pictures known)\n", std::size(kMenuLabels));
        if (g_fePc)
            std::fprintf(stderr, "[mksm] Options: a PC Settings row and page\n");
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
        // The window title: the port's name alone (patches/0023, 0079; the frame rate is in MKSM_FRAME_INFO's panel).
        ps2_frame_counter::titleName() = "WuShi Recomp";
        ps2_frame_counter::plainTitle() = true;
        // The window draws once per vertical blank of the game, with vertical sync (patches/0080): no game frame shown
        // twice or skipped against raylib's 60 Hz timer, no tearing; display.framerate raises the limit to 120 or the
        // monitor's refresh rate. MKSM_PACING=timer keeps the timer.
        mksm_live::applyFramerate(mksm_settings::value("display.framerate"));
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
        mksmInstallSettingsMenu(); // the PC settings menu over the picture (z_settings_menu.cpp)
        startWindowPlacement();
        startVolume();
        configureVideoMode(runtime);
        configureDebugMenu(runtime);
        replaceSbrk(runtime);
        installMovieSkip(runtime);
        installBootMessageSkip(runtime);
        installGameText(runtime);
        installSaveDeletion(runtime);
        installPcOptionRows(runtime);
        installFontLabels(runtime);
        installWide2d(runtime);
        installUnlockAll(runtime);
        installSpu2Trace(runtime);
        installSyncVTrace(runtime);
        installStall(runtime);
        installAdxRefillLockHook(runtime);
        installThreadTrace(runtime);
        installNodeLoopGuard(runtime);
        parseWatches();
        installCallTrace(runtime);
        startProfiler(runtime);
        startPadScript();
        startDisplayTrace(runtime);
        startRoomTrace(runtime);
        startThreadWatch(runtime);
        std::fprintf(stderr, "[mksm] overrides applied: MKSM (SLES-53524)\n");
    }
}

// The settings menu's live changes (settings_live.h); called on the window's thread.
namespace mksm_live
{
    bool applyAspect(const std::string &setting)
    {
        const float aspect = aspectOfSetting(setting.c_str());
        if (aspect < 0.0f || !g_displayRuntime)
            return false;
        g_displayRuntime->setDisplayAspect(aspect); // the aspect loop brings the 3D view in step
        return true;
    }

    void applyFilter(const std::string &setting) { ps2SetHostSmoothScaling(setting != "nearest"); }

    void applyDeinterlace(const std::string &setting)
    {
        if (g_displayRuntime)
            g_displayRuntime->gs().setFieldBlending(setting != "0");
    }

    // The window's frame-rate limit (patches/0080). 60: one window frame per vertical blank of the game, with
    // vertical sync. 120 or 240 (any number above 60): at most that many a second, with vertical sync up to the
    // monitor's refresh rate and without above it. monitor: every refresh of the monitor. The game runs at its own 60
    // frames a second in all of them. MKSM_PACING=timer keeps raylib's 60 Hz timer, without sync.
    void applyFramerate(const std::string &setting)
    {
        const char *pacing = std::getenv("MKSM_PACING");
        if (pacing && std::string(pacing) == "timer")
        {
            ps2HostFrameCap() = 60;
            ps2HostVsync() = false;
            ps2HostPaceToGame() = false;
            return;
        }
        const int cap = std::atoi(setting.c_str());
        const bool monitor = setting == "monitor", capped = cap > 60;
        ps2HostFrameCap() = capped ? cap : 0;
        ps2HostVsync() = true;
        ps2HostPaceToGame() = !capped && !monitor;
    }

    // the GPU backend changes its super-sampling rate and progressive scanout while running (patches/0077)
    void applyPicture()
    {
        if (!g_displayRuntime)
            return;
        const int samples = std::atoi(mksm_settings::value("display.supersampling").c_str());
        const bool highResolution = mksm_settings::value("display.resolution") == "2";
        g_displayRuntime->gs().setPictureSettings(static_cast<uint32_t>(std::max(samples, 1)), highResolution);
    }


    void holdGamePad(bool hold)
    {
        if (hold)
            ps2_stubs::setPadOverrideState(0xFFFFu, 0x80, 0x80, 0x80, 0x80);
        else
            releasePad();
    }
}

PS2_REGISTER_GAME_OVERRIDE("Mortal Kombat: Shaolin Monks (SLES-53524)", "SLES_535.24", 0x0011C038u, 0u, applyMksmOverrides)
