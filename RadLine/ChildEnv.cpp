// Variables whose names begin with one of the prefixes in RADLINE_PRIVATE_PREFIX are private to cmd:
// the programs it starts don't get them. It's a list separated by ;, in any case, by default _;RADLINE
// (RadLine's own settings). RADLINE_PRIVATE_PREFIX=; (no prefixes) turns this off.
// Hooks CreateProcessW and CreateProcessAsUserW, which cmd starts programs with, and gives the
// child a copy of the environment without them.
//
// The cmd that FOR /F starts to run its ('command'), and the cmd that runs a cmd command on either side
// of a pipe, do get them: they are part of this cmd's work, and RadLine isn't loaded into them,
// as a batch file's FOR /F ('set _') or set _ | findstr _ would expect.
//
// Programs that cmd hands to ShellExecuteEx (a document, or a program that needs elevation) still
// get the whole environment.
#include "ChildEnv.h"
#include "DynEnv.h"

#include <shlwapi.h>

#include <cwchar>
#include <string>
#include <vector>

decltype(&CreateProcessW)       pOrigCreateProcessW = nullptr;
decltype(&CreateProcessAsUserW) pOrigCreateProcessAsUserW = nullptr;

namespace
{
    const wchar_t* const DefaultPrivatePrefixes = L"_;RADLINE";

    // The prefixes in RADLINE_PRIVATE_PREFIX, or the default ones when it isn't set
    std::vector<std::wstring> PrivatePrefixes()
    {
        // Not through the GetEnvironmentVariable hook: it's a plain variable, with no need for Lua
        const auto pGetEnvironmentVariableW = pOrigGetEnvironmentVariableW != nullptr ? pOrigGetEnvironmentVariableW : &GetEnvironmentVariableW;
        std::wstring list(256, L'\0');
        DWORD len = pGetEnvironmentVariableW(L"RADLINE_PRIVATE_PREFIX", list.data(), static_cast<DWORD>(list.size()));
        if (len >= list.size())
        {
            list.resize(len);
            len = pGetEnvironmentVariableW(L"RADLINE_PRIVATE_PREFIX", list.data(), static_cast<DWORD>(list.size()));
        }
        if (len == 0 || len >= list.size())
            list = DefaultPrivatePrefixes;
        else
            list.resize(len);

        std::vector<std::wstring> prefixes;
        size_t begin = 0;
        while (begin <= list.size())
        {
            size_t end = list.find(L';', begin);
            if (end == std::wstring::npos)
                end = list.size();
            if (end > begin)
                prefixes.push_back(list.substr(begin, end - begin));
            begin = end + 1;
        }
        return prefixes;
    }

    // var is NAME=value: whether NAME begins with one of the prefixes, in any case
    bool IsPrivate(LPCWCH var, const std::vector<std::wstring>& prefixes)
    {
        for (const std::wstring& prefix : prefixes)
            if (_wcsnicmp(var, prefix.c_str(), prefix.size()) == 0)
                return true;
        return false;
    }

    // An environment block (NAME=value\0...\0) without the private variables, or empty if it has none
    std::vector<wchar_t> WithoutPrivate(LPCWCH block, const std::vector<std::wstring>& prefixes)
    {
        bool any = false;
        for (LPCWCH p = block; *p != L'\0' && !any; p += wcslen(p) + 1)
            any = IsPrivate(p, prefixes);
        if (!any)
            return {};

        std::vector<wchar_t> out;
        for (LPCWCH p = block; *p != L'\0'; p += wcslen(p) + 1)
            if (!IsPrivate(p, prefixes))    // the =C:=C:\folder entries for each drive's folder are kept
                out.insert(out.end(), p, p + wcslen(p) + 1);
        if (out.empty())
            out.push_back(L'\0');   // an empty block is two nulls
        out.push_back(L'\0');
        return out;
    }

    bool IsPipe(DWORD nStdHandle)
    {
        const HANDLE h = GetStdHandle(nStdHandle);
        return h != NULL && h != INVALID_HANDLE_VALUE && GetFileType(h) == FILE_TYPE_PIPE;
    }

    // A cmd that this cmd starts to do part of its own work, which keeps the private variables:
    // - FOR /F's ('command'): "<ComSpec> /c command", run as the program <ComSpec>, with its output
    //   read through the standard handles cmd gives it.
    // - each side of a pipe that is a cmd command (echo hello|echo foo): "<ComSpec>  /S /D /c" command"",
    //   run as <ComSpec> while cmd's own standard input or output is the pipe.
    // A cmd typed at the prompt, even as its full path, is started with two spaces before /c and no
    // standard handles; typed as the pipe's text, it isn't in a pipe.
    bool IsCmdPart(LPCWSTR lpApplicationName, LPCWSTR lpCommandLine, const STARTUPINFOW* lpStartupInfo)
    {
        if (lpApplicationName == nullptr || lpCommandLine == nullptr || lpStartupInfo == nullptr
            || _wcsicmp(PathFindFileNameW(lpApplicationName), L"cmd.exe") != 0)
            return false;
        const size_t len = wcslen(lpApplicationName);
        if (_wcsnicmp(lpCommandLine, lpApplicationName, len) != 0)
            return false;
        const LPCWSTR args = lpCommandLine + len;
        if (wcsncmp(args, L" /c ", 4) == 0)
            return (lpStartupInfo->dwFlags & STARTF_USESTDHANDLES) != 0;
        if (wcsncmp(args, L"  /S /D /c\"", 11) == 0)
            return IsPipe(STD_INPUT_HANDLE) || IsPipe(STD_OUTPUT_HANDLE);
        return false;
    }

    // Points lpEnvironment at block, a copy of the child's environment without the private variables.
    // A null lpEnvironment means the child inherits cmd's environment. An ANSI block is left alone.
    void FilterEnvironment(LPVOID& lpEnvironment, DWORD& dwCreationFlags, std::vector<wchar_t>& block)
    {
        const std::vector<std::wstring> prefixes = PrivatePrefixes();
        if (prefixes.empty())
            return;
        if (lpEnvironment == nullptr)
        {
            const LPWCH env = GetEnvironmentStringsW();
            if (env == nullptr)
                return;
            block = WithoutPrivate(env, prefixes);
            FreeEnvironmentStringsW(env);
        }
        else if (dwCreationFlags & CREATE_UNICODE_ENVIRONMENT)
            block = WithoutPrivate(static_cast<LPCWCH>(lpEnvironment), prefixes);
        if (!block.empty())
        {
            lpEnvironment = block.data();
            dwCreationFlags |= CREATE_UNICODE_ENVIRONMENT;
        }
    }
}

BOOL WINAPI RadCreateProcessW(
    _In_opt_ LPCWSTR lpApplicationName,
    _Inout_opt_ LPWSTR lpCommandLine,
    _In_opt_ LPSECURITY_ATTRIBUTES lpProcessAttributes,
    _In_opt_ LPSECURITY_ATTRIBUTES lpThreadAttributes,
    _In_ BOOL bInheritHandles,
    _In_ DWORD dwCreationFlags,
    _In_opt_ LPVOID lpEnvironment,
    _In_opt_ LPCWSTR lpCurrentDirectory,
    _In_ LPSTARTUPINFOW lpStartupInfo,
    _Out_ LPPROCESS_INFORMATION lpProcessInformation
)
{
    std::vector<wchar_t> block;
    if (!IsCmdPart(lpApplicationName, lpCommandLine, lpStartupInfo))
        FilterEnvironment(lpEnvironment, dwCreationFlags, block);
    return pOrigCreateProcessW(lpApplicationName, lpCommandLine, lpProcessAttributes, lpThreadAttributes,
        bInheritHandles, dwCreationFlags, lpEnvironment, lpCurrentDirectory, lpStartupInfo, lpProcessInformation);
}

BOOL WINAPI RadCreateProcessAsUserW(
    _In_opt_ HANDLE hToken,
    _In_opt_ LPCWSTR lpApplicationName,
    _Inout_opt_ LPWSTR lpCommandLine,
    _In_opt_ LPSECURITY_ATTRIBUTES lpProcessAttributes,
    _In_opt_ LPSECURITY_ATTRIBUTES lpThreadAttributes,
    _In_ BOOL bInheritHandles,
    _In_ DWORD dwCreationFlags,
    _In_opt_ LPVOID lpEnvironment,
    _In_opt_ LPCWSTR lpCurrentDirectory,
    _In_ LPSTARTUPINFOW lpStartupInfo,
    _Out_ LPPROCESS_INFORMATION lpProcessInformation
)
{
    std::vector<wchar_t> block;
    if (!IsCmdPart(lpApplicationName, lpCommandLine, lpStartupInfo))
        FilterEnvironment(lpEnvironment, dwCreationFlags, block);
    return pOrigCreateProcessAsUserW(hToken, lpApplicationName, lpCommandLine, lpProcessAttributes, lpThreadAttributes,
        bInheritHandles, dwCreationFlags, lpEnvironment, lpCurrentDirectory, lpStartupInfo, lpProcessInformation);
}
