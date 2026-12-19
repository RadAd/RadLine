/* A minimal lua.exe for running the tests:  luahost script [args]
 *
 * Built against RadLine's own Lua54.dll (Lua\Bin<Platform>), so the tests use the same Lua as
 * RadLine.dll and lrwin32.dll. The GitHub build compiles it, see .github\workflows\build.yml:
 *   cl /I Lua tests\luahost.c Lua\Binx64\Lua54.lib /Fe:lua.exe     and put Lua54.dll beside it
 *
 * Sets arg as lua.exe does: arg[0] the script, arg[-1] this program, arg[1]... the arguments.
 * Exits with 1 on an error, or with the script's os.exit code.
 */
#include <stdio.h>
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        fprintf(stderr, "usage: %s script [args]\n", argv[0]);
        return 1;
    }

    lua_State* L = luaL_newstate();
    if (L == NULL)
    {
        fprintf(stderr, "%s: not enough memory\n", argv[0]);
        return 1;
    }
    luaL_openlibs(L);

    lua_createtable(L, argc - 2, 2);
    for (int i = 0; i < argc; ++i)
    {
        lua_pushstring(L, argv[i]);
        lua_rawseti(L, -2, i - 1);
    }
    lua_setglobal(L, "arg");

    int status = luaL_loadfile(L, argv[1]);
    if (status == LUA_OK)
    {
        for (int i = 2; i < argc; ++i)
            lua_pushstring(L, argv[i]);     /* also as ... */
        status = lua_pcall(L, argc - 2, 0, 0);
    }
    if (status != LUA_OK)
    {
        const char* msg = lua_tostring(L, -1);
        fprintf(stderr, "%s\n", msg != NULL ? msg : "(error object is not a string)");
    }
    lua_close(L);
    return status == LUA_OK ? 0 : 1;
}
