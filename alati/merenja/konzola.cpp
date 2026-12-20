// konzola start <log> <exe> <args...>  -> starts a process in a new hidden console, prints its pid
// konzola q <pid> | konzola ctrlc <pid>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char** argv) {
    if (argc >= 4 && !strcmp(argv[1], "start")) {
        SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
        HANDLE log = CreateFileA(argv[2], GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, 0, nullptr);
        char cmd[2048] = "";
        for (int i = 3; i < argc; ++i) { strcat(cmd, "\""); strcat(cmd, argv[i]); strcat(cmd, "\" "); }
        STARTUPINFOA si{}; si.cb = sizeof si; si.dwFlags = STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES;
        si.wShowWindow = SW_HIDE; si.hStdOutput = log; si.hStdError = log; si.hStdInput = nullptr;
        // own std handles must not be inherited, otherwise $(...) waits for the child to exit
        SetHandleInformation(GetStdHandle(STD_OUTPUT_HANDLE), HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(GetStdHandle(STD_ERROR_HANDLE), HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(GetStdHandle(STD_INPUT_HANDLE), HANDLE_FLAG_INHERIT, 0);
        PROCESS_INFORMATION pi{};
        if (!CreateProcessA(nullptr, cmd, nullptr, nullptr, TRUE, CREATE_NEW_CONSOLE, nullptr, nullptr, &si, &pi)) { printf("greska %lu\n", GetLastError()); return 1; }
        printf("%lu\n", pi.dwProcessId); return 0;
    }
    if (argc == 3) {
        DWORD pid = (DWORD)atoi(argv[2]);
        FreeConsole();
        if (!AttachConsole(pid)) { return 1; }
        if (!strcmp(argv[1], "enter")) {
            HANDLE in = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
            INPUT_RECORD r[2]{}; for (int i = 0; i < 2; ++i) { r[i].EventType = KEY_EVENT; r[i].Event.KeyEvent.bKeyDown = i == 0; r[i].Event.KeyEvent.wRepeatCount = 1; r[i].Event.KeyEvent.wVirtualKeyCode = VK_RETURN; r[i].Event.KeyEvent.uChar.AsciiChar = '\r'; }
            DWORD n = 0; BOOL ok = WriteConsoleInputA(in, r, 2, &n); FreeConsole(); return ok ? 0 : 2;
        }
        if (!strcmp(argv[1], "q")) {
            HANDLE in = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
            INPUT_RECORD r[2]{}; for (int i = 0; i < 2; ++i) { r[i].EventType = KEY_EVENT; r[i].Event.KeyEvent.bKeyDown = i == 0; r[i].Event.KeyEvent.wRepeatCount = 1; r[i].Event.KeyEvent.wVirtualKeyCode = 'Q'; r[i].Event.KeyEvent.uChar.AsciiChar = 'q'; }
            DWORD n = 0; BOOL ok = WriteConsoleInputA(in, r, 2, &n); FreeConsole(); return ok ? 0 : 2;
        }
        SetConsoleCtrlHandler(nullptr, TRUE);
        BOOL ok = GenerateConsoleCtrlEvent(CTRL_C_EVENT, 0); Sleep(100); FreeConsole(); return ok ? 0 : 3;
    }
    return 64;
}
