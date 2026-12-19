/**
 * QvCompatHooks.h —— Quill 在「VC6 CRT 兼容模式」下使用的最小钩子。
 *
 * 为什么需要它们：Quill 里少数地方直接用 C 标准库（fprintf(stderr,...)、getenv_s、stdout/stderr），
 * 这些在 MSVC 14.x 头文件里是内联包装，最终会引用 __stdio_common_vfprintf / __acrt_iob_func /
 * _getenv_s 等 UCRT 专有符号。VC6 的 CRT（VC98 链接器）没有这些符号，而 UCRT 又自带同名符号，
 * 一份静态库里同时提供两者会造成 LNK2005。
 *
 * 做法：这几个点改成调用下面的钩子（由 quill_static.lib 的兼容层用 Win32 实现，不经过 CRT 的
 * FILE/环境变量设施）。只在 QUILL_VC6_COMPAT 下启用，其余构建完全走原来的标准库实现。
 */
#pragma once

#if defined(QUILL_VC6_COMPAT)

#include <cstddef>

extern "C"
{
  /// 原样把 _Text 写到 stderr（不含隐式换行），内部用 WriteFile，不走 CRT 的 FILE。
  void __cdecl qv_stderr_write(char const* _Text) noexcept;

  /// 输出 "Quill fatal error: <error>\n"。
  void __cdecl qv_fatal_write(char const* _Error) noexcept;

  /// 输出 "Quill assertion failed: <expr>, file <file>, line <line>. <msg>\n"。
  void __cdecl qv_assert_fail(char const* _Expr, char const* _File, int _Line, char const* _Msg) noexcept;

  /// 同上，但 msg 用 printf 风格格式串（内部用 Win32 wvsprintfA，不依赖 CRT 的 printf）。
  /// 输出 "<file>:<line>: assertion failed: <msg>\n"（fmt 内部断言用）。
  void __cdecl qv_assert_at(char const* _File, int _Line, char const* _Msg) noexcept;

  void __cdecl qv_assert_fail_fmt(char const* _Expr, char const* _File, int _Line, char const* _Format, ...) noexcept;

  /// getenv_s 的兼容实现（语义相同）。
  int __cdecl qv_getenv_s_compat(std::size_t* _Required, char* _Buffer, std::size_t _Buffer_count,
                                 char const* _Var_name) noexcept;

  /// 取标准流（1=stdout 2=stderr）的 FILE*，内部是 _fdopen，VC6 与新版 CRT 都有。
  void* __cdecl qv_std_file(int _Index) noexcept;
}

#endif // QUILL_VC6_COMPAT


