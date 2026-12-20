// RadLineInject: loads RadLine into the cmd that runs it.
//   "%APPDATA%\Radsoft\RadLine\%PROCESSOR_ARCHITECTURE%\RadLineInject.exe"     in the cmd to load RadLine into
// It takes no arguments: it loads the RadLine.dll beside it into its parent process, which must be a
// cmd.exe for the same machine (x64, x86) as itself, with the DLL's folder as the DLL directory
// while it loads, so RadLine.dll finds Lua54.dll beside it.
// It does nothing if its stdin, the cmd's, isn't the console: a cmd reading a file or a pipe has no use for RadLine.
// It says nothing when RadLine loads; otherwise it says why on stderr and exits with 1.

#include <cstdarg>
#include <cstdio>
#include <Windows.h>
#include <winternl.h>
#include <Shlwapi.h>
#include <Psapi.h>
#include <memory>
#include <string>
#include <vector>

namespace
{
    // Should be the same as PROCESS_BASIC_INFORMATION
    struct PROCESS_BASIC_INFORMATION_X
    {
        NTSTATUS ExitStatus;
        PPEB PebBaseAddress;
        ULONG_PTR AffinityMask;
        LONG BasePriority;
        HANDLE UniqueProcessId;
        HANDLE InheritedFromUniqueProcessId;
    };

    DWORD GetParentProcessId()
    {
        PROCESS_BASIC_INFORMATION_X pbi = {};
        ULONG ulRetLen = 0;
        const NTSTATUS ntStatus = NtQueryInformationProcess(GetCurrentProcess(), ProcessBasicInformation, &pbi, sizeof(PROCESS_BASIC_INFORMATION), &ulRetLen);
        return ntStatus == 0 ? (DWORD) (INT_PTR) pbi.InheritedFromUniqueProcessId : 0;
    }

    int Fail(LPCWSTR format, ...)
    {
        fputws(L"RadLineInject: ", stderr);
        va_list args;
        va_start(args, format);
        vfwprintf(stderr, format, args);
        va_end(args);
        fputws(L"\n", stderr);
        return EXIT_FAILURE;
    }

    // The folder this program is in, with a trailing backslash
    std::wstring GetProgramFolder()
    {
        std::vector<WCHAR> path(MAX_PATH);
        while (true)
        {
            const DWORD len = GetModuleFileNameW(NULL, path.data(), (DWORD) path.size());
            if (len == 0)
                return std::wstring();
            if (len < path.size())
                break;
            path.resize(path.size() * 2);
        }
        PathRemoveFileSpecW(path.data());
        return std::wstring(path.data()) + L'\\';
    }

    // The machine a process's code is for: IMAGE_FILE_MACHINE_AMD64, _I386, _ARM64... or _UNKNOWN.
    // IsWow64Process can't tell: on ARM64 Windows it is FALSE both for a native ARM64 process and for an x64 one,
    // which runs emulated, not under WOW64.
    USHORT GetProcessMachine(HANDLE hProcess)
    {
        PROCESS_MACHINE_INFORMATION info = {};
        if (GetProcessInformation(hProcess, ProcessMachineTypeInfo, &info, sizeof(info)))  // Windows 11
            return info.ProcessMachine;
        // Windows 10, which has no x64 emulation on ARM64: a process not under WOW64 is the machine's own kind
        USHORT process = IMAGE_FILE_MACHINE_UNKNOWN, native = IMAGE_FILE_MACHINE_UNKNOWN;
        if (IsWow64Process2(hProcess, &process, &native))
            return process != IMAGE_FILE_MACHINE_UNKNOWN ? process : native;
        return IMAGE_FILE_MACHINE_UNKNOWN;
    }

    LPCWSTR MachineName(USHORT machine)
    {
        switch (machine)
        {
        case IMAGE_FILE_MACHINE_AMD64:  return L"64-bit (x64)";
        case IMAGE_FILE_MACHINE_I386:   return L"32-bit (x86)";
        case IMAGE_FILE_MACHINE_ARM64:  return L"ARM64";
        case IMAGE_FILE_MACHINE_ARMNT:  return L"ARM";
        default:                        return L"of an unknown kind";
        }
    }

    // Runs a kernel32 function in the process, with one argument, and returns the thread's exit code: its result
    // cut to 32 bits.
    bool CallRemoteFunc(HANDLE hProcess, LPCSTR pProcName, void* pArg, DWORD* pRet)
    {
        const LPTHREAD_START_ROUTINE pRoutine = (LPTHREAD_START_ROUTINE) GetProcAddress(GetModuleHandleW(L"Kernel32"), pProcName);
        if (pRoutine == NULL)
        {
            Fail(L"GetProcAddress %S 0x%08x", pProcName, GetLastError());
            return false;
        }

        const HANDLE hThread = CreateRemoteThread(hProcess, NULL, 0, pRoutine, pArg, 0, NULL);
        if (hThread == NULL)
        {
            Fail(L"CreateRemoteThread 0x%08x", GetLastError());
            return false;
        }

        bool ok = false;
        if (WaitForSingleObject(hThread, INFINITE) == WAIT_FAILED)
            Fail(L"WaitForSingleObject 0x%08x", GetLastError());
        else if (!GetExitCodeThread(hThread, pRet))
            Fail(L"GetExitCodeThread 0x%08x", GetLastError());
        else
            ok = true;

        CloseHandle(hThread);
        return ok;
    }

    // The paths of the modules loaded in the process
    std::vector<std::wstring> GetRemoteModulePaths(HANDLE hProcess)
    {
        std::vector<std::wstring> paths;
        std::vector<HMODULE> modules(256);
        DWORD needed = 0;
        while (true)
        {
            if (!EnumProcessModulesEx(hProcess, modules.data(), (DWORD) (modules.size() * sizeof(HMODULE)), &needed, LIST_MODULES_ALL))
                return paths;
            if (needed <= modules.size() * sizeof(HMODULE))
                break;
            modules.resize(needed / sizeof(HMODULE));   // more loaded since: try again
        }
        modules.resize(needed / sizeof(HMODULE));

        for (HMODULE h : modules)
        {
            WCHAR path[MAX_PATH];
            if (GetModuleFileNameExW(hProcess, h, path, ARRAYSIZE(path)) != 0)
                paths.emplace_back(path);
        }
        return paths;
    }

    // Whether the module is loaded in the process. A remote thread's exit code is only 32 bits, which cuts a
    // 64-bit module handle, so the handle LoadLibrary returns can't be relied on: look for the module instead.
    bool IsRemoteModuleLoaded(HANDLE hProcess, const std::wstring& path)
    {
        for (const std::wstring& p : GetRemoteModulePaths(hProcess))
            if (_wcsicmp(p.c_str(), path.c_str()) == 0)
                return true;
        return false;
    }

    // The OriginalFilename in a file's version resource, or "" if it has none
    std::wstring GetOriginalFilename(const std::wstring& path)
    {
        DWORD handle = 0;
        const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &handle);
        if (size == 0)
            return std::wstring();
        std::vector<BYTE> data(size);
        if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data()))
            return std::wstring();

        struct Translation { WORD language, codepage; };
        Translation* translations = nullptr;
        UINT len = 0;
        if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", (LPVOID*) &translations, &len) || len < sizeof(Translation))
            return std::wstring();

        WCHAR block[64];
        swprintf_s(block, L"\\StringFileInfo\\%04x%04x\\OriginalFilename", translations[0].language, translations[0].codepage);
        LPCWSTR value = nullptr;
        if (!VerQueryValueW(data.data(), block, (LPVOID*) &value, &len) || len == 0)
            return std::wstring();
        return value;
    }

    // The path of a RadLine.dll loaded in the process, from wherever, or "". By its version resource, as the file
    // can have been renamed: the installer moves one that is in use aside, to %TEMP%\RadLine-...-RadLine.dll.old.
    // Only modules with RadLine in their name are read.
    std::wstring FindRadLine(HANDLE hProcess)
    {
        for (const std::wstring& p : GetRemoteModulePaths(hProcess))
        {
            std::wstring name = PathFindFileNameW(p.c_str());
            CharLowerBuffW(&name[0], (DWORD) name.size());
            if (name.find(L"radline") == std::wstring::npos)
                continue;
            const std::wstring original = GetOriginalFilename(p);
            if (_wcsicmp(original.c_str(), L"RadLine.dll") == 0 || (original.empty() && name == L"radline.dll"))
                return p;
        }
        return std::wstring();
    }

    class VirtualAllocDeleter
    {
    public:
        explicit VirtualAllocDeleter(HANDLE hProcess)
            : hProcess(hProcess)
        {
        }

        void operator()(void* p) const
        {
            if (p != nullptr)
                VirtualFreeEx(hProcess, p, 0, MEM_RELEASE);
        }

    private:
        HANDLE hProcess;
    };

    class HandleDeleter
    {
    public:
        typedef HANDLE pointer;
        void operator()(HANDLE h) const
        {
            if (h != NULL)
                CloseHandle(h);
        }
    };
}

int wmain(int argc, LPCWSTR* argv)
{
    if (argc > 1)
    {
        fputws(L"RadLineInject - loads the RadLine.dll beside it into the cmd that runs it. It takes no arguments.\n", stderr);
        return EXIT_FAILURE;
    }

    // stdin is inherited from the cmd: one reading a file or a pipe never reads the console, where RadLine works
    DWORD mode;
    if (!GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode))
        return EXIT_SUCCESS;

    const std::wstring folder = GetProgramFolder();
    if (folder.empty())
        return Fail(L"GetModuleFileName 0x%08x", GetLastError());
    const std::wstring dll = folder + L"RadLine.dll";
    if (!PathFileExistsW(dll.c_str()))
        return Fail(L"RadLine.dll not found: %s", dll.c_str());

    const DWORD pid = GetParentProcessId();
    if (pid == 0)
        return Fail(L"Can't find the process that started this");

    const std::unique_ptr<HANDLE, HandleDeleter> hProcess(OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE, FALSE, pid));
    if (!hProcess)
        return Fail(L"OpenProcess %u 0x%08x", pid, GetLastError());

    // Only into cmd: RadLine replaces cmd's line editing
    {
        WCHAR image[MAX_PATH];
        DWORD len = ARRAYSIZE(image);
        if (!QueryFullProcessImageNameW(hProcess.get(), 0, image, &len))
            return Fail(L"QueryFullProcessImageName 0x%08x", GetLastError());
        if (_wcsicmp(PathFindFileNameW(image), L"cmd.exe") != 0)
            return Fail(L"Not run from cmd.exe: %s", image);
    }

    // RadLine's code must be for the same machine as the cmd: a 64-bit RadLineInject.exe can't load into a 32-bit
    // cmd, the other way round, or into an ARM64 cmd (which an x64 one runs beside, emulated)
    {
        const USHORT cmdMachine = GetProcessMachine(hProcess.get());
        const USHORT ownMachine = GetProcessMachine(GetCurrentProcess());
        if (cmdMachine == IMAGE_FILE_MACHINE_UNKNOWN || cmdMachine != ownMachine)
            return Fail(L"This cmd is %s and this RadLineInject.exe is %s: they must be the same", MachineName(cmdMachine), MachineName(ownMachine));
    }

    // From here or elsewhere: two RadLines would both hook cmd
    const std::wstring already = FindRadLine(hProcess.get());
    if (!already.empty())
        return Fail(L"RadLine is already loaded: %s", already.c_str());

    // The DLL's path and its folder, in the cmd: the folder is the same string cut at its last backslash
    const size_t size = (dll.size() + 1) * sizeof(WCHAR);
    const std::unique_ptr<void, VirtualAllocDeleter> pRemote(VirtualAllocEx(hProcess.get(), NULL, size, MEM_COMMIT, PAGE_READWRITE), VirtualAllocDeleter(hProcess.get()));
    if (!pRemote)
        return Fail(L"VirtualAllocEx 0x%08x", GetLastError());

    std::wstring folderOnly = folder.substr(0, folder.size() - 1);
    if (!WriteProcessMemory(hProcess.get(), pRemote.get(), folderOnly.c_str(), (folderOnly.size() + 1) * sizeof(WCHAR), NULL))
        return Fail(L"WriteProcessMemory 0x%08x", GetLastError());

    DWORD ret = 0;
    if (!CallRemoteFunc(hProcess.get(), "SetDllDirectoryW", pRemote.get(), &ret))
        return EXIT_FAILURE;
    if (!ret)
        return Fail(L"SetDllDirectory failed");

    bool loaded = false;
    if (!WriteProcessMemory(hProcess.get(), pRemote.get(), dll.c_str(), size, NULL))
        Fail(L"WriteProcessMemory 0x%08x", GetLastError());
    else if (CallRemoteFunc(hProcess.get(), "LoadLibraryW", pRemote.get(), &ret))
    {
        loaded = ret != 0 || IsRemoteModuleLoaded(hProcess.get(), dll);
        if (!loaded)
            Fail(L"RadLine.dll didn't load");
    }

    // Back to the default DLL search. cmd's DLL directory before can't be read from here: cmd doesn't set one.
    CallRemoteFunc(hProcess.get(), "SetDllDirectoryW", nullptr, &ret);

    return loaded ? EXIT_SUCCESS : EXIT_FAILURE;
}
