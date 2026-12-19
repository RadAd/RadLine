#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <vector>
#include <string>
#include <Windows.h>

template <size_t size>
inline DWORD GetCurrentDirectoryA(CHAR(&rBuffer)[size])
{
    return GetCurrentDirectoryA(size, rBuffer);
}

template <size_t size>
inline DWORD GetCurrentDirectoryW(WCHAR(&rBuffer)[size])
{
    return GetCurrentDirectoryW(size, rBuffer);
}

// Returns the length, or 0 with an empty buffer when the variable isn't set or doesn't fit
// (GetEnvironmentVariableW then returns the size needed, which is past the end of the buffer)
template <size_t size>
inline DWORD GetEnvironmentVariableW(LPCWSTR lpName, WCHAR (&rBuffer)[size])
{
    const DWORD len = GetEnvironmentVariableW(lpName, rBuffer, size);
    if (len == 0 || len >= size)
    {
        rBuffer[0] = L'\0';
        return 0;
    }
    rBuffer[len] = L'\0';
    return len;
}

inline DWORD GetEnvironmentVariableW(LPCWSTR lpName, std::vector<wchar_t>& buffer)
{
    return GetEnvironmentVariableW(lpName, buffer.data(), (DWORD) buffer.size());
}

inline DWORD GetEnvironmentVariableA(LPCSTR lpName, std::vector<char>& buffer)
{
    return GetEnvironmentVariableA(lpName, buffer.data(), (DWORD)buffer.size());
}

inline int GetEnvironmentInt(LPCWSTR name, int def = 0)
{
    wchar_t value[100] = L"";
    if (GetEnvironmentVariableW(name, value) != 0)
        return _wtoi(value);
    else
        return def;
}

// Return the length (not including the terminating null), or 0 with an empty buffer when it fails
// or doesn't fit. ExpandEnvironmentStrings returns the size including the terminating null,
// which when it doesn't fit is the size needed, past the end of the buffer.
template <size_t size>
inline DWORD ExpandEnvironmentStringsA(LPCSTR lpSrc, CHAR(&rBuffer)[size])
{
    const DWORD len = ExpandEnvironmentStringsA(lpSrc, rBuffer, size);
    if (len == 0 || len > size)
    {
        rBuffer[0] = '\0';
        return 0;
    }
    return len - 1;
}

template <size_t size>
inline DWORD ExpandEnvironmentStringsW(LPCWSTR lpSrc, WCHAR(&rBuffer)[size])
{
    const DWORD len = ExpandEnvironmentStringsW(lpSrc, rBuffer, size);
    if (len == 0 || len > size)
    {
        rBuffer[0] = L'\0';
        return 0;
    }
    return len - 1;
}

// Expand in place
// Returns the length (not including the terminating null), or 0 if it doesn't fit or fails, in which case lpSrc is unchanged
inline DWORD ExpandEnvironmentStrings(_Inout_ LPWSTR lpSrc, _In_ DWORD nSize)
{
    std::vector<WCHAR> buffer(nSize);
    const DWORD ret = ExpandEnvironmentStringsW(lpSrc, buffer.data(), nSize);
    if (ret == 0 || ret > nSize)
        return 0;
    wmemcpy_s(lpSrc, nSize, buffer.data(), ret);
    return ret - 1;
}

inline CONSOLE_SCREEN_BUFFER_INFO GetConsoleScreenBufferInfo(const HANDLE hStdOutput)
{
    CONSOLE_SCREEN_BUFFER_INFO csbi = {};
    GetConsoleScreenBufferInfo(hStdOutput, &csbi);
    return csbi;
}

inline COORD GetConsoleCursorPosition(const HANDLE hStdOutput)
{
    const CONSOLE_SCREEN_BUFFER_INFO csbi = GetConsoleScreenBufferInfo(hStdOutput);
    return csbi.dwCursorPosition;
}

inline COORD normalize(COORD p, SHORT cols)
{
    while (p.X < 0)
    {
        p.X += cols;
        --p.Y;
    }
    p.Y += p.X / cols;
    p.X %= cols;
    return p;
}

inline COORD Add(COORD p, SHORT d, SHORT cols)
{
    p.X += d;
    return normalize(p, cols);
}

inline SHORT Diff(COORD a, COORD b, SHORT cols)
{
    return a.X - b.X + (a.Y - b.Y) * cols;
}

inline bool operator==(const COORD& a, const COORD& p)
{
    return a.X == p.X && a.Y == p.Y;
}

inline void EasyWriteChar(const HANDLE hStdOutput, WCHAR c)
{
    DWORD written = 0;
    WriteConsoleW(hStdOutput, &c, 1, &written, nullptr);
}

inline void EasyWriteString(const HANDLE hStdOutput, LPCWCHAR s)
{
    DWORD written = 0;
    WriteConsoleW(hStdOutput, s, (DWORD) wcslen(s), &written, nullptr);
}

inline void EasyWriteFormat(const HANDLE hStdOutput, LPCWCHAR format, ...)
{
    va_list args;
    va_start(args, format);
    va_list args_copy;
    va_copy(args_copy, args);
    // Size the buffer to the formatted length, a fixed buffer would call the invalid parameter handler on long messages
    const int required = _vscwprintf(format, args_copy);
    va_end(args_copy);
    if (required > 0)
    {
        std::vector<WCHAR> buffer(required + 1);
        const int len = _vsnwprintf_s(buffer.data(), buffer.size(), _TRUNCATE, format, args);
        if (len > 0)
        {
            DWORD written = 0;
            WriteConsoleW(hStdOutput, buffer.data(), len, &written, nullptr);
        }
    }
    va_end(args);
}

//std::vector<std::wstring> findAlias(const std::wstring& s);
//std::wstring getAlias(const std::wstring& s);
//std::vector<std::wstring> findRegKey(const std::wstring& s);
