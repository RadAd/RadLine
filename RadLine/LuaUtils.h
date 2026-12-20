#pragma once

extern "C"
{
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

//#include <assert.h>
#include <Shlwapi.h>
#include "StringUtils.h"
#include "WinHelpers.h"

class LuaCloser
{
public:
    void operator()(lua_State* lua)
    {
        lua_close(lua);
    }
};

inline void check(bool b, const char* msg)
{
    if (!b)
        throw std::exception(msg);
}

inline void LuaPush(lua_State* lua, std::wstring_view w)
{
    std::string s(To_utf8(w));
    lua_pushstring(lua, s.c_str());
}

#if 0
inline void LuaPush(lua_State* lua, const std::wstring& w)
{
    std::string s(To_utf8(w));
    lua_pushstring(lua, s.c_str());
}
#endif

inline void LuaPush(lua_State* lua, const std::vector<std::wstring_view>& v)
{
    lua_createtable(lua, (int) v.size(), 0);
    int i = 1;
    for (std::wstring_view w : v)
    {
        LuaPush(lua, w);
        lua_rawseti(lua, -2, i);
        ++i;
    }
}

inline void LuaPush(lua_State* lua, const std::vector<std::wstring>& v)
{
    lua_createtable(lua, (int)v.size(), 0);
    int i = 1;
    for (const std::wstring& w : v)
    {
        LuaPush(lua, w);
        lua_rawseti(lua, -2, i);
        ++i;
    }
}

inline std::wstring LuaPopString(lua_State* lua)
{
    check(lua_isstring(lua, -1), "string exepcted");
    std::wstring s = From_utf8(lua_tostring(lua, -1));
    lua_pop(lua, 1);
    return s;
}

inline lua_Integer LuaPopInteger(lua_State* lua)
{
    check(lua_isinteger(lua, -1), "integer expected");
    lua_Integer i = lua_tointeger(lua, -1);
    lua_pop(lua, 1);
    return i;
}

inline std::vector<std::wstring> LuaPopVectorOfStrings(lua_State* lua)
{
    check(lua_istable(lua, -1), "table expected");
    // TODO Check indexes are integers and not strings
    std::vector<std::wstring> vs;
    // lua_rawlen is 64-bit in a 32-bit build too, but a table in memory can't have more entries than size_t counts
    const size_t len = static_cast<size_t>(lua_rawlen(lua, -1));
    vs.reserve(len);
    for (size_t i = 1; i <= len; ++i)
    {
        lua_rawgeti(lua, -1, i);
        vs.emplace_back(LuaPopString(lua));
    }
    lua_pop(lua, 1);
    return vs;
}

// Loads modname with Lua's own require, in protected mode: the first package.path entry that
// can be opened wins (see SetLuaPath). The path bytes go from package.path to Lua's fopen
// unchanged, so they stay in the ANSI code page SetLuaPath built them in.
// On failure msg is Lua's message, which lists every file tried when none was found, and
// package.loaded[modname] isn't set.
inline bool LuaRequire(lua_State* lua, const char* modname, std::wstring& msg)
{
    assert(lua_gettop(lua) == 0);
    lua_getglobal(lua, "require");
    lua_pushstring(lua, modname);
    if (lua_pcall(lua, 1, 0, 0) != LUA_OK)
    {
        // The message has file paths in the ANSI code page, and may have UTF-8 from a script's
        // error(): read it as UTF-8 if it is valid UTF-8, else as ANSI.
        size_t len = 0;
        const char* s = lua_tolstring(lua, -1, &len);
        if (s != nullptr && len > 0)
        {
            UINT cp = CP_UTF8;
            int wlen = MultiByteToWideChar(cp, MB_ERR_INVALID_CHARS, s, (int) len, nullptr, 0);
            if (wlen == 0)
            {
                cp = CP_ACP;
                wlen = MultiByteToWideChar(cp, 0, s, (int) len, nullptr, 0);
            }
            msg.assign(wlen, L'\0');
            MultiByteToWideChar(cp, 0, s, (int) len, msg.data(), wlen);
        }
        if (msg.empty())
            msg = L"Error loading module";
        lua_pop(lua, 1);
    }
    assert(lua_gettop(lua) == 0);

    return msg.empty();
}
