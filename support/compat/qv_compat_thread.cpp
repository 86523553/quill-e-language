// qv_compat_thread.cpp —— _Thrd_* / _Mtx_* / _Cnd_* / 高精度时钟
//
// 这些是 MSVC STL（<thread>/<mutex>/<condition_variable>/<chrono>）在底层调用的
// 运行时函数，正常由 VS2015+ 的 CRT/STL 库提供；VC6 的 CRT 没有，这里用 Win32
// 自己实现一份。结构体布局直接来自 MSVC 的 __msvc_threads_core.hpp，所以和
// STL 头文件里内联出来的代码完全对得上。
//
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "qv_compat_weak.h"
#include <stdlib.h>

#include <yvals_core.h>
#include <xthreads.h>
#include <xtimec.h>

namespace
{
// VC6 的 kernel32.lib 里没有 Vista+ 的 SRWLOCK / 条件变量导入（XP 上这些 API 也不存在），
// 所以不直接按名字调用，改为运行时从 kernel32.dll 取地址。Win7 及以上都齐备。
typedef VOID (WINAPI* QvPFN_InitSRW)(SRWLOCK*);
typedef VOID (WINAPI* QvPFN_AcqSRW)(SRWLOCK*);
typedef BOOLEAN (WINAPI* QvPFN_TryAcqSRW)(SRWLOCK*);
typedef VOID (WINAPI* QvPFN_RelSRW)(SRWLOCK*);
typedef VOID (WINAPI* QvPFN_InitCV)(CONDITION_VARIABLE*);
typedef BOOL (WINAPI* QvPFN_SleepCVSRW)(CONDITION_VARIABLE*, SRWLOCK*, DWORD, ULONG);
typedef BOOL (WINAPI* QvPFN_SleepCVCS)(CONDITION_VARIABLE*, CRITICAL_SECTION*, DWORD);
typedef VOID (WINAPI* QvPFN_WakeCV)(CONDITION_VARIABLE*);
typedef VOID (WINAPI* QvPFN_WakeAllCV)(CONDITION_VARIABLE*);

struct QvThreadApi
{
  QvPFN_InitSRW     InitSRW;
  QvPFN_AcqSRW      AcqSRW;
  QvPFN_TryAcqSRW   TryAcqSRW;
  QvPFN_RelSRW      RelSRW;
  QvPFN_InitCV      InitCV;
  QvPFN_SleepCVSRW  SleepCVSRW;
  QvPFN_SleepCVCS   SleepCVCS;
  QvPFN_WakeCV      WakeCV;
  QvPFN_WakeAllCV   WakeAllCV;
};

QvThreadApi g_tapi = {};

void load_thread_api() noexcept
{
  HMODULE const k32 = ::GetModuleHandleW(L"kernel32.dll");
  if (k32 == nullptr)
  {
    return;
  }
  g_tapi.InitSRW    = reinterpret_cast<QvPFN_InitSRW>(::GetProcAddress(k32, "InitializeSRWLock"));
  g_tapi.AcqSRW     = reinterpret_cast<QvPFN_AcqSRW>(::GetProcAddress(k32, "AcquireSRWLockExclusive"));
  g_tapi.TryAcqSRW  = reinterpret_cast<QvPFN_TryAcqSRW>(::GetProcAddress(k32, "TryAcquireSRWLockExclusive"));
  g_tapi.RelSRW     = reinterpret_cast<QvPFN_RelSRW>(::GetProcAddress(k32, "ReleaseSRWLockExclusive"));
  g_tapi.InitCV     = reinterpret_cast<QvPFN_InitCV>(::GetProcAddress(k32, "InitializeConditionVariable"));
  g_tapi.SleepCVSRW = reinterpret_cast<QvPFN_SleepCVSRW>(::GetProcAddress(k32, "SleepConditionVariableSRW"));
  g_tapi.SleepCVCS  = reinterpret_cast<QvPFN_SleepCVCS>(::GetProcAddress(k32, "SleepConditionVariableCS"));
  g_tapi.WakeCV     = reinterpret_cast<QvPFN_WakeCV>(::GetProcAddress(k32, "WakeConditionVariable"));
  g_tapi.WakeAllCV  = reinterpret_cast<QvPFN_WakeAllCV>(::GetProcAddress(k32, "WakeAllConditionVariable"));
}

inline QvThreadApi& tapi() noexcept
{
  if (g_tapi.InitSRW == nullptr)
  {
    load_thread_api();
  }
  return g_tapi;
}

inline HANDLE process_heap() noexcept
{
  static HANDLE const heap = ::GetProcessHeap();
  return heap;
}

void* qv_alloc(SIZE_T size) noexcept
{
  return ::HeapAlloc(process_heap(), HEAP_ZERO_MEMORY, size);
}

// 惰性创建 SRWLOCK（std::mutex 的构造函数是 constexpr 的，真正初始化推迟到第一次 lock）
SRWLOCK* ensure_srwlock(void*& slot) noexcept
{
  SRWLOCK* p = static_cast<SRWLOCK*>(slot);
  if (p != nullptr)
  {
    return p;
  }
  void* const fresh = qv_alloc(sizeof(SRWLOCK));
  if (fresh == nullptr)
  {
    return nullptr;
  }
  tapi().InitSRW(static_cast<SRWLOCK*>(fresh));
  void* const prev = ::InterlockedCompareExchangePointer(&slot, fresh, nullptr);
  if (prev != nullptr)
  {
    ::HeapFree(process_heap(), 0, fresh);
    return static_cast<SRWLOCK*>(prev);
  }
  return static_cast<SRWLOCK*>(fresh);
}

// 递归互斥用 CRITICAL_SECTION，指针同样塞在 _M_srw_lock 槽里
CRITICAL_SECTION* ensure_cs(void*& slot) noexcept
{
  CRITICAL_SECTION* p = static_cast<CRITICAL_SECTION*>(slot);
  if (p != nullptr)
  {
    return p;
  }
  void* const fresh = qv_alloc(sizeof(CRITICAL_SECTION));
  if (fresh == nullptr)
  {
    return nullptr;
  }
  ::InitializeCriticalSection(static_cast<CRITICAL_SECTION*>(fresh));
  void* const prev = ::InterlockedCompareExchangePointer(&slot, fresh, nullptr);
  if (prev != nullptr)
  {
    ::DeleteCriticalSection(static_cast<CRITICAL_SECTION*>(fresh));
    ::HeapFree(process_heap(), 0, fresh);
    return static_cast<CRITICAL_SECTION*>(prev);
  }
  return static_cast<CRITICAL_SECTION*>(fresh);
}

CONDITION_VARIABLE* ensure_cv(void*& slot) noexcept
{
  CONDITION_VARIABLE* p = static_cast<CONDITION_VARIABLE*>(slot);
  if (p != nullptr)
  {
    return p;
  }
  void* const fresh = qv_alloc(sizeof(CONDITION_VARIABLE));
  if (fresh == nullptr)
  {
    return nullptr;
  }
  tapi().InitCV(static_cast<CONDITION_VARIABLE*>(fresh));
  void* const prev = ::InterlockedCompareExchangePointer(&slot, fresh, nullptr);
  if (prev != nullptr)
  {
    ::HeapFree(process_heap(), 0, fresh);
    return static_cast<CONDITION_VARIABLE*>(prev);
  }
  return static_cast<CONDITION_VARIABLE*>(fresh);
}

inline bool is_recursive(_Mtx_t m) noexcept
{
  return (m->_Type & _Mtx_recursive) != 0;
}
} // namespace

extern "C"
{
  // ------------------------------ 线程 ------------------------------
  _Thrd_result __cdecl _Thrd_join(_Thrd_t thr, int* res) noexcept
  {
    if (thr._Hnd == nullptr)
    {
      return _Thrd_result::_Error;
    }
    ::WaitForSingleObject(static_cast<HANDLE>(thr._Hnd), INFINITE);
    if (res != nullptr)
    {
      DWORD code = 0;
      if (::GetExitCodeThread(static_cast<HANDLE>(thr._Hnd), &code))
      {
        *res = static_cast<int>(code);
      }
    }
    ::CloseHandle(static_cast<HANDLE>(thr._Hnd));
    thr._Hnd = nullptr;
    return _Thrd_result::_Success;
  }

  _Thrd_result __cdecl _Thrd_detach(_Thrd_t thr) noexcept
  {
    if (thr._Hnd == nullptr)
    {
      return _Thrd_result::_Error;
    }
    ::CloseHandle(static_cast<HANDLE>(thr._Hnd));
    thr._Hnd = nullptr;
    return _Thrd_result::_Success;
  }

  void __cdecl _Thrd_yield() noexcept
  {
    ::SwitchToThread();
  }

  unsigned int __cdecl _Thrd_hardware_concurrency() noexcept
  {
    SYSTEM_INFO si{};
    ::GetSystemInfo(&si);
    return si.dwNumberOfProcessors;
  }

  _Thrd_id_t __cdecl _Thrd_id() noexcept
  {
    return static_cast<_Thrd_id_t>(::GetCurrentThreadId());
  }

  void __stdcall _Thrd_sleep_for(unsigned long ms) noexcept
  {
    ::Sleep(ms);
  }

  // ------------------------------ 互斥量 ------------------------------
  _Thrd_result __cdecl _Mtx_lock(_Mtx_t m) noexcept
  {
    if (m == nullptr)
    {
      return _Thrd_result::_Error;
    }
    if (is_recursive(m))
    {
      CRITICAL_SECTION* const cs = ensure_cs(m->_Critical_section._M_srw_lock);
      if (cs == nullptr)
      {
        return _Thrd_result::_Nomem;
      }
      ::EnterCriticalSection(cs);
    }
    else
    {
      SRWLOCK* const lock = ensure_srwlock(m->_Critical_section._M_srw_lock);
      if (lock == nullptr)
      {
        return _Thrd_result::_Nomem;
      }
      tapi().AcqSRW(lock);
    }
    m->_Thread_id = static_cast<long>(::GetCurrentThreadId());
    ++m->_Count;
    return _Thrd_result::_Success;
  }

  _Thrd_result __cdecl _Mtx_trylock(_Mtx_t m) noexcept
  {
    if (m == nullptr)
    {
      return _Thrd_result::_Error;
    }
    bool ok = false;
    if (is_recursive(m))
    {
      CRITICAL_SECTION* const cs = ensure_cs(m->_Critical_section._M_srw_lock);
      if (cs == nullptr)
      {
        return _Thrd_result::_Nomem;
      }
      // CRITICAL_SECTION 没有 TryEnterCriticalSection 的 VC6 头文件声明时也能直接用 Win32
      ok = ::TryEnterCriticalSection(cs) != FALSE;
    }
    else
    {
      SRWLOCK* const lock = ensure_srwlock(m->_Critical_section._M_srw_lock);
      if (lock == nullptr)
      {
        return _Thrd_result::_Nomem;
      }
      ok = tapi().TryAcqSRW(lock) != FALSE;
    }
    if (!ok)
    {
      return _Thrd_result::_Busy;
    }
    m->_Thread_id = static_cast<long>(::GetCurrentThreadId());
    ++m->_Count;
    return _Thrd_result::_Success;
  }

  _Thrd_result __cdecl _Mtx_unlock(_Mtx_t m) noexcept
  {
    if (m == nullptr)
    {
      return _Thrd_result::_Error;
    }
    if (m->_Count > 0)
    {
      --m->_Count;
    }
    if (is_recursive(m))
    {
      ::LeaveCriticalSection(static_cast<CRITICAL_SECTION*>(m->_Critical_section._M_srw_lock));
    }
    else
    {
      tapi().RelSRW(static_cast<SRWLOCK*>(m->_Critical_section._M_srw_lock));
    }
    if (m->_Count == 0)
    {
      m->_Thread_id = 0;
    }
    return _Thrd_result::_Success;
  }

  int __cdecl _Mtx_current_owns(_Mtx_t m) noexcept
  {
    if (m == nullptr || m->_Count <= 0)
    {
      return 0;
    }
    return m->_Thread_id == static_cast<long>(::GetCurrentThreadId()) ? 1 : 0;
  }

  // ------------------------------ 条件变量 ------------------------------
  _Thrd_result __cdecl _Cnd_wait(_Cnd_t cnd, _Mtx_t mtx) noexcept
  {
    if (cnd == nullptr || mtx == nullptr)
    {
      return _Thrd_result::_Error;
    }
    CONDITION_VARIABLE* const cv = ensure_cv(cnd->_Stl_cv._Win_cv);
    if (cv == nullptr)
    {
      return _Thrd_result::_Nomem;
    }
    BOOL ok = FALSE;
    if (is_recursive(mtx))
    {
      CRITICAL_SECTION* const cs = ensure_cs(mtx->_Critical_section._M_srw_lock);
      ok = tapi().SleepCVCS(cv, cs, INFINITE);
    }
    else
    {
      SRWLOCK* const lock = ensure_srwlock(mtx->_Critical_section._M_srw_lock);
      ok = tapi().SleepCVSRW(cv, lock, INFINITE, 0);
    }
    // 等待期间互斥量被释放又自动重新获取，递归计数不变
    return ok ? _Thrd_result::_Success : _Thrd_result::_Error;
  }

  _Thrd_result __stdcall _Cnd_timedwait_for_unchecked(_Cnd_t cnd, _Mtx_t mtx, unsigned int ms) noexcept
  {
    if (cnd == nullptr || mtx == nullptr)
    {
      return _Thrd_result::_Error;
    }
    CONDITION_VARIABLE* const cv = ensure_cv(cnd->_Stl_cv._Win_cv);
    if (cv == nullptr)
    {
      return _Thrd_result::_Nomem;
    }
    BOOL ok = FALSE;
    if (is_recursive(mtx))
    {
      CRITICAL_SECTION* const cs = ensure_cs(mtx->_Critical_section._M_srw_lock);
      ok = tapi().SleepCVCS(cv, cs, ms);
    }
    else
    {
      SRWLOCK* const lock = ensure_srwlock(mtx->_Critical_section._M_srw_lock);
      ok = tapi().SleepCVSRW(cv, lock, ms, 0);
    }
    if (ok)
    {
      return _Thrd_result::_Success;
    }
    return ::GetLastError() == ERROR_TIMEOUT ? _Thrd_result::_Timedout : _Thrd_result::_Error;
  }

  _Thrd_result __cdecl _Cnd_signal(_Cnd_t cnd) noexcept
  {
    if (cnd == nullptr)
    {
      return _Thrd_result::_Error;
    }
    CONDITION_VARIABLE* const cv = ensure_cv(cnd->_Stl_cv._Win_cv);
    if (cv == nullptr)
    {
      return _Thrd_result::_Nomem;
    }
    tapi().WakeCV(cv);
    return _Thrd_result::_Success;
  }

  _Thrd_result __cdecl _Cnd_broadcast(_Cnd_t cnd) noexcept
  {
    if (cnd == nullptr)
    {
      return _Thrd_result::_Error;
    }
    CONDITION_VARIABLE* const cv = ensure_cv(cnd->_Stl_cv._Win_cv);
    if (cv == nullptr)
    {
      return _Thrd_result::_Nomem;
    }
    tapi().WakeAllCV(cv);
    return _Thrd_result::_Success;
  }

  // notify_all_at_thread_exit / promise 用，本支持库不依赖；做成 no-op。
  void __cdecl _Cnd_register_at_thread_exit(_Cnd_t, _Mtx_t, int*) noexcept {}
  void __cdecl _Cnd_unregister_at_thread_exit(_Mtx_t) noexcept {}
  void __cdecl _Cnd_do_broadcast_at_thread_exit() noexcept {}

  // ------------------------------ 时钟 ------------------------------
  long long __cdecl _Query_perf_counter() noexcept
  {
    LARGE_INTEGER li{};
    ::QueryPerformanceCounter(&li);
    return li.QuadPart;
  }

  long long __cdecl _Query_perf_frequency() noexcept
  {
    LARGE_INTEGER li{};
    ::QueryPerformanceFrequency(&li);
    return li.QuadPart;
  }

  long long __cdecl _Xtime_get_ticks() noexcept
  {
    // 自 1970-01-01 起的 100ns 计数（system_clock::now 的基准）
    FILETIME ft{};
    ::GetSystemTimeAsFileTime(&ft);
    long long const ticks = (static_cast<long long>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    return ticks - 116444736000000000LL;
  }
} // extern "C"


