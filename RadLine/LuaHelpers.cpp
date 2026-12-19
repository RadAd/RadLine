#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "LuaHelpers.h"

#include <Windows.h>
#include <shlwapi.h>

#include "WinHelpers.h"

extern HMODULE g_hModule;

namespace
{
    std::wstring GetModuleFolder(HMODULE hModule)
    {
        std::wstring path(MAX_PATH, L'\0');
        while (true)
        {
            const DWORD len = GetModuleFileNameW(hModule, path.data(), (DWORD) path.size());
            if (len == 0)
                return {};
            if (len < path.size())
            {
                path.resize(len);
                break;
            }
            path.resize(path.size() * 2);
        }
        const size_t slash = path.find_last_of(L"\\/");
        if (slash != std::wstring::npos)
            path.resize(slash);
        return path;
    }

    std::wstring ExpandEnv(const wchar_t* s)
    {
        std::wstring out(MAX_PATH, L'\0');
        DWORD len = ExpandEnvironmentStringsW(s, out.data(), (DWORD) out.size());
        if (len > out.size())
        {
            out.resize(len);
            len = ExpandEnvironmentStringsW(s, out.data(), (DWORD) out.size());
            if (len > out.size())
                return {};
        }
        out.resize(len > 0 ? len - 1 : 0);  // len counts the terminating null
        return out;
    }

    // s in the ANSI code page, which Lua opens files with. False if a character isn't in that code page
    // (it would become '?') or is a '?' or ';', which mean something else in package.path
    bool ToAnsi(const std::wstring& s, std::string& out)
    {
        const UINT cp = GetACP();
        BOOL usedDefault = FALSE;
        // CP_UTF8 can show every character, and doesn't allow lpUsedDefaultChar
        BOOL* pUsedDefault = cp == CP_UTF8 ? nullptr : &usedDefault;
        const DWORD flags = cp == CP_UTF8 ? 0 : WC_NO_BEST_FIT_CHARS;
        const int n = WideCharToMultiByte(cp, flags, s.c_str(), (int) s.size(), nullptr, 0, nullptr, pUsedDefault);
        if (n <= 0 || usedDefault)
            return false;
        out.resize(n);
        WideCharToMultiByte(cp, flags, s.c_str(), (int) s.size(), out.data(), n, nullptr, nullptr);
        return out.find_first_of("?;") == std::string::npos;
    }

    // A folder as Lua can use it in package.path: as it is, or else its short (8.3) name, which is ASCII.
    // Empty if neither works (or the folder doesn't exist), so the folder is left out rather than searched wrongly.
    std::string LuaFolder(const std::wstring& folder)
    {
        std::string out;
        if (folder.empty())
            return out;
        if (ToAnsi(folder, out))
            return out;
        std::wstring shortPath(MAX_PATH, L'\0');
        DWORD len = GetShortPathNameW(folder.c_str(), shortPath.data(), (DWORD) shortPath.size());
        if (len > shortPath.size())
        {
            shortPath.resize(len);
            len = GetShortPathNameW(folder.c_str(), shortPath.data(), (DWORD) shortPath.size());
        }
        if (len == 0 || len >= shortPath.size())
            return {};
        shortPath.resize(len);
        if (ToAnsi(shortPath, out))
            return out;
        return {};
    }
}

// The folder of the installed scripts. The package has them at the top, shared by the AMD64\ and x86\
// folders RadLine.dll is in; a build has them beside RadLine.dll.
std::wstring GetRadLineInstallFolder()
{
    const std::wstring dll = GetModuleFolder(g_hModule);
    if (dll.empty() || GetFileAttributesW((dll + LR"(\RadLine.lua)").c_str()) != INVALID_FILE_ATTRIBUTES)
        return dll;
    const size_t slash = dll.find_last_of(L"\\/");
    if (slash == std::wstring::npos)
        return dll;
    const std::wstring parent = dll.substr(0, slash);
    if (GetFileAttributesW((parent + LR"(\RadLine.lua)").c_str()) != INVALID_FILE_ATTRIBUTES)
        return parent;
    return dll;
}

void SetLuaPath(lua_State* lua)
{
    lua_getglobal(lua, "package");
    {
        const std::wstring strRadLinePath = GetRadLineInstallFolder();

        std::string cur_path;
#if 0
        lua_getfield(lua, -1, "path");
        cur_path = LuaPopString(lua);
#endif

        // Highest priority first. The machine-wide Site folder is under the install folder rather
        // than %ProgramData%, where any user can create files that would then run for every user.
        const std::wstring paths[] = {
            ExpandEnv(LR"(%LOCALAPPDATA%\RadSoft\RadLine)"),    // this user's scripts
            strRadLinePath + LR"(\Site)",                       // scripts for every user, added by an administrator
            strRadLinePath,                                     // the installed scripts
        };
        for (const std::wstring& p : paths)
        {
            const std::string strPath = LuaFolder(p);
            if (strPath.empty())
                continue;   // leave this folder out rather than search "\?"
            if (!cur_path.empty())
                cur_path += ';';
            cur_path += strPath;
            cur_path += R"(\?;)";
            cur_path += strPath;
            cur_path += R"(\?.lua)";
        }
        lua_pushstring(lua, cur_path.c_str());
        lua_setfield(lua, -2, "path");
    }

    {
        const std::string strPath = LuaFolder(GetModuleFolder(GetModuleHandle(L"lua54.dll")));
        if (!strPath.empty())
        {
            lua_pushstring(lua, (strPath + R"(\?.dll)").c_str());
            lua_setfield(lua, -2, "cpath");
        }
    }

    lua_pop(lua, 1);
}
