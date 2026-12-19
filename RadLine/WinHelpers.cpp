#include "WinHelpers.h"

#if 0
std::wstring getAlias(const std::wstring& s)
{
    wchar_t buf[1024] = L"";
    GetConsoleAliasW((LPWSTR) s.c_str(), buf, ARRAYSIZE(buf), L"cmd.exe");  // TODO Use this exe
    return buf;
}
#endif
