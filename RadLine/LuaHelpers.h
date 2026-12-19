#pragma once

extern "C"
{
#include "lua.h"
}

#include <string>

void SetLuaPath(lua_State* lua);

// The folder of the installed scripts: RadLine.dll's, or the one above it in the package
std::wstring GetRadLineInstallFolder();
