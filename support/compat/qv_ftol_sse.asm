; qv_ftol_sse.asm —— 补齐 __ftol2_sse / __ftol2_pentium4 / __ftol2_sse_excpt 三个 SSE2 版
; double->__int64 转换辅助，目的不是「让它们被调用」，而是「让它们不被需要」：
;
; VC2017/2019/2022 的 libucrt.lib(cfout.obj)（printf 控制台输出）引用 __ftol2_sse，
; 一旦它被拉进来，libcmt.lib(ftol2.obj) 也会被拉进来——而那个成员里同时定义了 __ftol2，
; 就和本库为 VC98 准备的 __ftol2 撞成 LNK2005。
;
; 这三个符号由本成员提供后，ftol2.obj 永远不会被拉出，冲突消失；
; 而 VC6 的 CRT 里根本没有这三个名字，VC98 链接时也不会冲突。
;
; 语义：入参 double 在 XMM0，返回 __int64 于 edx:eax（向零截断）。

.686
.XMM
.MODEL FLAT

.CODE

; 公共实现体：XMM0 -> edx:eax
qv_ftol_sse_common PROC NEAR
    sub     esp, 16
    fnstcw  word ptr [esp+0]
    movzx   eax, word ptr [esp+0]
    or      eax, 0C00h
    mov     word ptr [esp+4], ax
    fldcw   word ptr [esp+4]
    movsd   qword ptr [esp+8], xmm0
    fld     qword ptr [esp+8]
    fistp   qword ptr [esp+8]
    fldcw   word ptr [esp+0]
    mov     edx, dword ptr [esp+12]
    mov     eax, dword ptr [esp+8]
    add     esp, 16
    ret
qv_ftol_sse_common ENDP

PUBLIC __ftol2_sse
__ftol2_sse PROC NEAR
    jmp     qv_ftol_sse_common
__ftol2_sse ENDP

PUBLIC __ftol2_pentium4
__ftol2_pentium4 PROC NEAR
    jmp     qv_ftol_sse_common
__ftol2_pentium4 ENDP

PUBLIC __ftol2_sse_excpt
__ftol2_sse_excpt PROC NEAR
    jmp     qv_ftol_sse_common
__ftol2_sse_excpt ENDP

END

