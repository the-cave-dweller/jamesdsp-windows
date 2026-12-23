#include "App.h"
#include "ApoSetup.h"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int)
{
    // No library of the current folder or of the PATH.
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32 | LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_USER_DIRS);
    int n = 0;
    LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &n);
    bool hidden = false, leave = false;
    for (int i = 1; i < n; i++) {
        std::wstring a = args[i], next = i + 1 < n ? args[i + 1] : L"";
        // The program calls itself as administrator for these two.
        if (a == L"--apo-install")
            return (int)apoInstall(next, programDirectory() + L"\\JamesDspApo.dll");
        if (a == L"--apo-remove")
            return next.empty() ? ERROR_INVALID_PARAMETER : (int)apoRemove(next == L"all" ? L"" : next);
        hidden = hidden || a == L"--hidden";
        leave = leave || a == L"--quit";
    }
    LocalFree(args);

    HANDLE one = CreateMutexW(nullptr, TRUE, L"Local\\JamesDSP.App");
    if (GetLastError() == ERROR_ALREADY_EXISTS || leave) {
        HWND w = FindWindowW(kWindowClass, nullptr);
        if (w) {
            DWORD process = 0;
            GetWindowThreadProcessId(w, &process);
            AllowSetForegroundWindow(process);
            HANDLE p = leave ? OpenProcess(SYNCHRONIZE, FALSE, process) : nullptr;
            PostMessageW(w, leave ? kQuitProgram : kShowWindow, 0, 0);
            if (p)
                WaitForSingleObject(p, 10000);
        }
        return 0;
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)))
        return 1;
    int code;
    {
        App app(instance, hidden);
        code = app.run();
    }
    CoUninitialize();
    ReleaseMutex(one);
    return code;
}
