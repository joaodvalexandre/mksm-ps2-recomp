// Finding Steam on Windows: its folder (the registry), its local users (userdata, loginusers.vdf) and whether it runs.
#include "steam_shortcuts.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstdio>
#include <map>
#include <system_error>
#include <tuple>

namespace steam
{
    std::filesystem::path steamFolder()
    {
        wchar_t path[MAX_PATH * 2];
        DWORD size = sizeof(path);
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, nullptr, path, &size) != ERROR_SUCCESS)
            return {};
        std::filesystem::path folder(path);
        std::error_code error;
        return std::filesystem::is_directory(folder / "userdata", error) ? folder.make_preferred() : std::filesystem::path();
    }

    namespace
    {
        // loginusers.vdf (text VDF): "users" { "<steam id 64>" { "AccountName" "..." "PersonaName" "..." "MostRecent" "1"
        // (older Steam) "AutoLogin" "1" "timestamp" "<unix time>" } }
        std::map<std::string, User> loginUsers(const std::filesystem::path &steam)
        {
            std::map<std::string, User> found;
            FILE *file = _wfopen((steam / "config" / "loginusers.vdf").wstring().c_str(), L"rb");
            if (!file)
                return found;
            std::string text;
            char buffer[4096];
            for (size_t n; (n = std::fread(buffer, 1, sizeof(buffer), file)) > 0;)
                text.append(buffer, n);
            std::fclose(file);
            std::vector<std::string> tokens;
            for (size_t at = 0; at < text.size(); ++at)
            {
                if (text[at] == '{' || text[at] == '}')
                    tokens.emplace_back(1, text[at]);
                else if (text[at] == '"')
                {
                    std::string token;
                    for (++at; at < text.size() && text[at] != '"'; ++at)
                    {
                        if (text[at] == '\\' && at + 1 < text.size())
                            ++at;
                        token.push_back(text[at]);
                    }
                    tokens.push_back(token);
                }
            }
            for (size_t i = 0; i + 1 < tokens.size(); ++i)
            {
                if (tokens[i + 1] != "{" || tokens[i].size() < 15 || tokens[i].find_first_not_of("0123456789") != std::string::npos)
                    continue;
                const unsigned long long id64 = std::stoull(tokens[i]);
                const std::string account = std::to_string(id64 - 76561197960265728ull);
                User user;
                user.id = account;
                user.known = true;
                for (size_t j = i + 2; j + 1 < tokens.size() && tokens[j] != "}"; j += 2)
                {
                    const std::string &key = tokens[j], &value = tokens[j + 1];
                    if (key == "PersonaName")
                        user.name = value;
                    else if (key == "MostRecent")
                        user.mostRecent = value == "1";
                    else if (key == "AutoLogin")
                        user.autoLogin = value == "1";
                    else if (key == "timestamp" && !value.empty() && value.find_first_not_of("0123456789") == std::string::npos)
                        user.timestamp = std::stoull(value);
                }
                found[account] = user;
            }
            return found;
        }
    }

    std::vector<User> users(const std::filesystem::path &steam)
    {
        std::vector<User> list;
        if (steam.empty())
            return list;
        const auto logins = loginUsers(steam);
        // the account signed in now, while Steam runs (0 otherwise)
        DWORD active = 0, size = sizeof(active);
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam\\ActiveProcess", L"ActiveUser", RRF_RT_REG_DWORD, nullptr, &active,
                         &size) != ERROR_SUCCESS)
            active = 0;
        std::error_code error;
        for (const auto &entry : std::filesystem::directory_iterator(steam / "userdata", error))
        {
            const std::string id = entry.path().filename().string();
            if (!entry.is_directory(error) || id.empty() || id == "0" || id.find_first_not_of("0123456789") != std::string::npos)
                continue;
            User user;
            user.id = id;
            if (auto login = logins.find(id); login != logins.end())
                user = login->second;
            user.active = active != 0 && id == std::to_string(active);
            list.push_back(user);
        }
        std::sort(list.begin(), list.end(), [](const User &a, const User &b) {
            // signed in now, then the last to sign in (MostRecent on older Steam, else the newest timestamp)
            return std::make_tuple(a.active, a.known, a.mostRecent, a.timestamp, a.autoLogin, a.id) >
                   std::make_tuple(b.active, b.known, b.mostRecent, b.timestamp, b.autoLogin, b.id);
        });
        return list;
    }

    bool steamRunning()
    {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE)
            return false;
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        bool running = false;
        for (BOOL more = Process32FirstW(snapshot, &entry); more && !running; more = Process32NextW(snapshot, &entry))
            running = _wcsicmp(entry.szExeFile, L"steam.exe") == 0;
        CloseHandle(snapshot);
        return running;
    }

    bool shutdownSteam(const std::filesystem::path &steam)
    {
        const std::wstring exe = (steam / "steam.exe").wstring();
        return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", exe.c_str(), L"-shutdown", nullptr, SW_HIDE)) > 32;
    }

    void openLibrary()
    {
        ShellExecuteW(nullptr, L"open", L"steam://open/games", nullptr, nullptr, SW_SHOWNORMAL);
    }
}
