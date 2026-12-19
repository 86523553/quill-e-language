; qv_compat_asm.asm —— 「编译器生成、C++ 源码里写不出名字」的符号
;
; ??_M  = eh vector destructor iterator（数组析构迭代器）
; ??__C = eh vector copy constructor iterator（数组拷贝构造迭代器）
;       这两个名字由编译器按签名修饰生成，C++ 源码里无法直接定义，只能写汇编。
;
; 另外 VC6 的 kernel32.lib 缺几个 Vista+ API（GetFinalPathNameByHandleW /
; GetFileInformationByHandleEx / CompareStringOrdinal / LCMapStringEx /
; CreateSymbolicLinkW）。这里把它们导出成「导入指针」(__imp_xxx) + 惰性跳板：
; 首次调用时解析真实地址并回写指针，之后直连。这样 STL 头文件里内联出来的
; dllimport 调用点也能在 VC6 的 CRT 下链上。
;
; 注意：所有 dd 必须放在 .data 段里（放到 .code 里会变成只读，回写时 AV）。

.386
.model flat

extern _qv_eh_vec_dtor@16:PROC
extern _qv_eh_vec_copy_ctor@24:PROC
extern _qv_resolve_get_final_path_name_by_handle:PROC
extern _qv_resolve_get_file_information_by_handle_ex:PROC
extern _qv_resolve_compare_string_ordinal:PROC
extern _qv_resolve_lcmap_string_ex:PROC
extern _qv_resolve_create_symbolic_link:PROC

.data
ALIGN 4
public __imp__GetFinalPathNameByHandleW@16
__imp__GetFinalPathNameByHandleW@16 dd offset _qv_thunk_gfpnbh

public __imp__GetFileInformationByHandleEx@16
__imp__GetFileInformationByHandleEx@16 dd offset _qv_thunk_gfibhx

public __imp__CompareStringOrdinal@20
__imp__CompareStringOrdinal@20 dd offset _qv_thunk_cso

public __imp__LCMapStringEx@36
__imp__LCMapStringEx@36 dd offset _qv_thunk_lcms

public ?_Raise_handler@std@@3P6AXABVexception@stdext@@@ZA
?_Raise_handler@std@@3P6AXABVexception@stdext@@@ZA dd 0

public __imp__CreateSymbolicLinkW@12
__imp__CreateSymbolicLinkW@12 dd offset _qv_thunk_cslw

.code

; 注意：这里**不再**定义 ??_M（eh vector destructor iterator）和
; ??__C（eh vector copy constructor iterator）。
; 本库以 /D_HAS_EXCEPTIONS=0 编译，obj 里没有异常表，也就从不引用这两个辅助函数；
; 但现代 CRT 的 libcmt.lib(ehvecdtr.obj / ehveccpy.obj) 一定会定义它们，
; 我们再定义一份就会 LNK2005（实测 VS2022/VS2026 链接器直接报错）。
; VC6 侧没有引用，同样不需要它们。

; ---------------------------------------------------------------------------
; 惰性跳板：call 解析器（stdcall/cdecl 无参，不影响栈上原有参数）
; ---------------------------------------------------------------------------
_qv_thunk_gfpnbh proc
    call _qv_resolve_get_final_path_name_by_handle
    mov  dword ptr [__imp__GetFinalPathNameByHandleW@16], eax
    jmp  eax
_qv_thunk_gfpnbh endp

_qv_thunk_gfibhx proc
    call _qv_resolve_get_file_information_by_handle_ex
    mov  dword ptr [__imp__GetFileInformationByHandleEx@16], eax
    jmp  eax
_qv_thunk_gfibhx endp

_qv_thunk_cso proc
    call _qv_resolve_compare_string_ordinal
    mov  dword ptr [__imp__CompareStringOrdinal@20], eax
    jmp  eax
_qv_thunk_cso endp

_qv_thunk_lcms proc
    call _qv_resolve_lcmap_string_ex
    mov  dword ptr [__imp__LCMapStringEx@36], eax
    jmp  eax
_qv_thunk_lcms endp

_qv_thunk_cslw proc
    call _qv_resolve_create_symbolic_link
    mov  dword ptr [__imp__CreateSymbolicLinkW@12], eax
    jmp  eax
_qv_thunk_cslw endp

; ---------------------------------------------------------------------------
; 64 位除/取余（商 edx:eax，余数 ebx:ecx）与 double→__int64（x87 栈顶 -> edx:eax）
; 参数/返回约定按 MSVC x86 编译器辅助函数的 ABI 写。
; ---------------------------------------------------------------------------
extern _qv_divmod64_s:PROC
extern _qv_divmod64_u:PROC

__alldvrm proc
    push ebp
    mov  ebp, esp
    push esi
    push edi
    sub  esp, 16
    lea  eax, [ebp-16]
    push eax
    lea  eax, [ebp-24]
    push eax
    push dword ptr [ebp+20]
    push dword ptr [ebp+16]
    push dword ptr [ebp+12]
    push dword ptr [ebp+8]
    call _qv_divmod64_s
    add  esp, 24
    mov  eax, dword ptr [ebp-24]
    mov  edx, dword ptr [ebp-20]
    mov  ecx, dword ptr [ebp-16]
    mov  ebx, dword ptr [ebp-12]
    lea  esp, [ebp-8]
    pop  edi
    pop  esi
    pop  ebp
    ret  16
__alldvrm endp

__aulldvrm proc
    push ebp
    mov  ebp, esp
    push esi
    push edi
    sub  esp, 16
    lea  eax, [ebp-16]
    push eax
    lea  eax, [ebp-24]
    push eax
    push dword ptr [ebp+20]
    push dword ptr [ebp+16]
    push dword ptr [ebp+12]
    push dword ptr [ebp+8]
    call _qv_divmod64_u
    add  esp, 24
    mov  eax, dword ptr [ebp-24]
    mov  edx, dword ptr [ebp-20]
    mov  ecx, dword ptr [ebp-16]
    mov  ebx, dword ptr [ebp-12]
    lea  esp, [ebp-8]
    pop  edi
    pop  esi
    pop  ebp
    ret  16
__aulldvrm endp


end


