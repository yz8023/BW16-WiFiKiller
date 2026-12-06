/* BW16Flasher.exe — 烧录助手启动器(v1.8.4 双包模式)。
 *
 * Python 环境解析顺序(自动检测, 不再强制 runtime/ 随包):
 *   1. 注册表 HKCU\Software\BW16Flasher\EnvDir   — 环境包【InstallEnv.exe】固化时写入
 *   2. %LOCALAPPDATA%\BW16Env\pythonw.exe        — 固化默认位置
 *   3. runtime\pythonw.exe(程序旁边)             — 旧版完整包布局(向后兼容)
 * 找到环境后先做健康检查(import PySide6, serial), 不完整则提示重跑环境包。
 * 程序代码在 <本目录>\app\app.py(助手包), 兼容 runtime\app\app.py(旧完整包)。
 * 引擎/固件/驱动(flasher\ firmware\ drivers\)与助手包放在一起, 缺失会明确提示。
 * --selftest = 同步运行并回传退出码(供自动化验证)。
 * 启动器自身的失败原因写入 launcher.log。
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

static void fail_box(const wchar_t *msg)
{
    char utf8[1024]; int k = WideCharToMultiByte(CP_UTF8, 0, msg, -1, utf8, sizeof(utf8), NULL, NULL);
    if (k > 0) write_log(utf8);
    MessageBoxW(NULL, msg, L"BW16 烧录助手", MB_OK | MB_ICONERROR);
}

static void warn_box(const wchar_t *msg)
{
    char utf8[1024]; int k = WideCharToMultiByte(CP_UTF8, 0, msg, -1, utf8, sizeof(utf8), NULL, NULL);
    if (k > 0) write_log(utf8);
    MessageBoxW(NULL, msg, L"BW16 烧录助手", MB_OK | MB_ICONWARNING);
}

/* 从注册表读取固化的环境目录 */
static BOOL env_from_registry(WCHAR *out, DWORD n)
{
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\BW16Flasher", 0,
                      KEY_QUERY_VALUE, &k) != ERROR_SUCCESS)
        return FALSE;
    DWORD type = 0, sz = n * sizeof(WCHAR);
    LONG r = RegQueryValueExW(k, L"EnvDir", NULL, &type, (BYTE *)out, &sz);
    RegCloseKey(k);
    return (r == ERROR_SUCCESS && type == REG_SZ && sz > sizeof(WCHAR));
}

static BOOL default_env_dir(WCHAR *out, DWORD n)
{
    WCHAR lad[MAX_PATH];
    DWORD sz = GetEnvironmentVariableW(L"LOCALAPPDATA", lad, MAX_PATH);
    if (!sz || sz >= MAX_PATH)
        return FALSE;
    swprintf(out, n, L"%ls\\BW16Env", lad);
    return TRUE;
}

/* 环境健康检查: python -c "import PySide6, serial", 退出码 0 = 完整 */
static BOOL env_healthy(const WCHAR *pyw)
{
    WCHAR cmd[1024];
    swprintf(cmd, 1024, L"\"%ls\" -c \"import PySide6, serial\"", pyw);
    STARTUPINFOW si; ZeroMemory(&si, sizeof(si)); si.cb = sizeof(si);
    PROCESS_INFORMATION pi; ZeroMemory(&pi, sizeof(pi));
    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
                        NULL, NULL, &si, &pi))
        return FALSE;
    WaitForSingleObject(pi.hProcess, 30000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return code == 0;
}

static BOOL app_path(WCHAR *buf, size_t n)
{
    WCHAR a[MAX_PATH];
    swprintf(a, MAX_PATH, L"%ls\\app\\app.py", g_dir);          /* 助手包布局 */
    if (PathFileExistsW(a)) { swprintf(buf, n, L"%ls", a); return TRUE; }
    swprintf(a, MAX_PATH, L"%ls\\runtime\\app\\app.py", g_dir); /* 旧完整包布局 */
    if (PathFileExistsW(a)) { swprintf(buf, n, L"%ls", a); return TRUE; }
    return FALSE;
}

/* 写 UTF-8 文本文件(启动引导脚本可能含非 ASCII 路径) */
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

    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    BOOL selftest = FALSE;
    for (int i = 1; argv && i < argc; i++)
        if (wcscmp(argv[i], L"--selftest") == 0) selftest = TRUE;
    if (argv) LocalFree(argv);

    /* 数据目录可写性 */
    CreateDirectoryW(L"data", NULL);
    HANDLE h = CreateFileW(L"data\\launcher_test.tmp", GENERIC_WRITE, 0, NULL,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        fail_box(L"数据目录(data/)不可写 — 权限不足。\n\n"
                 L"请把整个文件夹移动到普通目录再运行, 例如 D:\\BW16 或桌面;\n"
                 L"不要放在 Program Files、C 盘根目录等需要管理员权限的位置。\n\n"
                 L"(本工具正常运行不需要管理员权限)");
        return 1;
    }
    CloseHandle(h);
    DeleteFileW(L"data\\launcher_test.tmp");

    /* 程序代码 */
    WCHAR app[MAX_PATH];
    if (!app_path(app, MAX_PATH)) {
        fail_box(L"缺少程序代码(app/app.py)。\n\n"
                 L"· 助手包: 解压后整个文件夹一起使用, 不要单独拿出 exe;\n"
                 L"· 如果是把新包覆盖到旧文件夹, 请确认压缩包里的 app 文件夹\n"
                 L"  也复制过去了(选择\"替换目标中的文件\")。");
        return 1;
    }

    /* Python 环境三处解析 */
    WCHAR pyw[MAX_PATH]; BOOL have = FALSE;
    WCHAR envdir[MAX_PATH]; envdir[0] = 0;
    if (env_from_registry(envdir, MAX_PATH))
        swprintf(pyw, MAX_PATH, L"%ls\\pythonw.exe", envdir), have = PathFileExistsW(pyw);
    if (!have && default_env_dir(envdir, MAX_PATH))
        swprintf(pyw, MAX_PATH, L"%ls\\pythonw.exe", envdir), have = PathFileExistsW(pyw);
    if (!have) {
        envdir[0] = 0;
        swprintf(pyw, MAX_PATH, L"%ls\\runtime\\pythonw.exe", g_dir);   /* 旧完整包 */
        have = PathFileExistsW(pyw);
    }
    if (!have) {
        fail_box(L"未检测到 Python 运行环境。\n\n"
                 L"本工具由两个包组成:\n"
                 L"  · 环境包(Python 环境, 只需安装一次)\n"
                 L"  · 烧录助手包(本程序, 更新只需换它)\n\n"
                 L"请下载并解压【环境包】, 双击里面的 InstallEnv.exe 完成一键固化,\n"
                 L"然后重新打开本工具。详情见本文件夹里的 README.txt。");
        return 2;
    }
    /* 外置环境做健康检查(旧完整包内置环境跳过, 保持启动速度) */
    if (envdir[0] && !env_healthy(pyw)) {
        fail_box(L"Python 环境不完整(界面库缺失或损坏)。\n\n"
                 L"请重新运行环境包里的 InstallEnv.exe 修复(几秒钟, 不用重下助手包);\n"
                 L"若问题仍在, 重新下载最新环境包再运行一次。");
        return 3;
    }
    /* 程序代码在 app\, 告诉 Python 去哪找模块 */
    WCHAR pypath[MAX_PATH + 16];
    swprintf(pypath, MAX_PATH + 16, L"%ls\\app", g_dir);
    SetEnvironmentVariableW(L"PYTHONPATH", pypath);

    /* 引擎/固件随包检查(缺失给明确提示, 但不阻止打开界面) */
    WCHAR eng[MAX_PATH];
    swprintf(eng, MAX_PATH, L"%ls\\flasher\\upload_image_tool_windows.exe", g_dir);
    if (!PathFileExistsW(eng))
        warn_box(L"烧录引擎缺失(flasher 文件夹)。\n\n"
                 L"烧录助手包里应自带 flasher / firmware / drivers 三个文件夹,\n"
                 L"它们和程序放在一起。请完整解压助手包, 不要单独移动 exe;\n"
                 L"如果杀毒软件删除了文件, 请把本文件夹加入白名单后重新解压。");

    /* 生成 data\bootstrap.py: embeddable Python 的 ._pth 隔离模式不会自动把
     * 脚本目录加进 sys.path(也忽略 PYTHONPATH), 所以由引导脚本显式接管,
     * 环境包(任意位置)与旧完整包(runtime\app)两种布局通吃。 */
    WCHAR appdir[MAX_PATH]; lstrcpynW(appdir, app, MAX_PATH); PathRemoveFileSpecW(appdir);
    WCHAR code[4096];
    swprintf(code, 4096,
             L"import sys, runpy\n"
             L"sys.path.insert(0, r\"%ls\")\n"
             L"sys.argv = [r\"%ls\"] + sys.argv[1:]\n"
             L"runpy.run_path(r\"%ls\", run_name=\"__main__\")\n",
             appdir, app, app);
    WCHAR boot[MAX_PATH];
    swprintf(boot, MAX_PATH, L"%ls\\data\\bootstrap.py", g_dir);
    if (!write_utf8(boot, code)) {
        fail_box(L"无法写入启动引导文件(data/bootstrap.py) — 请检查文件夹是否可写。");
        return 1;
    }

    WCHAR cmd[32768];
    swprintf(cmd, 32768, selftest ? L"\"%ls\" \"%ls\" --selftest" : L"\"%ls\" \"%ls\"", pyw, boot);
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
