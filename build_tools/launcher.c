/* BW16Flasher.exe — 便携启动器:定位 runtime\pythonw.exe 并运行 runtime\app\app.py。
 * 双击 = 后台启动(无控制台);--selftest = 同步运行并回传退出码(供自动化验证)。
 * v1.8.3 起: 启动器自身的失败原因写入 launcher.log(便于远程排查), 并增加
 * 数据目录可写性检查(权限不足给出明确的"移动文件夹"指引)。
 */
#include <windows.h>
#include <shlwapi.h>
#include <stdio.h>

static WCHAR g_dir[MAX_PATH];

static void write_log(const char *msg)
{
    FILE *f = fopen("launcher.log", "a");
    if (f) {
        SYSTEMTIME st; GetLocalTime(&st);
        fprintf(f, "[%04u-%02u-%02u %02u:%02u:%02u] %s\n",
                st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, msg);
        fclose(f);
    }
}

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

/* 弹一个消息框告诉用户哪里坏了(启动器自身的失败,不是应用的), 同时落日志 */
static void fail_box(const wchar_t *msg)
{
    /* 宽字符转 UTF-8 落日志(文件用记事本可读) */
    char utf8[1024]; int k = WideCharToMultiByte(CP_UTF8, 0, msg, -1, utf8, sizeof(utf8), NULL, NULL);
    if (k > 0) write_log(utf8);
    MessageBoxW(NULL, msg, L"BW16 烧录助手", MB_OK | MB_ICONERROR);
}

/* 数据目录(data/)可写性: 配置/锁/日志都写这里, 不可写则后面必然异常 */
static BOOL data_dir_writable(void)
{
    CreateDirectoryW(L"data", NULL);
    HANDLE h = CreateFileW(L"data\\launcher_test.tmp", GENERIC_WRITE, 0, NULL,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(h);
    DeleteFileW(L"data\\launcher_test.tmp");
    return TRUE;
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

    if (!data_dir_writable()) {
        fail_box(L"数据目录(data/)不可写 — 权限不足。\n\n"
                 L"请把整个文件夹移动到普通目录再运行, 例如 D:\\BW16 或桌面;\n"
                 L"不要放在 Program Files、C 盘根目录等需要管理员权限的位置。\n\n"
                 L"(本工具正常运行不需要管理员权限)");
        return 1;
    }

    WCHAR cmd[32768];
    if (!build_cmdline(cmd, 32768, selftest)) {
        fail_box(L"缺少 runtime 运行环境。\n\n"
                 L"· 完整版 zip 自带运行环境, 解压后直接双击 BW16Flasher.exe 即可;\n"
                 L"· 更新包只含程序本身, 必须先解压过一次完整版, 再把更新包\n"
                 L"  解压覆盖到同一个文件夹里;\n"
                 L"· 也请确认 exe 和 runtime 文件夹在一起, 不要单独移动 exe。");
        return 1;
    }

    STARTUPINFOW si; ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi; ZeroMemory(&pi, sizeof(pi));
    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE,
                        CREATE_UNICODE_ENVIRONMENT | (selftest ? CREATE_NO_WINDOW : 0),
                        NULL, g_dir, &si, &pi)) {
        fail_box(L"启动失败 — 请确认文件完整, 并尝试把本文件夹加入杀毒软件白名单。");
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
