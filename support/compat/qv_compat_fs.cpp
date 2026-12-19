// qv_compat.cpp —— Quill 支持库的「VC6 CRT 兼容层」
//
// 目的：Quill v15 是 C++17 库，用 MSVC 14.5x 编译出来的 obj 会引用一批
// 只有 VS2015+ CRT/STL 才提供的符号（__std_fs_*、_Mtx_*、_Thrd_*、__std_* 等）。
// 易语言的静态编译可能落在 VC98 / 2017 / 2019 / 2022 / 2026 五个链接器上，
// 其中 VC98 链接器只有 VC6 时代的 CRT，缺这些符号，必然 LNK2001。
//
// 本文件用 Win32 API 把这些符号全部自己实现一遍，随 quill_static.lib 一起
// 发给链接器。这样同一份 obj 在五种链接器下都能解析完毕，不依赖任何外部
// 运行时、不需要安装任何工具集。
//
// 编译要求：cl /c /Zl /GS- /Zc:threadSafeInit- /EHsc /D_HAS_EXCEPTIONS=0
//   /Zl            不写 /DEFAULTLIB，CRT 由链接器现场提供（VC6 或新版）
//   /GS-           不引用 __security_cookie（VC6 CRT 没有）
//   threadSafeInit- 不引用 __Init_thread_*（VC6 CRT 没有）
//
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "qv_compat_weak.h"
#include <winioctl.h>
#include <time.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <malloc.h>
#include <new>

#include <yvals_core.h>
#include <xfilesystem_abi.h>
#include <xthreads.h>
#include <__msvc_system_error_abi.hpp>
#include <xtimec.h>

// ---------------------------------------------------------------------------
// 小工具
// ---------------------------------------------------------------------------
namespace
{
// 自己定义，避免依赖 winioctl.h 的版本宏
#define QV_FSCTL_GET_REPARSE_POINT 0x000900A8
#define QV_FSCTL_SET_REPARSE_POINT 0x000900A4
struct QV_REPARSE_HEADER
{
  unsigned long _Tag;
  unsigned short _Len;
  unsigned short _Reserved;
};

inline __std_win_error last_error() noexcept
{
  return static_cast<__std_win_error>(::GetLastError());
}

inline HANDLE to_handle(__std_fs_file_handle h) noexcept
{
  return reinterpret_cast<HANDLE>(static_cast<intptr_t>(h));
}

inline __std_fs_file_handle to_fs_handle(HANDLE h) noexcept
{
  return static_cast<__std_fs_file_handle>(reinterpret_cast<intptr_t>(h));
}

inline void fill_filetime(__std_fs_filetime& dst, FILETIME const& src) noexcept
{
  dst._Low = src.dwLowDateTime;
  dst._High = src.dwHighDateTime;
}

inline long long filetime_to_ll(FILETIME const& ft) noexcept
{
  return (static_cast<long long>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
}
} // namespace

// ---------------------------------------------------------------------------
// 1. std::filesystem 的 Win32 ABI（MSVC 的 xfilesystem_abi.h）
// ---------------------------------------------------------------------------
extern "C"
{
  __std_ulong_and_error __stdcall __std_fs_get_full_path_name(const wchar_t* _Source,
                                                              unsigned long _Target_size,
                                                              wchar_t* _Target) noexcept
  {
    DWORD const len = ::GetFullPathNameW(_Source, _Target_size, _Target, nullptr);
    __std_ulong_and_error r{};
    r._Size = len;
    r._Error = (len == 0 || len >= _Target_size) ? last_error() : __std_win_error::_Success;
    return r;
  }

  __std_win_error __stdcall __std_fs_open_handle(__std_fs_file_handle* _Handle, const wchar_t* _File_name,
                                                __std_access_rights _Desired_access,
                                                __std_fs_file_flags _Flags) noexcept
  {
    HANDLE const h = ::CreateFileW(_File_name, static_cast<DWORD>(_Desired_access),
                                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                  static_cast<DWORD>(_Flags) | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE)
    {
      *_Handle = __std_fs_file_handle::_Invalid;
      return last_error();
    }
    *_Handle = to_fs_handle(h);
    return __std_win_error::_Success;
  }

  void __stdcall __std_fs_close_handle(__std_fs_file_handle _Handle) noexcept
  {
    if (_Handle != __std_fs_file_handle::_Invalid)
    {
      ::CloseHandle(to_handle(_Handle));
    }
  }

  __std_win_error __stdcall __std_fs_get_file_attributes_by_handle(__std_fs_file_handle _Handle,
                                                                  unsigned long* _File_attributes) noexcept
  {
    BY_HANDLE_FILE_INFORMATION info{};
    if (!::GetFileInformationByHandle(to_handle(_Handle), &info))
    {
      return last_error();
    }
    *_File_attributes = info.dwFileAttributes;
    return __std_win_error::_Success;
  }

  __std_ulong_and_error __stdcall __std_fs_get_final_path_name_by_handle(__std_fs_file_handle _Handle,
                                                                        wchar_t* _Target, unsigned long _Target_size,
                                                                        __std_fs_volume_name_kind _Flags) noexcept
  {
    DWORD const len = ::GetFinalPathNameByHandleW(to_handle(_Handle), _Target, _Target_size,
                                                 static_cast<DWORD>(_Flags));
    __std_ulong_and_error r{};
    r._Size = len;
    r._Error = (len == 0 || len >= _Target_size) ? last_error() : __std_win_error::_Success;
    return r;
  }

  __std_fs_copy_file_result __stdcall __std_fs_copy_file(const wchar_t* _Source, const wchar_t* _Target,
                                                        __std_fs_copy_options _Options) noexcept
  {
    __std_fs_copy_file_result r{false, __std_win_error::_Success};
    unsigned const opts = static_cast<unsigned>(_Options);
    DWORD flags = 0;
    if ((opts & static_cast<unsigned>(__std_fs_copy_options::_Skip_existing)) != 0)
    {
      flags = COPY_FILE_FAIL_IF_EXISTS;
    }
    // 不支持 _Update_existing 的合并语义，退化为覆盖
    if (::CopyFileW(_Source, _Target, (flags & COPY_FILE_FAIL_IF_EXISTS) ? TRUE : FALSE) == FALSE)
    {
      r._Error = last_error();
      return r;
    }
    r._Copied = true;
    return r;
  }

  __std_win_error __stdcall __std_fs_directory_iterator_open(const wchar_t* _Path_spec,
                                                            __std_fs_dir_handle* _Handle,
                                                            __std_fs_find_data* _Results) noexcept
  {
    WIN32_FIND_DATAW fd{};
    HANDLE const h = ::FindFirstFileW(_Path_spec, &fd);
    if (h == INVALID_HANDLE_VALUE)
    {
      *_Handle = __std_fs_dir_handle::_Invalid;
      return last_error();
    }
    *_Handle = static_cast<__std_fs_dir_handle>(reinterpret_cast<intptr_t>(h));
    _Results->_Attributes = static_cast<__std_fs_file_attr>(fd.dwFileAttributes);
    fill_filetime(_Results->_Creation_time, fd.ftCreationTime);
    fill_filetime(_Results->_Last_access_time, fd.ftLastAccessTime);
    fill_filetime(_Results->_Last_write_time, fd.ftLastWriteTime);
    _Results->_File_size_high = fd.nFileSizeHigh;
    _Results->_File_size_low = fd.nFileSizeLow;
    _Results->_Reparse_point_tag = static_cast<__std_fs_reparse_tag>(fd.dwReserved0);
    _Results->_Reserved1 = 0;
    ::memcpy(_Results->_File_name, fd.cFileName, sizeof(fd.cFileName));
    ::memcpy(_Results->_Short_file_name, fd.cAlternateFileName, sizeof(fd.cAlternateFileName));
    return __std_win_error::_Success;
  }

  void __stdcall __std_fs_directory_iterator_close(__std_fs_dir_handle _Handle) noexcept
  {
    if (_Handle != __std_fs_dir_handle::_Invalid)
    {
      ::FindClose(reinterpret_cast<HANDLE>(static_cast<intptr_t>(_Handle)));
    }
  }

  __std_win_error __stdcall __std_fs_directory_iterator_advance(__std_fs_dir_handle _Handle,
                                                               __std_fs_find_data* _Results) noexcept
  {
    WIN32_FIND_DATAW fd{};
    if (!::FindNextFileW(reinterpret_cast<HANDLE>(static_cast<intptr_t>(_Handle)), &fd))
    {
      return last_error();
    }
    _Results->_Attributes = static_cast<__std_fs_file_attr>(fd.dwFileAttributes);
    fill_filetime(_Results->_Creation_time, fd.ftCreationTime);
    fill_filetime(_Results->_Last_access_time, fd.ftLastAccessTime);
    fill_filetime(_Results->_Last_write_time, fd.ftLastWriteTime);
    _Results->_File_size_high = fd.nFileSizeHigh;
    _Results->_File_size_low = fd.nFileSizeLow;
    _Results->_Reparse_point_tag = static_cast<__std_fs_reparse_tag>(fd.dwReserved0);
    _Results->_Reserved1 = 0;
    ::memcpy(_Results->_File_name, fd.cFileName, sizeof(fd.cFileName));
    ::memcpy(_Results->_Short_file_name, fd.cAlternateFileName, sizeof(fd.cAlternateFileName));
    return __std_win_error::_Success;
  }

  __std_win_error __stdcall __std_fs_get_stats(const wchar_t* _Path, __std_fs_stats* _Stats,
                                               __std_fs_stats_flags _Flags,
                                               __std_fs_file_attr _Symlink_attribute_hint) noexcept
  {
    unsigned const want = static_cast<unsigned>(_Flags);
    bool const follow = (want & static_cast<unsigned>(__std_fs_stats_flags::_Follow_symlinks)) != 0;

    // 默认先用不打开句柄的方式拿基本信息
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!follow)
    {
      DWORD attrs = static_cast<DWORD>(_Symlink_attribute_hint);
      if (attrs == INVALID_FILE_ATTRIBUTES)
      {
        attrs = ::GetFileAttributesW(_Path);
      }
      if (attrs == INVALID_FILE_ATTRIBUTES)
      {
        return last_error();
      }
      if (!::GetFileAttributesExW(_Path, GetFileExInfoStandard, &fad))
      {
        return last_error();
      }
    }
    else
    {
      HANDLE const h = ::CreateFileW(_Path, FILE_READ_ATTRIBUTES,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                    FILE_FLAG_BACKUP_SEMANTICS, nullptr);
      if (h == INVALID_HANDLE_VALUE)
      {
        return last_error();
      }
      BY_HANDLE_FILE_INFORMATION info{};
      BOOL const ok = ::GetFileInformationByHandle(h, &info);
      ::CloseHandle(h);
      if (!ok)
      {
        return last_error();
      }
      fad.dwFileAttributes = info.dwFileAttributes;
      fad.ftLastWriteTime = info.ftLastWriteTime;
      fad.nFileSizeHigh = info.nFileSizeHigh;
      fad.nFileSizeLow = info.nFileSizeLow;
    }

    _Stats->_Attributes = static_cast<__std_fs_file_attr>(fad.dwFileAttributes);
    _Stats->_File_size = (static_cast<unsigned long long>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
    _Stats->_Last_write_time = filetime_to_ll(fad.ftLastWriteTime);
    _Stats->_Reparse_point_tag = __std_fs_reparse_tag::_None;
    _Stats->_Link_count = 1;
    _Stats->_Available = static_cast<__std_fs_stats_flags>(
      static_cast<unsigned>(__std_fs_stats_flags::_Attributes) |
      static_cast<unsigned>(__std_fs_stats_flags::_File_size) |
      static_cast<unsigned>(__std_fs_stats_flags::_Last_write_time) |
      static_cast<unsigned>(__std_fs_stats_flags::_Link_count));

    // 需要重解析点标记时，单独开句柄读一次
    if ((want & static_cast<unsigned>(__std_fs_stats_flags::_Reparse_tag)) != 0 &&
        (fad.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
    {
      HANDLE const h = ::CreateFileW(_Path, FILE_READ_ATTRIBUTES,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                    FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
      if (h != INVALID_HANDLE_VALUE)
      {
        QV_REPARSE_HEADER tag_buf{};
        DWORD returned = 0;
        if (::DeviceIoControl(h, QV_FSCTL_GET_REPARSE_POINT, nullptr, 0, &tag_buf, sizeof(tag_buf), &returned,
                              nullptr))
        {
          _Stats->_Reparse_point_tag = static_cast<__std_fs_reparse_tag>(tag_buf._Tag);
          _Stats->_Available = static_cast<__std_fs_stats_flags>(
            static_cast<unsigned>(_Stats->_Available) |
            static_cast<unsigned>(__std_fs_stats_flags::_Reparse_tag));
        }
        ::CloseHandle(h);
      }
    }
    return __std_win_error::_Success;
  }

  __std_code_page __stdcall __std_fs_code_page() noexcept
  {
    // 关键：这里返回系统 ANSI 代码页（中文系统是 936/GBK），
    // 才能让 std::filesystem::path 直接吃易语言传进来的 GBK 路径。
    return static_cast<__std_code_page>(::GetACP());
  }

  __std_fs_convert_result __stdcall __std_fs_convert_narrow_to_wide(__std_code_page _Code_page,
                                                                   const char* _Input_str, int _Input_len,
                                                                   wchar_t* _Output_str, int _Output_len) noexcept
  {
    UINT const cp = _Code_page == __std_code_page::_Acp ? ::GetACP() : static_cast<UINT>(_Code_page);
    int const len = ::MultiByteToWideChar(cp, 0, _Input_str, _Input_len, _Output_str, _Output_len);
    __std_fs_convert_result r{};
    r._Len = len;
    r._Err = len == 0 ? last_error() : __std_win_error::_Success;
    return r;
  }

  __std_fs_convert_result __stdcall __std_fs_convert_wide_to_narrow(__std_code_page _Code_page,
                                                                   const wchar_t* _Input_str, int _Input_len,
                                                                   char* _Output_str, int _Output_len) noexcept
  {
    UINT const cp = _Code_page == __std_code_page::_Acp ? ::GetACP() : static_cast<UINT>(_Code_page);
    BOOL used_default = FALSE;
    int const len = ::WideCharToMultiByte(cp, 0, _Input_str, _Input_len, _Output_str, _Output_len, "?", &used_default);
    __std_fs_convert_result r{};
    r._Len = len;
    r._Err = len == 0 ? last_error() : __std_win_error::_Success;
    return r;
  }

  __std_fs_convert_result __stdcall __std_fs_convert_wide_to_narrow_replace_chars(__std_code_page _Code_page,
                                                                                 const wchar_t* _Input_str,
                                                                                 int _Input_len, char* _Output_str,
                                                                                 int _Output_len) noexcept
  {
    return __std_fs_convert_wide_to_narrow(_Code_page, _Input_str, _Input_len, _Output_str, _Output_len);
  }

  __std_fs_equivalent_result __stdcall __std_fs_equivalent(const wchar_t* _Path1, const wchar_t* _Path2) noexcept
  {
    __std_fs_equivalent_result r{false, __std_win_error::_Success};
    HANDLE const h1 = ::CreateFileW(_Path1, FILE_READ_ATTRIBUTES,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                   FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    HANDLE const h2 = ::CreateFileW(_Path2, FILE_READ_ATTRIBUTES,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                   FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    BY_HANDLE_FILE_INFORMATION i1{}, i2{};
    BOOL const ok1 = h1 != INVALID_HANDLE_VALUE && ::GetFileInformationByHandle(h1, &i1);
    BOOL const ok2 = h2 != INVALID_HANDLE_VALUE && ::GetFileInformationByHandle(h2, &i2);
    if (h1 != INVALID_HANDLE_VALUE)
    {
      ::CloseHandle(h1);
    }
    if (h2 != INVALID_HANDLE_VALUE)
    {
      ::CloseHandle(h2);
    }
    if (!ok1 || !ok2)
    {
      r._Error = last_error();
      return r;
    }
    r._Equivalent = i1.dwVolumeSerialNumber == i2.dwVolumeSerialNumber &&
                    i1.nFileIndexHigh == i2.nFileIndexHigh && i1.nFileIndexLow == i2.nFileIndexLow;
    return r;
  }

  __std_win_error __stdcall __std_fs_set_last_write_time(long long _Last_write_filetime,
                                                        const wchar_t* _Path) noexcept
  {
    HANDLE const h = ::CreateFileW(_Path, FILE_WRITE_ATTRIBUTES,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                  FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE)
    {
      return last_error();
    }
    FILETIME ft{};
    ft.dwLowDateTime = static_cast<DWORD>(_Last_write_filetime & 0xFFFFFFFF);
    ft.dwHighDateTime = static_cast<DWORD>(static_cast<unsigned long long>(_Last_write_filetime) >> 32);
    BOOL const ok = ::SetFileTime(h, nullptr, nullptr, &ft);
    ::CloseHandle(h);
    return ok ? __std_win_error::_Success : last_error();
  }

  __std_win_error __stdcall __std_fs_change_permissions(const wchar_t* _Path, bool _Follow_symlinks,
                                                       bool _Readonly) noexcept
  {
    DWORD attrs = ::GetFileAttributesW(_Path);
    if (attrs == INVALID_FILE_ATTRIBUTES)
    {
      return last_error();
    }
    if (_Readonly)
    {
      attrs |= FILE_ATTRIBUTE_READONLY;
    }
    else
    {
      attrs &= ~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY);
    }
    return ::SetFileAttributesW(_Path, attrs) ? __std_win_error::_Success : last_error();
  }

  __std_ulong_and_error __stdcall __std_fs_get_temp_path(wchar_t* _Target) noexcept
  {
    DWORD const len = ::GetTempPathW(static_cast<DWORD>(__std_fs_temp_path_max), _Target);
    __std_ulong_and_error r{};
    r._Size = len;
    r._Error = len == 0 ? last_error() : __std_win_error::_Success;
    return r;
  }

  __std_ulong_and_error __stdcall __std_fs_get_current_path(unsigned long _Target_size, wchar_t* _Target) noexcept
  {
    DWORD const len = ::GetCurrentDirectoryW(_Target_size, _Target);
    __std_ulong_and_error r{};
    r._Size = len;
    r._Error = len == 0 ? last_error() : __std_win_error::_Success;
    return r;
  }

  __std_win_error __stdcall __std_fs_set_current_path(const wchar_t* _Target) noexcept
  {
    return ::SetCurrentDirectoryW(_Target) ? __std_win_error::_Success : last_error();
  }

  __std_win_error __stdcall __std_fs_create_directory_symbolic_link(const wchar_t* _Symlink_file_name,
                                                                   const wchar_t* _Target_file_name) noexcept
  {
    DWORD flags = SYMBOLIC_LINK_FLAG_DIRECTORY;
    if (!::CreateSymbolicLinkW(_Symlink_file_name, _Target_file_name, flags))
    {
      return last_error();
    }
    return __std_win_error::_Success;
  }

  __std_win_error __stdcall __std_fs_create_hard_link(const wchar_t* _File_name,
                                                     const wchar_t* _Existing_file_name) noexcept
  {
    return ::CreateHardLinkW(_File_name, _Existing_file_name, nullptr) ? __std_win_error::_Success : last_error();
  }

  __std_win_error __stdcall __std_fs_create_symbolic_link(const wchar_t* _Symlink_file_name,
                                                          const wchar_t* _Target_file_name) noexcept
  {
    if (!::CreateSymbolicLinkW(_Symlink_file_name, _Target_file_name, 0))
    {
      return last_error();
    }
    return __std_win_error::_Success;
  }

  __std_win_error __stdcall __std_fs_read_reparse_data_buffer(__std_fs_file_handle _Handle, void* _Buffer,
                                                              unsigned long _Buffer_size) noexcept
  {
    DWORD returned = 0;
    if (!::DeviceIoControl(to_handle(_Handle), QV_FSCTL_GET_REPARSE_POINT, nullptr, 0, _Buffer, _Buffer_size, &returned,
                           nullptr))
    {
      return last_error();
    }
    return __std_win_error::_Success;
  }

  __std_win_error __stdcall __std_fs_write_reparse_data_buffer(__std_fs_file_handle _Handle,
                                                               const __std_fs_reparse_data_buffer* _Buffer) noexcept
  {
    DWORD returned = 0;
    unsigned long const size = static_cast<unsigned long>(_Buffer->_Reparse_data_length) + 8;
    if (!::DeviceIoControl(to_handle(_Handle), QV_FSCTL_SET_REPARSE_POINT, static_cast<LPVOID>(const_cast<
                                                                                          __std_fs_reparse_data_buffer*>(_Buffer)),
                           size, nullptr, 0, &returned, nullptr))
    {
      return last_error();
    }
    return __std_win_error::_Success;
  }

  bool __stdcall __std_fs_is_junction_from_reparse_data_buffer(
    const __std_fs_reparse_data_buffer* _Buffer) noexcept
  {
    return _Buffer->_Reparse_tag == 0xA0000003UL;
  }

  __std_win_error __stdcall __std_fs_read_name_from_reparse_data_buffer(__std_fs_reparse_data_buffer* _Buffer,
                                                                       wchar_t** _Offset,
                                                                       unsigned short* _Length) noexcept
  {
    bool const is_symlink = _Buffer->_Reparse_tag == 0xA000000CUL;
    bool const is_mount = _Buffer->_Reparse_tag == 0xA0000003UL;
    if (!is_symlink && !is_mount)
    {
      return __std_win_error::_Not_supported;
    }

    unsigned short offset = 0;
    unsigned short length = 0;
    bool use_print_name = true;
    if (is_symlink &&
        (_Buffer->_Symbolic_link_reparse_buffer._Flags & 1) != 0) // SYMLINK_FLAG_RELATIVE
    {
      offset = _Buffer->_Symbolic_link_reparse_buffer._Substitute_name_offset;
      length = _Buffer->_Symbolic_link_reparse_buffer._Substitute_name_length;
      use_print_name = false;
    }
    else if (is_symlink)
    {
      offset = _Buffer->_Symbolic_link_reparse_buffer._Print_name_offset;
      length = _Buffer->_Symbolic_link_reparse_buffer._Print_name_length;
    }
    else
    {
      offset = _Buffer->_Mount_point_reparse_buffer._Print_name_offset;
      length = _Buffer->_Mount_point_reparse_buffer._Print_name_length;
    }
    (void)use_print_name;

    *_Offset = reinterpret_cast<wchar_t*>(reinterpret_cast<unsigned char*>(_Buffer->_Symbolic_link_reparse_buffer._Path_buffer) + offset);
    *_Length = length;
    return __std_win_error::_Success;
  }

  __std_fs_create_directory_result __stdcall __std_fs_create_directory(const wchar_t* _New_directory) noexcept
  {
    __std_fs_create_directory_result r{false, __std_win_error::_Success};
    if (::CreateDirectoryW(_New_directory, nullptr))
    {
      r._Created = true;
      return r;
    }
    r._Error = last_error();
    return r;
  }

  __std_fs_remove_result __stdcall __std_fs_remove(const wchar_t* _Target) noexcept
  {
    __std_fs_remove_result r{false, __std_win_error::_Success};
    DWORD const attrs = ::GetFileAttributesW(_Target);
    if (attrs == INVALID_FILE_ATTRIBUTES)
    {
      r._Error = last_error();
      return r;
    }
    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0)
    {
      if (::RemoveDirectoryW(_Target))
      {
        r._Removed = true;
        return r;
      }
    }
    else
    {
      if (::DeleteFileW(_Target))
      {
        r._Removed = true;
        return r;
      }
    }
    r._Error = last_error();
    return r;
  }

  __std_win_error __stdcall __std_fs_rename(const wchar_t* _Source, const wchar_t* _Target) noexcept
  {
    return ::MoveFileExW(_Source, _Target, MOVEFILE_REPLACE_EXISTING) ? __std_win_error::_Success : last_error();
  }

  __std_win_error __stdcall __std_fs_resize_file(const wchar_t* _Target, uintmax_t _New_size) noexcept
  {
    HANDLE const h = ::CreateFileW(_Target, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
    {
      return last_error();
    }
    LARGE_INTEGER li{};
    li.QuadPart = static_cast<long long>(_New_size);
    BOOL ok = ::SetFilePointerEx(h, li, nullptr, FILE_BEGIN);
    if (ok)
    {
      ok = ::SetEndOfFile(h);
    }
    ::CloseHandle(h);
    return ok ? __std_win_error::_Success : last_error();
  }

  __std_win_error __stdcall __std_fs_space(const wchar_t* _Target, uintmax_t* _Available, uintmax_t* _Total_bytes,
                                          uintmax_t* _Free_bytes) noexcept
  {
    ULARGE_INTEGER avail{}, total{}, freeb{};
    if (!::GetDiskFreeSpaceExW(_Target, &avail, &total, &freeb))
    {
      return last_error();
    }
    if (_Available)
    {
      *_Available = avail.QuadPart;
    }
    if (_Total_bytes)
    {
      *_Total_bytes = total.QuadPart;
    }
    if (_Free_bytes)
    {
      *_Free_bytes = freeb.QuadPart;
    }
    return __std_win_error::_Success;
  }

  // ---- std::error_code 用到的字符串/消息 ----
  size_t __stdcall __std_get_string_size_without_trailing_whitespace(const char* _Str, size_t _Size) noexcept
  {
    while (_Size > 0)
    {
      char const c = _Str[_Size - 1];
      if (c != ' ' && c != '\t' && c != '\r' && c != '\n' && c != '\v' && c != '\f')
      {
        break;
      }
      --_Size;
    }
    return _Size;
  }

  size_t __stdcall __std_system_error_allocate_message(unsigned long _Message_id, char** _Ptr_str) noexcept
  {
    LPSTR buffer = nullptr;
    DWORD const len = ::FormatMessageA(
      FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
      _Message_id, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), reinterpret_cast<LPSTR>(&buffer), 0, nullptr);
    if (len == 0)
    {
      *_Ptr_str = nullptr;
      return 0;
    }
    size_t const size = __std_get_string_size_without_trailing_whitespace(buffer, len);
    *_Ptr_str = buffer;
    return size;
  }

  void __stdcall __std_system_error_deallocate_message(char* _Str) noexcept
  {
    if (_Str)
    {
      ::LocalFree(_Str);
    }
  }
} // extern "C"




// ---------------------------------------------------------------------------
// Vista+ 才有、VC6 的 kernel32.lib 里没有的两个 API：
// 导出成「导入指针」（__imp_xxx）形式，由汇编跳板在首次调用时解析真实地址。
// 这样无论是我们自己的 shim 还是现代头文件里的 dllimport 调用点，都能直接链上。
// ---------------------------------------------------------------------------
extern "C" void* __cdecl qv_resolve_get_final_path_name_by_handle(void) noexcept
{
  static void* fn = nullptr;
  if (fn == nullptr)
  {
    HMODULE const k32 = ::GetModuleHandleW(L"kernel32.dll");
    fn = reinterpret_cast<void*>(::GetProcAddress(k32, "GetFinalPathNameByHandleW"));
  }
  return fn;
}

extern "C" void* __cdecl qv_resolve_get_file_information_by_handle_ex(void) noexcept
{
  static void* fn = nullptr;
  if (fn == nullptr)
  {
    HMODULE const k32 = ::GetModuleHandleW(L"kernel32.dll");
    fn = reinterpret_cast<void*>(::GetProcAddress(k32, "GetFileInformationByHandleEx"));
  }
  return fn;
}

extern "C" void* __cdecl qv_resolve_compare_string_ordinal(void) noexcept
{
  static void* fn = nullptr;
  if (fn == nullptr)
  {
    fn = reinterpret_cast<void*>(::GetProcAddress(::GetModuleHandleW(L"kernel32.dll"), "CompareStringOrdinal"));
  }
  return fn;
}

extern "C" void* __cdecl qv_resolve_lcmap_string_ex(void) noexcept
{
  static void* fn = nullptr;
  if (fn == nullptr)
  {
    fn = reinterpret_cast<void*>(::GetProcAddress(::GetModuleHandleW(L"kernel32.dll"), "LCMapStringEx"));
  }
  return fn;
}

extern "C" void* __cdecl qv_resolve_create_symbolic_link(void) noexcept
{
  static void* fn = nullptr;
  if (fn == nullptr)
  {
    HMODULE const k32 = ::GetModuleHandleW(L"kernel32.dll");
    fn = reinterpret_cast<void*>(::GetProcAddress(k32, "CreateSymbolicLinkW"));
  }
  return fn;
}
