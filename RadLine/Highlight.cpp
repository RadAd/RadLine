#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "Highlight.h"

#include <shlwapi.h>
#include <cwctype>
#include <algorithm>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
    // Foreground colours: the background of the console's attribute is kept
    const WORD ColorCommand  = FOREGROUND_GREEN | FOREGROUND_INTENSITY;                     // a program or script that was found
    const WORD ColorBuiltin  = FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;   // an internal command, alias, keyword or label
    const WORD ColorMissing  = FOREGROUND_RED | FOREGROUND_INTENSITY;                       // a command that wasn't found
    const WORD ColorString   = FOREGROUND_RED | FOREGROUND_GREEN;                           // "quoted"
    const WORD ColorVariable = FOREGROUND_RED | FOREGROUND_BLUE | FOREGROUND_INTENSITY;     // %VAR% !VAR! %1 %~dp0 %%i
    const WORD ColorOperator = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY;    // & && | || > >> < 2>&1 ( ) @ ^
    const WORD ColorComment  = FOREGROUND_INTENSITY;                                        // rem ...  :: ...
    const WORD ColorOption   = FOREGROUND_GREEN | FOREGROUND_BLUE;                          // /b -v --name /out: -name= (dark cyan: bright blue is hard to read on black)
    const WORD ColorPath     = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY; // an existing file or folder

    const wchar_t* const Builtins[] = {
        L"assoc", L"break", L"call", L"cd", L"chdir", L"cls", L"color", L"copy", L"date", L"del", L"dir", L"dpath",
        L"echo", L"endlocal", L"erase", L"exit", L"for", L"ftype", L"goto", L"if", L"keys", L"md", L"mkdir", L"mklink",
        L"move", L"path", L"pause", L"popd", L"prompt", L"pushd", L"rd", L"rem", L"ren", L"rename", L"rmdir", L"set",
        L"setlocal", L"shift", L"start", L"time", L"title", L"type", L"ver", L"verify", L"vol",
    };

    struct Cache
    {
        bool loaded = false;
        std::vector<std::wstring> folders;      // where cmd looks for a command, in order
        std::vector<std::wstring> pathext;
        std::unordered_map<std::wstring, WORD> commands;    // lower case command -> its colour
        std::unordered_map<std::wstring, bool> paths;       // lower case path -> it exists
    };
    Cache g_cache;

    std::wstring ToLower(std::wstring s)
    {
        for (wchar_t& c : s)
            c = (wchar_t) std::towlower(c);
        return s;
    }

    std::wstring GetEnv(LPCWSTR name)
    {
        std::wstring value(256, L'\0');
        DWORD len = GetEnvironmentVariableW(name, value.data(), (DWORD) value.size());
        if (len >= value.size())
        {
            value.resize(len);
            len = GetEnvironmentVariableW(name, value.data(), (DWORD) value.size());
            if (len >= value.size())
                len = 0;
        }
        value.resize(len);
        return value;
    }

    std::vector<std::wstring> SplitList(const std::wstring& s)
    {
        std::vector<std::wstring> parts;
        size_t b = 0;
        while (b <= s.size())
        {
            size_t e = s.find(L';', b);
            if (e == std::wstring::npos)
                e = s.size();
            std::wstring part = s.substr(b, e - b);
            part.erase(std::remove(part.begin(), part.end(), L'"'), part.end());
            if (!part.empty())
                parts.push_back(part);
            b = e + 1;
        }
        return parts;
    }

    void LoadSearch()
    {
        if (g_cache.loaded)
            return;
        g_cache.loaded = true;
        g_cache.folders.clear();
        if (NeedCurrentDirectoryForExePathW(L"x"))   // cmd looks in the current folder first, unless turned off
            g_cache.folders.push_back(L".");
        for (const std::wstring& f : SplitList(GetEnv(L"PATH")))
            g_cache.folders.push_back(f);
        g_cache.pathext = SplitList(GetEnv(L"PATHEXT"));
        if (g_cache.pathext.empty())
            g_cache.pathext = { L".COM", L".EXE", L".BAT", L".CMD" };
    }

    bool IsFile(const std::wstring& path)
    {
        const DWORD attr = GetFileAttributesW(path.c_str());
        return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
    }

    bool HasExtension(const std::wstring& path)
    {
        const size_t dot = path.find_last_of(L'.');
        const size_t sep = path.find_last_of(L"\\/:");
        return dot != std::wstring::npos && (sep == std::wstring::npos || dot > sep) && dot + 1 < path.size();
    }

    // path as typed, or a folder from PATH with the name added: as is when it has an extension
    // (cmd opens any file through its association), then with each PATHEXT extension
    bool FindCommandFile(const std::wstring& path)
    {
        if (HasExtension(path) && IsFile(path))
            return true;
        for (const std::wstring& ext : g_cache.pathext)
            if (IsFile(path + ext))
                return true;
        return false;
    }

    // The internal command name at the start of a word: cmd also accepts some punctuation
    // straight after it (echo. cd.. cd\ echo:)
    std::wstring CommandHead(const std::wstring& lower)
    {
        return lower.substr(0, lower.find_first_of(L".\\/(=,;+[]:"));
    }

    bool IsBuiltin(const std::wstring& lower)
    {
        const std::wstring head = CommandHead(lower);
        for (const wchar_t* b : Builtins)
            if (head == b)
                return true;
        return false;
    }

    bool IsAlias(const std::wstring& name)
    {
        static wchar_t exe[MAX_PATH] = L"";
        if (exe[0] == L'\0')
        {
            wchar_t module[MAX_PATH] = L"";
            GetModuleFileNameW(NULL, module, ARRAYSIZE(module));
            wcscpy_s(exe, PathFindFileNameW(module));
        }
        std::wstring source = name;
        wchar_t target[1024];
        return GetConsoleAliasW(source.data(), target, sizeof(target), exe) != 0;
    }

    // A path on another computer: \\server\share or //server/share, or on a mapped network drive
    // (a relative path is on the current folder's drive). Checking whether a file is there can
    // take seconds when the server doesn't answer, too long to do as each key is typed.
    bool IsNetworkPath(const std::wstring& path)
    {
        const auto IsSlash = [](wchar_t c) { return c == L'\\' || c == L'/'; };
        if (path.size() >= 2 && IsSlash(path[0]) && IsSlash(path[1]))
            return true;
        wchar_t root[] = L"?:\\";
        if (path.size() >= 2 && std::iswalpha(path[0]) && path[1] == L':')
            root[0] = path[0];
        else
        {
            wchar_t current[MAX_PATH];
            const DWORD len = GetCurrentDirectoryW(ARRAYSIZE(current), current);
            if (len == 0 || len >= ARRAYSIZE(current))
                return true;    // can't tell, so don't risk it
            if (len >= 2 && IsSlash(current[0]) && IsSlash(current[1]))
                return true;
            root[0] = current[0];
        }
        return GetDriveTypeW(root) == DRIVE_REMOTE;
    }

    WORD LookUpCommand(const std::wstring& name, const std::wstring& lower)
    {
        if (IsBuiltin(lower))
            return ColorBuiltin;
        if (lower.size() == 2 && std::iswalpha(lower[0]) && lower[1] == L':')   // change drive
            return ColorBuiltin;
        if (IsAlias(name))
            return ColorBuiltin;

        LoadSearch();
        if (name.find_first_of(L"\\/:") != std::wstring::npos)  // a path: not searched for
        {
            if (IsNetworkPath(name))
                return 0;   // not checked: left uncoloured
            return FindCommandFile(name) ? ColorCommand : ColorMissing;
        }
        bool skipped = false;
        for (const std::wstring& folder : g_cache.folders)
        {
            if (IsNetworkPath(folder))
            {
                skipped = true;
                continue;
            }
            std::wstring path = folder;
            if (path.back() != L'\\' && path.back() != L'/')
                path += L'\\';
            path += name;
            if (FindCommandFile(path))
                return ColorCommand;
        }
        // Not missing for sure when it could be in a network folder that wasn't checked
        return skipped ? 0 : ColorMissing;
    }

    WORD ClassifyCommand(std::wstring name)
    {
        if (name.find(L'%') != std::wstring::npos)
        {
            wchar_t expanded[MAX_PATH * 2];
            const DWORD len = ExpandEnvironmentStringsW(name.c_str(), expanded, ARRAYSIZE(expanded));
            if (len > 0 && len <= ARRAYSIZE(expanded))
                name = expanded;
        }
        if (name.empty())
            return 0;
        const std::wstring lower = ToLower(name);
        const auto it = g_cache.commands.find(lower);
        if (it != g_cache.commands.end())
            return it->second;
        const WORD colour = LookUpCommand(name, lower);
        g_cache.commands.emplace(lower, colour);
        return colour;
    }

    std::wstring ExpandVariables(const std::wstring& s)
    {
        if (s.find(L'%') == std::wstring::npos)
            return s;
        wchar_t expanded[MAX_PATH * 2];
        const DWORD len = ExpandEnvironmentStringsW(s.c_str(), expanded, ARRAYSIZE(expanded));
        return len > 0 && len <= ARRAYSIZE(expanded) ? std::wstring(expanded) : s;
    }

    // A file or folder (or a wildcard matching one), relative to the current folder
    bool PathExists(const std::wstring& word)
    {
        const std::wstring path = ExpandVariables(word);
        if (path.empty() || path.size() >= MAX_PATH)
            return false;
        if (IsNetworkPath(path))
            return false;
        const std::wstring lower = ToLower(path);
        const auto it = g_cache.paths.find(lower);
        if (it != g_cache.paths.end())
            return it->second;
        bool exists = false;
        if (path.find_first_of(L"*?") != std::wstring::npos)
        {
            WIN32_FIND_DATAW fd;
            const HANDLE h = FindFirstFileExW(path.c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, 0);
            if (h != INVALID_HANDLE_VALUE)
            {
                exists = true;
                FindClose(h);
            }
        }
        else
            exists = GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
        g_cache.paths.emplace(lower, exists);
        return exists;
    }

    class Painter
    {
    public:
        Painter(LPCWSTR line, DWORD length, WORD* attributes, WORD defaultAttribute)
            : s(line), n(length), a(attributes), base(WORD(defaultAttribute & ~WORD(0x000F)))
        {
        }

        void Paint(DWORD b, DWORD e, WORD colour)
        {
            if (colour == 0)
                return;
            for (; b < e && b < n; ++b)
                a[b] = base | colour;
        }

        // %VAR% !VAR! %1 %* %~dp0 %%i
        void PaintVariables(DWORD b, const DWORD e)
        {
            while (b < e)
            {
                if (s[b] == L'%' && b + 1 < e)
                {
                    const wchar_t c = s[b + 1];
                    if (c == L'%')
                    {
                        if (b + 2 < e && std::iswalpha(s[b + 2]))
                        {
                            Paint(b, b + 3, ColorVariable);
                            b += 3;
                        }
                        else
                            b += 2;
                        continue;
                    }
                    if (std::iswdigit(c) || c == L'*')
                    {
                        Paint(b, b + 2, ColorVariable);
                        b += 2;
                        continue;
                    }
                    if (c == L'~')
                    {
                        DWORD k = b + 2;
                        while (k < e && std::iswalpha(s[k]))
                            ++k;
                        if (k < e && std::iswdigit(s[k]))
                            ++k;
                        Paint(b, k, ColorVariable);
                        b = k;
                        continue;
                    }
                    DWORD k = b + 1;
                    while (k < e && s[k] != L'%')
                        ++k;
                    if (k < e)
                    {
                        Paint(b, k + 1, ColorVariable);
                        b = k + 1;
                        continue;
                    }
                }
                else if (s[b] == L'!')
                {
                    DWORD k = b + 1;
                    while (k < e && s[k] != L'!')
                        ++k;
                    if (k < e && k > b + 1)
                    {
                        Paint(b, k + 1, ColorVariable);
                        b = k + 1;
                        continue;
                    }
                }
                ++b;
            }
        }

        // An argument: strings, ^ escapes and variables
        void PaintArgument(DWORD b, const DWORD e)
        {
            for (DWORD j = b; j < e;)
            {
                if (s[j] == L'"')
                {
                    const DWORD q = j++;
                    while (j < e && s[j] != L'"')
                        ++j;
                    if (j < e)
                        ++j;
                    Paint(q, j, ColorString);
                }
                else if (s[j] == L'^')
                {
                    Paint(j, j + 1, ColorOperator);
                    j += 2;
                }
                else
                    ++j;
            }
            PaintVariables(b, e);
        }

        // An argument that may be an existing file or folder. word is s[b..e) without quotes and ^
        void PaintPathOrArgument(DWORD b, const DWORD e, const std::wstring& word)
        {
            if (!word.empty() && PathExists(word))
            {
                Paint(b, e, ColorPath);
                PaintVariables(b, e);
            }
            else
                PaintArgument(b, e);
        }

        // An argument that may be an option: /x -x --name, up to and including a : or = before its
        // value, else maybe a path. word is s[b..e) without quotes and ^
        void PaintWord(DWORD b, const DWORD e, const std::wstring& word)
        {
            const bool network = e - b >= 2 && s[b] == L'/' && s[b + 1] == L'/';    // //server/share
            if ((s[b] == L'/' || s[b] == L'-') && !network)
            {
                DWORD k = b + 1;
                while (k < e && s[k] != L':' && s[k] != L'=' && s[k] != L'"' && s[k] != L'%' && s[k] != L'!')
                    ++k;
                if (k < e && (s[k] == L':' || s[k] == L'='))
                    ++k;
                Paint(b, k, ColorOption);
                // The value: its text is known when the option part had no quotes or ^
                if (k < e && word.size() > k - b && word.compare(0, k - b, s + b, k - b) == 0)
                    PaintPathOrArgument(k, e, word.substr(k - b));
                else
                    PaintArgument(k, e);
            }
            else
                PaintPathOrArgument(b, e, word);
        }

        const LPCWSTR s;
        const DWORD n;

    private:
        WORD* const a;
        const WORD base;
    };

    bool IsOneOf(const std::wstring& lower, std::initializer_list<const wchar_t*> words)
    {
        for (const wchar_t* w : words)
            if (lower == w)
                return true;
        return false;
    }
}

void ResetHighlightCache()
{
    g_cache = Cache();
}

void HighlightCommandLine(LPCWSTR line, DWORD length, WORD* attributes, WORD defaultAttribute)
{
    Painter p(line, length, attributes, defaultAttribute);
    const LPCWSTR s = line;
    const DWORD n = length;

    // What the next word is
    bool expectCommand = true;      // a command
    bool redirectTarget = false;    // the file after > or <
    // if [/i] [not] (exist x | defined x | errorlevel n | cmdextversion n | a==b | a op b) command
    enum { IfNone, IfStart, IfPath, IfArgument, IfOperator, IfSecond } ifState = IfNone;
    bool sawIf = false;     // else is a keyword
    bool sawFor = false;    // do is a keyword
    int depth = 0;          // open blocks: ( ... )

    DWORD i = 0;
    while (i < n)
    {
        const wchar_t c = s[i];
        if (c == L' ' || c == L'\t')
        {
            ++i;
            continue;
        }

        // Command separators: & && | ||
        if (c == L'&' || c == L'|')
        {
            const DWORD b = i++;
            if (i < n && s[i] == c)
                ++i;
            p.Paint(b, i, ColorOperator);
            expectCommand = true;
            redirectTarget = false;
            ifState = IfNone;
            sawIf = sawFor = false;
            continue;
        }

        if (expectCommand && (c == L'@' || c == L'('))
        {
            if (c == L'(')
                ++depth;
            p.Paint(i, i + 1, ColorOperator);
            ++i;
            continue;
        }

        if (c == L')' && depth > 0)
        {
            --depth;
            p.Paint(i, i + 1, ColorOperator);
            ++i;
            expectCommand = false;
            continue;
        }

        // Redirection: [n]> [n]>> [n]< and [n]>&m
        {
            DWORD j = i;
            if (std::iswdigit(c) && j + 1 < n && (s[j + 1] == L'>' || s[j + 1] == L'<'))
                ++j;
            if (s[j] == L'>' || s[j] == L'<')
            {
                const wchar_t r = s[j++];
                if (r == L'>' && j < n && s[j] == L'>')
                    ++j;
                bool handle = false;
                if (j + 1 < n && s[j] == L'&' && std::iswdigit(s[j + 1]))
                {
                    j += 2;
                    handle = true;
                }
                p.Paint(i, j, ColorOperator);
                redirectTarget = !handle;
                i = j;
                continue;
            }
        }

        // A word: up to a space or an operator, quotes and ^ escapes are part of it
        const DWORD b = i;
        std::wstring word;
        while (i < n)
        {
            const wchar_t ch = s[i];
            if (ch == L'"')
            {
                ++i;
                while (i < n && s[i] != L'"')
                    word += s[i++];
                if (i < n)
                    ++i;
                continue;
            }
            if (ch == L'^' && i + 1 < n)
            {
                word += s[i + 1];
                i += 2;
                continue;
            }
            if (ch == L' ' || ch == L'\t' || ch == L'&' || ch == L'|' || ch == L'<' || ch == L'>')
                break;
            if (ch == L')' && depth > 0)
                break;
            word += ch;
            ++i;
        }
        const DWORD e = i;
        const std::wstring lower = ToLower(word);

        if (redirectTarget)
        {
            redirectTarget = false;
            p.PaintPathOrArgument(b, e, word);
            continue;
        }

        if (expectCommand)
        {
            expectCommand = false;
            if (s[b] == L':')
            {
                if (b + 1 < n && s[b + 1] == L':')     // :: comment
                {
                    p.Paint(b, n, ColorComment);
                    return;
                }
                p.Paint(b, e, ColorBuiltin);         // :label
                continue;
            }
            const WORD colour = ClassifyCommand(word);
            p.Paint(b, e, colour);
            if (colour == ColorBuiltin)
            {
                const std::wstring head = CommandHead(lower);
                // A switch straight after the command: dir/b (only when the word is as typed, no quotes or ^)
                if (!head.empty() && word.size() == e - b && head.size() < word.size() && word[head.size()] == L'/')
                    p.PaintWord(b + DWORD(head.size()), e, word.substr(head.size()));
                if (head == L"rem")
                {
                    p.Paint(e, n, ColorComment);
                    return;
                }
                if (head == L"if")
                {
                    ifState = IfStart;
                    sawIf = true;
                }
                else if (head == L"for")
                    sawFor = true;
            }
            continue;
        }

        switch (ifState)
        {
        case IfStart:
            if (lower == L"/i")
                p.Paint(b, e, ColorOption);
            else if (lower == L"not")
                p.Paint(b, e, ColorBuiltin);
            else if (IsOneOf(lower, { L"exist", L"defined", L"errorlevel", L"cmdextversion" }))
            {
                p.Paint(b, e, ColorBuiltin);
                ifState = lower == L"exist" ? IfPath : IfArgument;
            }
            else
            {
                p.PaintArgument(b, e);
                const size_t eq = word.find(L"==");
                if (eq == std::wstring::npos)
                    ifState = IfOperator;
                else if (eq + 2 < word.size())      // a==b
                {
                    ifState = IfNone;
                    expectCommand = true;
                }
                else                                // a== b
                    ifState = IfSecond;
            }
            continue;

        case IfPath:
            p.PaintPathOrArgument(b, e, word);
            ifState = IfNone;
            expectCommand = true;
            continue;

        case IfArgument:
        case IfSecond:
            p.PaintArgument(b, e);
            ifState = IfNone;
            expectCommand = true;
            continue;

        case IfOperator:
            if (word == L"==")
            {
                p.Paint(b, e, ColorOperator);
                ifState = IfSecond;
            }
            else if (word.compare(0, 2, L"==") == 0)    // a ==b
            {
                p.PaintArgument(b, e);
                ifState = IfNone;
                expectCommand = true;
            }
            else if (IsOneOf(lower, { L"equ", L"neq", L"lss", L"leq", L"gtr", L"geq" }))
            {
                p.Paint(b, e, ColorBuiltin);
                ifState = IfSecond;
            }
            else
            {
                p.PaintArgument(b, e);
                ifState = IfNone;
            }
            continue;

        case IfNone:
            break;
        }

        if ((sawFor && lower == L"do") || (sawIf && lower == L"else"))
        {
            p.Paint(b, e, ColorBuiltin);
            expectCommand = true;
            continue;
        }

        p.PaintWord(b, e, word);
    }
}
