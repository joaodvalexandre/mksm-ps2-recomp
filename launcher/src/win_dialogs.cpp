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

    std::filesystem::path chooseDiscImage()
    {
        return chooseFile(L"PS2 disc image (*.iso)\0*.iso\0All files (*.*)\0*.*\0", L"Choose your PAL disc image (SLES-53524)");
    }

    std::filesystem::path chooseMemoryCard()
    {
        return chooseFile(L"PCSX2 memory card (*.ps2)\0*.ps2\0All files (*.*)\0*.*\0", L"Choose a PCSX2 memory card");
    }

    void openWithShell(const std::wstring &target)
    {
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
