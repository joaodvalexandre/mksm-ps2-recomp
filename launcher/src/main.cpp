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
        style.FramePadding = ImVec2(10.0f, 6.0f);
        style.ItemSpacing = ImVec2(10.0f, 10.0f);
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

    constexpr float kLabelWidth = 230.0f;

    // A setting row: label, a list of choices, a line of help under it. Saved at once.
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
        ImGui::SetNextItemWidth(260.0f);
        if (ImGui::BeginCombo("##value", shown))
        {
            for (const Choice &choice : choices)
            {
                const bool selected = current == choice.value;
                if (ImGui::Selectable(choice.label, selected))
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
        if (help && *help)
        {
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + kLabelWidth);
            ImGui::PushStyleColor(ImGuiCol_Text, kDim);
            ImGui::PushTextWrapPos(ImGui::GetContentRegionMax().x - 20.0f);
            ImGui::TextWrapped("%s", help);
            ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
        }
        ImGui::PopID();
        ImGui::Spacing();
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
        ImGui::Separator();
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

    void note(const char *text)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, kDim);
        ImGui::PushTextWrapPos(ImGui::GetContentRegionMax().x - 20.0f);
        ImGui::TextWrapped("%s", text);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }

    // ---- pages ------------------------------------------------------------------------------------------------------

    void graphicsPage()
    {
        heading("Display");
        choiceRow("Aspect ratio", "display.aspect",
                  {{"4:3", "4:3 (original)"}, {"16:10", "16:10"}, {"16:9", "16:9"}, {"21:9", "21:9"}, {"window", "Fill the window"}},
                  "Wider shapes widen the 3D view; the 2D screens keep their 4:3 shape.");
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
                  "The game always runs at 60; a higher limit draws its pictures more often.");

        ImGui::Spacing();
        heading("Quality");
        choiceRow("Super-sampling", "display.supersampling",
                  {{"1", "Off"}, {"2", "2x"}, {"4", "4x"}, {"8", "8x"}, {"16", "16x"}},
                  "Smoother edges; the graphics card's work grows with it.");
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

    void soundPage()
    {
        heading("Sound");
        Settings &settings = g_app.settings;
        int volume = std::clamp(std::atoi(settings.get("audio.volume").c_str()), 0, 100);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Volume");
        ImGui::SameLine(kLabelWidth);
        ImGui::BeginDisabled(settings.fromEnvironment("audio.volume"));
        ImGui::SetNextItemWidth(260.0f);
        if (ImGui::SliderInt("##volume", &volume, 0, 100, "%d %%"))
            settings.set("audio.volume", std::to_string(volume));
        if (ImGui::IsItemDeactivatedAfterEdit())
            saveSettings();
        ImGui::EndDisabled();
        if (restoreButton())
            restoreDefaults({"audio.volume"});
    }

    void gamePage()
    {
        heading("Language and text");
        std::vector<Choice> languages;
        static const char *kDisc[][2] = {{"en", "English"}, {"fr", "Français"}, {"it", "Italiano"}, {"de", "Deutsch"}, {"es", "Español"}};
        for (const auto &language : kDisc)
            languages.push_back({language[0], language[1]});
        for (const std::string &pack : g_app.languages)
            languages.push_back({pack.c_str(), pack.c_str()});
        choiceRow("Language", "game.language", languages,
                  "The disc's five languages, and the text packs found in Packs\\lang (translations).");
        onOffRow("PC wording", "game.pc_text", "Rewords the text that names the PS2's memory card and controller for a PC game.");
        ImGui::Spacing();
        heading("Menus and movies");
        onOffRow("Continue and Quit Game rows", "game.continue", "The main menu's Continue (the last played save) and Quit Game.");
        onOffRow("Skip the movies", "game.skip_movies", nullptr);
        ImGui::Spacing();
        heading("Launcher");
        onOffRow("Close when the game starts", "launcher.close_on_play", nullptr);
        if (restoreButton())
            restoreDefaults({"game.language", "game.pc_text", "game.continue", "game.skip_movies", "launcher.close_on_play"});
    }

    std::string sizeText(uint64_t bytes)
    {
        char text[32];
        std::snprintf(text, sizeof(text), "%.2f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
        return text;
    }

    void gameFilesPage()
    {
        heading("Game files");
        if (g_app.gameReady)
            ImGui::TextColored(ImVec4(0.55f, 0.80f, 0.45f, 1.0f), "Installed: the PAL disc (SLES-53524) in %s", g_app.paths.game.string().c_str());
        else
            ImGui::TextColored(kGold, "%s", g_app.gameWhy.c_str());
        note("The launcher copies the files of your own disc image (an ISO of the PAL disc, SLES-53524) into the game "
             "folder. Nothing of the game comes with the port. Your saved games (game\\mc0) are kept.");
        ImGui::Spacing();

        launcher::Installer &installer = g_app.installer;
        const launcher::Installer::State state = installer.state();
        const std::string imageSetting = g_app.settings.get("game.iso");
        if (g_app.chosenImage.empty() && !imageSetting.empty())
            g_app.chosenImage = std::filesystem::u8path(imageSetting);

        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Disc image");
        ImGui::SameLine(kLabelWidth - 120.0f);
        std::string shown = g_app.chosenImage.empty() ? std::string("(none chosen)") : g_app.chosenImage.string();
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 130.0f);
        ImGui::BeginDisabled(true);
        char buffer[1024];
        std::snprintf(buffer, sizeof(buffer), "%s", shown.c_str());
        ImGui::InputText("##image", buffer, sizeof(buffer), ImGuiInputTextFlags_ReadOnly);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(state == launcher::Installer::State::Running);
        if (ImGui::Button("Browse..."))
        {
            const std::filesystem::path chosen = launcher::chooseDiscImage();
            if (!chosen.empty())
                g_app.chosenImage = chosen;
        }
        ImGui::EndDisabled();

        ImGui::Spacing();
        if (state == launcher::Installer::State::Running)
        {
            const float fraction = static_cast<float>(installer.fraction());
            char overlay[64];
            std::snprintf(overlay, sizeof(overlay), "%.0f %%", fraction * 100.0f);
            ImGui::ProgressBar(fraction, ImVec2(ImGui::GetContentRegionAvail().x - 130.0f, 0.0f), overlay);
            ImGui::SameLine();
            if (ImGui::Button("Cancel"))
                installer.cancel();
            note(installer.message().c_str());
        }
        else
        {
            ImGui::BeginDisabled(g_app.chosenImage.empty());
            if (ImGui::Button(g_app.gameReady ? "Install again" : "Install", ImVec2(160.0f, 0.0f)))
            {
                if (!g_app.gameReady || launcher::askYesNo("Install again", "Copy the game files again from this disc image? Your saved games are kept."))
                {
                    std::string error;
                    if (installer.start(g_app.chosenImage, g_app.paths.game, error))
                        setStatus("Installing...");
                    else
                        setStatus(error);
                }
            }
            ImGui::EndDisabled();
            if (state == launcher::Installer::State::Done || state == launcher::Installer::State::Failed)
            {
                ImGui::SameLine();
                ImGui::TextUnformatted(installer.message().c_str());
            }
        }
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        if (ImGui::Button("Open the game folder"))
            launcher::openWithShell(g_app.paths.root.wstring());
        ImGui::SameLine();
        if (ImGui::Button("Open the logs folder"))
            launcher::openWithShell((g_app.paths.root / "logs").wstring());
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
        const saves::SaveFile &save = g_saves.save;
        if (!save.exists)
            ImGui::TextUnformatted("No save data yet: the game makes it the first time it saves.");
        else if (!save.sizeOk)
            ImGui::TextColored(kGold, "The save file is not of the right size: the game will call it damaged. Restore a backup below.");
        else
        {
            if (!save.crcOk)
                ImGui::TextColored(kGold, "The save file's check sum is wrong: the game will call it damaged. Restore a backup below.");
            note("Close the game before changing the saved games here.");
            if (ImGui::BeginTable("slots", 7, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp))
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
                    ImGui::AlignTextToFramePadding();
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

        ImGui::Spacing();
        heading("Backups");
        if (g_saves.backups.empty())
            note("No backups yet. Every change made here backs the save file up first, into saves\\backups.");
        else if (ImGui::BeginTable("backups", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_ScrollY,
                                   ImVec2(0.0f, std::min(6, static_cast<int>(g_saves.backups.size())) * 30.0f + 4.0f)))
        {
            ImGui::TableSetupColumn("File");
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 80.0f);
            for (const saves::BackupInfo &backup : g_saves.backups)
            {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(backup.name.c_str());
                ImGui::TableNextColumn();
                ImGui::PushID(backup.name.c_str());
                if (ImGui::SmallButton("Restore") &&
                    launcher::askYesNo("Restore a backup", "Put " + backup.name + " back as the save file? The current one is backed up first."))
                {
                    std::string error;
                    setStatus(saves::restore(backup.file, file, backupFolder(), error) ? "Restored " + backup.name + "."
                                                                                       : "Not restored: " + error + ".");
                    readSaves(true);
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }

        ImGui::Spacing();
        heading("Import from PCSX2");
        note("Copies this game's save from a PCSX2 memory card image (.ps2) into the port: the PAL save, or a US one "
             "(BASLUS-21087), which the PAL game reads as its own. It replaces the save data here (backed up first).");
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
    }

    void modsPage()
    {
        heading("HD textures");
        std::error_code error;
        const std::filesystem::path replacements = g_app.paths.root / "Packs" / "replacements";
        if (std::filesystem::is_directory(replacements, error))
            ImGui::Text("A texture pack was found in %s.", replacements.string().c_str());
        else
            ImGui::TextUnformatted("No texture pack found (Packs\\replacements).");
        note("The game's support for HD texture packs is being built (the Classic / HD toggle). The pack's download will be offered here.");
        ImGui::Spacing();
        heading("MKSMHook");
        const std::filesystem::path hook = g_app.paths.root / "Packs" / "MKSMHook.elf";
        if (std::filesystem::is_regular_file(hook, error))
            ImGui::TextUnformatted("MKSMHook was found in Packs.");
        else
            ImGui::TextUnformatted("MKSMHook is not in Packs.");
        note("ermaccer's MKSMHook (free camera, game modes, enemy spawner) for the recompiled game: planned.");
    }

    updates::Checker g_updates;

    void updatesPage()
    {
        heading("Updates");
        ImGui::Text("This launcher: version %s", launcher::kVersion);
        const updates::Checker::State state = g_updates.state();
        ImGui::BeginDisabled(state == updates::Checker::State::Checking);
        if (ImGui::Button("Check for updates"))
            g_updates.start();
        ImGui::EndDisabled();
        ImGui::SameLine();
        switch (state)
        {
        case updates::Checker::State::Idle: break;
        case updates::Checker::State::Checking: ImGui::TextUnformatted("Checking..."); break;
        case updates::Checker::State::NoRelease: ImGui::TextUnformatted("No release has been published yet."); break;
        case updates::Checker::State::Failed: ImGui::TextColored(kGold, "The check failed: %s.", g_updates.error().c_str()); break;
        case updates::Checker::State::UpToDate: ImGui::Text("Up to date (the newest release is %s).", g_updates.release().tag.c_str()); break;
        case updates::Checker::State::Available:
        {
            const updates::Release release = g_updates.release();
            ImGui::TextColored(kGold, "%s is available.", release.tag.c_str());
            if (ImGui::Button("Open the release page"))
                launcher::openWithShell(std::wstring(release.url.begin(), release.url.end()));
            if (!release.notes.empty())
            {
                ImGui::Spacing();
                note(release.notes.c_str());
            }
            break;
        }
        }
        ImGui::Spacing();
        note("The check asks GitHub for the port's newest release and sends nothing about you or your computer. "
             "Installing an update from here comes with the first packaged release.");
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
        Image logo = LoadImage(findAsset("logo-1024.png").string().c_str());
        if (!logo.data)
        {
            error = "the logo (assets\\logo-1024.png) was not found";
            return false;
        }
        ImageFormat(&logo, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
        Image backdrop{};
        if (const std::filesystem::path picture = packBackdrop(); !picture.empty())
            backdrop = LoadImage(picture.string().c_str());
        if (backdrop.data)
            ImageFormat(&backdrop, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
        const std::filesystem::path cinzel = findAsset("fonts/Cinzel.ttf");
        Font font = cinzel.empty() ? GetFontDefault() : LoadFontEx(cinzel.string().c_str(), 160, nullptr, 0);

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
            g_steam.users = steam::users(g_steam.folder);
        }
        if (GetTime() - g_steam.runningAt > 2.0)
        {
            g_steam.running = steam::steamRunning();
            g_steam.runningAt = GetTime();
        }
        note("Adds the game to your Steam library as a non-Steam game, with its artwork. Steam starts it through this "
             "launcher (--play), so the overlay, the controller settings and Big Picture work as with any game.");
        ImGui::Spacing();
        if (g_steam.folder.empty())
        {
            ImGui::TextUnformatted("Steam is not installed (or not set up for this Windows user).");
            return;
        }
        if (g_steam.users.empty())
        {
            ImGui::TextUnformatted("Steam has no user on this computer yet: sign in to Steam once first.");
            return;
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Steam account");
        ImGui::SameLine(kLabelWidth);
        ImGui::SetNextItemWidth(260.0f);
        auto label = [](const steam::User &user) { return user.name.empty() ? "Account " + user.id : user.name; };
        g_steam.user = std::clamp(g_steam.user, 0, static_cast<int>(g_steam.users.size()) - 1);
        if (ImGui::BeginCombo("##user", label(g_steam.users[static_cast<size_t>(g_steam.user)]).c_str()))
        {
            for (size_t i = 0; i < g_steam.users.size(); ++i)
                if (ImGui::Selectable(label(g_steam.users[i]).c_str(), static_cast<int>(i) == g_steam.user))
                    g_steam.user = static_cast<int>(i);
            ImGui::EndCombo();
        }
        const steam::User &user = g_steam.users[static_cast<size_t>(g_steam.user)];
        const std::filesystem::path config = g_steam.folder / "userdata" / user.id / "config";
        const std::filesystem::path shortcuts = config / "shortcuts.vdf";
        steam::Node root;
        const bool readable = steam::readFile(shortcuts, root);
        const bool added = readable && steam::has(root, kSteamName);
        ImGui::Spacing();
        if (!readable)
            ImGui::TextColored(kGold, "This account's shortcuts.vdf is damaged; the launcher leaves it alone.");
        else
            ImGui::TextUnformatted(added ? "The game is in this account's library." : "The game is not in this account's library yet.");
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
            if (ImGui::Button("Remove from Steam") && launcher::askYesNo("Remove from Steam", "Remove the game from this Steam library?"))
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
        const float height = 150.0f;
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
            ImGui::SetCursorScreenPos(ImVec2(origin.x + x, origin.y + 11.0f));
            rlImGuiImageSize(&g_app.logo, 128, 128);
            x += 128.0f + 20.0f;
        }
        ImGui::SetCursorScreenPos(ImVec2(origin.x + x, origin.y + 34.0f));
        ImGui::PushFont(g_fonts.title, 40.0f);
        ImGui::TextColored(kText, "WuShi Recomp");
        ImGui::PopFont();
        ImGui::SetCursorScreenPos(ImVec2(origin.x + x + 2.0f, origin.y + 88.0f));
        ImGui::TextColored(kDim, "MKSM for PC  -  a static recompilation of the PAL PS2 disc");

        // Play, on the right
        const ImVec2 play(200.0f, 64.0f);
        ImGui::SetCursorScreenPos(ImVec2(origin.x + width - play.x - 28.0f, origin.y + 30.0f));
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
        ImGui::SetCursorScreenPos(ImVec2(origin.x + width - play.x - 28.0f, origin.y + 30.0f + play.y + 8.0f));
        if (g_app.paths.runner.empty())
            ImGui::TextColored(kGold, "Game program not found");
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

        ImGui::SetCursorPos(ImVec2(20.0f, ImGui::GetCursorPosY() + 12.0f));
        ImGui::BeginGroup();
        const float footer = 34.0f;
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
                    ImGui::Dummy(ImVec2(0.0f, 6.0f));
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
    g_app.settings.load(g_app.paths.settings);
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

    if (const std::filesystem::path logo = findAsset("logo-1024.png"); !logo.empty())
    {
        Image image = LoadImage(logo.string().c_str());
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

    launcher::Installer::State lastState = launcher::Installer::State::Idle;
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
