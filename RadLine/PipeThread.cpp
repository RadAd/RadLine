#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <tchar.h>

#include "Debug.h"

#include <RadReadConsole.h>

#include <sddl.h>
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
                    WriteHistory(hPipe);

                FlushFileBuffers(hPipe);
            }
        }
        DisconnectNamedPipe(hPipe);
    }

    CloseHandle(hPipe);
    CloseHandle(hThread);
    return 0;
}
