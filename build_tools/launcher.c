/* BW16Flasher.exe — 便携启动器:定位 runtime\pythonw.exe 并运行 runtime\app\app.py。
 * 双击 = 后台启动(无控制台);--selftest = 同步运行并回传退出码(供自动化验证)。
 */
#include <windows.h>
#include <shlwapi.h>
#include <stdio.h>

static WCHAR g_dir[MAX_PATH];

static BOOL build_cmdline(wchar_t *buf, size_t n, BOOL selftest)
{
    WCHAR pyw[MAX_PATH], app[MAX_PATH];
    swprintf(pyw, MAX_PATH, L"%ls\\runtime\\pythonw.exe", g_dir);
    swprintf(app, MAX_PATH, L"%ls\\runtime\\app\\app.py", g_dir);
    if (!PathFileExistsW(pyw) || !PathFileExistsW(app))
        return FALSE;
    if (selftest)
        swprintf(buf, n, L"\"%ls\" \"%ls\" --selftest", pyw, app);
    else
        swprintf(buf, n, L"\"%ls\" \"%ls\"", pyw, app);
    return TRUE;
}

/* 弹一个消息框告诉用户哪里坏了(启动器自身的失败,不是应用的) */
static void fail_box(const wchar_t *msg)
{
    MessageBoxW(NULL, msg, L"BW16 烧录助手", MB_OK | MB_ICONERROR);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, PWSTR pCmdLine, int nShow)
{
    (void)hInst; (void)hPrev; (void)pCmdLine; (void)nShow;
    DWORD n = GetModuleFileNameW(NULL, g_dir, MAX_PATH);
    if (!n) { fail_box(L"无法定位程序目录"); return 1; }
    PathRemoveFileSpecW(g_dir);
    SetCurrentDirectoryW(g_dir);
    /* 强制 UTF-8 模式: 中文 Windows 默认 GBK, 避免 wisland 中文日志/配置在 print 与文件名上踩坑 */
    SetEnvironmentVariableW(L"PYTHONUTF8", L"1");

    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    BOOL selftest = FALSE;
    for (int i = 1; argv && i < argc; i++)
        if (wcscmp(argv[i], L"--selftest") == 0) selftest = TRUE;
    if (argv) LocalFree(argv);

    WCHAR cmd[32768];
    if (!build_cmdline(cmd, 32768, selftest)) {
        fail_box(L"缺少 runtime 运行环境 — 请完整解压后再运行,不要单独移动 exe。");
        return 1;
    }

    STARTUPINFOW si; ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi; ZeroMemory(&pi, sizeof(pi));
    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE,
                        CREATE_UNICODE_ENVIRONMENT | (selftest ? CREATE_NO_WINDOW : 0),
                        NULL, g_dir, &si, &pi)) {
        fail_box(L"启动失败 — 请确认文件完整,并尝试把本文件夹加入杀毒软件白名单。");
        return 1;
    }
    CloseHandle(pi.hThread);
    if (selftest) {
        WaitForSingleObject(pi.hProcess, 300000);
        DWORD code = 1;
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hProcess);
        return (int)code;
    }
    CloseHandle(pi.hProcess);
    return 0;
}
