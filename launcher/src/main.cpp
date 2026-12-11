// The Wu Shi Recomp launcher (docs/QOL.md, section 7): a banner with the logo and Play, tabs under it for the
// settings (settings.ini, shared with the game: src/settings_ini.h), the saves, the mods, updates, Steam and the
// game files (the first-run install from the player's disc image).
#include "launcher_core.h"
#include "saves.h"
#include "steam_shortcuts.h"
#include "updates.h"
#include "win_dialogs.h"

#include "settings_ini.h"

#include "imgui.h"
#include "raylib.h"
#include "rlImGui.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <cstdio>
#include <string>
#include <system_error>
#include <vector>

namespace
{
    using launcher::Paths;
    using launcher::Settings;

    // the logo's colours (assets/LOGO.md)
    const ImVec4 kInk{0.082f, 0.082f, 0.090f, 1.0f};     // #151517
    const ImVec4 kPanel{0.115f, 0.112f, 0.125f, 1.0f};
    const ImVec4 kRed{0.573f, 0.114f, 0.114f, 1.0f};     // #921d1d
    const ImVec4 kRedHot{0.639f, 0.078f, 0.102f, 1.0f};  // #a3141a
    const ImVec4 kGold{0.839f, 0.635f, 0.263f, 1.0f};    // #d6a243
    const ImVec4 kText{0.925f, 0.902f, 0.855f, 1.0f};
    const ImVec4 kDim{0.62f, 0.60f, 0.57f, 1.0f};

    struct Fonts
    {
        ImFont *body = nullptr;
        ImFont *bold = nullptr;
        ImFont *title = nullptr; // Cinzel, the game's lettering
    } g_fonts;

    struct Choice
    {
        const char *value;
        const char *label;
    };

    struct App
    {
        Paths paths;
        Settings settings;
        launcher::Installer installer;
        Texture2D logo{};
        bool hasLogo = false;
        Texture2D backdrop{}; // a picture of the game from the HD pack in Packs (never shipped with the port)
        bool hasBackdrop = false;
        std::string status;      // the line at the foot of the window
        double statusTime = 0.0; // when it was set
        bool gameReady = false;
        std::string gameWhy;
        std::filesystem::path chosenImage;
        bool quit = false;
        std::vector<std::string> languages; // the disc's and the packs in Packs/lang
        std::string startPage;              // --page <name>: the tab opened first
    } g_app;

    void setStatus(const std::string &text)
    {
        g_app.status = text;
        g_app.statusTime = GetTime();
    }

    void refreshGame()
    {
        g_app.gameReady = launcher::gameInstalled(g_app.paths.game, &g_app.gameWhy);
    }

    void saveSettings()
    {
        if (g_app.settings.save())
            setStatus("Saved to " + g_app.settings.file().filename().string() + ".");
        else
            setStatus("The settings could not be written to " + g_app.settings.file().string() + ".");
    }

    std::filesystem::path findAsset(const std::string &name)
    {
        const std::filesystem::path candidates[] = {
            launcher::launcherFolder() / "assets" / name,
            g_app.paths.root / "assets" / name,
            g_app.paths.root / "Packs" / name,
        };
        std::error_code error;
        for (const std::filesystem::path &candidate : candidates)
            if (std::filesystem::is_regular_file(candidate, error))
                return candidate;
        return {};
    }

    // The port's logo, built into the launcher (assets/logo-1024.png)
    Image logoImage()
    {
        static const std::string png = launcher::resourceBytes(L"LOGO");
        if (!png.empty())
            return LoadImageFromMemory(".png", reinterpret_cast<const unsigned char *>(png.data()), static_cast<int>(png.size()));
        const std::filesystem::path file = findAsset("logo-1024.png");
        return file.empty() ? Image{} : LoadImage(file.string().c_str());
    }

    void loadFonts()
    {
        ImGuiIO &io = ImGui::GetIO();
        const float scale = GetWindowScaleDPI().y > 0.0f ? GetWindowScaleDPI().y : 1.0f;
        auto load = [&](const std::filesystem::path &file, float size) -> ImFont * {
            std::error_code error;
            if (file.empty() || !std::filesystem::is_regular_file(file, error))
                return nullptr;
            ImFontConfig config;
            config.OversampleH = 2;
            return io.Fonts->AddFontFromFileTTF(file.string().c_str(), size * scale, &config);
        };
        g_fonts.body = load("C:/Windows/Fonts/segoeui.ttf", 18.0f);
        g_fonts.bold = load("C:/Windows/Fonts/seguisb.ttf", 18.0f);
        static const std::string cinzel = launcher::resourceBytes(L"CINZEL"); // built into the launcher
        if (!cinzel.empty())
        {
            ImFontConfig config;
            config.FontDataOwnedByAtlas = false;
            g_fonts.title = io.Fonts->AddFontFromMemoryTTF(const_cast<char *>(cinzel.data()), static_cast<int>(cinzel.size()), 40.0f * scale, &config);
        }
        else
            g_fonts.title = load(findAsset("fonts/Cinzel.ttf"), 40.0f);
        if (!g_fonts.body)
            g_fonts.body = io.Fonts->AddFontDefault();
        if (!g_fonts.bold)
            g_fonts.bold = g_fonts.body;
        if (!g_fonts.title)
            g_fonts.title = g_fonts.bold;
        io.FontDefault = g_fonts.body;
    }

    void applyStyle()
    {
        ImGuiStyle &style = ImGui::GetStyle();
        ImGui::StyleColorsDark(&style);
        style.WindowRounding = 0.0f;
        style.FrameRounding = 4.0f;
        style.GrabRounding = 4.0f;
        style.TabRounding = 4.0f;
        style.PopupRounding = 4.0f;
        style.FramePadding = ImVec2(10.0f, 5.0f);
        style.ItemSpacing = ImVec2(10.0f, 7.0f);
        style.WindowPadding = ImVec2(0.0f, 0.0f);
        style.TabBarBorderSize = 2.0f;
        ImVec4 *c = style.Colors;
        c[ImGuiCol_Text] = kText;
        c[ImGuiCol_TextDisabled] = kDim;
        c[ImGuiCol_WindowBg] = kInk;
        c[ImGuiCol_ChildBg] = kPanel;
        c[ImGuiCol_PopupBg] = ImVec4(0.10f, 0.10f, 0.11f, 0.98f);
        c[ImGuiCol_Border] = ImVec4(0.25f, 0.22f, 0.20f, 1.0f);
        c[ImGuiCol_FrameBg] = ImVec4(0.17f, 0.16f, 0.18f, 1.0f);
        c[ImGuiCol_FrameBgHovered] = ImVec4(0.24f, 0.20f, 0.20f, 1.0f);
        c[ImGuiCol_FrameBgActive] = ImVec4(0.30f, 0.20f, 0.20f, 1.0f);
        c[ImGuiCol_Button] = ImVec4(0.20f, 0.18f, 0.19f, 1.0f);
        c[ImGuiCol_ButtonHovered] = ImVec4(0.36f, 0.16f, 0.16f, 1.0f);
        c[ImGuiCol_ButtonActive] = kRed;
        c[ImGuiCol_Header] = ImVec4(0.36f, 0.16f, 0.16f, 1.0f);
        c[ImGuiCol_HeaderHovered] = ImVec4(0.45f, 0.17f, 0.17f, 1.0f);
        c[ImGuiCol_HeaderActive] = kRed;
        c[ImGuiCol_Tab] = ImVec4(0.13f, 0.125f, 0.14f, 1.0f);
        c[ImGuiCol_TabHovered] = ImVec4(0.45f, 0.17f, 0.17f, 1.0f);
        c[ImGuiCol_TabSelected] = kRed;
        c[ImGuiCol_TabSelectedOverline] = kGold;
        c[ImGuiCol_TabDimmed] = c[ImGuiCol_Tab];
        c[ImGuiCol_TabDimmedSelected] = kRed;
        c[ImGuiCol_CheckMark] = kGold;
        c[ImGuiCol_SliderGrab] = kGold;
        c[ImGuiCol_SliderGrabActive] = ImVec4(0.95f, 0.75f, 0.35f, 1.0f);
        c[ImGuiCol_PlotHistogram] = kRed;
        c[ImGuiCol_Separator] = ImVec4(0.25f, 0.22f, 0.20f, 1.0f);
        c[ImGuiCol_NavCursor] = kGold;
    }

    // ---- rows -------------------------------------------------------------------------------------------------------

    constexpr float kLabelWidth = 210.0f;
    constexpr float kBoxWidth = 250.0f;

    // dim text that wraps at the page's right edge, from where the cursor is
    void dimWrapped(const char *text)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, kDim);
        ImGui::PushTextWrapPos(ImGui::GetContentRegionMax().x - 16.0f);
        ImGui::TextWrapped("%s", text);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }

    // A setting row: label, a list of choices, its help beside it. Saved at once.
    void choiceRow(const char *label, const char *key, const std::vector<Choice> &choices, const char *help, bool enabled = true)
    {
        Settings &settings = g_app.settings;
        const bool locked = settings.fromEnvironment(key);
        const std::string current = settings.get(key);
        const char *shown = current.c_str();
        for (const Choice &choice : choices)
            if (current == choice.value)
                shown = choice.label;
        ImGui::PushID(key);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::SameLine(kLabelWidth);
        ImGui::BeginDisabled(locked || !enabled);
        ImGui::SetNextItemWidth(kBoxWidth);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f, 7.0f));
        const bool open = ImGui::BeginCombo("##value", shown, ImGuiComboFlags_HeightLargest);
        ImGui::PopStyleVar();
        if (open)
        {
            for (const Choice &choice : choices)
            {
                const bool selected = current == choice.value;
                if (ImGui::Selectable(choice.label, selected, 0, ImVec2(0.0f, 30.0f)))
                {
                    settings.set(key, choice.value);
                    saveSettings();
                }
                if (selected)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
        if (locked)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("(set by %s)", mksm_settings::findSetting(key)->environment);
        }
        else if (help && *help)
        {
            ImGui::SameLine(0.0f, 16.0f);
            dimWrapped(help);
        }
        ImGui::PopID();
    }

    void onOffRow(const char *label, const char *key, const char *help, bool enabled = true)
    {
        choiceRow(label, key, {{"0", "Off"}, {"1", "On"}}, help, enabled);
    }

    void restoreDefaults(std::initializer_list<const char *> keys)
    {
        for (const char *key : keys)
            g_app.settings.set(key, mksm_settings::findSetting(key)->defaultValue);
        saveSettings();
    }

    bool restoreButton()
    {
        ImGui::Spacing();
        return ImGui::Button("Restore defaults");
    }

    void heading(const char *text)
    {
        ImGui::PushFont(g_fonts.bold, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, kGold);
        ImGui::TextUnformatted(text);
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }

    void note(const char *text) { dimWrapped(text); }

    // ---- pages ------------------------------------------------------------------------------------------------------

    void graphicsPage()
    {
        heading("Display");
        choiceRow("Aspect ratio", "display.aspect",
                  {{"4:3", "4:3 (original)"}, {"16:10", "16:10"}, {"16:9", "16:9"}, {"21:9", "21:9"}, {"window", "Fill the window"}},
                  "Work in progress: wider shapes widen the 3D view; the 2D screens (menus, HUD) keep their 4:3 shape for "
                  "now and will be adapted to wide monitors later.");
        onOffRow("Fullscreen", "display.fullscreen", "F11 switches in the game.");
        std::vector<Choice> monitors{{"0", "Let Windows choose"}};
        static std::vector<std::string> monitorValues, monitorLabels;
        monitorValues.clear();
        monitorLabels.clear();
        const int count = GetMonitorCount();
        for (int i = 0; i < count; ++i)
        {
            monitorValues.push_back(std::to_string(i + 1));
            monitorLabels.push_back(std::to_string(i + 1) + (i == 0 ? " (primary)" : "") + "  " + GetMonitorName(i));
        }
        for (size_t i = 0; i < monitorValues.size(); ++i)
            monitors.push_back({monitorValues[i].c_str(), monitorLabels[i].c_str()});
        choiceRow("Monitor", "display.monitor", monitors, nullptr);
        choiceRow("Frame rate limit", "display.framerate",
                  {{"60", "60"}, {"120", "120"}, {"240", "240"}, {"monitor", "Monitor's refresh rate"}},
                  "Game speed is locked at 60 fps; a higher limit only makes it smoother.");

        ImGui::Spacing();
        heading("Quality");
        choiceRow("Super-sampling", "display.supersampling",
                  {{"1", "Off"}, {"2", "2x"}, {"4", "4x"}, {"8", "8x"}, {"16", "16x"}},
                  "Smoother edges; GPU intensive.");
        const bool canProgressive = std::atoi(g_app.settings.get("display.supersampling").c_str()) >= 4;
        onOffRow("High resolution (progressive)", "display.progressive",
                 canProgressive ? "Twice the resolution, without the interlaced weave."
                                : "Twice the resolution: needs super-sampling 4x or more.",
                 canProgressive);
        choiceRow("Scaling filter", "display.filter", {{"bilinear", "Bilinear (smooth)"}, {"nearest", "Nearest (sharp pixels)"}}, nullptr);
        onOffRow("Weave the fields", "display.deinterlace", "Off shows the interlaced fields one by one, as a CRT would.");
        if (restoreButton())
            restoreDefaults({"display.aspect", "display.fullscreen", "display.monitor", "display.framerate", "display.supersampling",
                             "display.progressive", "display.filter", "display.deinterlace"});
    }

    std::filesystem::path backupFolder();
    std::filesystem::path mc0Folder();

    // The game's own sound settings (its Options > Audio page), read from and written into its save file: the game
    // and the launcher share them. The first write of a session backs the save up first.
    struct SoundView
    {
        saves::Sound sound, onDisk;
        bool have = false;
        bool backedUp = false;
        double readAt = -100.0;
    } g_sound;

    void writeSound()
    {
        std::string error;
        const std::filesystem::path file = saves::saveFilePath(mc0Folder());
        if (saves::writeSound(file, g_sound.sound, g_sound.backedUp ? std::filesystem::path() : backupFolder(), error))
        {
            g_sound.backedUp = true;
            g_sound.onDisk = g_sound.sound;
            setStatus("Saved into the game's save file; the game uses it from its next start.");
        }
        else
            setStatus("The sound settings were not saved: " + error + ".");
    }

    void soundPage()
    {
        // read again every 2 s (the game may have changed them), unless a slider is held
        if (GetTime() - g_sound.readAt > 2.0 && !ImGui::IsAnyItemActive())
        {
            g_sound.readAt = GetTime();
            saves::Sound sound;
            g_sound.have = saves::readSound(saves::saveFilePath(mc0Folder()), sound);
            if (g_sound.have && !(sound == g_sound.onDisk))
                g_sound.sound = g_sound.onDisk = sound;
        }
        heading("Sound");
        if (!g_sound.have)
        {
            note("The game keeps its sound settings in its save file, which it writes on its first start. Start the game "
                 "once; its settings then show here.");
            return;
        }
        auto volumeRow = [](const char *label, float &value) {
            ImGui::PushID(label);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(label);
            ImGui::SameLine(kLabelWidth);
            int percent = static_cast<int>(std::lround(value * 100.0f));
            ImGui::SetNextItemWidth(kBoxWidth);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f, 7.0f));
            if (ImGui::SliderInt("##volume", &percent, 0, 100, "%d %%"))
                value = static_cast<float>(percent) / 100.0f;
            ImGui::PopStyleVar();
            if (ImGui::IsItemDeactivatedAfterEdit())
                writeSound();
            ImGui::PopID();
        };
        volumeRow("Music", g_sound.sound.music);
        volumeRow("Sound effects", g_sound.sound.effects);
        volumeRow("Speech", g_sound.sound.speech);

        static const char *kOutputs[] = {"Mono", "Stereo", "Surround", "Digital"};
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Output");
        ImGui::SameLine(kLabelWidth);
        ImGui::SetNextItemWidth(kBoxWidth);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f, 7.0f));
        const bool open = ImGui::BeginCombo("##output", kOutputs[std::min<int>(g_sound.sound.output, 3)], ImGuiComboFlags_HeightLargest);
        ImGui::PopStyleVar();
        if (open)
        {
            for (uint8_t i = 0; i < 4; ++i)
                if (ImGui::Selectable(kOutputs[i], g_sound.sound.output == i, 0, ImVec2(0.0f, 30.0f)) && g_sound.sound.output != i)
                {
                    g_sound.sound.output = i;
                    writeSound();
                }
            ImGui::EndCombo();
        }
        ImGui::SameLine(0.0f, 16.0f);
        dimWrapped("Stereo suits speakers and headphones.");
        ImGui::Spacing();
        note("These are the game's own settings, the same as its Options > Audio page: changed here, they go into the "
             "game's save file and apply from its next start; changed in the game, they show here.");
        if (restoreButton())
        {
            g_sound.sound = saves::Sound{};
            writeSound();
        }
    }

    void gamePage()
    {
        heading("Language");
        std::vector<Choice> languages;
        static const char *kDisc[][2] = {{"en", "English"}, {"fr", "Français"}, {"it", "Italiano"}, {"de", "Deutsch"}, {"es", "Español"}};
        for (const auto &language : kDisc)
            languages.push_back({language[0], language[1]});
        for (const std::string &pack : g_app.languages)
            languages.push_back({pack.c_str(), pack.c_str()});
        choiceRow("Language", "game.language", languages,
                  "The words of the game, from the disc's five languages or a translation in Packs\\lang. The game "
                  "itself stays English: its splash screens, menu pictures and voices.");
        ImGui::Spacing();
        heading("Classic mode");
        onOffRow("Classic mode", "game.classic",
                 "The game as it was made: without the port's changes to its menus and text (Continue and Quit Game, the PC "
                 "settings in the menus, the PC wording, deleting saved games).");
        ImGui::Spacing();
        heading("Launcher");
        onOffRow("Close when the game starts", "launcher.close_on_play", nullptr);
        if (restoreButton())
            restoreDefaults({"game.language", "game.classic", "launcher.close_on_play"});
    }

    std::filesystem::path gamesFolder() { return g_app.paths.root / "games"; }

    // the disc images placed in the games folder
    std::vector<std::filesystem::path> discImages()
    {
        std::vector<std::filesystem::path> images;
        std::error_code error;
        for (const auto &entry : std::filesystem::directory_iterator(gamesFolder(), error))
        {
            std::string extension = entry.path().extension().string();
            std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (entry.is_regular_file(error) && extension == ".iso")
                images.push_back(entry.path());
        }
        std::sort(images.begin(), images.end());
        return images;
    }

    void startInstall(const std::filesystem::path &image)
    {
        std::string error;
        g_app.chosenImage = image;
        if (g_app.installer.start(image, g_app.paths.game, error))
            setStatus("Installing...");
        else
            setStatus(error);
    }

    void gameFilesPage()
    {
        heading("Game files");
        if (g_app.gameReady)
            ImGui::TextColored(ImVec4(0.55f, 0.80f, 0.45f, 1.0f), "Installed: the PAL disc (SLES-53524).");
        else
            ImGui::TextColored(kGold, "%s", g_app.gameWhy.c_str());
        note("Put your own disc image (an ISO of the PAL disc, SLES-53524) in the games folder; the launcher finds it "
             "and copies the game's files from it. Nothing of the game comes with the port. Your saved games are kept.");
        ImGui::Spacing();
        if (ImGui::Button("Open the games folder"))
        {
            std::error_code error;
            std::filesystem::create_directories(gamesFolder(), error);
            launcher::openWithShell(gamesFolder().wstring());
        }

        launcher::Installer &installer = g_app.installer;
        if (installer.state() == launcher::Installer::State::Running)
        {
            ImGui::Spacing();
            const float fraction = static_cast<float>(installer.fraction());
            char overlay[64];
            std::snprintf(overlay, sizeof(overlay), "%.0f %%", fraction * 100.0f);
            ImGui::ProgressBar(fraction, ImVec2(ImGui::GetContentRegionAvail().x - 130.0f, 0.0f), overlay);
            ImGui::SameLine();
            if (ImGui::Button("Cancel"))
                installer.cancel();
            note(installer.message().c_str());
            return;
        }
        ImGui::Spacing();
        const std::vector<std::filesystem::path> images = discImages();
        if (images.empty())
            ImGui::TextUnformatted("No disc image in the games folder yet.");
        for (const std::filesystem::path &image : images)
        {
            ImGui::PushID(image.string().c_str());
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(image.filename().string().c_str());
            ImGui::SameLine();
            if (ImGui::SmallButton(g_app.gameReady ? "Install again" : "Install") &&
                (!g_app.gameReady || launcher::askYesNo("Install again", "Copy the game files again from this disc image? Your saved games are kept.")))
                startInstall(image);
            ImGui::PopID();
        }
        const launcher::Installer::State state = installer.state();
        if (state == launcher::Installer::State::Done || state == launcher::Installer::State::Failed)
            ImGui::TextUnformatted(installer.message().c_str());
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        if (ImGui::Button("Open the logs folder"))
        {
            std::error_code error;
            std::filesystem::create_directories(g_app.paths.root / "logs", error);
            launcher::openWithShell((g_app.paths.root / "logs").wstring());
        }
    }

    struct SavesView
    {
        saves::SaveFile save;
        std::map<uint32_t, std::string> rooms;
        std::vector<saves::BackupInfo> backups;
        double readAt = -100.0;
        std::vector<saves::CardFolder> cardFolders; // the chosen card's saves of this game
        std::filesystem::path card;
    } g_saves;

    std::filesystem::path backupFolder() { return g_app.paths.root / "saves" / "backups"; }
    std::filesystem::path mc0Folder() { return g_app.paths.game / "mc0"; }

    void readSaves(bool now = false)
    {
        if (!now && GetTime() - g_saves.readAt < 2.0)
            return;
        g_saves.readAt = GetTime();
        g_saves.save = saves::read(saves::saveFilePath(mc0Folder()));
        g_saves.backups = saves::listBackups(backupFolder());
        if (g_saves.rooms.empty())
            g_saves.rooms = saves::roomNames(g_app.paths.game / launcher::kGameElf);
    }

    void savesPage()
    {
        readSaves();
        const std::filesystem::path file = saves::saveFilePath(mc0Folder());
        heading("Saved games");
        ImGui::SameLine(0.0f, 16.0f);
        ImGui::TextDisabled("Close the game before changing them here.");
        const saves::SaveFile &save = g_saves.save;
        if (!save.exists)
            ImGui::TextUnformatted("No save data yet: the game makes it the first time it saves.");
        else if (!save.sizeOk)
            ImGui::TextColored(kGold, "The save file is not of the right size: the game will call it damaged. Restore a backup below.");
        else
        {
            if (!save.crcOk)
                ImGui::TextColored(kGold, "The save file's check sum is wrong: the game will call it damaged. Restore a backup below.");
            ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(6.0f, 2.0f));
            if (ImGui::BeginTable("slots", 7, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
            {
                ImGui::TableSetupColumn("Slot", ImGuiTableColumnFlags_WidthFixed, 44.0f);
                ImGui::TableSetupColumn("Character");
                ImGui::TableSetupColumn("Where");
                ImGui::TableSetupColumn("Progress", ImGuiTableColumnFlags_WidthFixed, 80.0f);
                ImGui::TableSetupColumn("Players", ImGuiTableColumnFlags_WidthFixed, 80.0f);
                ImGui::TableSetupColumn("Experience", ImGuiTableColumnFlags_WidthFixed, 100.0f);
                ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 80.0f);
                ImGui::TableHeadersRow();
                for (uint32_t i = 0; i < saves::kSlotCount; ++i)
                {
                    const saves::Slot &slot = save.slots[i];
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::Text("%u", i + 1);
                    if (!slot.used)
                    {
                        ImGui::TableNextColumn();
                        ImGui::TextDisabled("empty");
                        continue;
                    }
                    ImGui::TableNextColumn();
                    const std::string name = saves::characterName(slot.player);
                    ImGui::TextUnformatted(name.empty() ? "-" : name.c_str());
                    ImGui::TableNextColumn();
                    auto room = g_saves.rooms.find(slot.map);
                    ImGui::TextUnformatted(room != g_saves.rooms.end() ? room->second.c_str() : "-");
                    ImGui::TableNextColumn();
                    ImGui::Text("%u %%", slot.progress);
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(slot.coop ? "Ko-op" : "One");
                    ImGui::TableNextColumn();
                    ImGui::Text("%u", slot.experience);
                    ImGui::TableNextColumn();
                    ImGui::PushID(static_cast<int>(i));
                    if (ImGui::SmallButton("Delete") &&
                        launcher::askYesNo("Delete saved game", "Delete saved game " + std::to_string(i + 1) +
                                                                    "? A backup of the save file is made first."))
                    {
                        std::string error;
                        if (saves::deleteSlot(file, static_cast<int>(i + 1), backupFolder(), error))
                            setStatus("Saved game " + std::to_string(i + 1) + " deleted (a backup is in saves\\backups).");
                        else
                            setStatus("Not deleted: " + error + ".");
                        readSaves(true);
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::PopStyleVar();
        }
        ImGui::Spacing();
        ImGui::BeginDisabled(!save.exists);
        if (ImGui::Button("Back up now"))
        {
            std::string error;
            const std::filesystem::path copy = saves::backup(file, backupFolder(), error);
            setStatus(copy.empty() ? "No backup: " + error + "." : "Backed up as " + copy.filename().string() + ".");
            readSaves(true);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Open the save folder"))
            launcher::openWithShell(mc0Folder().wstring());
        ImGui::SameLine();
        if (ImGui::Button("Open the backups folder"))
        {
            std::error_code error;
            std::filesystem::create_directories(backupFolder(), error);
            launcher::openWithShell(backupFolder().wstring());
        }

        // the backups on the left, the import from PCSX2 on the right
        ImGui::Spacing();
        const float half = (ImGui::GetContentRegionAvail().x - 24.0f) * 0.5f;
        ImGui::BeginGroup();
        ImGui::PushItemWidth(half);
        heading("Backups");
        if (g_saves.backups.empty())
        {
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + half);
            ImGui::TextDisabled("None yet. Every change made here backs the save file up first, into saves\\backups.");
            ImGui::PopTextWrapPos();
        }
        else
        {
            static std::string chosen;
            const saves::BackupInfo *picked = &g_saves.backups.front();
            for (const saves::BackupInfo &backup : g_saves.backups)
                if (backup.name == chosen)
                    picked = &backup;
            ImGui::SetNextItemWidth(half - 100.0f);
            if (ImGui::BeginCombo("##backup", picked->name.c_str(), ImGuiComboFlags_HeightLarge))
            {
                for (const saves::BackupInfo &backup : g_saves.backups)
                    if (ImGui::Selectable(backup.name.c_str(), &backup == picked, 0, ImVec2(0.0f, 26.0f)))
                        chosen = backup.name;
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            if (ImGui::Button("Restore", ImVec2(90.0f, 0.0f)) &&
                launcher::askYesNo("Restore a backup", "Put " + picked->name + " back as the save file? The current one is backed up first."))
            {
                std::string error;
                setStatus(saves::restore(picked->file, file, backupFolder(), error) ? "Restored " + picked->name + "."
                                                                                     : "Not restored: " + error + ".");
                readSaves(true);
            }
            ImGui::TextDisabled("%zu backups, the newest first.", g_saves.backups.size());
        }
        ImGui::PopItemWidth();
        ImGui::EndGroup();

        ImGui::SameLine(0.0f, 24.0f);
        ImGui::BeginGroup();
        heading("Import from PCSX2");
        ImGui::PushStyleColor(ImGuiCol_Text, kDim);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + half);
        ImGui::TextWrapped("This game's save from a PCSX2 memory card (.ps2), PAL or US: it replaces the save data here "
                           "(backed up first).");
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        if (ImGui::Button("Choose a memory card..."))
        {
            const std::filesystem::path card = launcher::chooseMemoryCard();
            if (!card.empty())
            {
                std::vector<saves::CardFolder> folders;
                std::string error;
                g_saves.cardFolders.clear();
                g_saves.card = card;
                if (!saves::readCard(card, folders, error))
                    setStatus("The card cannot be read: " + error + ".");
                else
                {
                    for (saves::CardFolder &folder : folders)
                        if (folder.name == saves::kSaveName || folder.name == saves::kUsSaveName)
                            g_saves.cardFolders.push_back(std::move(folder));
                    if (g_saves.cardFolders.empty())
                        setStatus("This card holds no save of the game.");
                }
            }
        }
        for (const saves::CardFolder &folder : g_saves.cardFolders)
        {
            ImGui::PushID(folder.name.c_str());
            ImGui::AlignTextToFramePadding();
            ImGui::Text("%s  (%s release, on %s)", folder.name.c_str(), folder.name == saves::kSaveName ? "PAL" : "US",
                        g_saves.card.filename().string().c_str());
            ImGui::SameLine();
            if (ImGui::SmallButton("Import") &&
                launcher::askYesNo("Import a save", "Replace the save data here with " + folder.name + " from the card? The current save is backed up first."))
            {
                std::string error;
                setStatus(saves::importFolder(folder, mc0Folder(), backupFolder(), error) ? "Imported " + folder.name + "."
                                                                                          : "Not imported: " + error + ".");
                g_saves.cardFolders.clear();
                readSaves(true);
                ImGui::PopID();
                break;
            }
            ImGui::PopID();
        }
        ImGui::EndGroup();
    }

    std::filesystem::path packsFolder() { return g_app.paths.root / "Packs"; }

    // A file's extension in lower case
    std::string extensionOf(const std::filesystem::path &file)
    {
        std::string extension = file.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return extension;
    }

    // Installs a mod into Packs: a text pack (.txt) into Packs\lang, MKSMHook (.elf) into Packs, a zip unpacked
    // (Windows' own tar) with its textures (.png, .dds) into Packs\replacements, its text packs and .elf files as above.
    bool installMod(const std::filesystem::path &file, std::string &message)
    {
        std::error_code error;
        const std::filesystem::path packs = packsFolder();
        const std::string extension = extensionOf(file);
        auto place = [&](const std::filesystem::path &from, const std::filesystem::path &folder, bool move) {
            std::filesystem::create_directories(folder, error);
            const std::filesystem::path to = folder / from.filename();
            if (move)
                std::filesystem::rename(from, to, error);
            else
                std::filesystem::copy_file(from, to, std::filesystem::copy_options::overwrite_existing, error);
            return !error;
        };
        if (extension == ".txt" || extension == ".elf")
        {
            const bool ok = place(file, extension == ".txt" ? packs / "lang" : packs, false);
            message = ok ? "Installed " + file.filename().string() + "." : "Not installed: " + file.filename().string() + " could not be copied.";
            return ok;
        }
        if (extension != ".zip")
        {
            message = "Not installed: the launcher takes a .zip, a text pack (.txt) or MKSMHook (.elf).";
            return false;
        }
        const std::filesystem::path staging = packs / ".incoming";
        std::filesystem::remove_all(staging, error);
        std::filesystem::create_directories(staging, error);
        const char *system = std::getenv("SystemRoot");
        const std::filesystem::path tar = std::filesystem::path(system ? system : "C:\\Windows") / "System32" / "tar.exe";
        if (launcher::runProgram(tar, L"-xf \"" + file.wstring() + L"\" -C \"" + staging.wstring() + L"\"") != 0)
        {
            std::filesystem::remove_all(staging, error);
            message = "Not installed: the zip could not be unpacked.";
            return false;
        }
        int textures = 0, others = 0;
        for (auto it = std::filesystem::recursive_directory_iterator(staging, error); it != std::filesystem::recursive_directory_iterator(); it.increment(error))
        {
            if (error || !it->is_regular_file(error))
                continue;
            const std::string kind = extensionOf(it->path());
            if (kind == ".png" || kind == ".dds")
                textures += place(it->path(), packs / "replacements", true);
            else if (kind == ".txt" && it->path().filename().string().find("README") == std::string::npos)
                others += place(it->path(), packs / "lang", true);
            else if (kind == ".elf")
                others += place(it->path(), packs, true);
        }
        std::filesystem::remove_all(staging, error);
        if (textures + others == 0)
        {
            message = "Not installed: the zip holds no textures, text packs or MKSMHook.";
            return false;
        }
        message = "Installed " + file.filename().string() + ": " + std::to_string(textures) + " textures, " + std::to_string(others) + " other files.";
        return true;
    }

    void findLanguages();
    std::string megabytes(uint64_t bytes);

    // The HD texture pack's download (docs/QOL.md): the newest release of updates::kHdPackRepository, every
    // HDTextures*.zip in it (HDTextures.p1.zip, .p2.zip) downloaded into Packs\.download, checked against GitHub's digest, unpacked by installMod
    // and deleted, one at a time.
    struct HdDownload
    {
        enum class State { Idle, Working, Done, Failed };
        std::thread thread;
        std::atomic<State> state{State::Idle};
        std::atomic<uint64_t> done{0}, total{0};
        std::atomic<bool> cancel{false};
        mutable std::mutex mutex;
        std::string step;

        ~HdDownload()
        {
            cancel = true;
            if (thread.joinable())
                thread.join();
        }
        std::string stepText() const
        {
            std::lock_guard<std::mutex> lock(mutex);
            return step;
        }
        void setStep(const std::string &text)
        {
            std::lock_guard<std::mutex> lock(mutex);
            step = text;
        }
        void start()
        {
            if (state == State::Working)
                return;
            if (thread.joinable())
                thread.join();
            cancel = false;
            done = total = 0;
            state = State::Working;
            thread = std::thread([this]() { run(); });
        }
        void fail(const std::string &why)
        {
            setStep(why);
            state = State::Failed;
        }
        void run()
        {
            setStep("Looking for the pack's release...");
            std::string body;
            const int status = updates::get(std::string("https://api.github.com/repos/") + updates::kHdPackRepository + "/releases/latest", body);
            if (status == 404)
                return fail("The HD pack's release is not published yet.");
            if (status != 200)
                return fail(status ? "GitHub answered " + std::to_string(status) + "." : std::string("No connection to GitHub."));
            std::vector<updates::Asset> zips;
            for (const updates::Asset &asset : updates::parseAssets(body))
            {
                std::string name = asset.name;
                std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (name.rfind("hdtextures", 0) == 0 && name.size() > 4 && name.compare(name.size() - 4, 4, ".zip") == 0 &&
                    name.find_first_of("/\\:") == std::string::npos)
                {
                    zips.push_back(asset);
                    total += asset.size;
                }
            }
            if (zips.empty())
                return fail("The HD pack's release holds no HDTextures*.zip.");
            std::sort(zips.begin(), zips.end(), [](const updates::Asset &a, const updates::Asset &b) { return a.name < b.name; });

            std::error_code error;
            const std::filesystem::path folder = packsFolder() / ".download";
            std::filesystem::create_directories(folder, error);
            const uint64_t largest = std::max_element(zips.begin(), zips.end(), [](const updates::Asset &a, const updates::Asset &b) {
                                         return a.size < b.size; })->size;
            const std::filesystem::space_info space = std::filesystem::space(folder, error);
            const uint64_t needed = total + largest + (512ull << 20); // the pack, plus one zip while it is unpacked
            if (!error && space.available < needed)
                return fail("Not enough free space: the pack needs about " + megabytes(needed) + ", the drive has " + megabytes(space.available) + ".");

            int installed = 0;
            for (size_t i = 0; i < zips.size(); ++i)
            {
                const updates::Asset &zip = zips[i];
                const std::string part = "(" + std::to_string(i + 1) + " of " + std::to_string(zips.size()) + ")";
                const std::filesystem::path file = folder / zip.name;
                setStep("Downloading " + zip.name + " " + part + "...");
                std::string why;
                if (!updates::download(zip.url, file, &done, why, &cancel))
                {
                    std::filesystem::remove_all(folder, error);
                    return fail(cancel ? std::string("The download was cancelled.") : zip.name + ": " + why + ".");
                }
                if (!zip.sha256.empty())
                {
                    setStep("Checking " + zip.name + " " + part + "...");
                    if (updates::sha256File(file) != zip.sha256)
                    {
                        std::filesystem::remove_all(folder, error);
                        return fail(zip.name + " arrived damaged (its check sum differs); try again.");
                    }
                }
                setStep("Unpacking " + zip.name + " " + part + "...");
                std::string message;
                const bool ok = installMod(file, message);
                std::filesystem::remove(file, error);
                if (!ok)
                {
                    std::filesystem::remove_all(folder, error);
                    return fail(message);
                }
                ++installed;
            }
            std::filesystem::remove_all(folder, error);
            setStep("The HD pack is installed (" + std::to_string(installed) + " parts).");
            state = State::Done;
        }
    };
    HdDownload g_hd;

    void modsPage()
    {
        heading("Mods");
        note("Mods go in the Packs folder: texture packs in Packs\\replacements, translations in Packs\\lang, MKSMHook in "
             "Packs. Install one from a file here (a .zip is unpacked into the right folders), or put its files there yourself.");
        ImGui::BeginDisabled(g_hd.state == HdDownload::State::Working); // both unpack through Packs\.incoming
        if (ImGui::Button("Install a mod..."))
        {
            const std::filesystem::path file = launcher::chooseModFile();
            if (!file.empty())
            {
                std::string message;
                installMod(file, message);
                setStatus(message);
                g_app.languages.clear();
                findLanguages();
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Open the mods folder"))
        {
            std::error_code error;
            std::filesystem::create_directories(packsFolder(), error);
            launcher::openWithShell(packsFolder().wstring());
        }

        ImGui::Spacing();
        heading("HD textures");
        std::error_code error;
        const std::filesystem::path replacements = packsFolder() / "replacements";
        if (std::filesystem::is_directory(replacements, error) && !std::filesystem::is_empty(replacements, error))
            ImGui::TextUnformatted("A texture pack is installed (Packs\\replacements).");
        else
            ImGui::TextUnformatted("No texture pack installed.");
        note("The HD texture pack is by TheSampaio (gbatemp.net/members/thesampaio.671890). It downloads from the port's copy "
             "on GitHub (about 2.5 GB, and as much again while it unpacks) into Packs\\replacements. The game's support for "
             "it (the Classic / HD choice) is being built.");
        if (g_hd.state == HdDownload::State::Working)
        {
            ImGui::TextUnformatted(g_hd.stepText().c_str());
            const uint64_t total = g_hd.total, done = g_hd.done;
            const std::string label = megabytes(done) + " of " + megabytes(total);
            ImGui::ProgressBar(total ? static_cast<float>(static_cast<double>(done) / static_cast<double>(total)) : 0.0f,
                               ImVec2(-1.0f, 0.0f), label.c_str());
            if (ImGui::Button("Cancel"))
                g_hd.cancel = true;
        }
        else
        {
            if (ImGui::Button("Download the HD pack"))
                g_hd.start();
            if (g_hd.state != HdDownload::State::Idle)
                note(g_hd.stepText().c_str());
        }

        ImGui::Spacing();
        heading("MKSMHook");
        if (std::filesystem::is_regular_file(packsFolder() / "MKSMHook.elf", error))
            ImGui::TextUnformatted("MKSMHook is in Packs.");
        else
            ImGui::TextUnformatted("MKSMHook is not in Packs.");
        note("ermaccer's MKSMHook (free camera, game modes, enemy spawner) for the recompiled game: planned.");
    }

    updates::Updater g_updater;

    std::string megabytes(uint64_t bytes)
    {
        char text[32];
        std::snprintf(text, sizeof(text), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
        return text;
    }

    void updatesPage()
    {
        heading("Updates");
        ImGui::Text("This launcher: version %s", launcher::kVersion);
        const updates::Updater::State state = g_updater.state();
        using State = updates::Updater::State;
        const bool busy = state == State::Checking || state == State::Downloading;
        ImGui::BeginDisabled(busy);
        if (ImGui::Button("Check for updates"))
            g_updater.check(g_app.paths.root);
        ImGui::EndDisabled();
        ImGui::Spacing();
        switch (state)
        {
        case State::Idle: break;
        case State::Checking: ImGui::TextUnformatted("Checking..."); break;
        case State::NoRelease: ImGui::TextUnformatted("No release has been published yet."); break;
        case State::Failed: ImGui::TextColored(kGold, "The update stopped: %s.", g_updater.error().c_str()); break;
        case State::UpToDate: ImGui::Text("Up to date (%s).", g_updater.release().tag.c_str()); break;
        case State::Available:
        {
            const updates::Release release = g_updater.release();
            const size_t files = g_updater.pending().size();
            ImGui::TextColored(kGold, "%s is available: %zu file%s to download, %s.", release.tag.c_str(), files, files == 1 ? "" : "s",
                               megabytes(g_updater.pendingBytes()).c_str());
            if (ImGui::Button("Update"))
                g_updater.install(g_app.paths.root);
            if (!release.notes.empty())
            {
                ImGui::Spacing();
                note(release.notes.c_str());
            }
            break;
        }
        case State::Downloading:
        {
            const float fraction = static_cast<float>(g_updater.fraction());
            char overlay[64];
            std::snprintf(overlay, sizeof(overlay), "%.0f %%", fraction * 100.0f);
            ImGui::ProgressBar(fraction, ImVec2(ImGui::GetContentRegionAvail().x - 20.0f, 0.0f), overlay);
            break;
        }
        case State::Installed:
            ImGui::TextUnformatted("The update is installed.");
            if (g_updater.restartNeeded() && ImGui::Button("Restart the launcher"))
            {
                launcher::startProgram(launcher::launcherFolder() / "WuShiLauncher.exe", L"");
                g_app.quit = true;
            }
            break;
        }
        ImGui::Spacing();
        note("Only the files that changed are downloaded, from the port's releases on GitHub. Nothing about you or your "
             "computer is sent.");
    }

    // ---- Steam -------------------------------------------------------------------------------------------------------

    struct SteamView
    {
        bool read = false;
        std::filesystem::path folder;
        std::vector<steam::User> users;
        int user = 0;
        bool running = false;
        double runningAt = -100.0;
    } g_steam;

    constexpr const char *kSteamName = "WuShi Recomp";

    // Draws a picture over a target rectangle, cropped to fill it (cover)
    void drawCover(Image &target, const Image &source, Rectangle area)
    {
        const float scale = std::max(area.width / source.width, area.height / source.height);
        const float w = area.width / scale, h = area.height / scale;
        const Rectangle crop{(source.width - w) * 0.5f, (source.height - h) * 0.55f, w, h};
        ImageDraw(&target, source, crop, area, WHITE);
    }

    std::filesystem::path packBackdrop()
    {
        std::error_code error;
        const std::filesystem::path pack = g_app.paths.root / "Packs" / "replacements";
        if (std::filesystem::is_directory(pack, error))
            for (const auto &entry : std::filesystem::directory_iterator(pack, error))
                if (entry.path().filename().string().rfind("4c912549c69df556-", 0) == 0 && entry.path().extension() == ".png")
                    return entry.path();
        return {};
    }

    // The artwork Steam shows for the shortcut, made here from the port's logo, its lettering and (when the HD pack is
    // in Packs) the game's misty temples; written into config\grid named after the shortcut's id.
    bool writeSteamArtwork(const std::filesystem::path &grid, uint32_t id, std::string &error)
    {
        std::error_code code;
        std::filesystem::create_directories(grid, code);
        Image logo = logoImage();
        if (!logo.data)
        {
            error = "the logo could not be read";
            return false;
        }
        ImageFormat(&logo, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
        Image backdrop{};
        if (const std::filesystem::path picture = packBackdrop(); !picture.empty())
            backdrop = LoadImage(picture.string().c_str());
        if (backdrop.data)
            ImageFormat(&backdrop, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
        const std::string cinzel = launcher::resourceBytes(L"CINZEL");
        Font font = cinzel.empty() ? GetFontDefault()
                                   : LoadFontFromMemory(".ttf", reinterpret_cast<const unsigned char *>(cinzel.data()), static_cast<int>(cinzel.size()), 160, nullptr, 0);

        auto background = [&](int w, int h) {
            Image image = GenImageGradientLinear(w, h, 0, Color{58, 14, 14, 255}, Color{21, 21, 23, 255});
            if (backdrop.data)
            {
                drawCover(image, backdrop, Rectangle{0, 0, static_cast<float>(w), static_cast<float>(h)});
                ImageColorBrightness(&image, -45);
                ImageColorTint(&image, Color{255, 225, 215, 255});
            }
            return image;
        };
        auto title = [&](Image &image, float x, float y, float size) {
            ImageDrawTextEx(&image, font, "WUSHI RECOMP", Vector2{x + 3, y + 3}, size, size * 0.05f, Color{0, 0, 0, 200});
            ImageDrawTextEx(&image, font, "WUSHI RECOMP", Vector2{x, y}, size, size * 0.05f, Color{236, 230, 218, 255});
        };
        auto centredTitle = [&](Image &image, float y, float size) {
            const Vector2 measure = MeasureTextEx(font, "WUSHI RECOMP", size, size * 0.05f);
            title(image, (image.width - measure.x) * 0.5f, y, size);
        };
        const Rectangle logoSource{0, 0, static_cast<float>(logo.width), static_cast<float>(logo.height)};
        bool ok = true;
        auto save = [&](Image &image, const std::string &name) {
            ok &= ExportImage(image, (grid / name).string().c_str());
            UnloadImage(image);
        };
        const std::string base = std::to_string(id);

        Image portrait = background(600, 900); // the library's capsule
        ImageDraw(&portrait, logo, logoSource, Rectangle{80, 150, 440, 440}, WHITE);
        centredTitle(portrait, 640, 56);
        save(portrait, base + "p.png");

        Image wide = background(920, 430); // the wide capsule
        ImageDraw(&wide, logo, logoSource, Rectangle{40, 45, 340, 340}, WHITE);
        title(wide, 400, 180, 54);
        save(wide, base + ".png");

        Image hero = background(1920, 620); // behind the game's page; Steam lays the logo over it
        save(hero, base + "_hero.png");

        Image mark = GenImageColor(1200, 400, BLANK); // the logo over the hero
        ImageDraw(&mark, logo, logoSource, Rectangle{0, 0, 400, 400}, WHITE);
        title(mark, 430, 140, 88);
        save(mark, base + "_logo.png");

        if (!cinzel.empty())
            UnloadFont(font);
        UnloadImage(logo);
        if (backdrop.data)
            UnloadImage(backdrop);
        if (!ok)
            error = "the pictures could not be written to " + grid.string();
        return ok;
    }

    void steamPage()
    {
        heading("Steam");
        if (!g_steam.read)
        {
            g_steam.read = true;
            g_steam.folder = steam::steamFolder();
            g_steam.users = steam::users(g_steam.folder); // the account signed in last first
        }
        if (GetTime() - g_steam.runningAt > 2.0)
        {
            g_steam.running = steam::steamRunning();
            g_steam.runningAt = GetTime();
        }
        note("Adds the game to your Steam library with its name, icon, banner and logo. Steam starts it through this "
             "launcher, so the overlay, the controller settings and Big Picture work as with any game.");
        ImGui::Spacing();
        if (g_steam.folder.empty() || g_steam.users.empty())
        {
            ImGui::TextUnformatted(g_steam.folder.empty() ? "Steam is not installed." : "Sign in to Steam once first.");
            return;
        }
        const std::filesystem::path config = g_steam.folder / "userdata" / g_steam.users.front().id / "config";
        const std::filesystem::path shortcuts = config / "shortcuts.vdf";
        steam::Node root;
        const bool readable = steam::readFile(shortcuts, root);
        const bool added = readable && steam::has(root, kSteamName);
        if (!readable)
            ImGui::TextColored(kGold, "Steam's list of shortcuts is damaged; the launcher leaves it alone.");
        else if (added)
            ImGui::TextUnformatted("The game is in your Steam library.");
        if (g_steam.running)
            ImGui::TextColored(kGold, "Close Steam first: it writes its shortcuts again when it closes, over any change.");
        ImGui::Spacing();
        ImGui::BeginDisabled(!readable || g_steam.running);
        if (ImGui::Button(added ? "Update in Steam" : "Add to Steam", ImVec2(180.0f, 0.0f)))
        {
            const std::filesystem::path exe = launcher::launcherFolder() / "WuShiLauncher.exe";
            steam::Shortcut shortcut;
            shortcut.name = kSteamName;
            shortcut.exe = "\"" + exe.u8string() + "\"";
            shortcut.startDir = "\"" + exe.parent_path().u8string() + "\"";
            shortcut.icon = exe.u8string();
            shortcut.launchOptions = "--play";
            const uint32_t id = steam::addOrUpdate(root, shortcut);
            std::string error;
            if (!steam::writeFile(shortcuts, root, g_app.paths.root / "saves" / "backups", error))
                setStatus("Not added: " + error + ".");
            else if (!writeSteamArtwork(config / "grid", id, error))
                setStatus("Added, without artwork: " + error + ".");
            else
                setStatus("Added to Steam. Start Steam to see it in the library.");
        }
        if (added)
        {
            ImGui::SameLine();
            if (ImGui::Button("Remove from Steam") && launcher::askYesNo("Remove from Steam", "Remove the game from your Steam library?"))
            {
                std::string error;
                steam::remove(root, kSteamName);
                setStatus(steam::writeFile(shortcuts, root, g_app.paths.root / "saves" / "backups", error) ? "Removed from Steam."
                                                                                                       : "Not removed: " + error + ".");
            }
        }
        ImGui::EndDisabled();
    }

    // ---- frame ------------------------------------------------------------------------------------------------------

    void banner(float width)
    {
        const float height = 112.0f;
        ImDrawList *draw = ImGui::GetWindowDrawList();
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        if (g_app.hasBackdrop)
        {
            // a band of the picture (2:1) across the banner, darker on the left where the text is
            const float band = height / width * 2.0f;
            const float centre = 0.62f;
            draw->AddImage(static_cast<ImTextureID>(g_app.backdrop.id), origin, ImVec2(origin.x + width, origin.y + height),
                           ImVec2(0.0f, centre - band * 0.5f), ImVec2(1.0f, centre + band * 0.5f));
            draw->AddRectFilledMultiColor(origin, ImVec2(origin.x + width, origin.y + height), ImGui::GetColorU32(ImVec4(0.06f, 0.03f, 0.03f, 0.92f)),
                                          ImGui::GetColorU32(ImVec4(0.06f, 0.03f, 0.03f, 0.35f)), ImGui::GetColorU32(ImVec4(0.06f, 0.03f, 0.03f, 0.55f)),
                                          ImGui::GetColorU32(ImVec4(0.06f, 0.03f, 0.03f, 0.95f)));
        }
        else
            draw->AddRectFilledMultiColor(origin, ImVec2(origin.x + width, origin.y + height), ImGui::GetColorU32(ImVec4(0.22f, 0.05f, 0.05f, 1.0f)),
                                          ImGui::GetColorU32(kInk), ImGui::GetColorU32(kInk), ImGui::GetColorU32(ImVec4(0.16f, 0.04f, 0.04f, 1.0f)));
        draw->AddLine(ImVec2(origin.x, origin.y + height - 1.0f), ImVec2(origin.x + width, origin.y + height - 1.0f), ImGui::GetColorU32(kGold), 2.0f);

        float x = 24.0f;
        if (g_app.hasLogo)
        {
            ImGui::SetCursorScreenPos(ImVec2(origin.x + x, origin.y + 8.0f));
            rlImGuiImageSize(&g_app.logo, 96, 96);
            x += 96.0f + 18.0f;
        }
        ImGui::SetCursorScreenPos(ImVec2(origin.x + x, origin.y + 20.0f));
        ImGui::PushFont(g_fonts.title, 38.0f);
        ImGui::TextColored(kText, "WuShi Recomp");
        ImGui::PopFont();
        ImGui::SetCursorScreenPos(ImVec2(origin.x + x + 2.0f, origin.y + 68.0f));
        ImGui::TextColored(kDim, "MKSM for PC  -  a static recompilation of the PAL PS2 disc");

        // Play, on the right
        const ImVec2 play(190.0f, 56.0f);
        ImGui::SetCursorScreenPos(ImVec2(origin.x + width - play.x - 28.0f, origin.y + 16.0f));
        ImGui::PushStyleColor(ImGuiCol_Button, kRed);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kRedHot);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.75f, 0.10f, 0.12f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
        ImGui::PushFont(g_fonts.title, 30.0f);
        const bool canPlay = g_app.gameReady && !g_app.paths.runner.empty() && g_app.installer.state() != launcher::Installer::State::Running;
        ImGui::BeginDisabled(!canPlay);
        if (ImGui::Button("PLAY", play))
        {
            std::string error;
            if (launcher::startGame(g_app.paths, error))
            {
                setStatus("The game is starting...");
                if (g_app.settings.get("launcher.close_on_play") == "1")
                    g_app.quit = true;
            }
            else
                setStatus(error);
        }
        ImGui::EndDisabled();
        ImGui::PopFont();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(3);
        ImGui::SetCursorScreenPos(ImVec2(origin.x + width - play.x - 28.0f, origin.y + 16.0f + play.y + 6.0f));
        if (g_app.paths.runner.empty())
            ImGui::TextColored(kGold, "Download the game in Updates");
        else if (!g_app.gameReady)
            ImGui::TextColored(kGold, "Install the game files first");
        else
            ImGui::TextColored(kDim, "Ready to play");

        ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + height));
    }

    void frame()
    {
        const ImGuiViewport *viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->Pos);
        ImGui::SetNextWindowSize(viewport->Size);
        ImGui::Begin("launcher", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
        banner(viewport->Size.x);

        ImGui::SetCursorPos(ImVec2(20.0f, ImGui::GetCursorPosY() + 8.0f));
        ImGui::BeginGroup();
        const float footer = 30.0f;
        ImGui::BeginChild("pages", ImVec2(viewport->Size.x - 40.0f, viewport->Size.y - ImGui::GetCursorPosY() - footer), ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoBackground);
        if (ImGui::BeginTabBar("tabs"))
        {
            struct Page
            {
                const char *name;
                void (*draw)();
            };
            static const Page kPages[] = {{"Graphics", graphicsPage}, {"Sound", soundPage},     {"Game", gamePage},
                                          {"Saves", savesPage},       {"Mods & HD", modsPage},  {"Updates", updatesPage},
                                          {"Steam", steamPage},       {"Game files", gameFilesPage}};
            // on the first start without game files, the Game files tab opens first
            static bool first = true;
            for (const Page &page : kPages)
            {
                ImGuiTabItemFlags flags = 0;
                if (first && (g_app.startPage.empty() ? !g_app.gameReady && page.draw == gameFilesPage : g_app.startPage == page.name))
                    flags |= ImGuiTabItemFlags_SetSelected;
                if (ImGui::BeginTabItem(page.name, nullptr, flags))
                {
                    ImGui::BeginChild("page", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
                    ImGui::Dummy(ImVec2(0.0f, 2.0f));
                    ImGui::Indent(8.0f);
                    page.draw();
                    ImGui::Unindent(8.0f);
                    ImGui::EndChild();
                    ImGui::EndTabItem();
                }
            }
            first = false;
            ImGui::EndTabBar();
        }
        ImGui::EndChild();
        ImGui::EndGroup();

        // the foot: the last message, the settings file
        ImGui::SetCursorPos(ImVec2(20.0f, viewport->Size.y - footer + 6.0f));
        if (!g_app.status.empty() && GetTime() - g_app.statusTime < 8.0)
            ImGui::TextColored(kGold, "%s", g_app.status.c_str());
        else
            ImGui::TextColored(kDim, "Settings: %s", g_app.settings.file().string().c_str());

        // a disc image placed in the games folder while the game is not installed: asked once per image
        static double scanned = -100.0;
        static std::vector<std::filesystem::path> asked;
        static std::filesystem::path found;
        if (!g_app.gameReady && g_app.installer.state() != launcher::Installer::State::Running && GetTime() - scanned > 3.0)
        {
            scanned = GetTime();
            for (const std::filesystem::path &image : discImages())
                if (std::find(asked.begin(), asked.end(), image) == asked.end())
                {
                    asked.push_back(image);
                    found = image;
                    ImGui::OpenPopup("Game found");
                    break;
                }
        }
        if (ImGui::BeginPopupModal("Game found", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::Text("The disc image %s was found in the games folder.", found.filename().string().c_str());
            ImGui::TextUnformatted("Install the game from it now?");
            ImGui::Spacing();
            if (ImGui::Button("Install", ImVec2(120.0f, 0.0f)))
            {
                startInstall(found);
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Not now", ImVec2(120.0f, 0.0f)))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::End();
    }

    void findLanguages()
    {
        std::error_code error;
        const std::filesystem::path folder = g_app.paths.root / "Packs" / "lang";
        if (!std::filesystem::is_directory(folder, error))
            return;
        for (const auto &entry : std::filesystem::directory_iterator(folder, error))
            if (entry.path().extension() == ".txt")
                g_app.languages.push_back(entry.path().stem().string());
        std::sort(g_app.languages.begin(), g_app.languages.end());
    }
}

// launcher [--page <tab name>]
int main(int argc, char **argv)
{
    bool play = false;
    for (int i = 1; i < argc; ++i)
    {
        if (std::string(argv[i]) == "--page" && i + 1 < argc)
            g_app.startPage = argv[++i];
        else if (std::string(argv[i]) == "--play")
            play = true;
    }
    g_app.paths = launcher::findPaths(launcher::launcherFolder());
    // a launcher started alone (downloaded to the Desktop, say) moves into a folder of its own first
    if (!play && g_app.paths.root == launcher::launcherFolder() && launcher::moveIntoOwnFolder("WuShi Recomp"))
        return 0;
    {
        // the folders around it, and the file the settings go in; the copy an update replaced
        std::error_code error;
        for (const char *folder : {"games", "Packs", "saves", "logs"})
            std::filesystem::create_directories(g_app.paths.root / folder, error);
        std::filesystem::remove(launcher::launcherFolder() / "WuShiLauncher.exe.old", error);
    }
    g_app.settings.load(g_app.paths.settings);
    {
        std::error_code error;
        if (!std::filesystem::exists(g_app.paths.settings, error))
            g_app.settings.save();
    }
    refreshGame();
    findLanguages();
    if (play)
    {
        // Steam's start: the game at once, the launcher waiting for it to close; the window only if it cannot start
        std::string error;
        if (launcher::startGame(g_app.paths, error, true))
            return 0;
        setStatus(error);
    }

    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT | FLAG_VSYNC_HINT | FLAG_WINDOW_HIGHDPI);
    SetTraceLogLevel(LOG_WARNING);
    InitWindow(1040, 680, "WuShi Recomp Launcher");
    SetWindowMinSize(900, 600);
    SetTargetFPS(60);
    SetExitKey(KEY_NULL);

    {
        Image image = logoImage();
        if (image.data)
        {
            ImageResize(&image, 256, 256);
            SetWindowIcon(image);
            g_app.logo = LoadTextureFromImage(image);
            SetTextureFilter(g_app.logo, TEXTURE_FILTER_BILINEAR);
            g_app.hasLogo = g_app.logo.id != 0;
            UnloadImage(image);
        }
    }

    // the banner's backdrop: the misty temples of the game's sky, from the HD pack in Packs\replacements when it is
    // there (by its texture hash); the port ships no picture of the game
    {
        std::error_code error;
        const std::filesystem::path pack = g_app.paths.root / "Packs" / "replacements";
        if (std::filesystem::is_directory(pack, error))
            for (const auto &entry : std::filesystem::directory_iterator(pack, error))
                if (entry.path().filename().string().rfind("4c912549c69df556-", 0) == 0 && entry.path().extension() == ".png")
                {
                    Image image = LoadImage(entry.path().string().c_str());
                    if (image.data)
                    {
                        ImageResize(&image, 1600, 800);
                        g_app.backdrop = LoadTextureFromImage(image);
                        SetTextureFilter(g_app.backdrop, TEXTURE_FILTER_BILINEAR);
                        g_app.hasBackdrop = g_app.backdrop.id != 0;
                        UnloadImage(image);
                    }
                    break;
                }
    }

    rlImGuiBeginInitImGui();
    loadFonts();
    applyStyle();
    rlImGuiEndInitImGui();
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    ImGui::GetIO().IniFilename = nullptr;

    g_updater.check(g_app.paths.root); // the newest release, in the background
    launcher::Installer::State lastState = launcher::Installer::State::Idle;
    updates::Updater::State lastUpdate = updates::Updater::State::Idle;
    while (!WindowShouldClose() && !g_app.quit)
    {
        // an install that ends: the game folder is checked again, the image kept for the game's sector reads
        const launcher::Installer::State state = g_app.installer.state();
        if (state != lastState && state == launcher::Installer::State::Done)
        {
            refreshGame();
            g_app.settings.set("game.iso", g_app.chosenImage.u8string());
            saveSettings();
            setStatus(g_app.installer.message());
        }
        else if (state != lastState && state == launcher::Installer::State::Failed)
            setStatus(g_app.installer.message());
        lastState = state;
        // an update that put the game's program in place
        if (g_updater.state() != lastUpdate && g_updater.state() == updates::Updater::State::Installed)
            g_app.paths.runner = launcher::findRunner(g_app.paths.root, launcher::launcherFolder());
        lastUpdate = g_updater.state();

        BeginDrawing();
        ClearBackground(Color{21, 21, 23, 255});
        rlImGuiBegin();
        frame();
        rlImGuiEnd();
        EndDrawing();
    }

    rlImGuiShutdown();
    if (g_app.hasLogo)
        UnloadTexture(g_app.logo);
    if (g_app.hasBackdrop)
        UnloadTexture(g_app.backdrop);
    CloseWindow();
    return 0;
}
