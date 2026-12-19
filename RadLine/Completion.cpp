#include "Completion.h"

#undef min
#undef max

#include <vector>
#include <algorithm>
#include <string_view>
#include <memory>
#include <cctype>

#include "bufstring.h"
#include "WinHelpers.h"
//#include "Debug.h"
#include "LuaUtils.h"
#include "LuaHelpers.h"

namespace {
    bool isCommandSeparator(std::wstring_view s)
    {
        return s.compare(L"&") == 0
            || s.compare(L"|") == 0
            || s.compare(L"&&") == 0
            || s.compare(L"||") == 0;
    }

    inline bool CharCaseInsensitiveEqual(wchar_t a, wchar_t b)
    {
        return std::toupper(a) == std::toupper(b);
    }

    std::wstring_view getLongestMatch(const std::vector<std::wstring>& list)
    {
        std::wstring_view match = list.front();
        for (const std::wstring& p : list)
        {
            std::size_t l = std::min(match.length(), p.length());
            auto mm = std::mismatch(match.begin(), match.begin() + l, p.begin(), CharCaseInsensitiveEqual);
            match.remove_suffix(match.end() - mm.first);
            if (match.empty())
                break;
        }
        return match;
    }

    const wchar_t* ws = L" \t";
    const wchar_t* delim2 = L"=<>|&";
    inline bool isWhiteSpace(wchar_t c) { return wcschr(ws, c) != nullptr; }
    inline bool isDelim(wchar_t c) { return wcschr(delim2, c) != nullptr; }

    std::vector<bufstring_view> findParam(bufstring& line)
    {
        std::vector<bufstring_view> rs;
        bufstring::iterator begin = line.begin();
        while (begin < line.end())
        {
            while (begin < line.end() && isWhiteSpace(*begin))
                ++begin;
            if (begin < line.end())
            {
                bufstring::iterator end = begin;
                while (end < line.end() && !isWhiteSpace(*end))
                {
                    if ((end == begin || *(end - 1) != '^') && isDelim(*end))
                    {
                        if (end == begin || isWhiteSpace(*(end - 1)))
                            while ((end == begin || *(end - 1) != '^') && isDelim(*end))
                                ++end;
                        break;
                    }
                    else if (*end == L'\"')
                    {
                        ++end;
                        while (end < line.end() && *end != L'\"')
                            ++end;
                        if (end < line.end())
                            ++end;
                    }
                    else
                    {
                        ++end;
                    }
                }
                rs.push_back({ begin, end });
                begin = end;
            }
        }
        return rs;
    }

    inline void LuaPush(lua_State* lua, const bufstring& s, const std::vector<bufstring_view>& v)
    {
        lua_createtable(lua, (int)v.size(), 0);
        int i = 1;
        for (bufstring_view w : v)
        {
            LuaPush(lua, w.substr(s));
            lua_rawseti(lua, -2, i);
            ++i;
        }
    }

#if 0
    int l_FindAlias(lua_State* lua)
    {
        std::wstring s = From_utf8(luaL_checklstring(lua, -1, nullptr));
        std::vector<std::wstring> f = findAlias(s);
        LuaPush(lua, f);
        return 1;  /* number of results */
    }
#endif

#if 0
    int l_FindRegKey(lua_State* lua)
    {
        std::wstring s = From_utf8(luaL_checklstring(lua, -1, nullptr));
        std::vector<std::wstring> f = findRegKey(s);
        LuaPush(lua, f);
        return 1;  /* number of results */
    }
#endif

    std::vector<std::wstring> findPotential(const bufstring& line, const std::vector<bufstring_view>& params, std::vector<bufstring_view>::const_iterator p, size_t len, std::size_t* i, std::wstring& msg)
    {
        std::unique_ptr<lua_State, LuaCloser> L(luaL_newstate());
        luaL_openlibs(L.get());
        SetLuaPath(L.get());

        //lua_register(L.get(), "FindAlias", l_FindAlias);
        //lua_register(L.get(), "FindRegKey", l_FindRegKey);

        std::vector<std::wstring> all;
        try
        {
            if (!LuaRequire(L.get(), "UserRadLine", msg))
                return {};

            assert(lua_gettop(L.get()) == 0);

            //int fi = 0;
            //int di = 0;
            if (lua_getglobal(L.get(), "FindPotential") != LUA_TFUNCTION)
            {
                msg = L"FindPotential is not a function";
                lua_pop(L.get(), 1);
            }
            else if (//fi = lua_absindex(L.get(), 0),
                    LuaPush(L.get(), line, params),
                    lua_pushinteger(L.get(), std::distance(params.begin(), p) + 1),
                    lua_pushinteger(L.get(), len),
                    //di = lua_absindex(L.get(), 0),
                    lua_pcall(L.get(), 3, 2, 0) != LUA_OK)
            {
                msg = LuaPopString(L.get());
            }
            else
            {
                *i = (size_t) (lua_isnil(L.get(), -1) ? (lua_pop(L.get(), 1), 0) : LuaPopInteger(L.get()) - 1);
                all = LuaPopVectorOfStrings(L.get());
            }
        }
        catch (const std::exception& e)
        {
            // Don't let the exception escape into cmd.exe, eg FindPotential returned the wrong types
            msg = L"Error in FindPotential: " + From_utf8(e.what());
            all.clear();
            *i = 0;
            lua_settop(L.get(), 0);
        }
        assert(lua_gettop(L.get()) == 0);

        return all;
    }

    SHORT MakeRoom(const HANDLE hConsoleOutput, SHORT req_lines)
    {
        CONSOLE_SCREEN_BUFFER_INFO csbi = {};
        GetConsoleScreenBufferInfo(hConsoleOutput, &csbi);

        if ((csbi.dwCursorPosition.Y + req_lines) > csbi.srWindow.Bottom)
        {
            if (csbi.srWindow.Bottom < (csbi.dwSize.Y - 1))
            {
                SHORT d = std::min(req_lines, (SHORT) (csbi.dwSize.Y - csbi.srWindow.Bottom));
                csbi.srWindow.Top += d;
                csbi.srWindow.Bottom += d;
                SetConsoleWindowInfo(hConsoleOutput, TRUE, &csbi.srWindow);
                req_lines -= d;
            }

            if (req_lines > 0)
            {
                SMALL_RECT sr = {};
                sr.Top = req_lines;
                sr.Left = 0;
                sr.Bottom = csbi.dwSize.Y - 1;
                sr.Right = csbi.dwSize.X - 1;
                CHAR_INFO ci = {};
                ci.Attributes = csbi.wAttributes;
                ci.Char.UnicodeChar = L' ';
                ScrollConsoleScreenBufferW(hConsoleOutput, &sr, nullptr, COORD({ 0,0 }), &ci);

                csbi.dwCursorPosition.Y -= req_lines;
                SetConsoleCursorPosition(hConsoleOutput, csbi.dwCursorPosition);
            }

            return req_lines;
        }
        else
            return 0;
    }
};

SHORT DisplayPotentials(const HANDLE hConsoleOutput, const std::vector<std::wstring>& list, const COORD size, SHORT below, Extra* extra)
{
    size_t l = 0;
    for (const std::wstring& p : list)
        l = std::max(l, p.length() + 1);
    // At least one column, an entry wider than the console wraps onto more than one line
    const size_t c = std::max<size_t>(1, size.X / l);
    const SHORT row_lines = (SHORT) std::min<size_t>((l + size.X - 1) / size.X, SHRT_MAX);
    const size_t total_lines = (list.size() + c - 1) / c * row_lines;
    const SHORT req_lines = (SHORT) std::min<size_t>(total_lines, SHRT_MAX);

    SHORT scroll = 0;
    COORD pos = GetConsoleCursorPosition(hConsoleOutput);

    if (req_lines > 10)
    {
        extra->length = 1;
        scroll -= MakeRoom(hConsoleOutput, extra->length);
        pos.Y += scroll;
        extra->line = pos.Y + below;

        const COORD newpos = { 0, extra->line };
        SetConsoleCursorPosition(hConsoleOutput, newpos);

        EasyWriteFormat(hConsoleOutput, L"Found %d possibilities", (int) list.size());
    }
    else
    {
        extra->length = req_lines;
        scroll -= MakeRoom(hConsoleOutput, extra->length);
        pos.Y += scroll;
        extra->line = pos.Y + below;

        COORD newpos = { 0, extra->line };
        SetConsoleCursorPosition(hConsoleOutput, newpos);

        size_t cc = 0;
        for (const std::wstring& p : list)
        {
            ++cc;
            EasyWriteFormat(hConsoleOutput, L"%-*s", (int) l, p.c_str());
            if (cc == c)
            {
                newpos.Y += row_lines;
                SetConsoleCursorPosition(hConsoleOutput, newpos);
                cc = 0;
            }
        }
    }

    SetConsoleCursorPosition(hConsoleOutput, pos);
    return scroll;
}

SHORT DisplayMessage(const HANDLE hConsoleOutput, const std::wstring& msg, const COORD size, SHORT below, Extra* extra)
{
    // Each '\n' separated line takes one screen line, plus one for each time it wraps
    size_t total_lines = 0;
    size_t l = 0;
    while (true)
    {
        const size_t i = msg.find(L'\n', l);
        const size_t len = (i != std::wstring::npos ? i : msg.length()) - l;
        total_lines += len / size.X + 1;
        if (i == std::wstring::npos)
            break;
        l = i + 1;
    }
    const SHORT req_lines = (SHORT) std::min<size_t>(total_lines, SHRT_MAX);

    SHORT scroll = 0;
    COORD pos = GetConsoleCursorPosition(hConsoleOutput);

    extra->length = req_lines;
    scroll -= MakeRoom(hConsoleOutput, extra->length);
    pos.Y += scroll;
    extra->line = pos.Y + below;

    COORD newpos = { 0, extra->line };
    SetConsoleCursorPosition(hConsoleOutput, newpos);

    DWORD written = 0;
    WriteConsoleW(hConsoleOutput, msg.c_str(), (DWORD) msg.length(), &written, nullptr);

    SetConsoleCursorPosition(hConsoleOutput, pos);
    return scroll;
}

void Complete(const HANDLE hConsoleOutput, bufstring& line, size_t* i, Extra* extra, const COORD size)
{
    std::vector<bufstring_view> params = findParam(line);

    std::vector<bufstring_view>::const_iterator p = params.begin();
    while (p != params.end() && (line.begin() + *i) > p->end)
        ++p;

    // TODO substr could be a wstring_view except that line could be modified before we compare it
    const std::wstring substr = p != params.end() && (line.begin() + *i) >= p->begin
        ? std::wstring(line.substr(p->begin, std::min(line.cbegin() + *i, p->end)))
        : std::wstring();

    // Lua sees the word being completed only up to the cursor, as substr is: the position it returns
    // is in that text, and the rest of the word is replaced by the match
    std::vector<bufstring_view> luaParams = params;
    if (p != params.end() && (line.begin() + *i) >= p->begin)
    {
        bufstring_view& lp = luaParams[std::distance(params.cbegin(), p)];
        lp.end = std::min(line.cbegin() + *i, p->end);
    }

    std::wstring msg;
    std::size_t rp = 0;
    const std::vector<std::wstring> list = findPotential(line, luaParams, luaParams.cbegin() + std::distance(params.cbegin(), p), substr.length(), &rp, msg);
    // FindPotential can return any position: keep it within the text it was given
    if (rp > substr.length())
        rp = substr.length();

    const COORD posstart = Add(GetConsoleCursorPosition(hConsoleOutput), -(SHORT)*i, size.X);

    if (!msg.empty())
    {
        SHORT below = (SHORT)(line.length() / size.X - *i / size.X + 1);
        DisplayMessage(hConsoleOutput, msg, size, below, extra);
    }
    else if (!list.empty())
    {
        const std::wstring_view match = getLongestMatch(list);
        bufstring_view::const_iterator refresh = line.end();

        if ((match.length() > (substr.length() - rp) || list.size() == 1)
            && !line.fits(match.length() + 3))  // Most it can grow: the match, opening and closing quotes and a space
        {
            SHORT below = (SHORT)(line.length() / size.X - *i / size.X + 1);
            DisplayMessage(hConsoleOutput, L"Line is too long to complete", size, below, extra);
        }
        else if (match.length() > (substr.length() - rp) || list.size() == 1)
        {
            const size_t oldlength = line.length();    // what is on screen now
            bufstring_view r = p != params.end() ? *p : bufstring_view({ line.end(), line.end() });

            bool openquote = false;
            if (r.begin < line.end())
            {
                if (r.front() == L'"')
                {
                    openquote = true;
                    ++r.begin;
                    assert(rp > 0);
                    if (rp > 0)
                        --rp;
                }
                else if (match.find(L' ') != std::wstring::npos)
                {
                    openquote = true;
                    line.insert(r.begin, L'"');
                    refresh = std::min(refresh, r.begin);
                    ++r.begin;
                    ++r.end;
                    ++* i;
                }
            }

            bool removequote = rp > 0 && r[rp - 1] == L'"';

            if (substr.compare(rp, std::wstring::npos, match) != 0)
            {
                // TODO Make sure replace doesn't go over nSize
                bufstring_view nr = r;
                nr.begin += rp;
                if (removequote)
                    --nr.begin;
                const size_t start = nr.begin - line.begin();
                line.replace(nr.begin, nr.length(), match);
                refresh = std::min(refresh, nr.begin);
                // The cursor goes after the match (it can have been in the middle of the replaced text)
                *i = start + match.length();
                r.end = nr.begin + match.length();
            }

            bool closequote = openquote && list.size() == 1 && r.back() != L'"';
            if (closequote)
            {
                line.insert(r.end, L'\"');
                refresh = std::min(refresh, r.end);
                ++*i;
            }

            if (list.size() == 1 && match.back() != L'\\' && *i == line.length())
            {
                refresh = std::min(refresh, line.cend());
                line += L' ';
                ++*i;
            }

            {
                const COORD pos = Add(posstart, (SHORT)(refresh - line.begin()), size.X);
                SetConsoleCursorPosition(hConsoleOutput, pos);
                EasyWriteString(hConsoleOutput, refresh);
                // The line can get shorter (completing in the middle of a word replaces the rest of it):
                // blank what is left of the old line
                if (oldlength > line.length())
                {
                    DWORD written = 0;
                    FillConsoleOutputCharacterW(hConsoleOutput, L' ', (DWORD) (oldlength - line.length()), Add(posstart, (SHORT) line.length(), size.X), &written);
                }
                // TODO This could cause the screen to scroll shifting posstart
            }
            const int scroll = std::max(Add(posstart, (SHORT)line.length(), size.X).Y - size.Y + 1, 0);
            const COORD newposstart = Add(posstart, (SHORT)-scroll * size.X, size.X);
            {
                const COORD pos = Add(newposstart, (SHORT)*i, size.X);
                SetConsoleCursorPosition(hConsoleOutput, pos);
            }

            assert(GetConsoleCursorPosition(hConsoleOutput) == Add(newposstart, (SHORT)*i, size.X));
#if _DEBUG
            std::vector<WCHAR> buf(line.length() + 1);
            DWORD read = 0;
            ReadConsoleOutputCharacterW(hConsoleOutput, buf.data(), (DWORD)buf.size(), newposstart, &read);
            buf[line.length()] = L'\0';
            assert(std::wstring_view(line.begin(), line.length()).compare(buf.data()) == 0);
#endif
        }
        else
        {
            SHORT below = (SHORT)(line.length() / size.X - *i / size.X + 1);
            DisplayPotentials(hConsoleOutput, list, size, below, extra);
        }
    }
}

void CleanUpExtra(const HANDLE hConsoleOutput, Extra* extra)
{
    if (extra->length != 0)
    {
        CONSOLE_SCREEN_BUFFER_INFO csbi = {};
        GetConsoleScreenBufferInfo(hConsoleOutput, &csbi);

        COORD pos = { 0, extra->line };
        DWORD written = 0;
        FillConsoleOutputCharacter(hConsoleOutput, L' ', extra->length * csbi.dwSize.X, pos, &written);

        extra->length = 0;
    }
}

#if 0
void ExpandAlias(bufstring& line)
{
    std::vector<bufstring_view> params = findParam(line);
    if (params.empty())
        return;

    // TODO Repeat for all alias ie use isFirstCommand

    std::vector<bufstring_view>::iterator pb = params.begin();
    std::wstring ae = getAlias(std::wstring(pb->substr(line)));
    if (!ae.empty())
    {
        std::vector<bufstring_view>::iterator pe = pb;
        if (pe != params.end())
        {
            while ((pe + 1) != params.end() && !isCommandSeparator((pe + 1)->substr(line)))
                ++pe;
        }

        // TODO How to handle $T - ReadConsoleW splits it and returns the rest in the next call
        std::size_t i = 0;
        while ((i = ae.find(L'$', i)) != std::wstring::npos)
        {
            ++i;
            if (i < ae.length())
            {
                wchar_t c = ae[i];
                switch (c)
                {
                case L'B': case L'b':
                    ae.replace(i - 1, 2, L"|");
                    break;
                case L'G': case L'g':
                    ae.replace(i - 1, 2, L">");
                    break;
                case L'L': case L'l':
                    ae.replace(i - 1, 2, L"<");
                    break;
                case L'1': case L'2': case L'3': case L'4': case L'5':
                case L'6': case L'7': case L'8': case L'9':
                    {
                        int j = c - L'0';
                        std::wstring_view s;
                        if (std::distance(params.begin(), pb) + j <= std::distance(params.begin(), pe))
                            s = (pb + j)->substr(line);
                        ae.replace(i - 1, 2, s);
                        i += s.length() - 1;
                    }
                    break;
                case L'*':
                    {
                        std::wstring_view s;
                        if ((pb + 1) <= pe)
                            s = line.substr((pb + 1)->begin, pe->end);
                        ae.replace(i - 1, 2, s);
                        i += s.length() - 1;

                    }
                    break;
                default:
                    ++i;
                    break;
                }
            }
            else
                break;
        }

        line.replace(pb->begin, pe->length(), ae);
    }
}
#endif
