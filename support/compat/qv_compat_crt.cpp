// qv_compat_crt.cpp —— 补齐 VC6 CRT 缺少的「工具链 / STL 内部」符号
//
// 覆盖：
//   operator new/delete 全套（含 sized / aligned / nothrow）
//   __std_*  向量化算法辅助函数（14.4x 才有的，老链接器目录里没有）
//   std::_X*  抛异常的内部函数（本库禁止异常，直接 abort）
//   locale 相关内部函数（只在构造 std::locale 时才会真正走到）
//   __stdio_common_v*printf / qv_acrt_iob_func（VC6 是 CRT 内部另一套实现）
//   __time64 / __gmtime64_s / __localtime64_s（VC6 只有 32 位 time）
//   各种编译器辅助符号（__purecall、__CxxFrameHandler3、__dyn_tls_init 等）
//
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "qv_compat_weak.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>
#include <malloc.h>
#include <new>
#include <exception>

#include <yvals_core.h>

// ---------------------------------------------------------------------------
// operator new / delete
// ---------------------------------------------------------------------------
namespace
{
void* qv_alloc_impl(size_t n) noexcept
{
  if (n == 0)
  {
    n = 1;
  }
  return ::malloc(n);
}

void* qv_alloc_aligned(size_t n, size_t align) noexcept
{
  if (n == 0)
  {
    n = 1;
  }
  return ::_aligned_malloc(n, align == 0 ? 16 : align);
}

int qv_fill_tm(struct tm* tm_out, SYSTEMTIME const& st) noexcept
{
  if (tm_out == nullptr)
  {
    return 22; // EINVAL
  }
  tm_out->tm_sec = st.wSecond;
  tm_out->tm_min = st.wMinute;
  tm_out->tm_hour = st.wHour;
  tm_out->tm_mday = st.wDay;
  tm_out->tm_mon = st.wMonth - 1;
  tm_out->tm_year = st.wYear - 1900;
  tm_out->tm_wday = st.wDayOfWeek;

  static int const days_before_month[12] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
  int doy = days_before_month[st.wMonth - 1] + st.wDay - 1;
  bool const leap = (st.wYear % 4 == 0 && st.wYear % 100 != 0) || (st.wYear % 400 == 0);
  if (leap && st.wMonth > 2)
  {
    ++doy;
  }
  tm_out->tm_yday = doy;
  tm_out->tm_isdst = 0;
  return 0;
}

void _time64_to_filetime(__time64_t t, FILETIME& ft) noexcept
{
  unsigned long long const ticks = (static_cast<unsigned long long>(t) + 11644473600ULL) * 10000000ULL;
  ft.dwLowDateTime = static_cast<DWORD>(ticks & 0xFFFFFFFFULL);
  ft.dwHighDateTime = static_cast<DWORD>(ticks >> 32);
}
} // namespace

// 注意：operator new(size_t) / operator delete(void*) 这两个最基础的重载
// 不在这里给出「强」定义。原因是目标程序（易语言静态编译）会同时链接
// nafxcw.lib / libc，其中已用同名强符号定义了它们，而 VC98 的 link.exe
// 不支持 /alternatename，遇到重复定义直接报 LNK2005 + LNK1169 失败。
// 因此这里改为 qv_op_new / qv_op_delete，再由 qv_compat_weak.h 用
// /alternatename 做弱绑定（现代链接器生效）；VC98 下由宿主 CRT 提供。
extern "C" void* __cdecl qv_op_new(size_t n)
{
  void* const p = qv_alloc_impl(n);
  if (p == nullptr)
  {
    ::abort();
  }
  return p;
}

extern "C" void __cdecl qv_op_delete(void* p)
{
  ::free(p);
}

void* __cdecl operator new[](size_t n)
{
  return qv_op_new(n);
}

void __cdecl operator delete[](void* p) noexcept
{
  ::free(p);
}

void __cdecl operator delete(void* p, size_t) noexcept
{
  ::free(p);
}

void __cdecl operator delete[](void* p, size_t) noexcept
{
  ::free(p);
}

void* __cdecl operator new(size_t n, std::align_val_t align)
{
  void* const p = qv_alloc_aligned(n, static_cast<size_t>(align));
  if (p == nullptr)
  {
    ::abort();
  }
  return p;
}

void* __cdecl operator new[](size_t n, std::align_val_t align)
{
  return ::operator new(n, align);
}

void __cdecl operator delete(void* p, std::align_val_t) noexcept
{
  ::_aligned_free(p);
}

void __cdecl operator delete[](void* p, std::align_val_t) noexcept
{
  ::_aligned_free(p);
}

void __cdecl operator delete(void* p, size_t, std::align_val_t align) noexcept
{
  ::operator delete(p, align);
}

void __cdecl operator delete[](void* p, size_t, std::align_val_t align) noexcept
{
  ::operator delete(p, align);
}

void* __cdecl operator new(size_t n, std::nothrow_t const&) noexcept
{
  return qv_alloc_impl(n);
}

void* __cdecl operator new[](size_t n, std::nothrow_t const&) noexcept
{
  return qv_alloc_impl(n);
}

void* __cdecl operator new(size_t n, std::align_val_t align, std::nothrow_t const&) noexcept
{
  return qv_alloc_aligned(n, static_cast<size_t>(align));
}

void* __cdecl operator new[](size_t n, std::align_val_t align, std::nothrow_t const&) noexcept
{
  return qv_alloc_aligned(n, static_cast<size_t>(align));
}

void __cdecl operator delete(void* p, std::nothrow_t const&) noexcept
{
  ::free(p);
}

void __cdecl operator delete[](void* p, std::nothrow_t const&) noexcept
{
  ::free(p);
}

void __cdecl operator delete(void* p, std::align_val_t, std::nothrow_t const&) noexcept
{
  ::_aligned_free(p);
}

void __cdecl operator delete[](void* p, std::align_val_t, std::nothrow_t const&) noexcept
{
  ::_aligned_free(p);
}

// ---------------------------------------------------------------------------
// 现代 CRT 已经提供了下面这些函数时，优先转调系统 DLL 里的实现：
//   1) 不会因为「同名的本地实现调用同名的 CRT 包装」而无限递归；
//   2) VC6 环境里系统 DLL 没有这些导出，取到 nullptr，就走本地实现。
// ---------------------------------------------------------------------------
static void* qv_system_proc(char const* _Name, wchar_t const* _Dll1, wchar_t const* _Dll2) noexcept
{
  HMODULE const mods[2] = {::GetModuleHandleW(_Dll1), _Dll2 != nullptr ? ::GetModuleHandleW(_Dll2) : nullptr};
  for (int i = 0; i < 2; ++i)
  {
    if (mods[i] == nullptr)
    {
      continue;
    }
    void* const fn = reinterpret_cast<void*>(::GetProcAddress(mods[i], _Name));
    if (fn != nullptr)
    {
      return fn;
    }
  }
  return nullptr;
}

// ---------------------------------------------------------------------------
// 编译器 / CRT 辅助
// ---------------------------------------------------------------------------
extern "C"
{
  // VC6 CRT 的 FILE 数组（现代头文件里已经不让直接用了，这里自己声明）
  extern FILE _iob[];

  void* __cdecl __aligned_malloc(size_t size, size_t alignment)
  {
    return ::_aligned_malloc(size, alignment);
  }

  void __cdecl __aligned_free(void* p)
  {
    ::_aligned_free(p);
  }

  int __cdecl __purecall()
  {
    ::abort();
    return 0;
  }

  [[noreturn]] void __cdecl qv_std_terminate()
  {
    typedef void(__cdecl* qv_std_terminate_fn)();
    static qv_std_terminate_fn const real = reinterpret_cast<qv_std_terminate_fn>(
        qv_system_proc("__std_terminate", L"vcruntime140.dll", L"vcruntime140d.dll"));
    if (real != nullptr)
    {
      real();
    }
    ::abort();
  }

  // 注意：这里**不能**定义 __CxxFrameHandler3。
  // 本库以 /D_HAS_EXCEPTIONS=0 编译，所有 obj 都不产生异常表，也就从不引用它；
  // 但现代 CRT（libvcruntime.lib）一定会提供它，我们这边再定义一份就会
  // LNK2005: ___CxxFrameHandler3 已经在 quill_static.lib(qv_compat_crt.obj) 中定义。
  // VC6 侧同样不需要：没有引用，就不会去找它。

  int __stdcall __dyn_tls_init(void*, unsigned long, void*)
  {
    return 1;
  }

  int __cdecl __tlregdtor(void (*)(void*))
  {
    return 0;
  }

  typedef errno_t(__cdecl* qv_getenv_s_fn)(size_t*, char*, size_t, char const*);
  errno_t __cdecl qv_getenv_s(size_t* _Required, char* _Buffer, size_t _Buffer_count, const char* _Var_name)
  {
    static qv_getenv_s_fn const real = reinterpret_cast<qv_getenv_s_fn>(
        qv_system_proc("getenv_s", L"ucrtbase.dll", L"msvcrt.dll"));
    if (real != nullptr)
    {
      return real(_Required, _Buffer, _Buffer_count, _Var_name);
    }
    char const* const value = ::getenv(_Var_name);
    if (_Required != nullptr)
    {
      *_Required = value != nullptr ? ::strlen(value) + 1 : 0;
    }
    if (value == nullptr)
    {
      if (_Buffer != nullptr && _Buffer_count > 0)
      {
        _Buffer[0] = '\0';
      }
      return 0;
    }
    if (_Buffer != nullptr && _Buffer_count > 0)
    {
      size_t const len = ::strlen(value);
      if (len + 1 > _Buffer_count)
      {
        _Buffer[0] = '\0';
        return 34; // ERANGE
      }
      ::memcpy(_Buffer, value, len + 1);
    }
    return 0;
  }

  // 数组析构/拷贝构造迭代器（??_M / ??__C 跳板会跳到这两个函数）
  void __stdcall qv_eh_vec_dtor(void* first, unsigned count, unsigned element_size,
                                void(__thiscall* dtor)(void*))
  {
    unsigned char* const p = static_cast<unsigned char*>(first);
    for (unsigned i = count; i-- > 0;)
    {
      dtor(p + static_cast<size_t>(i) * element_size);
    }
  }

  void __stdcall qv_eh_vec_copy_ctor(void* dst, void* src, unsigned count, unsigned element_size,
                                     void(__thiscall* copy_ctor)(void*, void*),
                                     void(__thiscall* dtor)(void*))
  {
    unsigned char* const d = static_cast<unsigned char*>(dst);
    unsigned char* const s = static_cast<unsigned char*>(src);
    unsigned i = 0;
    for (; i < count; ++i)
    {
      copy_ctor(d + static_cast<size_t>(i) * element_size, s + static_cast<size_t>(i) * element_size);
    }
    (void)dtor;
  }

  int qv_vformat_win32(char* _Buffer, size_t _Count, char const* _Format, va_list _Args);

  // 用 Win32 wvsprintfA 做 printf 风格格式化（只支持 %s/%d/%u/%x/%c/%p，足够断言与控制台输出），
  // 彻底绕开 CRT 的 __stdio_common_* 依赖。
  int qv_vformat_win32(char* _Buffer, size_t _Count, char const* _Format, va_list _Args)
  {
    if ((_Buffer == nullptr) || (_Count == 0)) { return 0; }
    char qv_tmp[1024];
    qv_tmp[0] = 0;
    ::wvsprintfA(qv_tmp, _Format, _Args);
    size_t n = 0;
    while (qv_tmp[n] != 0) { ++n; }
    size_t const copy = (n < (_Count - 1)) ? n : (_Count - 1);
    for (size_t i = 0; i < copy; ++i) { _Buffer[i] = qv_tmp[i]; }
    _Buffer[copy] = 0;
    return static_cast<int>(n);
  }

  // ---- printf 家族内部入口（VC6 的 CRT 用完全不同的实现） ----
  typedef int(__cdecl* qv_vfprintf_fn)(unsigned __int64, FILE*, char const*, _locale_t, va_list);
  int __cdecl qv_stdio_common_vfprintf(unsigned __int64 _Options, FILE* _Stream, char const* _Format,
                                     _locale_t _Locale, va_list _Arglist)
  {
    static qv_vfprintf_fn const real = reinterpret_cast<qv_vfprintf_fn>(
        qv_system_proc("__stdio_common_vfprintf", L"ucrtbase.dll", L"msvcrt.dll"));
    if (real != nullptr)
    {
      return real(_Options, _Stream, _Format, _Locale, _Arglist);
    }
    (void)_Options;
    // 没有系统的 __stdio_common_vfprintf 时（VC6 环境）：先格式化到缓冲区再写流
    char qv_buf[1024];
    int const qv_n = qv_vformat_win32(qv_buf, sizeof(qv_buf), _Format, _Arglist);
    qv_buf[sizeof(qv_buf) - 1] = 0;
    if (qv_n > 0)
    {
      size_t const qv_len = (qv_n < static_cast<int>(sizeof(qv_buf))) ? static_cast<size_t>(qv_n)
                                                                     : sizeof(qv_buf) - 1;
      ::fwrite(qv_buf, 1, qv_len, _Stream);
    }
    return qv_n;
  }

  typedef int(__cdecl* qv_vsprintf_fn)(unsigned __int64, char*, size_t, char const*, _locale_t, va_list);
  int __cdecl qv_stdio_common_vsprintf(unsigned __int64 _Options, char* _Buffer, size_t _Buffer_count,
                                      char const* _Format, _locale_t _Locale, va_list _Arglist)
  {
    static qv_vsprintf_fn const real = reinterpret_cast<qv_vsprintf_fn>(
        qv_system_proc("__stdio_common_vsprintf", L"ucrtbase.dll", L"msvcrt.dll"));
    if (real != nullptr)
    {
      return real(_Options, _Buffer, _Buffer_count, _Format, _Locale, _Arglist);
    }
    (void)_Options;
    return qv_vformat_win32(_Buffer, _Buffer_count, _Format, _Arglist);
  }

  typedef int(__cdecl* qv_vsprintf_s_fn)(unsigned __int64, char*, size_t, char const*, _locale_t, va_list);
  int __cdecl qv_stdio_common_vsprintf_s(unsigned __int64 _Options, char* _Buffer, size_t _Buffer_count,
                                        char const* _Format, _locale_t _Locale, va_list _Arglist)
  {
    static qv_vsprintf_s_fn const real = reinterpret_cast<qv_vsprintf_s_fn>(
        qv_system_proc("__stdio_common_vsprintf_s", L"ucrtbase.dll", L"msvcrt.dll"));
    if (real != nullptr)
    {
      return real(_Options, _Buffer, _Buffer_count, _Format, _Locale, _Arglist);
    }
    (void)_Options;
    return qv_vformat_win32(_Buffer, _Buffer_count, _Format, _Arglist);
  }


  typedef int(__cdecl* qv_vsnprintf_s_fn)(unsigned __int64, char*, size_t, size_t, char const*, _locale_t, va_list);
  int __cdecl qv_stdio_common_vsnprintf_s(unsigned __int64 _Options, char* _Buffer, size_t _Buffer_count,
                                         size_t _Max_count, char const* _Format, _locale_t _Locale,
                                         va_list _Arglist)
  {
    static qv_vsnprintf_s_fn const real = reinterpret_cast<qv_vsnprintf_s_fn>(
        qv_system_proc("__stdio_common_vsnprintf_s", L"ucrtbase.dll", L"msvcrt.dll"));
    if (real != nullptr)
    {
      return real(_Options, _Buffer, _Buffer_count, _Max_count, _Format, _Locale, _Arglist);
    }
    (void)_Options;
    (void)_Max_count;
    return qv_vformat_win32(_Buffer, _Buffer_count, _Format, _Arglist);
  }

  typedef FILE*(__cdecl* qv_iob_func_fn)(unsigned);
  FILE* __cdecl qv_acrt_iob_func(unsigned _Index)
  {
    static qv_iob_func_fn const real = reinterpret_cast<qv_iob_func_fn>(
        qv_system_proc("__acrt_iob_func", L"ucrtbase.dll", L"msvcrt.dll"));
    if (real != nullptr)
    {
      return real(_Index);
    }
    // VC6 的 CRT 里就是 _iob 这个数组
    return &(_iob[_Index]);
  }

  // ---- 64 位时间 ----
  __time64_t __cdecl _time64(__time64_t* _Time)
  {
    FILETIME ft{};
    ::GetSystemTimeAsFileTime(&ft);
    long long const ticks = (static_cast<long long>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    __time64_t const seconds = ticks / 10000000LL - 11644473600LL;
    if (_Time != nullptr)
    {
      *_Time = seconds;
    }
    return seconds;
  }

  // 以下两个 shim 已停用：quill 的时间格式化改走 Win32 API，不再引用它们；
  // 留着会和现代 libucrt 的 gmtime.obj/localtime.obj 撞成 LNK2005。
  // 需要时可以恢复。
#if 0
  errno_t __cdecl _gmtime64_s(struct tm* _Tm, __time64_t const* _Time)
  {
    if (_Tm == nullptr || _Time == nullptr)
    {
      return 22;
    }
    FILETIME ft{};
    _time64_to_filetime(*_Time, ft);
    SYSTEMTIME st{};
    if (!::FileTimeToSystemTime(&ft, &st))
    {
      return 22;
    }
    return qv_fill_tm(_Tm, st);
  }

  errno_t __cdecl _localtime64_s(struct tm* _Tm, __time64_t const* _Time)
  {
    if (_Tm == nullptr || _Time == nullptr)
    {
      return 22;
    }
    FILETIME ft{};
    _time64_to_filetime(*_Time, ft);
    SYSTEMTIME utc{};
    if (!::FileTimeToSystemTime(&ft, &utc))
    {
      return 22;
    }
    SYSTEMTIME local{};
    if (!::SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local))
    {
      return 22;
    }
    return qv_fill_tm(_Tm, local);
  }
#endif
} // extern "C"

// ---------------------------------------------------------------------------
// STL 内部抛异常函数 —— 本库不抛异常，直接终止
// ---------------------------------------------------------------------------
namespace std
{
[[noreturn]] void _Xlength_error(char const*)
{
  ::abort();
}

[[noreturn]] void _Xout_of_range(char const*)
{
  ::abort();
}

[[noreturn]] void _Xruntime_error(char const*)
{
  ::abort();
}

[[noreturn]] void _Xbad_alloc()
{
  ::abort();
}

[[noreturn]] void _Xbad_function_call()
{
  ::abort();
}

[[noreturn]] void __cdecl _Throw_Cpp_error(int)
{
  ::abort();
}
} // namespace std


// ---------------------------------------------------------------------------
// UCRT 内部函数：_dsign(x) —— 返回符号位（<0 返回 1，否则 0）。fmt 的 signbit 用它。
// ---------------------------------------------------------------------------
extern "C" int __cdecl _dsign(double _X)
{
  unsigned __int64 bits;
  ::memcpy(&bits, &_X, sizeof(bits));
  return static_cast<int>(bits >> 63);
}

// ---------------------------------------------------------------------------
// 64 位无符号除法内核：给汇编里的 __aulldvrm / __alldvrm 用
//   a/b 指针各指向 2 个 dword（低半在前），q/r 输出商与余数
// ---------------------------------------------------------------------------
extern "C" void __cdecl qv_udivmod64(unsigned __int64 const* _A, unsigned __int64 const* _B,
                                      unsigned __int64* _Q, unsigned __int64* _R) noexcept
{
  unsigned __int64 const a = *_A;
  unsigned __int64 const b = *_B;
  if (b == 0)
  {
    *_Q = 0;
    *_R = 0;
    return;
  }
  unsigned __int64 q = 0;
  unsigned __int64 r = 0;
  for (int i = 63; i >= 0; --i)
  {
    r = (r << 1) | ((a >> i) & 1ULL);
    if (r >= b)
    {
      r -= b;
      q |= (1ULL << i);
    }
  }
  *_Q = q;
  *_R = r;
}


// ---------------------------------------------------------------------------
// UCRT 的浮点分类：fpclassify 直接映射到 _dclass/_fdclass/_ldclass，
// isfinite 判 <=0、isinf 判 ==1、isnan 判 ==2。
// ---------------------------------------------------------------------------
#pragma function(_dclass, _fdclass, _ldclass, _dsign)   // /O2 会把它们当内部函数，这里强制走真实函数

extern "C" short __cdecl _dclass(double _X)
{
  unsigned __int64 bits;
  ::memcpy(&bits, &_X, sizeof(bits));
  unsigned __int64 const exp = (bits >> 52) & 0x7FFULL;
  if (exp != 0x7FFULL)
  {
    return 0;
  }
  return ((bits & 0x000FFFFFFFFFFFFFULL) != 0) ? 2 : 1;
}

extern "C" short __cdecl _fdclass(float _X)
{
  unsigned int bits;
  ::memcpy(&bits, &_X, sizeof(bits));
  unsigned int const exp = (bits >> 23) & 0xFFU;
  if (exp != 0xFFU)
  {
    return 0;
  }
  return ((bits & 0x007FFFFFU) != 0) ? 2 : 1;
}

extern "C" short __cdecl _ldclass(long double _X)
{
  unsigned char bytes[16] = {0};
  ::memcpy(bytes, &_X, sizeof(long double));
  unsigned int const exp = static_cast<unsigned int>(bytes[8]) | (static_cast<unsigned int>(bytes[9]) << 8);
  if ((exp & 0x7FFFU) != 0x7FFFU)
  {
    return 0;
  }
  unsigned __int64 mant = 0;
  ::memcpy(&mant, bytes, 8);
  return (mant != 0) ? 2 : 1;
}

// ---------------------------------------------------------------------------
// 供 qv_compat_asm.asm 里的 __alldvrm / __aulldvrm 跳板调用（cdecl，64 位参数走栈）
// ---------------------------------------------------------------------------
extern "C" void __cdecl qv_divmod64_s(long long _A, long long _B, long long* _Q, long long* _R) noexcept
{
  if (_B == 0)
  {
    *_Q = 0;
    *_R = 0;
    return;
  }
  *_Q = _A / _B;
  *_R = _A % _B;
}

extern "C" void __cdecl qv_divmod64_u(unsigned long long _A, unsigned long long _B, unsigned long long* _Q,
                                      unsigned long long* _R) noexcept
{
  if (_B == 0)
  {
    *_Q = 0;
    *_R = 0;
    return;
  }
  *_Q = _A / _B;
  *_R = _A % _B;
}

// ---------------------------------------------------------------------------
// __ftol2：x87 栈顶 double -> __int64（结果 edx:eax）。
// 写成 COMDAT 的 inline 函数，这样 libcmt/ftol2.obj 里同名的一份不会引起 LNK2005。
// ---------------------------------------------------------------------------
extern "C" inline long long __cdecl _ftol2()
{
  long long result;
  unsigned short cw_save;
  unsigned short cw_trunc;
  __asm {
    fnstcw word ptr cw_save
    mov  ax, word ptr cw_save
    or   ax, 0C00h
    mov  word ptr cw_trunc, ax
    fldcw word ptr cw_trunc
    fistp qword ptr result
    fldcw word ptr cw_save
  }
  return result;
}

void* volatile qv_keep_ftol2 = reinterpret_cast<void*>(&_ftol2);






