#pragma once
#include "RadLineReadConsole.h"
#include "DynEnv.h"

#include "Completion.h"
#include "Highlight.h"
#include "WinHelpers.h"
#include "Debug.h"
#include "bufstring.h"

#include <RadReadConsole.h>

#include <wchar.h>
#include <wctype.h>
#include <string>
#include <vector>
#include <deque>

namespace
{
    std::wstring GetEnv(LPCWSTR name, bool orig = false)
    {
        typedef DWORD (WINAPI *FuncGetEnvironmentVariableW)(LPCWSTR, LPWSTR, DWORD);
        const FuncGetEnvironmentVariableW pGetEnvironmentVariableW = orig && pOrigGetEnvironmentVariableW != nullptr
            ? pOrigGetEnvironmentVariableW : static_cast<FuncGetEnvironmentVariableW>(&::GetEnvironmentVariableW);
        std::wstring value(256, L'\0');
        DWORD len = pGetEnvironmentVariableW(name, value.data(), (DWORD) value.size());
        if (len >= value.size())
        {
            value.resize(len);
            len = pGetEnvironmentVariableW(name, value.data(), (DWORD) value.size());
            if (len >= value.size())
                len = 0;
        }
        value.resize(len);
        return value;
    }

    // Quote the command if it is just the path to an existing file (it may contain spaces or parentheses)
    std::wstring QuoteIfFile(const std::wstring& s)
    {
        if (!s.empty() && s.front() != L'"' && GetFileAttributesW(s.c_str()) != INVALID_FILE_ATTRIBUTES)
            return L'"' + s + L'"';
        return s;
    }

    struct CmdChar
    {
        wchar_t c;
        size_t pos;     // Position in the original line, npos if it came from an expanded variable
    };

    // Expand %var% the same as cmd does before parsing, as the parentheses are parsed after expansion
    // (eg %PATH% often contains "Program Files (x86)")
    // Returns false if the expansion can't be determined
    bool ExpandVars(std::wstring_view line, std::vector<CmdChar>& out)
    {
        for (size_t i = 0; i < line.size(); ++i)
        {
            if (line[i] == L'%')
            {
                const size_t e = line.find(L'%', i + 1);
                if (e != std::wstring_view::npos && e > i + 1)
                {
                    std::wstring name(line.substr(i + 1, e - i - 1));
                    // %[cmd]% runs a command and %{lua}% Lua code: don't run them twice, or cut short at a ':' in
                    // them (%[dir c:\]%), or with a ??default (%[git x]??none%). They are RadLine's, not real variables.
                    if (name.front() == L'[' || name.front() == L'{')
                        return false;
                    const size_t colon = name.find(L':');
                    const bool modified = colon != std::wstring::npos;     // %var:~n,m% or %var:a=b%
                    if (modified)
                        name.resize(colon);

                    std::wstring value;
                    if (!name.empty())
                        value = GetEnv(name.c_str(), true);
                    // RadLine dynamic variables (RADLINE_DIR, Lua variables) - cmd will expand these through the hook
                    if (value.empty() && !name.empty())
                        value = GetEnv(name.c_str());
                    // cmd dynamic variables, only used if there isn't a real environment variable
                    if (value.empty() && _wcsicmp(name.c_str(), L"CD") == 0)
                    {
                        // The folder can be longer than MAX_PATH: then the first call returns the size needed
                        value.resize(MAX_PATH);
                        DWORD len = GetCurrentDirectoryW((DWORD) value.size(), value.data());
                        if (len >= value.size())
                        {
                            value.resize(len);
                            len = GetCurrentDirectoryW((DWORD) value.size(), value.data());
                            if (len >= value.size())
                                len = 0;
                        }
                        value.resize(len);
                    }
                    else if (value.empty() && _wcsicmp(name.c_str(), L"CMDCMDLINE") == 0)
                        value = GetCommandLineW();

                    if (!value.empty())
                    {
                        if (modified && value.find_first_of(L"\"()^&|<>%") != std::wstring::npos)
                            return false;
                        for (wchar_t c : value)
                            out.push_back({ c, std::wstring_view::npos });
                        i = e;
                        continue;
                    }
                }
            }
            out.push_back({ line[i], i });
        }
        return true;
    }

    class CmdScanner
    {
    public:
        CmdScanner(const std::vector<CmdChar>& s) : m_s(s) {}

        // Find the ')' that need to be escaped so the command can be wrapped in parentheses
        // Returns false if the command can't be safely wrapped
        bool Scan(std::vector<size_t>& escape)
        {
            enum class Mode { Command, Args, AfterBlock } mode = Mode::Command;
            int depth = 0;

            while (true)
            {
                if (mode == Mode::Command)
                {
                    while (!AtEnd() && wcschr(L" \t;,=@", Peek()) != nullptr)
                        ++m_i;
                    if (AtEnd())
                        break;
                    if (Peek() == L'(')
                    {
                        ++m_i;
                        ++depth;
                        continue;
                    }
                    if (Peek() == L')')
                    {
                        if (depth == 0)
                            return false;
                        ++m_i;
                        --depth;
                        mode = Mode::AfterBlock;
                        continue;
                    }
                    if (IsOperator())
                    {
                        SkipOperator();
                        continue;
                    }

                    std::wstring name;
                    if (!ReadWord(name, L" \t;,=()&|<>"))
                        return false;
                    if (name.empty())
                        return false;

                    if (name[0] == L':')    // Label or :: comment, would swallow the rest of the line
                        return false;
                    if (name.compare(0, 3, L"rem") == 0 && (name.size() == 3 || !iswalnum(name[3])))
                        return false;   // Comment would swallow the rest of the line
                    else if (name == L"if")
                    {
                        if (!ScanIfCondition())
                            return false;
                        mode = Mode::Command;
                    }
                    else if (name == L"for")
                    {
                        if (!ScanForHeader())
                            return false;
                        mode = Mode::Command;
                    }
                    else
                        mode = Mode::Args;
                }
                else if (mode == Mode::Args)
                {
                    bool quote = false;
                    while (!AtEnd())
                    {
                        const wchar_t c = Peek();
                        if (c == L'"')
                            quote = !quote;
                        else if (quote)
                            ;
                        else if (c == L'^')
                        {
                            ++m_i;
                            if (AtEnd())
                                return false;   // Line continuation
                        }
                        else if ((c == L'>' || c == L'<') && Peek(1) == L'&')
                            ++m_i;  // Redirection eg 2>&1
                        else if (IsOperator())
                            break;
                        else if (c == L')')
                        {
                            if (depth > 0)
                                break;
                            // At the top level the ')' is a literal, but it would close the wrapping parentheses so escape it
                            if (m_s[m_i].pos == std::wstring_view::npos)
                                return false;   // From an expanded variable, can't escape it
                            escape.push_back(m_s[m_i].pos);
                        }
                        ++m_i;
                    }
                    if (quote)
                        return false;   // Wrapping ')' would be quoted
                    if (AtEnd())
                        break;
                    if (Peek() == L')')
                    {
                        ++m_i;
                        --depth;
                        mode = Mode::AfterBlock;
                    }
                    else
                    {
                        SkipOperator();
                        mode = Mode::Command;
                    }
                }
                else if (mode == Mode::AfterBlock)
                {
                    SkipSpace();
                    if (AtEnd())
                        break;
                    if (Peek() == L')')
                    {
                        if (depth == 0)
                            return false;
                        ++m_i;
                        --depth;
                    }
                    else if (IsOperator())
                    {
                        SkipOperator();
                        mode = Mode::Command;
                    }
                    else
                    {
                        const size_t save = m_i;
                        std::wstring word;
                        if (!ReadWord(word, L" \t()&|<>"))
                            return false;
                        if (word == L"else")
                            mode = Mode::Command;
                        else
                        {
                            m_i = save;     // eg redirection after the block
                            mode = Mode::Args;
                        }
                    }
                }
            }

            return depth == 0;  // Otherwise cmd will ask for More?
        }

    private:
        bool AtEnd() const { return m_i >= m_s.size(); }
        wchar_t Peek(size_t o = 0) const { return (m_i + o) < m_s.size() ? m_s[m_i + o].c : L'\0'; }

        void SkipSpace()
        {
            while (!AtEnd() && (Peek() == L' ' || Peek() == L'\t'))
                ++m_i;
        }

        bool IsOperator() const { return Peek() == L'&' || Peek() == L'|'; }

        void SkipOperator()
        {
            const wchar_t c = Peek();
            ++m_i;
            if (Peek() == c)
                ++m_i;
        }

        // Reads a word, lower case, respecting quotes and escapes
        // Returns false on a line continuation or an unclosed quote
        bool ReadWord(std::wstring& word, const wchar_t* delims)
        {
            SkipSpace();
            word.clear();
            bool quote = false;
            while (!AtEnd())
            {
                const wchar_t c = Peek();
                if (c == L'"')
                    quote = !quote;
                else if (!quote && c == L'^')
                {
                    ++m_i;
                    if (AtEnd())
                        return false;
                }
                else if (!quote && wcschr(delims, c) != nullptr)
                    break;
                word += (wchar_t) towlower(Peek());
                ++m_i;
            }
            return !quote;
        }

        bool ReadIfWord(std::wstring& word)
        {
            return ReadWord(word, L" \t(&|<>") && !word.empty();
        }

        bool ScanIfCondition()
        {
            std::wstring t;
            if (!ReadIfWord(t))
                return false;
            if (t == L"/i" && !ReadIfWord(t))
                return false;
            if (t == L"not" && !ReadIfWord(t))
                return false;

            if (t == L"exist" || t == L"defined" || t == L"errorlevel" || t == L"cmdextversion")
                return ReadIfWord(t);

            const size_t eq = t.find(L"==");
            if (eq != std::wstring::npos)
                return eq + 2 < t.size() || ReadIfWord(t);    // a==b or a== b

            std::wstring op;
            if (!ReadIfWord(op))
                return false;
            if (op == L"==" || op == L"equ" || op == L"neq" || op == L"lss" || op == L"leq" || op == L"gtr" || op == L"geq")
                return ReadIfWord(t);
            return op.compare(0, 2, L"==") == 0;    // a ==b
        }

        bool ScanForHeader()
        {
            std::wstring t;
            do
            {
                if (!ReadWord(t, L" \t(&|<>") || t.empty())
                    return false;
            } while (t != L"in");

            SkipSpace();
            if (Peek() != L'(')
                return false;
            ++m_i;

            // The set
            bool quote = false;
            while (!AtEnd() && (quote || Peek() != L')'))
            {
                if (Peek() == L'"')
                    quote = !quote;
                else if (!quote && Peek() == L'^')
                    ++m_i;
                ++m_i;
            }
            if (AtEnd())
                return false;
            ++m_i;

            if (!ReadWord(t, L" \t(&|<>") || t != L"do")
                return false;
            return true;
        }

        const std::vector<CmdChar>& m_s;
        size_t m_i = 0;
    };

    // Wrap the command as (pre)&(cmd)&(post) so the pre and post commands run regardless of the command
    // Returns false if it can't be safely wrapped
    bool WrapCommand(std::wstring_view line, const std::wstring& pre, const std::wstring& post, std::wstring& result)
    {
        std::vector<CmdChar> expanded;
        if (!ExpandVars(line, expanded))
            return false;

        std::vector<size_t> escape;
        if (!CmdScanner(expanded).Scan(escape))
            return false;

        std::wstring cmd(line);
        for (auto it = escape.rbegin(); it != escape.rend(); ++it)
            cmd.insert(*it, 1, L'^');

        result.clear();
        if (!pre.empty())
            result += L"(" + QuoteIfFile(pre) + L")&";
        result += L"(" + cmd + L")";
        if (!post.empty())
            result += L"&(" + QuoteIfFile(post) + L")";
        return true;
    }

    // A message from cmd's message table, so it is in the user's language.
    // The fallback when it isn't a short one line message: not cmd, or a version where the id is something else
    std::wstring CmdMessage(DWORD id, const wchar_t* fallback)
    {
        std::wstring s;
        LPWSTR p = nullptr;
        if (FormatMessageW(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_IGNORE_INSERTS,
                GetModuleHandleW(nullptr), id, 0, reinterpret_cast<LPWSTR>(&p), 0, nullptr) != 0 && p != nullptr)
        {
            s = p;
            LocalFree(p);
        }
        if (s.empty() || s.size() > 80 || s.find_first_of(L"\r\n%") != std::wstring::npos)
            s = fallback;
        DebugOut(TEXT("RadLine cmd message 0x%04x \"%s\"\n"), id, s.c_str());
        return s;
    }

    // cmd's "More? " prompt for a command that continues on the next line
    const std::wstring& MorePrompt()
    {
        static const std::wstring more = CmdMessage(0x2352, L"More? ");
        return more;
    }

    // cmd's "Terminate batch job (Y/N)? " prompt after Ctrl+C in a batch file
    const std::wstring& TerminateBatchPrompt()
    {
        static const std::wstring terminate = CmdMessage(0x237B, L"Terminate batch job (Y/N)? ");
        return terminate;
    }

    // The letter cmd takes as yes at its (Y/N) prompts: J in German, O in French...
    // cmd's message is the letters for no and yes ("NY")
    wchar_t YesLetter()
    {
        static const wchar_t yes = []
        {
            const std::wstring ny = CmdMessage(0x2328, L"NY");
            return ny.size() == 2 && iswalpha(ny[0]) && iswalpha(ny[1]) ? ny[1] : L'Y';
        }();
        return yes;
    }

    // Whether the text just before the cursor is s: a prompt cmd has written
    bool BeforeCursor(HANDLE hOutput, const std::wstring& s)
    {
        std::vector<WCHAR> buf(s.size());
        const CONSOLE_SCREEN_BUFFER_INFO csbi = GetConsoleScreenBufferInfo(hOutput);
        const COORD pos = Add(csbi.dwCursorPosition, -(SHORT) buf.size(), csbi.dwSize.X);

        DWORD read = 0;
        ReadConsoleOutputCharacterW(hOutput, buf.data(), (DWORD) buf.size(), pos, &read);
        return read == buf.size() && wcsncmp(buf.data(), s.c_str(), buf.size()) == 0;
    }

    // RADLINE_PREPOST_LINES (the default): lines to give cmd for its next command reads, instead of reading from the console
    std::deque<std::wstring> g_queuedLines;

    // Whether echo is off at the prompt. cmd doesn't tell, so RadLine follows the "echo off" and "echo on"
    // commands typed at the prompt (a batch file's echo state is put back when it ends).
    // The post command line restores it, rather than always turning echo on.
    bool g_echoOff = false;

    // Follow an "echo off" or "echo on" command in the line: at the start, or after &, |, ( or @
    void TrackEcho(std::wstring_view line)
    {
        auto isSpace = [](wchar_t c) { return c == L' ' || c == L'\t'; };
        auto startsWith = [](std::wstring_view s, std::wstring_view w) {
            return s.size() >= w.size() && _wcsnicmp(s.data(), w.data(), w.size()) == 0;
        };
        auto endsWord = [&](std::wstring_view s, size_t n) {
            return s.size() == n || isSpace(s[n]) || wcschr(L"&|)\r\n", s[n]) != nullptr;
        };

        bool atCommand = true;
        bool inQuote = false;
        for (size_t i = 0; i < line.size(); ++i)
        {
            const wchar_t c = line[i];
            if (c == L'"')
            {
                inQuote = !inQuote;
                atCommand = false;
            }
            else if (inQuote)
                ;
            else if (c == L'^')
            {
                ++i;    // the next character is literal
                atCommand = false;
            }
            else if (c == L'&' || c == L'|' || c == L'(')
                atCommand = true;
            else if (isSpace(c) || c == L'@')
                ;
            else if (atCommand)
            {
                atCommand = false;
                std::wstring_view rest = line.substr(i);
                if (startsWith(rest, L"echo") && rest.size() > 4 && isSpace(rest[4]))
                {
                    size_t j = 4;
                    while (j < rest.size() && isSpace(rest[j]))
                        ++j;
                    rest = rest.substr(j);
                    if (startsWith(rest, L"off") && endsWord(rest, 3))
                        g_echoOff = true;
                    else if (startsWith(rest, L"on") && endsWord(rest, 2))
                        g_echoOff = false;
                }
            }
        }
    }
}

WCHAR* FindMaskedChar(WCHAR* s, DWORD nSize, ULONG uMask)
{
    for (DWORD i = 0; i < nSize; ++i)
    {
        if (s[i] <= 0x1F && (uMask & (1 << s[i])))
            return s + i;
    }
    return nullptr;
}

extern "C" {
    decltype(&ReadConsoleW) pOrigReadConsoleW = nullptr;

    // Designed to replace ReadConsoleW
    __declspec(dllexport)
        BOOL WINAPI RadLineReadConsoleW(
            _In_     HANDLE  hConsoleInput,
            _Out_    LPVOID  lpBuffer,
            _In_     DWORD   nNumberOfCharsToRead,
            _Out_    LPDWORD lpNumberOfCharsRead,
            _In_opt_ PCONSOLE_READCONSOLE_CONTROL pInputControl
        )
    {
        DebugOut(TEXT("RadLine RadLineReadConsoleW 0x%08p 0x%p %d 0x%p 0x%p\n"), hConsoleInput, lpBuffer, nNumberOfCharsToRead, lpNumberOfCharsRead, pInputControl);

        // Some console functions call ReadConsoleW internally (ie WriteConsoleInputW on Windows 10),
        // which would recurse back into here, so pass any nested call straight through
        thread_local bool s_inReadConsole = false;
        if (s_inReadConsole)
        {
            DebugOut(TEXT("RadLine   RadLineReadConsoleW Reentrant\n"));
            return pOrigReadConsoleW(hConsoleInput, lpBuffer, nNumberOfCharsToRead, lpNumberOfCharsRead, pInputControl);
        }
        struct ReentrancyGuard
        {
            bool& flag;
            explicit ReentrancyGuard(bool& f) : flag(f) { flag = true; }
            ~ReentrancyGuard() { flag = false; }
            ReentrancyGuard(const ReentrancyGuard&) = delete;
            ReentrancyGuard& operator=(const ReentrancyGuard&) = delete;
        } guard(s_inReadConsole);

        if (lpNumberOfCharsRead != nullptr)
            DebugOut(TEXT("RadLine   NumberOfCharsRead %u\n"), *lpNumberOfCharsRead);
        if (pInputControl != nullptr)
            DebugOut(TEXT("RadLine   PCONSOLE_READCONSOLE_CONTROL %d %d 0x%08x 0x%08x\n"), pInputControl->nLength, pInputControl->nInitialChars, pInputControl->dwCtrlWakeupMask, pInputControl->dwControlKeyState);

        const int enabled = GetEnvironmentInt(L"RADLINE", 2);

        const HANDLE hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);

        if (GetFileType(hConsoleInput) != FILE_TYPE_CHAR || GetFileType(hStdOutput) != FILE_TYPE_CHAR)
        {
            return pOrigReadConsoleW(hConsoleInput, lpBuffer, nNumberOfCharsToRead, lpNumberOfCharsRead, pInputControl);
        }
        else if (nNumberOfCharsToRead == 1)
        {
            DebugOut(TEXT("RadLine   RadLineReadConsoleW Orig\n"));

            // Given to cmd one character at a time, from the end: yes, then Enter
            static const WCHAR response[] = { L'\n', L'\r', YesLetter(), L'\0' };
            static int response_count = 0;

            if (response_count == 0)
            {
                if (GetEnvironmentInt(L"RADLINE_AUTO_TERMINATE_BATCH") && BeforeCursor(hStdOutput, TerminateBatchPrompt()))
                    response_count = ARRAYSIZE(response) - 1;
            }

            if (response_count > 0)
            {
                WCHAR* pStr = reinterpret_cast<TCHAR*>(lpBuffer);
                --response_count;
                pStr[0] = response[response_count];
                *lpNumberOfCharsRead = 1;

                DWORD written = 0;
                WriteConsoleW(hStdOutput, lpBuffer, 1, &written, nullptr);

                return TRUE;
            }
            else
                return pOrigReadConsoleW(hConsoleInput, lpBuffer, nNumberOfCharsToRead, lpNumberOfCharsRead, pInputControl);
        }
        else if (enabled >= 1
            && pInputControl != nullptr && pInputControl->dwCtrlWakeupMask != 0
            && lpNumberOfCharsRead != nullptr)
        {
            DebugOut(TEXT("RadLine   RadLineReadConsoleW 1\n"));

            const bool ismore = BeforeCursor(hStdOutput, MorePrompt());

            // A queued line from RADLINE_PREPOST_LINES: give it to cmd's next command read.
            // Not to a "More? " read (the rest of a multi-line command comes from the user)
            // or a "set /p" read (nNumberOfCharsToRead == 1023)
            if (!g_queuedLines.empty() && !ismore && nNumberOfCharsToRead != 1023)
            {
                const std::wstring queued = std::move(g_queuedLines.front());
                g_queuedLines.pop_front();
                if (queued.size() < nNumberOfCharsToRead)
                {
                    DebugOut(TEXT("RadLine   Queued line %s"), queued.c_str());
                    WCHAR* const pStr = reinterpret_cast<WCHAR*>(lpBuffer);
                    wmemcpy_s(pStr, nNumberOfCharsToRead, queued.data(), queued.size());
                    *lpNumberOfCharsRead = static_cast<DWORD>(queued.size());
                    return TRUE;
                }
            }

            // Assume first character is the completion character
            unsigned long t = 0;
            _BitScanForward(&t, pInputControl->dwCtrlWakeupMask);
            const WCHAR c = (WCHAR) t;

            BOOL r = TRUE;
            BOOL complete = FALSE;
            Extra extra = {};

            CONSOLE_READCONSOLE_CONTROL LocalInputControl = *pInputControl;
            const struct {} pInputControl = {}; // Hide variable
            LocalInputControl.dwCtrlWakeupMask |= 1 << ('e' - 'a' + 1); // Ctrl+e

            if (enabled == 2)
            {
                // Syntax highlighting in RadReadConsole, unless RADLINE_HIGHLIGHT=0.
                // Not for "set /p" (nNumberOfCharsToRead == 1023) or a "More? " line: they aren't commands
                const bool highlight = GetEnvironmentInt(L"RADLINE_HIGHLIGHT", 1) != 0
                    && nNumberOfCharsToRead != 1023 && !ismore;
                RadSetHighlight(highlight ? HighlightCommandLine : nullptr);
                ResetHighlightCache();  // PATH or the current folder may have changed since the last line
            }

            while (TRUE)
            {
                if (enabled == 2)
                    r = RadReadConsole(hConsoleInput, lpBuffer, nNumberOfCharsToRead, lpNumberOfCharsRead, &LocalInputControl);
                else
                    r = pOrigReadConsoleW(hConsoleInput, lpBuffer, nNumberOfCharsToRead, lpNumberOfCharsRead, &LocalInputControl);

                CleanUpExtra(hStdOutput, &extra);

                if (!r)
                    break;

                WCHAR* const pStr = reinterpret_cast<TCHAR*>(lpBuffer);

                size_t CursorOffset = 0;
                while (CursorOffset < *lpNumberOfCharsRead)
                {
                    if (pStr[CursorOffset] < 32 && (1 << pStr[CursorOffset]) & LocalInputControl.dwCtrlWakeupMask)
                        break;
                    ++CursorOffset;
                }

                if (CursorOffset >= *lpNumberOfCharsRead)
                {
                    complete = TRUE;
                    break;
                }

                WCHAR* const pChar = pStr + CursorOffset;
                const WCHAR cChar = *pChar;

                // Looks like a bug but the tab character overwrites instead of inserts, but the length is still increased by one
                const CONSOLE_SCREEN_BUFFER_INFO csbi = GetConsoleScreenBufferInfo(hStdOutput);
                COORD startpos = Add(csbi.dwCursorPosition, -(SHORT) CursorOffset, csbi.dwSize.X);
                DWORD read = 0;
                ReadConsoleOutputCharacter(hStdOutput, pChar, 1, csbi.dwCursorPosition, &read);
                --*lpNumberOfCharsRead;

                if (cChar == c)
                {
                    bufstring line(pStr, nNumberOfCharsToRead, *lpNumberOfCharsRead);
                    try
                    {
                        Complete(hStdOutput, line, &CursorOffset, &extra, csbi.dwSize);
                    }
                    catch (const std::exception& e)
                    {
                        // Don't let an exception escape into cmd.exe: keep the line as it is
                        DebugOut(TEXT("RadLine Complete exception %S\n"), e.what());
                        if (CursorOffset > line.length())
                            CursorOffset = line.length();
                    }
                    LocalInputControl.nInitialChars = (ULONG) line.length();
                }
                else if (cChar == ('e' - 'a' + 1))
                {
                    // %CD% is cmd's own, which ExpandEnvironmentStrings doesn't know: set it for the expansion, unless
                    // there is a CD variable already, which cmd uses instead too (and must be kept)
                    const bool setCD = GetEnvironmentVariableW(L"CD", nullptr, 0) == 0;
                    if (setCD)
                    {
                        wchar_t CurrentDirectory[MAX_PATH] = L"";
                        GetCurrentDirectoryW(CurrentDirectory);
                        SetEnvironmentVariableW(L"CD", CurrentDirectory);
                    }

                    pStr[*lpNumberOfCharsRead] = L'\0';
                    const DWORD len = ExpandEnvironmentStrings(pStr, nNumberOfCharsToRead);
                    // If it doesn't fit leave the line unchanged
                    LocalInputControl.nInitialChars = len != 0 ? len : *lpNumberOfCharsRead;

                    if (setCD)
                        SetEnvironmentVariableW(L"CD", nullptr);

                    if (CursorOffset != 0)
                        SetConsoleCursorPosition(hStdOutput, startpos);

                    WriteConsole(hStdOutput, pStr, LocalInputControl.nInitialChars, nullptr, 0);
                    CursorOffset = LocalInputControl.nInitialChars;
                }
                else
                {
                    ++*lpNumberOfCharsRead;
                    LocalInputControl.nInitialChars = *lpNumberOfCharsRead;
                    *pChar = cChar;
                    break;
                }

                // Complete (DisplayMessage/MakeRoom or wrapping past the bottom) and WriteConsole can scroll the buffer,
                // the cursor is left at CursorOffset so recalculate startpos from it
                startpos = Add(GetConsoleCursorPosition(hStdOutput), -(SHORT) CursorOffset, csbi.dwSize.X);

                // Leave cursor at end of line, pOrigReadConsoleW has no way of starting with the cursor in the middle
                if (LocalInputControl.nInitialChars != CursorOffset)
                {
                    const COORD pos = Add(startpos, (SHORT) LocalInputControl.nInitialChars, csbi.dwSize.X);
                    SetConsoleCursorPosition(hStdOutput, pos);
                }
                assert(GetConsoleCursorPosition(hStdOutput) == Add(startpos, (SHORT) LocalInputControl.nInitialChars, csbi.dwSize.X));

                if (LocalInputControl.nInitialChars != CursorOffset)
                {
                    // Insert left key into input queue to return cursor to correct position
                    const HANDLE hStdInput = GetStdHandle(STD_INPUT_HANDLE);

                    // Fill in a complete key record, conhost misbehaves with wRepeatCount == 0
                    INPUT_RECORD ir[2] = {};
                    for (INPUT_RECORD& r : ir)
                    {
                        r.EventType = KEY_EVENT;
                        r.Event.KeyEvent.wRepeatCount = 1;
                        r.Event.KeyEvent.wVirtualKeyCode = VK_LEFT;
                        r.Event.KeyEvent.wVirtualScanCode = (WORD) MapVirtualKeyW(VK_LEFT, MAPVK_VK_TO_VSC);
                        r.Event.KeyEvent.uChar.UnicodeChar = L'\0';
                        r.Event.KeyEvent.dwControlKeyState = ENHANCED_KEY;
                    }
                    ir[0].Event.KeyEvent.bKeyDown = TRUE;
                    ir[1].Event.KeyEvent.bKeyDown = FALSE;

                    std::vector<INPUT_RECORD> irs;
                    for (size_t i = CursorOffset; i < LocalInputControl.nInitialChars; ++i)
                        irs.insert(irs.end(), std::begin(ir), std::end(ir));

                    DWORD written = 0;
                    if (!irs.empty())
                        WriteConsoleInputW(hStdInput, irs.data(), (DWORD) irs.size(), &written);
                }
            }

            // nNumberOfCharsToRead == 1023 when used for "set /p"
            if (complete && nNumberOfCharsToRead != 1023 && *lpNumberOfCharsRead > 2 && *lpNumberOfCharsRead < nNumberOfCharsToRead
                && GetEnvironmentInt(L"RADLINE_TILDE", 1))
            {
                const wchar_t replace[] = L"%USERPROFILE%";
                // ReadConsoleW doesn't null terminate, bufstring does so the search stays within the line
                bufstring cmd(reinterpret_cast<WCHAR*>(lpBuffer), nNumberOfCharsToRead, *lpNumberOfCharsRead);
                // A ~ is the profile only at the start of an argument: ~, ~\dir, "~\dir", x=~\dir. One inside quoted
                // text (git commit -m "a ~ b") is left alone, so quotes are tracked.
                const auto argStart = [&cmd](size_t j) { return j == 0 || wcschr(L" =", cmd.begin()[j - 1]) != nullptr; };
                bool inQuote = false;
                for (size_t i = 0; i < cmd.length(); ++i)
                {
                    const wchar_t* found = cmd.begin() + i;
                    if (*found == L'"')
                        inQuote = !inQuote;
                    if (*found != L'~')
                        continue;
                    // In quotes only right after the opening quote, which starts the argument
                    const bool atStart = inQuote ? (i >= 1 && found[-1] == L'"' && argStart(i - 1)) : argStart(i);
                    if (atStart && i + 1 < cmd.length() && wcschr(L"\r\\ \"", found[1]) != nullptr)
                    {
                        if (!cmd.replace(found, 1, replace))
                            break;  // Doesn't fit, leave the rest unchanged
                        i += ARRAYSIZE(replace) - 2;    // past the replacement, which has no quotes
                    }
                }
                *lpNumberOfCharsRead = static_cast<DWORD>(cmd.length());
            }

            // nNumberOfCharsToRead == 1023 when used for "set /p"
            if (complete && nNumberOfCharsToRead != 1023 && *lpNumberOfCharsRead > 2 && !ismore)
            {
                const std::wstring pre = GetEnv(L"RADLINE_PRE");
                const std::wstring post = GetEnv(L"RADLINE_POST");
                WCHAR* const pStr = reinterpret_cast<WCHAR*>(lpBuffer);
                const std::wstring_view line(pStr, *lpNumberOfCharsRead);
                const std::wstring_view eol(L"\r\n");
                TrackEcho(line);
                std::wstring wrapped;
                if (GetEnvironmentInt(L"RADLINE_PREPOST_LINES", 1) != 0)
                {
                    // Three lines, each read by cmd on its own: "@echo off&pre", the command, "@echo on&post".
                    // Each is expanded when it runs (%ERRORLEVEL% in post is the command's) and the command
                    // isn't changed. Echo off stops cmd printing a prompt before the queued lines.
                    if ((!pre.empty() || !post.empty()) && pStr[0] != L' '
                        && line.size() > eol.size() && line.compare(line.size() - eol.size(), eol.size(), eol) == 0)
                    {
                        const std::wstring first = L"@echo off" + (pre.empty() ? std::wstring() : L"&" + QuoteIfFile(pre)) + std::wstring(eol);
                        // Back to the echo state the command leaves, as far as RadLine can tell
                        const std::wstring last = (g_echoOff ? L"@echo off" : L"@echo on") + (post.empty() ? std::wstring() : L"&" + QuoteIfFile(post)) + std::wstring(eol);
                        if (first.size() < nNumberOfCharsToRead && last.size() < nNumberOfCharsToRead)
                        {
                            g_queuedLines.assign({ std::wstring(line), last });
                            wmemcpy_s(pStr, nNumberOfCharsToRead, first.data(), first.size());
                            *lpNumberOfCharsRead = static_cast<DWORD>(first.size());
                        }
                    }
                }
                else if ((!pre.empty() || !post.empty()) && pStr[0] != L' ' && pStr[0] != L'('
                    && line.size() > eol.size() && line.compare(line.size() - eol.size(), eol.size(), eol) == 0
                    && WrapCommand(line.substr(0, line.size() - eol.size()), pre, post, wrapped))
                {
                    wrapped += eol;
                    if (wrapped.size() < nNumberOfCharsToRead)
                    {
                        wmemcpy_s(pStr, nNumberOfCharsToRead, wrapped.data(), wrapped.size());
                        pStr[wrapped.size()] = L'\0';
                        *lpNumberOfCharsRead = static_cast<DWORD>(wrapped.size());
                    }
                }
            }

            return r;
        }
        else
        {
            DebugOut(TEXT("RadLine   RadLineReadConsoleW Orig\n"));
            return pOrigReadConsoleW(hConsoleInput, lpBuffer, nNumberOfCharsToRead, lpNumberOfCharsRead, pInputControl);
        }
    }
}
