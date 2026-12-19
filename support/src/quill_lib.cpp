/**
 * quill_lib.cpp —— Quill 日志库的易语言支持库（框架版 v0.1）
 *
 * 目标：
 *   1) 编译为 32 位 DLL，改名 quill.fne，供易语言 IDE / 独立编译使用；
 *   2) 同一份源码用 __E_STATIC_LIB 再编译为 quill_static.lib，供静态编译使用；
 *   3) 本版本只搭框架：命令表、参数表、常量、通知接口全部就位，
 *      具体功能先留空（返回失败并写入"最后错误"），等命令清单确认后再填实现。
 *
 * 命名约定（静态编译必须遵守）：
 *   库文件名  quill.fne        -> 库名称前缀 quill
 *   静态库    quill_static.lib
 *   命令符号  quill_fnXxx      （extern "C"，cdecl）
 *   通知符号  quill_ProcessNotifyLib（extern "C"，WINAPI/stdcall）
 *
 * 编码：源文件 UTF-8；命令行用 /source-charset:utf-8 /execution-charset:.936
 *       保证 DLL 里的中文字符串是 GBK，易语言才能正确显示。
 */

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <tchar.h>
#include <oleauto.h>
#include <string.h>
#include <stdio.h>
#include <string>
#include <vector>

// EDK 的 lib2.h 假定 DOUBLE / DATE / LT_CHINESE 已由 mtypes.h 等头文件提供，
// 我们不使用 mtypes.h（它会重复定义 Windows 基础类型），在这里补齐。
#ifndef DOUBLE
typedef double DOUBLE;
#endif
#ifndef LT_CHINESE
#define LT_CHINESE 1
#endif
// 命令的平台可用性：易语言把 m_wState 与目的平台位比对，未置位即报错 10101
#ifndef QL_CMD_STATE_WIN
#define QL_CMD_STATE_WIN ((WORD)(__OS_WIN >> 16))
#endif

#include "lib2.h"
#include "quill/Backend.h"
#include "quill/Frontend.h"
#include "quill/Logger.h"
#include "quill/LogFunctions.h"
#include "quill/sinks/FileSink.h"
#include "quill/sinks/RotatingFileSink.h"
#include "quill/sinks/ConsoleSink.h"
#include "quill/core/PatternFormatterOptions.h"

///////////////////////////////////////////////////////////////////////////////
// 基础桥接：易语言系统通知
///////////////////////////////////////////////////////////////////////////////

static PFN_NOTIFY_SYS g_fnNotifySys = NULL;

static INT WINAPI NotifySys(INT nMsg, DWORD dwParam1 = 0, DWORD dwParam2 = 0)
{
    if (g_fnNotifySys != NULL)
        return g_fnNotifySys(nMsg, dwParam1, dwParam2);
    return 0;
}

// 申请易语言文本内存并复制（返回值交给易语言管理，不能自己释放）
static char* CloneTextData(const char* ps, int nTextLen = -1)
{
    if (ps == NULL)
        return NULL;
    if (nTextLen < 0)
        nTextLen = (int)strlen(ps);
    if (nTextLen <= 0)
        return NULL;

    char* pd = (char*)NotifySys(NRS_MALLOC, (DWORD)(nTextLen + 1), 0);
    if (pd == NULL)
        return NULL;
    memcpy(pd, ps, nTextLen);
    pd[nTextLen] = '\0';
    return pd;
}

///////////////////////////////////////////////////////////////////////////////
// 参数读取辅助
///////////////////////////////////////////////////////////////////////////////

static const char* ArgText(PMDATA_INF pArgInf, INT nArgCount, INT nIndex)
{
    if (nIndex < 0 || nIndex >= nArgCount)
        return NULL;
    if (pArgInf[nIndex].m_dtDataType == _SDT_NULL)
        return NULL;
    return pArgInf[nIndex].m_pText;
}

static INT ArgInt(PMDATA_INF pArgInf, INT nArgCount, INT nIndex, INT nDefault)
{
    if (nIndex < 0 || nIndex >= nArgCount)
        return nDefault;
    if (pArgInf[nIndex].m_dtDataType == _SDT_NULL)
        return nDefault;
    return pArgInf[nIndex].m_int;
}

static bool ArgBool(PMDATA_INF pArgInf, INT nArgCount, INT nIndex, bool bDefault)
{
    if (nIndex < 0 || nIndex >= nArgCount)
        return bDefault;
    if (pArgInf[nIndex].m_dtDataType == _SDT_NULL)
        return bDefault;
    return pArgInf[nIndex].m_bool != 0;
}

static void RetText(PMDATA_INF pRetData, const char* s)
{
    pRetData->m_pText = CloneTextData(s);
}

// 易语言里 `返回值 ＝ 真` 这类比较是按数值比的：实测只有 1 才等于 真、
// 0 才等于 假（SDK 的 BL_TRUE=-1 反而两边都不等，写 -1 会让 `＝ 真` 恒为假）。
static void RetBool(PMDATA_INF pRetData, bool b)
{
    pRetData->m_bool = b ? 1 : 0;
}

///////////////////////////////////////////////////////////////////////////////
// 运行期状态（Quill 真实对象）
///////////////////////////////////////////////////////////////////////////////

namespace ql
{
    static bool              g_initialized = false;             // 是否已 初始化
    static INT               g_level       = 2;                 // 0..5 输出级别，6 = 关闭
    static std::string       g_last_error;                      // 最近一次错误（GBK）
    static quill::Logger*    g_logger      = NULL;              // 全局日志器

    static std::string       g_file_name   = "app.log";         // 文件名
    static std::string       g_dir;                             // 目录（空 = 当前目录）
    static std::string       g_pattern;                         // 空 = 默认格式
    static bool              g_console     = true;              // 控制台输出
    static bool              g_file_output = true;              // 文件输出
    static bool              g_rotation    = false;             // 是否按大小滚动
    static bool              g_immediate   = false;             // 每条立即刷新
    static INT               g_max_bytes   = 10 * 1024 * 1024;  // 单文件上限
    static INT               g_backup      = 5;                 // 保留个数

    // 多线程并发写日志时这几个计数与时间戳会被同时改写，必须原子/加锁，
    // 否则会出现 "日志里 4000 条、统计只报 3726 条" 这种少算，甚至字符串竞争。
    static volatile LONG     g_written     = 0;                 // 已写入条数
    static volatile LONG     g_rejected    = 0;                 // 因级别/未初始化被丢弃条数
    static std::string       g_first_time;                      // 首条写入时间
    static std::string       g_last_time;                       // 末条写入时间
    static volatile LONG     g_time_lock   = 0;                 // 时间戳自旋锁

    static void TimeLock()
    {
        while (::InterlockedCompareExchange(&g_time_lock, 1, 0) != 0)
        {
            ::Sleep(0);
        }
    }
    static void TimeUnlock()
    {
        ::InterlockedExchange(&g_time_lock, 0);
    }

    static char const* const kDefaultPattern = "%(time) [%(log_level:<7)] %(message)";

    // ---------------------------------------------------------------- 工具

    static void SetError(char const* szText)
    {
        g_last_error = (szText != NULL) ? szText : "";
        if (g_logger != NULL)
        {
            g_logger->flush_log();
        }
    }

    static void NowText(char* szBuf, int nSize)
    {
        SYSTEMTIME st;
        ::GetLocalTime(&st);
        wsprintfA(szBuf, "%04d-%02d-%02d %02d:%02d:%02d", (int)st.wYear, (int)st.wMonth, (int)st.wDay,
                  (int)st.wHour, (int)st.wMinute, (int)st.wSecond);
        (void)nSize;
    }

    // 易语言文本是 GBK，Quill 按字节原样写文件，所以这里统一转成 UTF-8 再进库
    static std::string ToUtf8(char const* szText)
    {
        if (szText == NULL || szText[0] == '\0')
        {
            return std::string();
        }
        int const nWide = ::MultiByteToWideChar(936, 0, szText, -1, NULL, 0);
        if (nWide <= 1)
        {
            return std::string(szText);
        }
        std::wstring wide(static_cast<size_t>(nWide), L'\0');
        ::MultiByteToWideChar(936, 0, szText, -1, &wide[0], nWide);

        int const nUtf8 = ::WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, NULL, 0, NULL, NULL);
        if (nUtf8 <= 1)
        {
            return std::string(szText);
        }
        std::string utf8(static_cast<size_t>(nUtf8), '\0');
        ::WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, &utf8[0], nUtf8, NULL, NULL);
        utf8.resize(static_cast<size_t>(nUtf8 - 1));
        return utf8;
    }

    static quill::LogLevel LevelOf(INT nLevel)
    {
        switch (nLevel)
        {
            case 0: return quill::LogLevel::TraceL1;
            case 1: return quill::LogLevel::Debug;
            case 3: return quill::LogLevel::Warning;
            case 4: return quill::LogLevel::Error;
            case 5: return quill::LogLevel::Critical;
            case 6: return quill::LogLevel::None;
            case 2:
            default: return quill::LogLevel::Info;
        }
    }

    static std::string JoinPath(std::string const& dir, std::string const& file)
    {
        if (dir.empty())
        {
            return file;
        }
        std::string s = dir;
        char const c = s[s.size() - 1];
        if (c != '\\' && c != '/')
        {
            s += '\\';
        }
        s += file;
        return s;
    }

    static std::string FullPath()
    {
        return JoinPath(g_dir, g_file_name);
    }

    // ---------------------------------------------------------------- 建/拆日志器

    static bool BuildLogger()
    {
        std::vector<std::shared_ptr<quill::Sink>> sinks;

        if (g_file_output)
        {
            std::string const path = FullPath();
            if (g_rotation)
            {
                quill::RotatingFileSinkConfig cfg;
                cfg.set_open_mode('a');
                cfg.set_rotation_max_file_size(static_cast<size_t>(g_max_bytes));
                cfg.set_max_backup_files(static_cast<uint32_t>(g_backup));
                sinks.push_back(quill::Frontend::create_or_get_sink<quill::RotatingFileSink>(path, cfg));
            }
            else
            {
                quill::FileSinkConfig cfg;
                cfg.set_open_mode('a');
                sinks.push_back(quill::Frontend::create_or_get_sink<quill::FileSink>(path, cfg));
            }
        }

        if (g_console)
        {
            quill::ConsoleSinkConfig cfg;
            cfg.set_colour_mode(quill::ConsoleSinkConfig::ColourMode::Automatic);
            sinks.push_back(quill::Frontend::create_or_get_sink<quill::ConsoleSink>("quill_console", cfg));
        }

        if (sinks.empty())
        {
            SetError("初始化：文件输出与控制台输出不能同时关闭");
            return false;
        }

        quill::PatternFormatterOptions options{
            g_pattern.empty() ? kDefaultPattern : g_pattern.c_str(), "%Y-%m-%d %H:%M:%S.%Qms",
            quill::Timezone::LocalTime, true};

        g_logger = quill::Frontend::create_or_get_logger("quill", std::move(sinks), options);
        if (g_logger == NULL)
        {
            SetError("初始化：创建日志器失败");
            return false;
        }
        g_logger->set_log_level(LevelOf(g_level));
        if (g_immediate)
        {
            g_logger->set_immediate_flush(1);
        }
        return true;
    }

    static void DropLogger()
    {
        if (g_logger != NULL)
        {
            g_logger->flush_log();
            quill::Frontend::remove_logger_blocking(g_logger);
            g_logger = NULL;
        }
    }

    // 配置变更后重建（格式/输出目标/滚动策略）
    static bool RebuildLogger()
    {
        if (!g_initialized)
        {
            return true; // 还没初始化，等 初始化 时统一生效
        }
        DropLogger();
        if (!BuildLogger())
        {
            g_initialized = false;
            return false;
        }
        return true;
    }

    // ---------------------------------------------------------------- 写日志

    static bool Write(char const* szText, INT nLevel)
    {
        if (!g_initialized || g_logger == NULL)
        {
            ::InterlockedIncrement(&g_rejected);
            SetError("写日志：尚未初始化，请先调用 初始化()");
            return false;
        }
        if (nLevel < 0 || nLevel > 6)
        {
            ::InterlockedIncrement(&g_rejected);
            SetError("写日志：级别取值必须为 0 - 6");
            return false;
        }
        if (nLevel == 6)
        {
            ::InterlockedIncrement(&g_rejected);
            return true;
        }

        std::string const utf8 = ToUtf8((szText != NULL) ? szText : "");
        quill::detail::log(g_logger, LevelOf(nLevel), quill::detail::FormatString{"{}"}, nullptr, utf8.c_str());
        ::InterlockedIncrement(&g_written);

        char szNow[32];
        NowText(szNow, sizeof(szNow));
        TimeLock();
        if (g_first_time.empty())
        {
            g_first_time = szNow;
        }
        g_last_time = szNow;
        TimeUnlock();
        return true;
    }
}

///////////////////////////////////////////////////////////////////////////////
// 命令实现
///////////////////////////////////////////////////////////////////////////////

// 0. 取版本
extern "C" void quill_fnGetVersion(PMDATA_INF pRetData, INT nArgCount, PMDATA_INF pArgInf)
{
    (void)nArgCount; (void)pArgInf;
    RetText(pRetData, "Quill 异步日志支持库 1.0 build 20 / Quill 15.0.0 (x86 静态 CRT)");
}

// 1. 初始化
extern "C" void quill_fnInit(PMDATA_INF pRetData, INT nArgCount, PMDATA_INF pArgInf)
{
    char const* szFile    = ArgText(pArgInf, nArgCount, 0);
    char const* szDir     = ArgText(pArgInf, nArgCount, 1);
    INT         nLevel    = ArgInt(pArgInf, nArgCount, 2, 2);
    bool        bConsole  = ArgBool(pArgInf, nArgCount, 3, true);

    if (nLevel < 0 || nLevel > 6)
    {
        ql::SetError("初始化：级别取值必须为 0 - 6");
        RetBool(pRetData, false);
        return;
    }

    if (ql::g_initialized)
    {
        ql::DropLogger();
        ql::g_initialized = false;
    }

    ql::g_file_name = (szFile != NULL && szFile[0] != '\0') ? szFile : "app.log";
    ql::g_dir       = (szDir != NULL) ? szDir : "";
    ql::g_level     = nLevel;
    ql::g_console   = bConsole;

    // 后端异步线程：Quill 第一次写日志时自动启动，也可以显式启动
    quill::Backend::start();

    if (!ql::BuildLogger())
    {
        RetBool(pRetData, false);
        return;
    }

    ql::g_initialized = true;
    ql::g_last_error.clear();
    RetBool(pRetData, true);
}

// 2. 关闭
extern "C" void quill_fnShutdown(PMDATA_INF pRetData, INT nArgCount, PMDATA_INF pArgInf)
{
    (void)pRetData; (void)nArgCount; (void)pArgInf;

    if (ql::g_initialized)
    {
        ql::DropLogger();
        quill::Backend::stop();
        ql::g_initialized = false;
    }
    ql::g_last_error.clear();
}

// 3. 刷新
extern "C" void quill_fnFlush(PMDATA_INF pRetData, INT nArgCount, PMDATA_INF pArgInf)
{
    (void)pRetData; (void)nArgCount; (void)pArgInf;
    if (ql::g_logger != NULL)
    {
        ql::g_logger->flush_log();
    }
}

// 4. 是否已初始化
extern "C" void quill_fnIsInitialized(PMDATA_INF pRetData, INT nArgCount, PMDATA_INF pArgInf)
{
    (void)nArgCount; (void)pArgInf;
    RetBool(pRetData, ql::g_initialized);
}

// 5. 设置级别
extern "C" void quill_fnSetLevel(PMDATA_INF pRetData, INT nArgCount, PMDATA_INF pArgInf)
{
    INT nLevel = ArgInt(pArgInf, nArgCount, 0, 2);
    if (nLevel < 0 || nLevel > 6)
    {
        ql::SetError("设置级别：级别取值必须为 0 - 6");
        RetBool(pRetData, false);
        return;
    }
    ql::g_level = nLevel;
    if (ql::g_logger != NULL)
    {
        ql::g_logger->set_log_level(ql::LevelOf(nLevel));
    }
    RetBool(pRetData, true);
}

// 6. 取级别
extern "C" void quill_fnGetLevel(PMDATA_INF pRetData, INT nArgCount, PMDATA_INF pArgInf)
{
    (void)nArgCount; (void)pArgInf;
    pRetData->m_int = ql::g_level;
}

// 7. 设置格式
extern "C" void quill_fnSetPattern(PMDATA_INF pRetData, INT nArgCount, PMDATA_INF pArgInf)
{
    char const* szPattern = ArgText(pArgInf, nArgCount, 0);
    ql::g_pattern = (szPattern != NULL) ? szPattern : "";
    RetBool(pRetData, ql::RebuildLogger());
}

// 8. 设置控制台输出
extern "C" void quill_fnSetConsoleEnabled(PMDATA_INF pRetData, INT nArgCount, PMDATA_INF pArgInf)
{
    bool bEnable = ArgBool(pArgInf, nArgCount, 0, true);
    if (!bEnable && !ql::g_file_output)
    {
        ql::SetError("设置控制台输出：文件输出已关闭，两者不能同时关闭");
        RetBool(pRetData, false);
        return;
    }
    ql::g_console = bEnable;
    RetBool(pRetData, ql::RebuildLogger());
}

// 9. 设置文件输出
extern "C" void quill_fnSetFileEnabled(PMDATA_INF pRetData, INT nArgCount, PMDATA_INF pArgInf)
{
    bool bEnable = ArgBool(pArgInf, nArgCount, 0, true);
    if (!bEnable && !ql::g_console)
    {
        ql::SetError("设置文件输出：控制台输出已关闭，两者不能同时关闭");
        RetBool(pRetData, false);
        return;
    }
    ql::g_file_output = bEnable;
    RetBool(pRetData, ql::RebuildLogger());
}

// 10. 设置文件滚动
extern "C" void quill_fnSetRotation(PMDATA_INF pRetData, INT nArgCount, PMDATA_INF pArgInf)
{
    INT nMaxBytes   = ArgInt(pArgInf, nArgCount, 0, 10 * 1024 * 1024);
    INT nBackupNums = ArgInt(pArgInf, nArgCount, 1, 5);

    if (nMaxBytes <= 0)
    {
        // 传 0 或负数 = 关闭滚动（单文件一直追加）
        ql::g_rotation = false;
        RetBool(pRetData, ql::RebuildLogger());
        return;
    }
    if (nBackupNums < 1)
    {
        nBackupNums = 1;
    }
    ql::g_max_bytes = nMaxBytes;
    ql::g_backup    = nBackupNums;
    ql::g_rotation  = true;
    RetBool(pRetData, ql::RebuildLogger());
}

// 11. 设置立即刷新
extern "C" void quill_fnSetImmediateFlush(PMDATA_INF pRetData, INT nArgCount, PMDATA_INF pArgInf)
{
    bool bEnable = ArgBool(pArgInf, nArgCount, 0, false);
    ql::g_immediate = bEnable;
    if (ql::g_logger != NULL)
    {
        ql::g_logger->set_immediate_flush(bEnable ? 1 : 0);
    }
    RetBool(pRetData, true);
}

// 12. 写日志（通用，带级别）
extern "C" void quill_fnLog(PMDATA_INF pRetData, INT nArgCount, PMDATA_INF pArgInf)
{
    INT         nLevel = ArgInt(pArgInf, nArgCount, 0, 2);
    char const* szText = ArgText(pArgInf, nArgCount, 1);
    RetBool(pRetData, ql::Write(szText, nLevel));
}

// 13-17. 分级写入
extern "C" void quill_fnDebug(PMDATA_INF pRetData, INT nArgCount, PMDATA_INF pArgInf)
{
    (void)pRetData;
    ql::Write(ArgText(pArgInf, nArgCount, 0), 1);
}

extern "C" void quill_fnInfo(PMDATA_INF pRetData, INT nArgCount, PMDATA_INF pArgInf)
{
    (void)pRetData;
    ql::Write(ArgText(pArgInf, nArgCount, 0), 2);
}

extern "C" void quill_fnWarning(PMDATA_INF pRetData, INT nArgCount, PMDATA_INF pArgInf)
{
    (void)pRetData;
    ql::Write(ArgText(pArgInf, nArgCount, 0), 3);
}

extern "C" void quill_fnError(PMDATA_INF pRetData, INT nArgCount, PMDATA_INF pArgInf)
{
    (void)pRetData;
    ql::Write(ArgText(pArgInf, nArgCount, 0), 4);
}

extern "C" void quill_fnCritical(PMDATA_INF pRetData, INT nArgCount, PMDATA_INF pArgInf)
{
    (void)pRetData;
    ql::Write(ArgText(pArgInf, nArgCount, 0), 5);
}

// 18. 取统计
extern "C" void quill_fnGetStats(PMDATA_INF pRetData, INT nArgCount, PMDATA_INF pArgInf)
{
    (void)nArgCount; (void)pArgInf;

    char szBuf[512];
    char const* szMode = ql::g_rotation ? "按大小滚动" : "单文件";

    // 时间戳在自旋锁内取快照，避免和正在写入的线程撞车
    char szFirst[32];
    char szLast[32];
    ql::TimeLock();
    lstrcpynA(szFirst, ql::g_first_time.empty() ? "-" : ql::g_first_time.c_str(), 32);
    lstrcpynA(szLast,  ql::g_last_time.empty()  ? "-" : ql::g_last_time.c_str(),  32);
    ql::TimeUnlock();

    wsprintfA(szBuf, "初始化=%s；级别=%d；写入=%ld；丢弃=%ld；文件=%s；输出=%s%s；滚动=%s（上限 %d 字节 / 保留 %d）；首条=%s；末条=%s",
              ql::g_initialized ? "是" : "否", (int)ql::g_level,
              (long)ql::g_written, (long)ql::g_rejected,
              ql::g_file_output ? ql::FullPath().c_str() : "（关闭）",
              ql::g_file_output ? "文件" : "", ql::g_console ? "控制台" : "", szMode,
              (int)ql::g_max_bytes, (int)ql::g_backup,
              szFirst, szLast);
    RetText(pRetData, szBuf);
}

// 19. 取最后错误
extern "C" void quill_fnGetLastError(PMDATA_INF pRetData, INT nArgCount, PMDATA_INF pArgInf)
{
    (void)nArgCount; (void)pArgInf;
    RetText(pRetData, ql::g_last_error.c_str());
}

///////////////////////////////////////////////////////////////////////////////
// 参数定义
///////////////////////////////////////////////////////////////////////////////

// 初始化
static ARG_INFO s_Arg_Init[] =
{
    { _T("日志文件名"), _T("日志文件名，可包含相对路径。默认 app.log"), 0, 0,
      SDT_TEXT, (INT)(size_t)_T("app.log"), AS_HAS_DEFAULT_VALUE },
    { _T("日志目录"),   _T("日志文件所在目录。留空表示程序当前目录"), 0, 0,
      SDT_TEXT, 0, AS_DEFAULT_VALUE_IS_EMPTY },
    { _T("级别"),       _T("初始日志级别：0 跟踪 1 调试 2 信息 3 警告 4 错误 5 严重 6 关闭。默认 2"), 0, 0,
      SDT_INT, 2, AS_HAS_DEFAULT_VALUE },
    { _T("控制台输出"), _T("是否同时输出到控制台。默认 真"), 0, 0,
      SDT_BOOL, 1, AS_HAS_DEFAULT_VALUE },
};

// 设置级别
static ARG_INFO s_Arg_SetLevel[] =
{
    { _T("级别"), _T("0 跟踪 1 调试 2 信息 3 警告 4 错误 5 严重 6 关闭"), 0, 0,
      SDT_INT, 2, AS_HAS_DEFAULT_VALUE },
};

// 设置格式
static ARG_INFO s_Arg_SetPattern[] =
{
    { _T("格式"), _T("Quill 格式串，例如 \"%(time) [%(log_level)] %(message)\"；"
                    "留空表示恢复默认格式"), 0, 0,
      SDT_TEXT, 0, AS_DEFAULT_VALUE_IS_EMPTY },
};

// 一个逻辑开关参数
static ARG_INFO s_Arg_Switch[] =
{
    { _T("开关"), _T("真 为开启，假 为关闭"), 0, 0,
      SDT_BOOL, 1, AS_HAS_DEFAULT_VALUE },
};

// 设置文件滚动
static ARG_INFO s_Arg_SetRotation[] =
{
    { _T("单文件最大字节"), _T("超过该大小后滚动；传 0 表示关闭滚动。默认 10485760（10 MB）"), 0, 0,
      SDT_INT, 10 * 1024 * 1024, AS_HAS_DEFAULT_VALUE },
    { _T("保留文件数"),     _T("滚动后保留的历史文件个数。默认 5"), 0, 0,
      SDT_INT, 5, AS_HAS_DEFAULT_VALUE },
};

// 写日志
static ARG_INFO s_Arg_Log[] =
{
    { _T("级别"), _T("0 跟踪 1 调试 2 信息 3 警告 4 错误 5 严重"), 0, 0,
      SDT_INT, 2, AS_HAS_DEFAULT_VALUE },
    { _T("内容"), _T("日志正文（GBK 文本，写入时转换为 UTF-8）"), 0, 0,
      SDT_TEXT, 0, AS_DEFAULT_VALUE_IS_EMPTY },
};

// 单文本参数（写调试 / 写信息 / ...）
static ARG_INFO s_Arg_Content[] =
{
    { _T("内容"), _T("日志正文（GBK 文本，写入时转换为 UTF-8）"), 0, 0,
      SDT_TEXT, 0, AS_DEFAULT_VALUE_IS_EMPTY },
};

///////////////////////////////////////////////////////////////////////////////
// 命令定义表
///////////////////////////////////////////////////////////////////////////////

static CMD_INFO s_CmdInfo[] =
{
    // 0
    { _T("取版本"), _T("GetVersion"),
      _T("返回支持库版本以及底层 Quill 版本。"),
      1, QL_CMD_STATE_WIN, SDT_TEXT, 0, LVL_SIMPLE, 0, 0, 0, NULL },
    // 1
    { _T("初始化"), _T("Init"),
      _T("创建文件/控制台输出并启动后台写线程。使用日志命令前必须先调用本命令。"),
      1, QL_CMD_STATE_WIN, SDT_BOOL, 0, LVL_SIMPLE, 0, 0, 4, s_Arg_Init },
    // 2
    { _T("关闭日志"), _T("Shutdown"),
      _T("刷新并停止后台写线程，释放全部日志资源。"),
      1, QL_CMD_STATE_WIN, _SDT_NULL, 0, LVL_SIMPLE, 0, 0, 0, NULL },
    // 3
    { _T("刷新日志"), _T("Flush"),
      _T("立即把缓冲区中的日志写入磁盘（同步等待）。"),
      1, QL_CMD_STATE_WIN, _SDT_NULL, 0, LVL_SIMPLE, 0, 0, 0, NULL },
    // 4
    { _T("是否已初始化"), _T("IsInitialized"),
      _T("返回是否已经成功调用过“初始化”。"),
      1, QL_CMD_STATE_WIN, SDT_BOOL, 0, LVL_SIMPLE, 0, 0, 0, NULL },
    // 5
    { _T("设置级别"), _T("SetLevel"),
      _T("设置全局日志级别，低于该级别的日志将被丢弃。"),
      1, QL_CMD_STATE_WIN, SDT_BOOL, 0, LVL_SIMPLE, 0, 0, 1, s_Arg_SetLevel },
    // 6
    { _T("取级别"), _T("GetLevel"),
      _T("返回当前全局日志级别。"),
      1, QL_CMD_STATE_WIN, SDT_INT, 0, LVL_SIMPLE, 0, 0, 0, NULL },
    // 7
    { _T("设置格式"), _T("SetPattern"),
      _T("设置日志输出格式（Quill 格式串）。"),
      1, QL_CMD_STATE_WIN, SDT_BOOL, 0, LVL_SIMPLE, 0, 0, 1, s_Arg_SetPattern },
    // 8
    { _T("设置控制台输出"), _T("SetConsoleEnabled"),
      _T("开启或关闭控制台输出。"),
      1, QL_CMD_STATE_WIN, SDT_BOOL, 0, LVL_SIMPLE, 0, 0, 1, s_Arg_Switch },
    // 9
    { _T("设置文件输出"), _T("SetFileEnabled"),
      _T("开启或关闭文件输出。"),
      1, QL_CMD_STATE_WIN, SDT_BOOL, 0, LVL_SIMPLE, 0, 0, 1, s_Arg_Switch },
    // 10
    { _T("设置文件滚动"), _T("SetRotation"),
      _T("设置按大小滚动的文件策略。"),
      1, QL_CMD_STATE_WIN, SDT_BOOL, 0, LVL_SIMPLE, 0, 0, 2, s_Arg_SetRotation },
    // 11
    { _T("设置立即刷新"), _T("SetImmediateFlush"),
      _T("每条日志写入后立即刷新（性能下降，仅调试或崩溃取证时使用）。"),
      1, QL_CMD_STATE_WIN, SDT_BOOL, 0, LVL_SIMPLE, 0, 0, 1, s_Arg_Switch },
    // 12
    { _T("写日志"), _T("Log"),
      _T("按指定级别写入一条日志。"),
      1, QL_CMD_STATE_WIN, SDT_BOOL, 0, LVL_SIMPLE, 0, 0, 2, s_Arg_Log },
    // 13
    { _T("写调试"), _T("Debug"),
      _T("写入一条“调试”级别日志。"),
      1, QL_CMD_STATE_WIN, _SDT_NULL, 0, LVL_SIMPLE, 0, 0, 1, s_Arg_Content },
    // 14
    { _T("写信息"), _T("Info"),
      _T("写入一条“信息”级别日志。"),
      1, QL_CMD_STATE_WIN, _SDT_NULL, 0, LVL_SIMPLE, 0, 0, 1, s_Arg_Content },
    // 15
    { _T("写警告"), _T("Warning"),
      _T("写入一条“警告”级别日志。"),
      1, QL_CMD_STATE_WIN, _SDT_NULL, 0, LVL_SIMPLE, 0, 0, 1, s_Arg_Content },
    // 16
    { _T("写错误"), _T("Error"),
      _T("写入一条“错误”级别日志。"),
      1, QL_CMD_STATE_WIN, _SDT_NULL, 0, LVL_SIMPLE, 0, 0, 1, s_Arg_Content },
    // 17
    { _T("写严重"), _T("Critical"),
      _T("写入一条“严重”级别日志。"),
      1, QL_CMD_STATE_WIN, _SDT_NULL, 0, LVL_SIMPLE, 0, 0, 1, s_Arg_Content },
    // 18
    { _T("取统计"), _T("GetStats"),
      _T("返回运行时统计：已写条数、队列丢弃条数等。"),
      1, QL_CMD_STATE_WIN, SDT_TEXT, 0, LVL_SIMPLE, 0, 0, 0, NULL },
    // 19（注意：不能叫“取最后错误”，系统核心支持库已有同名命令返回整数型，
    //      同名会让易语言把调用解析到核心库那条，本命令永远取不到）
    { _T("取日志错误"), _T("GetLastError"),
      _T("返回最近一次失败命令的错误说明；无错误时为空文本。"),
      1, QL_CMD_STATE_WIN, SDT_TEXT, 0, LVL_SIMPLE, 0, 0, 0, NULL },
};


///////////////////////////////////////////////////////////////////////////////
// 常量定义（易语言中显示为 #跟踪、#信息 ...）
///////////////////////////////////////////////////////////////////////////////

#ifndef __E_STATIC_LIB
static LIB_CONST_INFO s_ConstInfo[] =
{
    { _T("跟踪"), _T("Trace"),    _T("最低级别，输出全部日志"), LVL_SIMPLE, CT_NUM, NULL, 0 },
    { _T("调试"), _T("Debug"),    _T("调试信息"),               LVL_SIMPLE, CT_NUM, NULL, 1 },
    { _T("信息"), _T("Info"),     _T("常规信息，默认级别"),     LVL_SIMPLE, CT_NUM, NULL, 2 },
    { _T("警告"), _T("Warning"),  _T("警告"),                   LVL_SIMPLE, CT_NUM, NULL, 3 },
    { _T("错误"), _T("Error"),    _T("错误"),                   LVL_SIMPLE, CT_NUM, NULL, 4 },
    { _T("严重"), _T("Critical"), _T("严重错误"),               LVL_SIMPLE, CT_NUM, NULL, 5 },
    { _T("关闭"), _T("Off"),      _T("关闭日志输出"),           LVL_SIMPLE, CT_NUM, NULL, 6 },
};
#endif

///////////////////////////////////////////////////////////////////////////////
// 命令实现函数表（与 s_CmdInfo 顺序严格一一对应）
///////////////////////////////////////////////////////////////////////////////

static PFN_EXECUTE_CMD s_RunFunc[] =
{
    quill_fnGetVersion,
    quill_fnInit,
    quill_fnShutdown,
    quill_fnFlush,
    quill_fnIsInitialized,
    quill_fnSetLevel,
    quill_fnGetLevel,
    quill_fnSetPattern,
    quill_fnSetConsoleEnabled,
    quill_fnSetFileEnabled,
    quill_fnSetRotation,
    quill_fnSetImmediateFlush,
    quill_fnLog,
    quill_fnDebug,
    quill_fnInfo,
    quill_fnWarning,
    quill_fnError,
    quill_fnCritical,
    quill_fnGetStats,
    quill_fnGetLastError,
};

static_assert(sizeof(s_RunFunc) / sizeof(s_RunFunc[0]) == sizeof(s_CmdInfo) / sizeof(s_CmdInfo[0]),
              "命令定义表与实现函数表数量必须一致");

///////////////////////////////////////////////////////////////////////////////
// 静态编译辅助信息（易语言链接时向 DLL 索取）
///////////////////////////////////////////////////////////////////////////////

#ifndef __E_STATIC_LIB
static const char* const s_CmdFuncNames[] =
{
    "quill_fnGetVersion",
    "quill_fnInit",
    "quill_fnShutdown",
    "quill_fnFlush",
    "quill_fnIsInitialized",
    "quill_fnSetLevel",
    "quill_fnGetLevel",
    "quill_fnSetPattern",
    "quill_fnSetConsoleEnabled",
    "quill_fnSetFileEnabled",
    "quill_fnSetRotation",
    "quill_fnSetImmediateFlush",
    "quill_fnLog",
    "quill_fnDebug",
    "quill_fnInfo",
    "quill_fnWarning",
    "quill_fnError",
    "quill_fnCritical",
    "quill_fnGetStats",
    "quill_fnGetLastError",
};

static_assert(sizeof(s_CmdFuncNames) / sizeof(s_CmdFuncNames[0]) ==
              sizeof(s_CmdInfo) / sizeof(s_CmdInfo[0]),
              "命令名数组必须与命令定义表等长");
#endif

///////////////////////////////////////////////////////////////////////////////
// 通知处理
///////////////////////////////////////////////////////////////////////////////

static INT WINAPI ProcessNotifyLib(INT nMsg, DWORD dwParam1, DWORD dwParam2)
{
    switch (nMsg)
    {
    case NL_SYS_NOTIFY_FUNCTION:
        g_fnNotifySys = (PFN_NOTIFY_SYS)dwParam1;
        return NR_OK;

    case NL_FREE_LIB_DATA:
        return NR_OK;

    case NL_UNLOAD_FROM_IDE:
        return NR_OK;

    default:
        return NR_ERR;
    }
}

extern "C" __declspec(dllexport) INT WINAPI quill_ProcessNotifyLib(INT nMsg, DWORD dwParam1, DWORD dwParam2)
{
#ifndef __E_STATIC_LIB
    if (nMsg == NL_GET_CMD_FUNC_NAMES)
        return (INT)s_CmdFuncNames;
    else if (nMsg == NL_GET_NOTIFY_LIB_FUNC_NAME)
        return (INT)"quill_ProcessNotifyLib";
    else if (nMsg == NL_GET_DEPENDENT_LIBS)
        return (INT)NULL;   // 静态库无额外依赖的 .lib
#endif
    return ProcessNotifyLib(nMsg, dwParam1, dwParam2);
}

///////////////////////////////////////////////////////////////////////////////
// 支持库信息（静态库中必须剔除）
///////////////////////////////////////////////////////////////////////////////

#ifndef __E_STATIC_LIB

static LIB_INFO s_LibInfo =
{
    /* 库格式号        */ LIB_FORMAT_VER,

    /* 库 GUID         */ _T("7C3A2E109B4D4F6A9E215D8C7B3A1F60"),

    /* 主版本号        */ 1,
    /* 次版本号        */ 0,
    /* 构建号          */ 20,

    /* 需要易语言主版本 */ 5,
    /* 需要易语言次版本 */ 0,
    /* 需要核心库主版本 */ 3,
    /* 需要核心库次版本 */ 0,

    /* 库名            */ _T("Quill 异步日志支持库"),
    /* 语言            */ LT_CHINESE,
    /* 详细解释        */ _T("基于 Quill（C++17 异步低延迟日志库）封装的易语言支持库。"
                             "20 条命令全部为真实 Quill 调用，支持独立编译与静态编译。"),

    /* 状态            */ _LIB_OS(__OS_WIN),

    /* 作者            */ _T("Quill 包装项目"),
    /* 邮编            */ _T(""),
    /* 地址            */ _T(""),
    /* 电话            */ _T(""),
    /* 传真            */ _T(""),
    /* 邮件            */ _T(""),
    /* 主页            */ _T(""),
    /* 其他            */ _T(""),

    /* 数据类型数目    */ 0,
    /* 数据类型指针    */ NULL,

    /* 命令类别数目    */ 1,
    /* 类别说明表      */ _T("0000日志\0\0"),

    /* 命令数目        */ sizeof(s_CmdInfo) / sizeof(s_CmdInfo[0]),
    /* 命令定义表      */ s_CmdInfo,
    /* 命令实现表      */ s_RunFunc,

    /* AddIn 回调      */ NULL,
    /* AddIn 说明      */ NULL,

    /* 系统通知函数    */ quill_ProcessNotifyLib,

    /* 超级模板        */ NULL,
    /* 超级模板说明    */ NULL,

    /* 常量数目        */ sizeof(s_ConstInfo) / sizeof(s_ConstInfo[0]),
    /* 常量表          */ s_ConstInfo,

    /* 依赖文件        */ NULL,
};

#endif // __E_STATIC_LIB

///////////////////////////////////////////////////////////////////////////////
// 导出入口
///////////////////////////////////////////////////////////////////////////////

#ifndef __E_STATIC_LIB
extern "C" __declspec(dllexport) PLIB_INFO WINAPI GetNewInf()
{
    return &s_LibInfo;
}
#endif





