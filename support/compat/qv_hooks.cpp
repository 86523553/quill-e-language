// qv_hooks.cpp —— Quill 的 VC6 CRT 兼容钩子实现（只依赖 Win32，不碰 CRT 的 FILE/环境设施）
//
// 对应 src\include\quill\core\QvCompatHooks.h。只在 QUILL_VC6_COMPAT 构建里被引用，
// 这样 quill_core.obj 就不再直接引用 __stdio_common_vfprintf / __acrt_iob_func / _getenv_s，
// 两个 CRT（VC6 / UCRT）都能满足它。

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <string>

namespace
{
void write_all(HANDLE _Handle, char const* _Text, size_t _Length) noexcept
{
  DWORD written = 0;
  while (_Length > 0)
  {
    DWORD const chunk = static_cast<DWORD>(_Length > 4096 ? 4096 : _Length);
    if (!::WriteFile(_Handle, _Text, chunk, &written, nullptr) || written == 0)
    {
      return;
    }
    _Text += written;
    _Length -= written;
  }
}

// 极简 printf 风格格式化：只支持 %s %c %d %i %u %x %X %p %% 与 l/ll/h 长度修饰、
// 简单的宽度/精度（按最长补齐规则忽略），足够断言信息使用，且完全不经过 CRT。
void put_uint(char* _Buf, size_t _Cap, size_t& _Pos, unsigned __int64 _Value, unsigned _Base, bool _Upper) noexcept
{
  char tmp[32];
  int n = 0;
  if (_Value == 0)
  {
    tmp[n++] = '0';
  }
  while ((_Value != 0) && (n < 32))
  {
    unsigned const d = static_cast<unsigned>(_Value % _Base);
    tmp[n++] = static_cast<char>(d < 10 ? ('0' + d) : ((_Upper ? 'A' : 'a') + (d - 10)));
    _Value /= _Base;
  }
  while ((n > 0) && (_Pos + 1 < _Cap))
  {
    _Buf[_Pos++] = tmp[--n];
  }
}

void qv_vformat_mini(char* _Dst, size_t _Cap, char const* _Fmt, va_list _Args) noexcept
{
  if ((_Dst == nullptr) || (_Cap == 0))
  {
    return;
  }
  size_t pos = 0;
  char const* p = (_Fmt != nullptr) ? _Fmt : "";
  while ((*p != 0) && (pos + 1 < _Cap))
  {
    if (*p != '%')
    {
      _Dst[pos++] = *p++;
      continue;
    }
    ++p;
    if (*p == '%')
    {
      _Dst[pos++] = '%';
      ++p;
      continue;
    }
    // 跳过标志/宽度/精度
    while ((*p == '-') || (*p == '+') || (*p == ' ') || (*p == '#') || (*p == '0') || (*p == '.') ||
           ((*p >= '0') && (*p <= '9')))
    {
      ++p;
    }
    int long_count = 0;
    while ((*p == 'l') || (*p == 'h'))
    {
      long_count += (*p == 'l') ? 1 : -1;
      ++p;
    }
    char const conv = *p;
    if (conv == 0)
    {
      break;
    }
    ++p;
    switch (conv)
    {
      case 's':
      {
        char const* s = va_arg(_Args, char const*);
        if (s == nullptr)
        {
          s = "(null)";
        }
        while ((*s != 0) && (pos + 1 < _Cap))
        {
          _Dst[pos++] = *s++;
        }
        break;
      }
      case 'c':
      {
        _Dst[pos++] = static_cast<char>(va_arg(_Args, int));
        break;
      }
      case 'd':
      case 'i':
      {
        __int64 v;
        if (long_count >= 2)
        {
          v = va_arg(_Args, __int64);
        }
        else
        {
          v = static_cast<int>(va_arg(_Args, int));
        }
        if (v < 0)
        {
          if (pos + 1 < _Cap)
          {
            _Dst[pos++] = '-';
          }
          v = -v;
        }
        put_uint(_Dst, _Cap, pos, static_cast<unsigned __int64>(v), 10, false);
        break;
      }
      case 'u':
      case 'x':
      case 'X':
      {
        unsigned __int64 v;
        if (long_count >= 2)
        {
          v = va_arg(_Args, unsigned __int64);
        }
        else
        {
          v = va_arg(_Args, unsigned int);
        }
        put_uint(_Dst, _Cap, pos, v, (conv == 'u') ? 10 : 16, conv == 'X');
        break;
      }
      case 'p':
      {
        unsigned __int64 const v = reinterpret_cast<unsigned __int64>(va_arg(_Args, void*));
        _Dst[pos++] = '0';
        if (pos + 1 < _Cap)
        {
          _Dst[pos++] = 'x';
        }
        put_uint(_Dst, _Cap, pos, v, 16, false);
        break;
      }
      default:
      {
        _Dst[pos++] = '%';
        if (pos + 1 < _Cap)
        {
          _Dst[pos++] = conv;
        }
        break;
      }
    }
  }
  _Dst[pos] = 0;
}

void stderr_write(char const* _Text) noexcept
{
  if (_Text == nullptr)
  {
    return;
  }
  HANDLE const handle = ::GetStdHandle(STD_ERROR_HANDLE);
  if (handle != nullptr && handle != INVALID_HANDLE_VALUE)
  {
    write_all(handle, _Text, ::strlen(_Text));
  }
}
} // namespace

extern "C"
{
  void __cdecl qv_stderr_write(char const* _Text) noexcept
  {
    stderr_write(_Text);
  }

  void __cdecl qv_fatal_write(char const* _Error) noexcept
  {
    std::string line{"Quill fatal error: "};
    if (_Error != nullptr)
    {
      line += _Error;
    }
    line += '\n';
    stderr_write(line.c_str());
  }

  void __cdecl qv_assert_fail(char const* _Expr, char const* _File, int _Line, char const* _Msg) noexcept
  {
    std::string line{"Quill assertion failed: "};
    line += (_Expr != nullptr) ? _Expr : "";
    line += ", file ";
    line += (_File != nullptr) ? _File : "";
    line += ", line ";
    line += std::to_string(_Line);
    line += ". ";
    line += (_Msg != nullptr) ? _Msg : "";
    line += '\n';
    stderr_write(line.c_str());
  }

  void __cdecl qv_assert_at(char const* _File, int _Line, char const* _Msg) noexcept
  {
    char line_buf[32];
    line_buf[0] = '\0';
    ::wsprintfA(line_buf, "%d", _Line);
    stderr_write(_File != nullptr ? _File : "");
    stderr_write(":");
    stderr_write(line_buf);
    stderr_write(": assertion failed: ");
    stderr_write(_Msg != nullptr ? _Msg : "");
    stderr_write("\n");
  }

  void __cdecl qv_assert_fail_fmt(char const* _Expr, char const* _File, int _Line, char const* _Format, ...) noexcept
  {
    char msg[512];
    msg[0] = '\0';
    va_list args;
    va_start(args, _Format);
    qv_vformat_mini(msg, sizeof(msg), _Format, args);
    va_end(args);
    qv_assert_fail(_Expr, _File, _Line, msg);
  }

  int __cdecl qv_getenv_s_compat(std::size_t* _Required, char* _Buffer, std::size_t _Buffer_count,
                                 char const* _Var_name) noexcept
  {
    static thread_local char value[2048];
    value[0] = '\0';

    DWORD const len = (_Var_name != nullptr)
                          ? ::GetEnvironmentVariableA(_Var_name, value, static_cast<DWORD>(sizeof(value)))
                          : 0;

    if (_Required != nullptr)
    {
      *_Required = static_cast<std::size_t>(len) + 1; // 含结尾 0，和 CRT 语义一致
    }
    if (len == 0)
    {
      if (_Buffer != nullptr && _Buffer_count > 0)
      {
        _Buffer[0] = '\0';
      }
      return 0;
    }
    if (_Buffer != nullptr && _Buffer_count > 0)
    {
      if (static_cast<std::size_t>(len) + 1 > _Buffer_count)
      {
        _Buffer[0] = '\0';
        return 34; // ERANGE
      }
      ::memcpy(_Buffer, value, static_cast<size_t>(len) + 1);
    }
    return 0;
  }

  void* __cdecl qv_std_file(int _Index) noexcept
  {
    // 运行时从 CRT DLL 拿 stdout/stderr 的 FILE*，完全不在链接期引用 CRT 的 stdio
    // （一旦引用 _fdopen，链接器就会拉进 libucrt 的 output/cfout 一整套 printf，
    //  而 cfout.obj 又引用 __ftol2_sse，进而把 libcmt(ftol2.obj) 拉进来和本库的
    //  __ftol2 撞成 LNK2005）。
    static void* files[2] = {nullptr, nullptr};
    int const slot = (_Index == 1) ? 0 : 1;
    if (files[slot] != nullptr)
    {
      return files[slot];
    }

    HMODULE const ucrt = ::GetModuleHandleA("ucrtbase.dll");
    if (ucrt != nullptr)
    {
      typedef void*(__cdecl * iob_func_t)(unsigned);
      iob_func_t const fn = reinterpret_cast<iob_func_t>(::GetProcAddress(ucrt, "__acrt_iob_func"));
      if (fn != nullptr)
      {
        files[slot] = fn(static_cast<unsigned>(_Index));
        if (files[slot] != nullptr)
        {
          return files[slot];
        }
      }
    }

    HMODULE const msvcrt = ::GetModuleHandleA("msvcrt.dll");
    if (msvcrt != nullptr)
    {
      typedef void**(__cdecl * legacy_iob_t)();
      legacy_iob_t const fn = reinterpret_cast<legacy_iob_t>(::GetProcAddress(msvcrt, "__iob_func"));
      if (fn != nullptr)
      {
        void** const iob = fn();
        if (iob != nullptr)
        {
          files[slot] = iob[_Index];
        }
      }
    }
    return files[slot];
  }
}



