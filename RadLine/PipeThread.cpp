#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <tchar.h>

#include "Debug.h"
#include "WinHelpers.h"

#include <RadReadConsole.h>

#include <sddl.h>
#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace
{
    struct LocalFreeDeleter
    {
        void operator()(void* p) const { LocalFree(p); }
    };

    // Only this user (and SYSTEM) may open the pipe: by default any user could connect and read the history
    std::unique_ptr<void, LocalFreeDeleter> UserOnlySecurityDescriptor()
    {
        HANDLE hToken = NULL;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken))
            return nullptr;
        std::vector<BYTE> buffer(256);
        DWORD size = 0;
        BOOL ok = GetTokenInformation(hToken, TokenUser, buffer.data(), (DWORD) buffer.size(), &size);
        if (!ok && GetLastError() == ERROR_INSUFFICIENT_BUFFER)
        {
            buffer.resize(size);
            ok = GetTokenInformation(hToken, TokenUser, buffer.data(), (DWORD) buffer.size(), &size);
        }
        CloseHandle(hToken);
        if (!ok)
            return nullptr;

        LPWSTR sid = nullptr;
        if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid, &sid))
            return nullptr;
        // Protected DACL: full access for the user and SYSTEM, nothing for anyone else
        const std::wstring sddl = std::wstring(L"D:P(A;;GA;;;") + sid + L")(A;;GA;;;SY)";
        LocalFree(sid);

        PSECURITY_DESCRIPTOR psd = nullptr;
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &psd, nullptr))
            return nullptr;
        return std::unique_ptr<void, LocalFreeDeleter>(psd);
    }

    // Cancels the pipe thread's blocking read or write when a request takes too long,
    // so a client that connects and then never writes, or never reads, can't stop the pipe
    class RequestTimeout
    {
    public:
        RequestTimeout(HANDLE hThread, DWORD ms)
            : m_hThread(hThread)
        {
            if (!CreateTimerQueueTimer(&m_hTimer, NULL, OnTimeout, this, ms, 0, WT_EXECUTEONLYONCE))
                m_hTimer = NULL;
        }

        ~RequestTimeout()
        {
            // INVALID_HANDLE_VALUE: wait for a callback that is running to finish
            if (m_hTimer != NULL)
                DeleteTimerQueueTimer(NULL, m_hTimer, INVALID_HANDLE_VALUE);
        }

        RequestTimeout(const RequestTimeout&) = delete;
        RequestTimeout& operator=(const RequestTimeout&) = delete;

    private:
        static VOID CALLBACK OnTimeout(PVOID lpParameter, BOOLEAN)
        {
            const RequestTimeout* self = static_cast<const RequestTimeout*>(lpParameter);
            DebugOut(TEXT("RadLine PipeThread Request timed out\n"));
            CancelSynchronousIo(self->m_hThread);
        }

        HANDLE m_hThread;
        HANDLE m_hTimer = NULL;
    };

    BOOL WriteAll(HANDLE hOutput, const void* data, DWORD cbBytes)
    {
        DWORD cbBytesWritten = 0;
        return WriteFile(hOutput, data, cbBytes, &cbBytesWritten, nullptr) && cbBytesWritten == cbBytes;
    }

    // The history cmd's own line editor keeps (RADLINE=0 or 1), as doskey /history shows it: the console keeps it
    // for each exe name, oldest first. Written as WriteHistory writes RadLine's: each command followed by "\n".
    BOOL WriteConsoleHistory(HANDLE hOutput)
    {
        // Declared in consoleapi3.h, exported by kernel32.dll but not in kernel32.lib
        typedef DWORD(APIENTRY* GetConsoleCommandHistoryLengthWFunc)(LPWSTR ExeName);
        typedef DWORD(APIENTRY* GetConsoleCommandHistoryWFunc)(LPWSTR Commands, DWORD CommandBufferLength, LPWSTR ExeName);
        const HMODULE hKernel32 = GetModuleHandleW(L"kernel32.dll");
        if (hKernel32 == NULL)
            return FALSE;
        const auto pGetConsoleCommandHistoryLengthW = reinterpret_cast<GetConsoleCommandHistoryLengthWFunc>(GetProcAddress(hKernel32, "GetConsoleCommandHistoryLengthW"));
        const auto pGetConsoleCommandHistoryW = reinterpret_cast<GetConsoleCommandHistoryWFunc>(GetProcAddress(hKernel32, "GetConsoleCommandHistoryW"));
        if (pGetConsoleCommandHistoryLengthW == nullptr || pGetConsoleCommandHistoryW == nullptr)
            return FALSE;

        WCHAR path[MAX_PATH];
        const DWORD len = GetModuleFileNameW(NULL, path, ARRAYSIZE(path));
        if (len == 0 || len >= ARRAYSIZE(path))
            return FALSE;
        WCHAR* exeName = wcsrchr(path, L'\\');
        exeName = exeName != nullptr ? exeName + 1 : path;

        const DWORD cbLength = pGetConsoleCommandHistoryLengthW(exeName);
        if (cbLength == 0)
            return TRUE;
        std::vector<WCHAR> commands(cbLength / sizeof(WCHAR) + 1, L'\0');
        const DWORD cbRead = pGetConsoleCommandHistoryW(commands.data(), cbLength, exeName);
        if (cbRead == 0)
            return FALSE;

        // Null-separated commands
        const WCHAR* const end = commands.data() + std::min<size_t>(cbRead / sizeof(WCHAR), commands.size() - 1);
        for (const WCHAR* p = commands.data(); p < end; p += wcslen(p) + 1)
        {
            const DWORD cb = DWORD(wcslen(p) * sizeof(WCHAR));
            if (!WriteAll(hOutput, p, cb) || !WriteAll(hOutput, L"\n", sizeof(WCHAR)))
                return FALSE;
        }
        return TRUE;
    }
}

DWORD WINAPI PipeThread(LPVOID lpvParam)
{
    DebugOut(TEXT("RadLine PipeThread Started\n"));

    TCHAR pipename[100];
    _stprintf_s(pipename, TEXT("\\\\.\\pipe\\radline.%d"), GetCurrentProcessId());

    const std::unique_ptr<void, LocalFreeDeleter> psd = UserOnlySecurityDescriptor();
    if (!psd)
    {
        DebugOut(TEXT("RadLine PipeThread Error creating the security descriptor %d\n"), GetLastError());
        return 0;   // Not without it: the default lets other users connect
    }
    SECURITY_ATTRIBUTES sa = { sizeof(sa), psd.get(), FALSE };

    // A real handle to this thread for the timeout to cancel its I/O (GetCurrentThread is a pseudo handle)
    HANDLE hThread = NULL;
    if (!DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &hThread, THREAD_TERMINATE, FALSE, 0))
    {
        DebugOut(TEXT("RadLine PipeThread Error DuplicateHandle %d\n"), GetLastError());
        return 0;
    }

    HANDLE hPipe = CreateNamedPipe(
        pipename,
        PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,     // fail if another process already made this pipe
        PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        1,    // nMaxInstances: only this one
        512,  // nOutBufferSize
        512,  // nInBufferSize
        NMPWAIT_USE_DEFAULT_WAIT,
        &sa);

    if (hPipe == INVALID_HANDLE_VALUE)
    {
        DebugOut(TEXT("RadLine PipeThread Error CreateNamedPipe %d\n"), GetLastError());
        CloseHandle(hThread);
        return 0;
    }

    const int MaxFailures = 10;
    int failures = 0;
    while (true)
    {
        BOOL fConnected = ConnectNamedPipe(hPipe, NULL) ? TRUE : (GetLastError() == ERROR_PIPE_CONNECTED);
        if (!fConnected)
        {
            DebugOut(TEXT("RadLine PipeThread Error ConnectNamedPipe %d\n"), GetLastError());
            // eg ERROR_NO_DATA when the client has already gone, disconnect to reset the pipe
            DisconnectNamedPipe(hPipe);
            if (++failures >= MaxFailures)
            {
                DebugOut(TEXT("RadLine PipeThread Too many failures, stopping\n"));
                break;
            }
            Sleep(100 * failures);
            continue;
        }
        failures = 0;

        {
            // The whole request: reading it, writing the history and waiting for the client to read it
            const RequestTimeout timeout(hThread, 5000);

            TCHAR buffer[1024];
            DWORD cbBytesRead = 0;
            const BOOL fSuccess = ReadFile(hPipe, buffer, (ARRAYSIZE(buffer) - 1) * sizeof(TCHAR), &cbBytesRead, nullptr);

            if (!fSuccess || cbBytesRead == 0)
                DebugOut(TEXT("RadLine PipeThread Error ReadFile %d\n"), GetLastError());  // ERROR_OPERATION_ABORTED when timed out
            else
            {
                buffer[cbBytesRead / sizeof(TCHAR)] = TEXT('\0');

                if (_tcscmp(buffer, TEXT("hist\n")) == 0)
                {
                    // The history of the line editor in use now: RadLine's own only has the lines read with it
                    if (GetEnvironmentInt(L"RADLINE", 2) == 2)
                        WriteHistory(hPipe);
                    else
                        WriteConsoleHistory(hPipe);
                }

                FlushFileBuffers(hPipe);
            }
        }
        DisconnectNamedPipe(hPipe);
    }

    CloseHandle(hPipe);
    CloseHandle(hThread);
    return 0;
}
