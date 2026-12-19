<#
    build.ps1 —— 构建 Quill 易语言支持库（真实功能版）

    用法：
        pwsh -File build.ps1              仅构建 quill.fne（DLL 版支持库）
        pwsh -File build.ps1 -Static      同时构建 quill_static.lib
        pwsh -File build.ps1 -Clean       清理输出

    关键点：
        * 全部目标文件用 /Zl 编译（不写 /DEFAULTLIB），CRT 交给现场链接器；
        * VC6 缺的那批 CRT/标准库符号由 compat\ 下的兼容层补齐，
          所以同一份 quill_static.lib 能被 VC98 / VC2017 / VC2019 / VC2022 / VC2026 链接；
        * 不产生任何额外 DLL 依赖（只 import KERNEL32/USER32）；
        * 只在 support\build 与 dist\ 里出文件，安装动作由用户确认后单独做。
#>
param(
    [switch]$Static,
    [switch]$Clean
)

$ErrorActionPreference = 'Stop'
$here  = $PSScriptRoot
$root  = Split-Path $here -Parent
$build = Join-Path $here 'build'
$dist  = Join-Path $root 'dist'

New-Item -ItemType Directory -Force $build, $dist | Out-Null

if ($Clean) {
    Remove-Item (Join-Path $build '*') -Force -Recurse -ErrorAction SilentlyContinue
    Write-Host '已清理 build 目录'
    return
}

. 'J:\msvc\msvc-env.ps1' -Target x86 -StaticCrt *> $null
$env:CL = '/nologo'

$flags = @(
    '/c', '/std:c++17', '/O2', '/MT', '/Zl', '/Gy', '/GS-', '/GR-', '/arch:IA32', '/Zc:threadSafeInit-',
    '/DNOMINMAX', '/DWIN32_LEAN_AND_MEAN', '/D_CRT_SECURE_NO_WARNINGS',
    '/D_HAS_EXCEPTIONS=0', '/DQUILL_NO_EXCEPTIONS', '/DQUILL_VC6_COMPAT', '/D_USE_STD_VECTOR_ALGORITHMS=0',
    '/source-charset:utf-8', '/execution-charset:.936',
    "/I$root\src\include", "/I$here\include", "/I$here\compat"
)

$compatObjs = @(
    'qv_compat_fs.obj', 'qv_compat_thread.obj', 'qv_compat_crt.obj', 'qv_compat_std.obj',
    'qv_compat_locale.obj', 'qv_hooks.obj', 'qv_compat_asm.obj', 'qv_ftol_sse.obj'
)

Push-Location $here
try {
    Write-Host '== 1/4 编译 CRT 兼容层 =='
    $compatSrc = @{
        'qv_compat_fs.obj'     = 'compat\qv_compat_fs.cpp'
        'qv_compat_thread.obj' = 'compat\qv_compat_thread.cpp'
        'qv_compat_crt.obj'    = 'compat\qv_compat_crt.cpp'
        'qv_compat_std.obj'    = 'compat\qv_compat_std.cpp'
        'qv_compat_locale.obj' = 'compat\qv_compat_locale.cpp'
        'qv_hooks.obj'         = 'compat\qv_hooks.cpp'
    }
    foreach ($obj in $compatSrc.Keys) {
        & cl @flags "/Fo:$build\$obj" $compatSrc[$obj] | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "编译失败：$($compatSrc[$obj])" }
    }
    & ml /nologo /c /coff /Fo"$build\qv_compat_asm.obj" compat\qv_compat_asm.asm | Out-Null
    if ($LASTEXITCODE -ne 0) { throw '汇编失败：qv_compat_asm.asm' }
    & ml /nologo /c /coff /Fo"$build\qv_ftol_sse.obj" compat\qv_ftol_sse.asm | Out-Null
    if ($LASTEXITCODE -ne 0) { throw '汇编失败：qv_ftol_sse.asm' }

    Write-Host '== 2/4 编译支持库（DLL 版） =='
    & cl @flags "/Fo:$build\quill_lib.obj" "/Fd:$build\quill_lib.pdb" 'src\quill_lib.cpp' | Out-Null
    if ($LASTEXITCODE -ne 0) { throw '编译失败：src\quill_lib.cpp' }

    Write-Host '== 3/4 链接 quill.fne =='
    $compatObjPaths = $compatObjs | ForEach-Object { "$build\$_" }
    & link /nologo /DLL /INCREMENTAL:NO /DEF:"$here\quill.def" /OUT:"$build\quill.dll" `
        "$build\quill_lib.obj" @compatObjPaths `
        libcmt.lib libcpmt.lib oldnames.lib kernel32.lib user32.lib advapi32.lib | Out-Null
    if ($LASTEXITCODE -ne 0) { throw '链接失败：quill.dll' }

    $dstFne = Join-Path $dist 'quill.fne'
    $ok = $false
    for ($i = 0; $i -lt 5; $i++) {
        try { Copy-Item "$build\quill.dll" $dstFne -Force -ErrorAction Stop; $ok = $true; break }
        catch { Start-Sleep -Seconds 2 }
    }
    if ($ok) { Write-Host "已生成：$dstFne" }
    else { Write-Host "警告：$dstFne 被占用（易语言可能正打开它），新文件留在 $build\quill.dll" }

    if ($Static) {
        Write-Host '== 4/4 编译静态库 quill_static.lib =='
        & cl @flags /D__E_STATIC_LIB "/Fo:$build\quill_static.obj" "/Fd:$build\quill_static.pdb" 'src\quill_lib.cpp' | Out-Null
        if ($LASTEXITCODE -ne 0) { throw '编译失败：quill_static.obj' }

        # 抹掉 .obj 里的 .drectve（/FAILIFMISMATCH、/alternatename 等），
        # 否则 VC98 的 LINK 6.0 会对每条都报 LNK4044，几百条警告会让易语言
        # 判定"支持库有问题"并中止静态编译。
        & pwsh -NoProfile -File 'strip-drectve.ps1' "$build\quill_static.obj" @compatObjPaths | Out-Null

        Remove-Item "$build\quill_static.lib" -Force -ErrorAction SilentlyContinue
        & lib /nologo /OUT:"$build\quill_static.lib" "$build\quill_static.obj" @compatObjPaths | Out-Null
        if ($LASTEXITCODE -ne 0) { throw '打包失败：quill_static.lib' }

        Copy-Item "$build\quill_static.lib" (Join-Path $dist 'quill_static.lib') -Force
        Write-Host "已生成：$dist\quill_static.lib"
    }
}
finally {
    Pop-Location
}

Write-Host '完成。'


