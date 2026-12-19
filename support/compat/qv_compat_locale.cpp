// qv_compat_locale.cpp —— locale 相关的 STL 内部符号
//
// Quill 的时间格式化路径会间接引用 std::locale 的内部函数。VC6 的 CRT 完全没有
// locale 机制，老链接器目录里的 libcpmt 版本也对不上，所以这里给出最小实现：
//   * _Lockit                  —— 全局临界区（MSVC 里就是一把锁，保护 locale 引用计数）
//   * _Facet_Register          —— facet 登记，做空实现（不影响功能）
//   * locale::_Init            —— 没有可用的 locale 实现，返回空
//   * locale::id::_Id_cnt      —— facet id 计数器
//   * _Locinfo_ctor / _dtor    —— 字符集转换上下文，做空实现
// 这些函数只有在真的构造 std::locale 时才会被调用，本支持库的命令不会走到。
//
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "qv_compat_weak.h"
#include <locale.h>
#include <stdlib.h>
#include <string.h>

#include <yvals_core.h>
#include <locale>
#include <xlocinfo>
#include <system_error>

namespace
{
CRITICAL_SECTION& qv_locale_lock(int kind) noexcept
{
  // MSVC 里 _Lockit 有两把锁：0 = locale 全局锁，1 = codecvt 锁
  static CRITICAL_SECTION locks[2];
  static volatile long inited = 0;
  if (::InterlockedCompareExchange(&inited, 1, 0) == 0)
  {
    ::InitializeCriticalSection(&locks[0]);
    ::InitializeCriticalSection(&locks[1]);
  }
  return locks[(kind >= 0 && kind < 2) ? kind : 0];
}
} // namespace

// _Lockit 的声明在 yvals.h 里（只有 __thiscall 声明，没有实现）。
namespace std
{
_Lockit::_Lockit() noexcept : _Locktype(0)
{
  ::EnterCriticalSection(&qv_locale_lock(0));
}

_Lockit::_Lockit(int _Kind) noexcept : _Locktype(_Kind)
{
  ::EnterCriticalSection(&qv_locale_lock(_Kind));
}

_Lockit::~_Lockit() noexcept
{
  ::LeaveCriticalSection(&qv_locale_lock(_Locktype));
}

void __cdecl _Lockit::_Lockit_ctor(int) noexcept {}
void __cdecl _Lockit::_Lockit_dtor(int) noexcept {}

void _Facet_Register(_Facet_base*)
{
}

locale::_Locimp* locale::_Init(bool)
{
  return nullptr;
}

locale::_Locimp* locale::_Getgloballocale()
{
  static _Locimp* global = nullptr;
  return global;
}

int locale::id::_Id_cnt = 0;

void _Locinfo::_Locinfo_ctor(_Locinfo*, char const*)
{
}

void _Locinfo::_Locinfo_dtor(_Locinfo*)
{
}

const char* _Syserror_map(int _Errcode)
{
  return ::strerror(_Errcode);
}

int _Winerror_map(int _Errcode)
{
  return _Errcode;
}
} // namespace std

// CRT 内部名（VC6 里叫 localeconv）
extern "C" struct lconv* __cdecl _localeconv(void)
{
  return ::localeconv();
}

