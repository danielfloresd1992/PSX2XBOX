/* Lanzador de PSX2XBOX para Windows: abre la app con el Python integrado,
   sin ventana de consola. Desarrollado por raterito66. */
#include <windows.h>
#include <wchar.h>

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, LPWSTR args, int show) {
    (void)inst; (void)prev; (void)show;
    static wchar_t dir[MAX_PATH], py[MAX_PATH + 64], script[MAX_PATH + 64], cmd[32768];
    GetModuleFileNameW(NULL, dir, MAX_PATH);
    wchar_t *slash = wcsrchr(dir, L'\\');
    if (slash) *slash = 0;
    swprintf(py, MAX_PATH + 64, L"%ls\\python\\pythonw.exe", dir);
    swprintf(script, MAX_PATH + 64, L"%ls\\app\\run.py", dir);
    swprintf(cmd, 32768, L"\"%ls\" \"%ls\" %ls", py, script, args ? args : L"");
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    if (!CreateProcessW(py, cmd, NULL, NULL, FALSE, 0, NULL, dir, &si, &pi)) {
        wchar_t msg[1024];
        swprintf(msg, 1024, L"No se pudo iniciar PSX2XBOX.\n\nFalta: %ls\n\nReinstala la aplicación.", py);
        MessageBoxW(NULL, msg, L"PSX2XBOX", MB_ICONERROR);
        return 1;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
