/* InstallEnv.exe — BW16 环境包入口(带灵动岛 UI 的环境管理器)。
 * 定位本程序旁边的 runtime\pythonw.exe, 运行 runtime\envapp\env_main.py。
 * 命令行透传: InstallEnv.exe --install = 无界面直接固化(--status/--clean 同理)。
 * 失败原因写入 env_install.log。
 */
#include <windows.h>
#include <shlwapi.h>
#include <stdio.h>

static WCHAR g_dir[MAX_PATH];

static void write_log(const char *msg)
{
    FILE *f = fopen("env_install.log", "a");
    if (f) {
        SYSTEMTIME st; GetLocalTime(&st);
        fprintf(f, "[%04u-%02u-%02u %02u:%02u:%02u] %s\n",
                st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, msg);
        fclose(f);
    }
}

static void fail_box(const wchar_t *msg)
{
    char utf8[1024]; int k = WideCharToMultiByte(CP_UTF8, 0, msg, -1, utf8, sizeof(utf8), NULL, NULL);
    if (k > 0) write_log(utf8);
    MessageBoxW(NULL, msg, L"BW16 环境管理器", MB_OK | MB_ICONERROR);
}

static BOOL write_utf8(const wchar_t *path, const wchar_t *text)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return FALSE;
    char *buf = (char *)HeapAlloc(GetProcessHeap(), 0, n);
    if (!buf) return FALSE;
    WideCharToMultiByte(CP_UTF8, 0, text, -1, buf, n, NULL, NULL);
    FILE *f = _wfopen(path, L"wb");
    BOOL ok = FALSE;
    if (f) { ok = fwrite(buf, 1, n - 1, f) == (size_t)(n - 1); fclose(f); }
    HeapFree(GetProcessHeap(), 0, buf);
    return ok;
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, PWSTR pCmdLine, int nShow)
{
    (void)hInst; (void)hPrev; (void)pCmdLine; (void)nShow;
    DWORD n = GetModuleFileNameW(NULL, g_dir, MAX_PATH);
    if (!n) { fail_box(L"无法定位程序目录"); return 1; }
    PathRemoveFileSpecW(g_dir);
    SetCurrentDirectoryW(g_dir);
    SetEnvironmentVariableW(L"PYTHONUTF8", L"1");

    WCHAR pyw[MAX_PATH], app[MAX_PATH], boot[MAX_PATH];
    swprintf(pyw, MAX_PATH, L"%ls\\runtime\\pythonw.exe", g_dir);
    swprintf(app, MAX_PATH, L"%ls\\runtime\\envapp\\env_main.py", g_dir);
    if (!PathFileExistsW(pyw) || !PathFileExistsW(app)) {
        fail_box(L"找不到运行环境(runtime)或环境管理器程序(envapp)。\n\n"
                 L"请不要单独移动 InstallEnv.exe — 保持它和 runtime 文件夹在一起"
                 L"(完整解压环境包 zip 后再运行)。");
        return 1;
    }
    SetCurrentDirectoryW(g_dir);
    PathAppendW(g_dir, L"runtime");          /* 引擎工作目录无关紧要, 但保持 cwd 在包内 */

    /* 命令行参数透传(--install/--status/--clean) */
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    WCHAR args[1024] = L"";
    for (int i = 1; argv && i < argc; i++) {
        wcsncat(args, L" \"", 1023 - lstrlenW(args));
        wcsncat(args, argv[i], 1020 - lstrlenW(args));
        wcsncat(args, L"\"", 1023 - lstrlenW(args));
    }
    if (argv) LocalFree(argv);

    /* data 目录可写性 */
    CreateDirectoryW(L"data", NULL);
    HANDLE h = CreateFileW(L"data\\env_test.tmp", GENERIC_WRITE, 0, NULL,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        fail_box(L"数据目录(data/)不可写 — 权限不足。\n\n"
                 L"请把环境包解压到普通文件夹(如 D:\\Env)再运行 InstallEnv.exe;\n"
                 L"不要放在 Program Files、C 盘根目录等需要管理员权限的位置。");
        return 1;
    }
    CloseHandle(h);
    DeleteFileW(L"data\\env_test.tmp");

    /* 生成 bootstrap(与烧录助手同因: ._pth 隔离模式不带脚本目录) */
    PathRemoveFileSpecW(g_dir);              /* 回到包根 */
    PathAppendW(g_dir, L"data");
    CreateDirectoryW(g_dir, NULL);
    swprintf(boot, MAX_PATH, L"%ls\\bootstrap.py", g_dir);
    {
        WCHAR code[2048];
        swprintf(code, 2048,
                 L"import sys, runpy\n"
                 L"sys.path.insert(0, r\"%ls\")\n"
                 L"sys.argv = [r\"%ls\"]%ls\n"
                 L"runpy.run_path(r\"%ls\", run_name=\"__main__\")\n",
                 app, app, args[0] ? args : L"", app);
        if (!write_utf8(boot, code)) {
            fail_box(L"无法写入启动引导文件(data/bootstrap.py) — 文件夹不可写。");
            return 1;
        }
    }
    PathRemoveFileSpecW(g_dir);              /* 回到包根 */

    WCHAR cmd[32768];
    swprintf(cmd, 32768, L"\"%ls\" \"%ls\"", pyw, boot);
    STARTUPINFOW si; ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi; ZeroMemory(&pi, sizeof(pi));
    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_UNICODE_ENVIRONMENT,
                        NULL, g_dir, &si, &pi)) {
        fail_box(L"启动失败 — 请把本文件夹加入杀毒软件白名单后重试。");
        return 1;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
