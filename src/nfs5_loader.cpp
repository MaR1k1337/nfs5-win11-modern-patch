// src/nfs5_loader.cpp
// x86 (32-bit) Smart 1-Click Launcher & Injector for Need for Speed: Porsche Unleashed
// - If Porsche.exe is NOT running: starts Porsche.exe SUSPENDED, injects nfs5_internal.dll BEFORE WinMain
//   (activating High-DPI, 512MB RAM fix, and native Borderless 1920x1080 from frame 0!), then resumes!
// - If Porsche.exe IS already running: attaches and injects into the running process.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <cstdio>
#include <cwchar>

static DWORD find_porsche_pid() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W pe = {};
    pe.dwSize = sizeof(pe);
    DWORD pid = 0;
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, L"Porsche.exe") == 0) { pid = pe.th32ProcessID; break; }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return pid;
}

static bool inject_dll(HANDLE hProc, const wchar_t* dllPath) {
    size_t bytes = (wcslen(dllPath) + 1) * sizeof(wchar_t);
    void* remoteBuf = VirtualAllocEx(hProc, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remoteBuf || !WriteProcessMemory(hProc, remoteBuf, dllPath, bytes, nullptr)) {
        if (remoteBuf) VirtualFreeEx(hProc, remoteBuf, 0, MEM_RELEASE);
        return false;
    }
    FARPROC pLoadLib = GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW");
    HANDLE hThread = CreateRemoteThread(hProc, nullptr, 0, reinterpret_cast<LPTHREAD_START_ROUTINE>(pLoadLib), remoteBuf, 0, nullptr);
    if (!hThread) {
        VirtualFreeEx(hProc, remoteBuf, 0, MEM_RELEASE);
        return false;
    }
    WaitForSingleObject(hThread, 8000);
    DWORD exitCode = 0;
    GetExitCodeThread(hThread, &exitCode);
    CloseHandle(hThread);
    VirtualFreeEx(hProc, remoteBuf, 0, MEM_RELEASE);
    return exitCode != 0;
}

int wmain() {
    wchar_t dir[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, dir, MAX_PATH);
    wchar_t* slash = wcsrchr(dir, L'\\');
    if (slash) slash[1] = L'\0';

    wchar_t dllPath[MAX_PATH] = {};
    wchar_t exePath[MAX_PATH] = {};
    swprintf_s(dllPath, L"%snfs5_internal.dll", dir);
    swprintf_s(exePath, L"%sPorsche.exe", dir);

    if (GetFileAttributesW(dllPath) == INVALID_FILE_ATTRIBUTES) {
        wprintf(L"[NFS5 Launcher] ERROR: Missing %s\n", dllPath);
        Sleep(2500);
        return 1;
    }

    DWORD pid = find_porsche_pid();
    if (pid == 0) {
        STARTUPINFOW si = {};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi = {};
        wprintf(L"[NFS5 Launcher] Starting Porsche.exe in Full HD Borderless Mode...\n");
        if (!CreateProcessW(exePath, nullptr, nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, dir, &si, &pi)) {
            wprintf(L"[NFS5 Launcher] CreateProcess failed (err=%lu). Try running as Administrator.\n", GetLastError());
            Sleep(3000);
            return 1;
        }
        bool ok = inject_dll(pi.hProcess, dllPath);
        ResumeThread(pi.hThread);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        if (ok) {
            wprintf(L"[NFS5 Launcher] Launched & patched OK! (PID=%lu)\n", pi.dwProcessId);
            return 0;
        } else {
            wprintf(L"[NFS5 Launcher] DLL injection failed!\n");
            Sleep(3000);
            return 1;
        }
    } else {
        wprintf(L"[NFS5 Launcher] Attaching to running Porsche.exe (PID=%lu)...\n", pid);
        HANDLE hProc = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
        if (!hProc) {
            wprintf(L"[NFS5 Launcher] OpenProcess failed (err=%lu). Run as Administrator.\n", GetLastError());
            Sleep(3000);
            return 1;
        }
        bool ok = inject_dll(hProc, dllPath);
        CloseHandle(hProc);
        if (ok) {
            wprintf(L"[NFS5 Launcher] Injected OK!\n");
            return 0;
        } else {
            wprintf(L"[NFS5 Launcher] Injection failed!\n");
            Sleep(3000);
            return 1;
        }
    }
}
