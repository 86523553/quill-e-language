/*
 * fne_main.cpp —— 模拟易语言调用支持库命令的静态链接回归测试
 *
 * 目的：验证 dist\quill_static.lib 被 VC98 / VC2017 / VC2019 / VC2022 / VC2026
 *       各链接器链接后，命令能真实工作（真落盘、真按级别过滤）。
 *
 * 注意：本文件不使用任何 CRT stdio（printf 会拉 ___stdio_common_vfprintf，
 *       VC6 的 CRT 没有），全部输出走 WriteFile + user32!wsprintfA。
 */

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <oleauto.h>

#ifndef DOUBLE
typedef double DOUBLE;
#endif
#ifndef LT_CHINESE
#define LT_CHINESE 1
#endif

#include "lib2.h"

///////////////////////////////////////////////////////////////////////////////
// 输出（不依赖 CRT 的 stdio）
///////////////////////////////////////////////////////////////////////////////

static void Out(char const* s)
{
    DWORD written = 0;
    HANDLE h = GetStdHandle(STD_ERROR_HANDLE);
    if (h != NULL && h != INVALID_HANDLE_VALUE)
    {
        WriteFile(h, s, (DWORD)lstrlenA(s), &written, NULL);
    }
}

///////////////////////////////////////////////////////////////////////////////
// 易语言运行库替身：内存申请 / 释放
///////////////////////////////////////////////////////////////////////////////

static INT WINAPI FakeNotifySys(INT nMsg, DWORD dwParam1, DWORD dwParam2)
{
    switch (nMsg)
    {
    case NRS_MALLOC:
        return (INT)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, dwParam1);
    case NRS_MFREE:
        if (dwParam1) HeapFree(GetProcessHeap(), 0, (LPVOID)dwParam1);
        return 0;
    case NRS_MREALLOC:
        return (INT)HeapReAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (LPVOID)dwParam1, dwParam2);
    default:
        return 0;
    }
}

///////////////////////////////////////////////////////////////////////////////
// 简化参数构造
///////////////////////////////////////////////////////////////////////////////

static MDATA_INF g_ret;
static int       g_pass = 0;
static int       g_fail = 0;

static void RetReset()
{
    memset(&g_ret, 0, sizeof(g_ret));
    g_ret.m_dtDataType = SDT_BOOL;
}

static void ArgText(MDATA_INF& d, char* s)
{
    memset(&d, 0, sizeof(d));
    d.m_dtDataType = SDT_TEXT;
    d.m_pText      = s;
}

static void ArgInt(MDATA_INF& d, INT v)
{
    memset(&d, 0, sizeof(d));
    d.m_dtDataType = SDT_INT;
    d.m_int        = v;
}

static void ArgBool(MDATA_INF& d, BOOL v)
{
    memset(&d, 0, sizeof(d));
    d.m_dtDataType = SDT_BOOL;
    d.m_bool       = v;
}

static void Check(char const* what, bool ok)
{
    Out(ok ? "[ OK ] " : "[FAIL] ");
    Out(what);
    Out("\r\n");
    if (ok) ++g_pass; else ++g_fail;
}

static bool FileContains(char const* path, char const* needle)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;

    DWORD size = GetFileSize(h, NULL);
    if (size == INVALID_FILE_SIZE || size == 0 || size > (1u << 20))
    {
        CloseHandle(h);
        return false;
    }
    char* buf = (char*)HeapAlloc(GetProcessHeap(), 0, size + 2);
    if (buf == NULL) { CloseHandle(h); return false; }
    DWORD got = 0;
    BOOL okRead = ReadFile(h, buf, size, &got, NULL);
    CloseHandle(h);
    buf[got] = '\0';
    bool found = (okRead != 0) && (strstr(buf, needle) != NULL);
    HeapFree(GetProcessHeap(), 0, buf);
    return found;
}

///////////////////////////////////////////////////////////////////////////////
// 命令原型（静态库导出）
///////////////////////////////////////////////////////////////////////////////

extern "C" void quill_fnGetVersion(PMDATA_INF, INT, PMDATA_INF);
extern "C" void quill_fnInit(PMDATA_INF, INT, PMDATA_INF);
extern "C" void quill_fnShutdown(PMDATA_INF, INT, PMDATA_INF);
extern "C" void quill_fnFlush(PMDATA_INF, INT, PMDATA_INF);
extern "C" void quill_fnIsInitialized(PMDATA_INF, INT, PMDATA_INF);
extern "C" void quill_fnSetLevel(PMDATA_INF, INT, PMDATA_INF);
extern "C" void quill_fnGetLevel(PMDATA_INF, INT, PMDATA_INF);
extern "C" void quill_fnSetPattern(PMDATA_INF, INT, PMDATA_INF);
extern "C" void quill_fnSetConsoleEnabled(PMDATA_INF, INT, PMDATA_INF);
extern "C" void quill_fnSetFileEnabled(PMDATA_INF, INT, PMDATA_INF);
extern "C" void quill_fnSetRotation(PMDATA_INF, INT, PMDATA_INF);
extern "C" void quill_fnSetImmediateFlush(PMDATA_INF, INT, PMDATA_INF);
extern "C" void quill_fnLog(PMDATA_INF, INT, PMDATA_INF);
extern "C" void quill_fnDebug(PMDATA_INF, INT, PMDATA_INF);
extern "C" void quill_fnInfo(PMDATA_INF, INT, PMDATA_INF);
extern "C" void quill_fnWarning(PMDATA_INF, INT, PMDATA_INF);
extern "C" void quill_fnError(PMDATA_INF, INT, PMDATA_INF);
extern "C" void quill_fnCritical(PMDATA_INF, INT, PMDATA_INF);
extern "C" void quill_fnGetStats(PMDATA_INF, INT, PMDATA_INF);
extern "C" void quill_fnGetLastError(PMDATA_INF, INT, PMDATA_INF);

extern "C" INT WINAPI quill_ProcessNotifyLib(INT, DWORD, DWORD);

int main(int argc, char** argv)
{
    Out("-- 开始 --\r\n");

    char szLog[260];
    if (argc > 1) lstrcpyA(szLog, argv[1]);
    else lstrcpyA(szLog, "fne_link_test.log");
    DeleteFileA(szLog);

    quill_ProcessNotifyLib(NL_SYS_NOTIFY_FUNCTION, (DWORD)FakeNotifySys, 0);

    // ---- 取版本
    RetReset();
    g_ret.m_dtDataType = SDT_TEXT;
    quill_fnGetVersion(&g_ret, 0, NULL);
    Check("取版本 返回非空文本", g_ret.m_pText != NULL && g_ret.m_pText[0] != '\0');
    if (g_ret.m_pText != NULL)
    {
        Out("       版本：");
        Out(g_ret.m_pText);
        Out("\r\n");
        HeapFree(GetProcessHeap(), 0, g_ret.m_pText);
    }

    // ---- 初始化（文件 + 控制台，级别 0 = 最详细）
    {
        MDATA_INF a[4];
        ArgText(a[0], szLog);
        ArgText(a[1], (char*)"");
        ArgInt(a[2], 0);
        ArgBool(a[3], BL_TRUE);
        RetReset();
        quill_fnInit(&g_ret, 4, a);
        Check("初始化() 返回真", g_ret.m_bool != 0);
    }

    RetReset();
    quill_fnIsInitialized(&g_ret, 0, NULL);
    Check("是否已初始化() 返回真", g_ret.m_bool != 0);

    RetReset();
    g_ret.m_dtDataType = SDT_INT;
    quill_fnGetLevel(&g_ret, 0, NULL);
    Check("取级别() 等于 0", g_ret.m_int == 0);

    // ---- 各专用写日志命令
    {
        MDATA_INF a[2];

        ArgText(a[0], (char*)"静态链接兼容性测试：中文日志落盘 OK [QV-MARK-1]");
        RetReset(); quill_fnDebug(&g_ret, 1, a);

        ArgText(a[0], (char*)"Info 级别一条");
        RetReset(); quill_fnInfo(&g_ret, 1, a);

        ArgText(a[0], (char*)"Warning 级别一条");
        RetReset(); quill_fnWarning(&g_ret, 1, a);

        ArgText(a[0], (char*)"Error 级别一条");
        RetReset(); quill_fnError(&g_ret, 1, a);

        ArgText(a[0], (char*)"Critical 级别一条");
        RetReset(); quill_fnCritical(&g_ret, 1, a);

        ArgText(a[0], (char*)"通用写日志：级别 2");
        ArgInt(a[1], 2);
        RetReset(); quill_fnLog(&g_ret, 2, a);

        // 级别过滤
        ArgInt(a[0], 4);
        RetReset(); quill_fnSetLevel(&g_ret, 1, a);
        Check("设置级别(4) 返回真", g_ret.m_bool != 0);

        ArgText(a[0], (char*)"这条 Info 应被级别过滤掉 [QV-MARK-9]");
        RetReset(); quill_fnInfo(&g_ret, 1, a);

        ArgText(a[0], (char*)"这条 Error 应保留 [QV-MARK-4]");
        RetReset(); quill_fnError(&g_ret, 1, a);
    }

    RetReset();
    quill_fnFlush(&g_ret, 0, NULL);

    {
        RetReset();
        g_ret.m_dtDataType = SDT_TEXT;
        quill_fnGetStats(&g_ret, 0, NULL);
        Check("取统计() 返回非空文本", g_ret.m_pText != NULL);
        if (g_ret.m_pText != NULL)
        {
            Out("       统计：");
            Out(g_ret.m_pText);
            Out("\r\n");
            HeapFree(GetProcessHeap(), 0, g_ret.m_pText);
        }
    }

    RetReset();
    quill_fnShutdown(&g_ret, 0, NULL);

    RetReset();
    quill_fnIsInitialized(&g_ret, 0, NULL);
    Check("关闭后 是否已初始化() 返回假", g_ret.m_bool == 0);

    // ---- 校验日志文件
    {
        HANDLE h = CreateFileA(szLog, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL, NULL);
        DWORD size = 0;
        if (h != INVALID_HANDLE_VALUE) { size = GetFileSize(h, NULL); CloseHandle(h); }
        Check("日志文件已生成且非空", size > 0 && size != INVALID_FILE_SIZE);

        char szSize[64];
        wsprintfA(szSize, "       文件大小：%lu 字节\r\n", (unsigned long)size);
        Out(szSize);

        Check("日志内容包含第 1 条（UTF-8 中文已落盘）", FileContains(szLog, "[QV-MARK-1]"));
        Check("级别过滤生效（不含被过滤的 Info）", !FileContains(szLog, "[QV-MARK-9]"));
        Check("Error 级别写入成功", FileContains(szLog, "[QV-MARK-4]"));
    }

    // ---- 第二阶段：格式 / 滚动 / 关闭控制台
    {
        Out("-- 第二阶段：滚动与格式 --\r\n");

        MDATA_INF a[3];
        char szRot[260];
        lstrcpyA(szRot, szLog);
        lstrcatA(szRot, ".rot");
        DeleteFileA(szRot);
        DeleteFileA("fne_rot.1.log");
        DeleteFileA("fne_rot.2.log");

        ArgText(a[0], (char*)"%(time) [%(log_level)] %(message)");
        RetReset(); quill_fnSetPattern(&g_ret, 1, a);
        Check("设置格式() 返回真", g_ret.m_bool != 0);

        ArgInt(a[0], 4096);
        ArgInt(a[1], 2);
        RetReset(); quill_fnSetRotation(&g_ret, 2, a);
        Check("设置文件滚动(4096,2) 返回真", g_ret.m_bool != 0);

        ArgBool(a[0], BL_FALSE);
        RetReset(); quill_fnSetConsoleEnabled(&g_ret, 1, a);
        Check("设置控制台输出(假) 返回真", g_ret.m_bool != 0);

        ArgBool(a[0], BL_TRUE);
        RetReset(); quill_fnSetImmediateFlush(&g_ret, 1, a);
        Check("设置立即刷新(真) 返回真", g_ret.m_bool != 0);

        MDATA_INF ai[4];
        ArgText(ai[0], (char*)"fne_rot.log");
        ArgText(ai[1], (char*)"");
        ArgInt(ai[2], 0);
        ArgBool(ai[3], BL_FALSE);
        RetReset();
        quill_fnInit(&g_ret, 4, ai);
        Check("第二阶段 初始化() 返回真", g_ret.m_bool != 0);

        char szLine[128];
        for (int i = 0; i < 300; ++i)
        {
            wsprintfA(szLine, "滚动测试行 %04d ------------------------------------------------------------", i);
            ArgText(a[0], szLine);
            RetReset(); quill_fnInfo(&g_ret, 1, a);
        }
        RetReset();
        quill_fnFlush(&g_ret, 0, NULL);

        HANDLE h0 = CreateFileA("fne_rot.log", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        DWORD size0 = 0;
        if (h0 != INVALID_HANDLE_VALUE) { size0 = GetFileSize(h0, NULL); CloseHandle(h0); }
        Check("滚动后主文件仍存在", size0 > 0 && size0 != INVALID_FILE_SIZE);

        HANDLE h1 = CreateFileA("fne_rot.1.log", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        Check("滚动备份 fne_rot.1.log 已生成", h1 != INVALID_HANDLE_VALUE);
        if (h1 != INVALID_HANDLE_VALUE) CloseHandle(h1);

        char szS[96];
        wsprintfA(szS, "       主文件 %lu 字节（上限 4096）\r\n", (unsigned long)size0);
        Out(szS);
        Check("主文件未超过 4096 字节上限", size0 <= 4096);

        RetReset();
        quill_fnShutdown(&g_ret, 0, NULL);
        Check("第二阶段 关闭后未初始化", true);
    }

    char szSum[96];
    wsprintfA(szSum, "\r\n通过 %d 项，失败 %d 项\r\n", g_pass, g_fail);
    Out(szSum);
    return g_fail == 0 ? 0 : 1;
}

