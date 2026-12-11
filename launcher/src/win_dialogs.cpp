#include "win_dialogs.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>

namespace launcher
{
    namespace
    {
        std::wstring wide(const std::string &text)
        {
            if (text.empty())
                return {};
            const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
            std::wstring out(static_cast<size_t>(n), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), n);
            return out;
        }
    }

    namespace
    {
        std::filesystem::path chooseFile(const wchar_t *filter, const wchar_t *title)
        {
            wchar_t file[MAX_PATH * 4] = L"";
            OPENFILENAMEW dialog{};
            dialog.lStructSize = sizeof(dialog);
            dialog.hwndOwner = GetActiveWindow();
            dialog.lpstrFilter = filter;
            dialog.lpstrFile = file;
            dialog.nMaxFile = static_cast<DWORD>(sizeof(file) / sizeof(file[0]));
            dialog.lpstrTitle = title;
            dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
            if (!GetOpenFileNameW(&dialog))
                return {};
            return std::filesystem::path(file);
        }
    }

    std::filesystem::path chooseMemoryCard()
    {
        return chooseFile(L"PCSX2 memory card (*.ps2)\0*.ps2\0All files (*.*)\0*.*\0", L"Choose a PCSX2 memory card");
    }

    std::filesystem::path chooseModFile()
    {
        return chooseFile(L"Mods (*.zip;*.txt;*.elf)\0*.zip;*.txt;*.elf\0All files (*.*)\0*.*\0", L"Choose a mod to install");
    }

    std::string resourceBytes(const wchar_t *name)
    {
        HRSRC resource = FindResourceW(nullptr, name, MAKEINTRESOURCEW(10)); // RT_RCDATA
        HGLOBAL loaded = resource ? LoadResource(nullptr, resource) : nullptr;
        const void *data = loaded ? LockResource(loaded) : nullptr;
        return data ? std::string(static_cast<const char *>(data), SizeofResource(nullptr, resource)) : std::string();
    }

    bool startProgram(const std::filesystem::path &exe, const std::wstring &arguments)
    {
        std::wstring command = L"\"" + exe.wstring() + L"\" " + arguments;
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        const std::wstring folder = exe.parent_path().wstring();
        if (!CreateProcessW(exe.wstring().c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, folder.c_str(), &startup, &process))
            return false;
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return true;
    }

    int runProgram(const std::filesystem::path &exe, const std::wstring &arguments)
    {
        std::wstring command = L"\"" + exe.wstring() + L"\" " + arguments;
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(exe.wstring().c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process))
            return -1;
        WaitForSingleObject(process.hProcess, INFINITE);
        DWORD code = 0;
        GetExitCodeProcess(process.hProcess, &code);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return static_cast<int>(code);
    }

    bool moveIntoOwnFolder(const char *folderName)
    {
        wchar_t path[MAX_PATH * 4];
        const DWORD n = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(sizeof(path) / sizeof(path[0])));
        const std::filesystem::path self(std::wstring(path, n));
        const std::filesystem::path folder = self.parent_path();
        const std::filesystem::path own = folder / wide(folderName);
        std::error_code error;
        // already in place: in its folder, or beside the files of an install
        if (folder.filename() == own.filename())
            return false;
        for (const char *marker : {"settings.ini", "games", "game", "ps2EntryRunner.exe"})
            if (std::filesystem::exists(folder / marker, error))
                return false;
        std::filesystem::create_directories(own, error);
        const std::filesystem::path moved = own / L"WuShiLauncher.exe";
        if (!std::filesystem::exists(moved, error))
        {
            // a running program can be renamed on its own drive; elsewhere it is copied
            if (!MoveFileExW(self.wstring().c_str(), moved.wstring().c_str(), MOVEFILE_COPY_ALLOWED))
                return false;
        }
        return startProgram(moved, L"");
    }

    void openFolder(const std::filesystem::path &folder)
    {
        // a folder not made yet (the save folder before the game's first save) is made, so the shell can open it
        std::error_code error;
        std::filesystem::create_directories(folder, error);
        const std::wstring target = std::filesystem::path(folder).make_preferred().wstring();
        ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }

    bool askYesNo(const std::string &title, const std::string &text)
    {
        return MessageBoxW(GetActiveWindow(), wide(text).c_str(), wide(title).c_str(), MB_YESNO | MB_ICONQUESTION) == IDYES;
    }

    std::filesystem::path launcherFolder()
    {
        wchar_t path[MAX_PATH * 4];
        const DWORD n = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(sizeof(path) / sizeof(path[0])));
        return std::filesystem::path(std::wstring(path, n)).parent_path();
    }
}
