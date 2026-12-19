require "Utils"

-- Runs a command and returns its output, or nil when it can't be run
function poutput(cmd)
    local openPop = io.popen(cmd, 'r')
    if openPop == nil then
        print("Error popen: "..cmd)
        return nil
    end
    local output = openPop:read('*all')
    openPop:close()
    return output
end

-- The dynamic environment variables: a name in upper case, and a value or a function that returns it.
-- They are added by the Env\*.lua files, loaded at the end of this file.
env = {}

-- Called by RadLine.dll for every environment variable cmd reads:
--   %[command]%  the output of the command, its lines joined by ;
--   a name in env  its value
--   anything else  the real environment variable
function GetEnvironmentVariable(name)
    if name:beginswith('[') and name:endswith(']') then
        local o = poutput(name:sub(2, -2))
        if o == nil then return nil end
        o = o:gsub('[\r\n]+$', '')    -- drop all trailing line breaks
        o = o:gsub('\r?\n', ';')      -- CRLF or LF is one separator
        o = o:gsub('\r', ';')         -- lone CR (old Mac style)
        return o
    else
        local nameu = name:upper()
        local e = env[nameu]
        if e == nil then
            return OrigGetEnvironmentVariable(name)
        elseif type(e) == "function" then
            return e()
        else
            return e
        end
    end
end

-- The dynamic variables: Env\*.lua from each RadLine folder (see LoadScripts in Utils.lua),
-- e.g. %LOCALAPPDATA%\RadSoft\RadLine\Env\mine.lua containing
--   function env.__WEEK__() return os.date("%V") end
-- A UserRadEnv.lua there replaces this file: it needs a GetEnvironmentVariable(name) function,
-- and can call LoadScripts("Env") to keep the Env files.
-- A file with an error is skipped; its message is kept in UserRadEnvErrors.
UserRadEnvErrors = LoadScripts("Env")
