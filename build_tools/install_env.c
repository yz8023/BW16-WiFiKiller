/* InstallEnv.exe — BW16 烧录助手【环境包】一键固化程序。
 *
 * 作用: 把本程序旁边的 runtime\(Python + 界面库)完整复制到
 *       %LOCALAPPDATA%\BW16Env, 并写入注册表 HKCU\Software\BW16Flasher\EnvDir,
 *       让烧录助手(任意版本/任意文件夹)都能自动检测到这套环境。
 * 只需运行一次; 以后更新烧录助手包不用再装。重复运行 = 覆盖修复。
 * 不写任何系统目录、不需要管理员权限。
 */
#include <windows.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <stdio.h>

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

static void boxlog(const wchar_t *msg, UINT icon)
{
    char utf8[2048]; int k = WideCharToMultiByte(CP_UTF8, 0, msg, -1, utf8, sizeof(utf8), NULL, NULL);
    if (k > 0) write_log(utf8);
    MessageBoxW(NULL, msg, L"BW16 烧录助手 — 安装环境", MB_OK | icon);
}

static void dz(wchar_t *buf, size_t n)      /* SHFileOperation 要求双 \0 结尾 */
{
    size_t l = lstrlenW(buf);
    if (l + 1 < n) { buf[l + 1] = 0; }
    else { buf[l] = 0; }
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, PWSTR pCmdLine, int nShow)
{
    (void)hInst; (void)hPrev; (void)pCmdLine; (void)nShow;
    WCHAR src[MAX_PATH], dst[MAX_PATH], lad[MAX_PATH];

    DWORD n = GetModuleFileNameW(NULL, src, MAX_PATH);
    if (!n) { boxlog(L"无法定位程序目录", MB_ICONERROR); return 1; }
    PathRemoveFileSpecW(src);                       /* 环境包解压目录 */
    PathAppendW(src, L"runtime");
    if (!PathFileExistsW(src)) {
        boxlog(L"找不到 runtime 文件夹 — 请不要单独移动 InstallEnv.exe,\n"
               L"保持它和 runtime 文件夹在一起(完整解压环境包)。", MB_ICONERROR);
        return 1;
    }

    DWORD sz = GetEnvironmentVariableW(L"LOCALAPPDATA", lad, MAX_PATH);
    if (!sz || sz >= MAX_PATH) {
        sz = GetEnvironmentVariableW(L"USERPROFILE", lad, MAX_PATH);
        if (!sz || sz >= MAX_PATH) {
            boxlog(L"无法定位用户目录(LOCALAPPDATA/USERPROFILE 都不可用)。", MB_ICONERROR);
            return 1;
        }
        PathAppendW(lad, L"AppData\\Local");
        CreateDirectoryW(lad, NULL);
    }
    swprintf(dst, MAX_PATH, L"%ls\\BW16Env", lad);

    /* 若已存在旧环境 → 先删除(重复运行 = 覆盖修复) */
    if (PathFileExistsW(dst)) {
        wchar_t del[MAX_PATH + 2]; lstrcpynW(del, dst, MAX_PATH); dz(del, MAX_PATH + 2);
        SHFILEOPSTRUCTW op; ZeroMemory(&op, sizeof(op));
        op.hwnd = NULL; op.wFunc = FO_DELETE; op.pFrom = del;
        op.fFlags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
        int r = SHFileOperationW(&op);
        if (r != 0 || PathFileExistsW(dst)) {
            boxlog(L"旧环境文件夹无法删除(可能被占用)。\n\n"
                   L"请关闭正在运行的 BW16 烧录助手后重试; 若仍失败,\n"
                   L"手动删除 %LOCALAPPDATA%\\BW16Env 后再运行本程序。", MB_ICONERROR);
            return 1;
        }
    }

    /* 复制 runtime\ → BW16Env */
    wchar_t from[MAX_PATH + 2], to[MAX_PATH + 2];
    lstrcpynW(from, src, MAX_PATH); dz(from, MAX_PATH + 2);
    lstrcpynW(to, dst, MAX_PATH);   dz(to, MAX_PATH + 2);
    SHFILEOPSTRUCTW cp; ZeroMemory(&cp, sizeof(cp));
    cp.hwnd = NULL; cp.wFunc = FO_COPY; cp.pFrom = from; cp.pTo = to;
    cp.fFlags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI | FOF_NOCONFIRMMKDIR;
    int rc = SHFileOperationW(&cp);
    WCHAR pyw[MAX_PATH];
    swprintf(pyw, MAX_PATH, L"%ls\\pythonw.exe", dst);
    if (rc != 0 || cp.fAnyOperationsAborted || !PathFileExistsW(pyw)) {
        boxlog(L"环境复制失败(磁盘空间不足或被杀毒软件拦截?)。\n\n"
               L"· 确认目标盘剩余空间充足(约 1GB);\n"
               L"· 把环境包解压到本地磁盘再运行(不要在压缩软件里直接双击);\n"
               L"· 加入杀毒软件白名单后重试。", MB_ICONERROR);
        return 1;
    }

    /* 版本标记(将来环境升级时用于检测) */
    {
        wchar_t mk[MAX_PATH]; swprintf(mk, MAX_PATH, L"%ls\\env_version.txt", dst);
        FILE *f = _wfopen(mk, L"w");
        if (f) { fputs("py311-pyside693-1\n", f); fclose(f); }
    }

    /* 写注册表: 烧录助手从此自动检测到这里 */
    {
        HKEY k;
        LONG r = RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\BW16Flasher", 0, NULL, 0,
                                 KEY_SET_VALUE, NULL, &k, NULL);
        if (r == ERROR_SUCCESS) {
            RegSetValueExW(k, L"EnvDir", 0, REG_SZ, (const BYTE *)dst,
                           (lstrlenW(dst) + 1) * sizeof(WCHAR));
            RegCloseKey(k);
        } else {
            /* 注册表写不进去也能用: 助手会探测默认位置 %LOCALAPPDATA%\BW16Env */
            write_log("registry write failed (will rely on default path)");
        }
    }

    boxlog(L"环境已固化完成(一次性)。\n\n"
           L"· 已安装到: %LOCALAPPDATA%\\BW16Env\n"
           L"· 以后更新【烧录助手包】不需要再装环境;\n"
           L"· 本环境包可以删除, 也可以留着重装系统后再用;\n"
           L"· 现在可以打开烧录助手了(BW16Flasher.exe)。",
           MB_ICONINFORMATION);
    return 0;
}
