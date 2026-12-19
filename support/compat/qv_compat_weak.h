// qv_compat_weak.h —— 只给「现代 CRT 也有、VC98 的 CRT 没有」的 6 个符号做弱绑定。
//
// VC98 的 LINK 6.0 不支持 /alternatename，所以：
//   * 现代链接器：这 6 个符号由 CRT 提供，我们的实现退到后台（不产生 LNK2005）
//   * VC98：这 6 个符号仍然需要（见 docs\链接器兼容性.md 的说明）
#pragma once

#pragma comment(linker, "/alternatename:_getenv_s=_qv_getenv_s")
#pragma comment(linker, "/alternatename:___acrt_iob_func=_qv_acrt_iob_func")
#pragma comment(linker, "/alternatename:___stdio_common_vfprintf=_qv_stdio_common_vfprintf")
#pragma comment(linker, "/alternatename:___stdio_common_vsprintf=_qv_stdio_common_vsprintf")
#pragma comment(linker, "/alternatename:___stdio_common_vsnprintf_s=_qv_stdio_common_vsnprintf_s")
#pragma comment(linker, "/alternatename:___stdio_common_vsprintf_s=_qv_stdio_common_vsprintf_s")
#pragma comment(linker, "/alternatename:___std_terminate=_qv_std_terminate")

// 最基础的 operator new(size_t) / operator delete(void*)：本库不再给出任何形式的
// 定义（也不做 /alternatename，因为 LINK 会把别名当成第二个定义 → LNK2005），
// 完全交给宿主 CRT 提供（易语言静态编译必带 libc / nafxcw）。
