#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <stdio.h>
#include <wchar.h>
#include <shlwapi.h>
#include <memory>
#include <mutex>
#include <chrono>

typedef decltype(&GetEnvironmentVariableW) FuncGetEnvironmentVariableW;

extern HMODULE g_hModule;

#include "bufstring.h"
#include "WinHelpers.h"
#include "LuaUtils.h"
#include "LuaHelpers.h"
//#include "Debug.h"

extern "C" {
    FuncGetEnvironmentVariableW pOrigGetEnvironmentVariableW = nullptr;
}

namespace
{
    int l_OrigGetEnvironmentVariable(lua_State* lua)
    {
        std::wstring name = From_utf8(luaL_checklstring(lua, -1, nullptr));
        std::vector<WCHAR> buffer(1024);
        DWORD ret = pOrigGetEnvironmentVariableW(name.c_str(), buffer.data(), (DWORD) buffer.size());
        if (ret >= buffer.size())
        {
            // Buffer too small, ret is the required size including the terminating null
            buffer.resize(ret);
            ret = pOrigGetEnvironmentVariableW(name.c_str(), buffer.data(), (DWORD) buffer.size());
            if (ret >= buffer.size())
                ret = 0;
        }
        LuaPush(lua, std::wstring_view(buffer.data(), ret));
        return 1;  /* number of results */
    }

    lua_State* InitLua()
    {
        std::unique_ptr<lua_State, LuaCloser> L(luaL_newstate());
        luaL_openlibs(L.get());
        SetLuaPath(L.get());
        return L.release();
    }

    // Copy a value to the caller's buffer the same as GetEnvironmentVariableW:
    // returns the length if it fits, otherwise the required size including the terminating null and leaves the buffer unchanged
    DWORD CopyValue(std::wstring_view value, _Out_writes_to_(nSize, return +1) LPWSTR lpBuffer, _In_ DWORD nSize)
    {
        if (value.size() < nSize)
        {
            wmemcpy_s(lpBuffer, nSize, value.data(), value.size());
            lpBuffer[value.size()] = L'\0';
            return (DWORD) value.size();
        }
        return (DWORD) value.size() + 1;
    }

#if 0
    DWORD GetUserCurrentDirectory(_Out_writes_to_(nSize, return +1) LPWSTR lpBuffer, _In_ DWORD nSize)
    {
        wchar_t UserProfile[MAX_PATH] = L"";
        DWORD len = GetEnvironmentVariableW(L"USERPROFILE", UserProfile);
        DWORD ret = GetCurrentDirectoryW(nSize, lpBuffer);
        if (ret >= len && _wcsnicmp(UserProfile, lpBuffer, len) == 0)
        {
            bufstring s(lpBuffer, nSize, ret);
            s.replace(s.begin(), len, L"~", 1);
            ret = static_cast<DWORD>(s.length());
        }
        return ret;
    }
#endif
}

namespace
{
    // RadGetEnvironmentVariableW with g_luaMutex held
    DWORD GetEnvironmentVariableLocked(
        _In_opt_ LPCWSTR lpName,
        _Out_writes_to_opt_(nSize, return +1) LPWSTR lpBuffer,
        _In_ DWORD nSize
    )
    {
        std::wstring msg;
        static std::unique_ptr<lua_State, LuaCloser> L;
        if (!L)
        {
            L.reset(InitLua());
            lua_register(L.get(), "OrigGetEnvironmentVariable", l_OrigGetEnvironmentVariable);
            try
            {
                LuaRequire(L.get(), "RadLine", msg);
            }
            catch (const std::exception& e)
            {
                msg = From_utf8(e.what());
                lua_settop(L.get(), 0);
            }
        }
        assert(!L || lua_gettop(L.get()) == 0);
        if (!msg.empty())
            EasyWriteFormat(GetStdHandle(STD_ERROR_HANDLE), TEXT("Error loading RadLine: %s\n"), msg.c_str());

        // When the buffer is too small the caller retries with a bigger buffer.
        // Serve the retry from the result of the first call, so a dynamic variable isn't evaluated twice
        // (ie %[cmd]% would run the command again) and the value matches the size returned.
        static std::wstring cacheName;
        static std::wstring cacheResult;
        std::wstring cachedName, cachedResult;
        cachedName.swap(cacheName);    // Only valid for the very next call
        cachedResult.swap(cacheResult);

        DWORD ret = 0;

        if (lpBuffer == nullptr || lpName == nullptr)
            // TODO Handle the case when lpBuffer == nullptr
            ret = pOrigGetEnvironmentVariableW(lpName, lpBuffer, nSize);
        else if (_wcsicmp(lpName, L"RADLINE_LOADED") == 0)
            ret = CopyValue(L"1", lpBuffer, nSize);
        else if (_wcsicmp(lpName, L"RADLINE_DIR") == 0)
            ret = CopyValue(GetRadLineInstallFolder(), lpBuffer, nSize);    // the scripts' folder, above AMD64\ or x86\ in the package
#if 0
        else if (_wcsicmp(lpName, L"RAWPROMPT") == 0)
        {
            ret = pOrigGetEnvironmentVariableW(L"PROMPT", lpBuffer, nSize);
        }
#endif
        else
        {
            bool haveResult = false;
            std::wstring result;
            bool luaAnswered = false;   // Lua handled the name, ??default included: no default here
            if (!cachedName.empty() && _wcsicmp(cachedName.c_str(), lpName) == 0)
            {
                result.swap(cachedResult);
                haveResult = true;
            }
            else try
            {
                if (lua_getglobal(L.get(), "GetEnvironmentVariable") != LUA_TFUNCTION)
                {
                    msg = L"GetEnvironmentVariable is not a function";
                    lua_pop(L.get(), 1);

                    ret = pOrigGetEnvironmentVariableW(lpName, lpBuffer, nSize);
                }
                else if (
                    LuaPush(L.get(), lpName);
                    lua_pcall(L.get(), 1, 1, 0) != LUA_OK)
                {
                    EasyWriteFormat(GetStdHandle(STD_ERROR_HANDLE), TEXT("Error calling GetEnvironmentVariable: %s\n"), LuaPopString(L.get()).c_str());
                    ret = pOrigGetEnvironmentVariableW(lpName, lpBuffer, nSize);
                }
                else if (lua_isnil(L.get(), -1))
                {
                    // nil means unset (ie %{nil}%, an unset %{@NAME}%, a failed %[cmd]%), not an error
                    lua_pop(L.get(), 1);
                    ret = 0;
                    SetLastError(ERROR_ENVVAR_NOT_FOUND);
                    luaAnswered = true;
                }
                else
                {
                    result = LuaPopString(L.get());
                    haveResult = true;
                }
            }
            catch (const std::exception& e)
            {
                // Don't let the exception escape into cmd.exe, eg GetEnvironmentVariable returned nil or a non-string error
                lua_settop(L.get(), 0);
                EasyWriteFormat(GetStdHandle(STD_ERROR_HANDLE), TEXT("Error calling GetEnvironmentVariable: %s\n"), From_utf8(e.what()).c_str());
                haveResult = false;
                ret = pOrigGetEnvironmentVariableW(lpName, lpBuffer, nSize);
            }

            if (haveResult)
            {
                luaAnswered = true;
                ret = CopyValue(result, lpBuffer, nSize);
                if (ret == 0)
                    SetLastError(ERROR_ENVVAR_NOT_FOUND);
                else if (ret > result.size())
                {
                    // Buffer too small, the caller will retry with a bigger buffer
                    cacheName = lpName;
                    cacheResult.swap(result);
                }
            }

#if 0
            if (wcscmp(lpName, L"PROMPT") == 0)
            {
                LPWSTR e = wcsstr(lpBuffer, L"$U");
                if (e != nullptr)
                {
                    wchar_t UserDirectory[MAX_PATH];
                    DWORD len = GetUserCurrentDirectory(UserDirectory, ARRAYSIZE(UserDirectory));

                    bufstring str(lpBuffer, nSize, ret);
                    str.replace(e, 2, UserDirectory, len);
                    ret = static_cast<DWORD>(str.length());
                }
                e = wcsstr(lpBuffer, L"$-");
                if (e != nullptr)
                {
                    DWORD pid;
                    DWORD count = GetConsoleProcessList(&pid, 1);
#if 0
                    // Can't use wcscpy_s with overlapping strings
                    wcscpy_s(e + count, nSize - (e - lpBuffer) - count, e + 2);
                    wmemset(e, L'-', count);
                    ret += count - 2;
#else
                    bufstring str(lpBuffer, nSize, ret);
                    str.replacecount(e, 2, L'-', count);
                    ret = static_cast<DWORD>(str.length());
#endif
                }
                for (int i = 0; lpBuffer[i] != L'\0'; ++i)
                    if (lpBuffer[i] == L'!')
                        lpBuffer[i] = L'%';
                ret = ExpandEnvironmentStrings(lpBuffer, nSize); // Note doesn't use GetEnvironmentVariable
            }
            else
#endif
                if (ret == 0 && !luaAnswered)
            {
                // %name??default%, as RadLine.lua's SplitDefault does, for when the script couldn't be used
                if (const wchar_t* p = wcsstr(lpName, L"??"))
                    ret = CopyValue(p + 2, lpBuffer, nSize);
            }
        }
        return ret;
    }

    // The Lua state and the retry cache are used by one thread at a time. Not only cmd's thread calls this:
    // RadLine's own PipeThread does (setting up its pipe looks up _CLUSTER_NETWORK_NAME_), at the same time
    // as cmd's first lookup, and two threads loading the scripts into one Lua state corrupt the heap.
    // Recursive: the scripts call GetEnvironmentVariableW on the same thread.
    std::recursive_timed_mutex g_luaMutex;
}

extern "C" {
    __declspec(dllexport)
    DWORD WINAPI RadGetEnvironmentVariableW(
        _In_opt_ LPCWSTR lpName,
        _Out_writes_to_opt_(nSize, return +1) LPWSTR lpBuffer,
        _In_ DWORD nSize
    )
    {
        // Waiting without a limit could deadlock: a thread holding the loader lock (in a DllMain) calling this
        // while the thread with g_luaMutex loads a dll (Lua's require). Then this thread gets the plain value.
        std::unique_lock<std::recursive_timed_mutex> lock(g_luaMutex, std::defer_lock);
        if (!lock.try_lock_for(std::chrono::seconds(2)))
            return pOrigGetEnvironmentVariableW(lpName, lpBuffer, nSize);
        return GetEnvironmentVariableLocked(lpName, lpBuffer, nSize);
    }
}
