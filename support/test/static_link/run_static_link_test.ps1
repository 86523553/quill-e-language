# run_static_link_test.ps1 —— 用 6 个易语言链接器各链一次 dist\quill_static.lib，并真实运行
#
# 与之前的 build_compat.ps1 -LinkTest 的区别：
#   旧脚本只链 quill_core.obj（只证明"能链"）；
#   本脚本链最终交付的 dist\quill_static.lib + fne_main.obj，真正调用 20 条命令，
#   检查日志落盘、中文、级别过滤。
#
# 用法： pwsh -File run_static_link_test.ps1

param(
    [switch]$KeepObj
)

$ErrorActionPreference = 'Stop'
$here  = $PSScriptRoot
$root  = Split-Path (Split-Path (Split-Path $here -Parent) -Parent) -Parent   # ...\Quill
$dist  = Join-Path $root 'dist'
$lib   = Join-Path $dist 'quill_static.lib'
$out   = Join-Path $here 'build'
$run   = Join-Path $out 'run'

if (-not (Test-Path $lib)) { throw "找不到 $lib，请先运行 support\build.ps1 -Static" }
New-Item -ItemType Directory -Force $out, $run | Out-Null

. 'J:\msvc\msvc-env.ps1' -Target x86 -StaticCrt *> $null
$env:CL = '/nologo'

$flags = @(
    '/c', '/std:c++17', '/O2', '/MT', '/Zl', '/Gy', '/GS-', '/arch:IA32', '/Zc:threadSafeInit-',
    
    '/DNOMINMAX', '/DWIN32_LEAN_AND_MEAN', '/D_CRT_SECURE_NO_WARNINGS',
    '/source-charset:utf-8', '/execution-charset:.936',
    '/D_HAS_EXCEPTIONS=0', '/D_USE_STD_VECTOR_ALGORITHMS=0', '/I' + (Join-Path $root 'support\include')
)

Write-Host '== 编译测试 main =='
& cl @flags "/Fo:$out\fne_main.obj" (Join-Path $here 'fne_main.cpp') | Out-Null
if ($LASTEXITCODE -ne 0) { throw '编译失败：fne_main.cpp' }

$linkers = [ordered]@{
    'VC98'    = 'J:\e\linker\VC98linker'
    'VC2017'  = 'J:\e\linker\VC2017linker'
    'VC2019'  = 'J:\e\linker\VC2019linker'
    'VC2022'  = 'J:\e\linker\VC2022linker 5.12 8034'
    'VC2022b' = 'J:\e\linker\Visual Studio 2022 14.36.35721'
    'VC2026'  = 'J:\e\linker\Visual Studio 2026 14.50.35721'
}

$pass = 0
$fail = 0
$rows = @()

foreach ($name in $linkers.Keys) {
    $base = $linkers[$name]
    $linkExe = $null
    foreach ($cand in @((Join-Path $base 'Bin\link.exe'), (Join-Path $base 'bin\link.exe'))) {
        if (Test-Path $cand) { $linkExe = Get-Item $cand; break }
    }
    if ($null -eq $linkExe) {
        $linkExe = Get-ChildItem $base -Recurse -Filter link.exe -ErrorAction SilentlyContinue |
            Select-Object -First 1
    }
    if ($null -eq $linkExe) { Write-Host "$name 找不到 link.exe，跳过" -ForegroundColor Yellow; continue }

    $libPath = $null
    foreach ($cand in @((Join-Path $base 'Lib'), (Join-Path $base 'lib'))) {
        if (Test-Path $cand) { $libPath = (Get-Item $cand).FullName; break }
    }
    if ($null -eq $libPath) { $libPath = Split-Path $linkExe.FullName -Parent }

    $exe = Join-Path $run "fne_$name.exe"
    Remove-Item $exe -Force -ErrorAction SilentlyContinue
    $log = Join-Path $run "fne_$name.link.log"

    & $linkExe.FullName /nologo /LIBPATH:$libPath /OUT:$exe /SUBSYSTEM:CONSOLE `
        "$out\fne_main.obj" $lib `
        libcmt.lib libcpmt.lib oldnames.lib kernel32.lib user32.lib advapi32.lib 2>&1 |
        Out-File -Encoding utf8 $log

    if (-not (Test-Path $exe)) {
        $first = ((Get-Content $log | Select-String 'LNK\d+' | Select-Object -First 3) -join ' | ')
        Write-Host ("{0,-8} 链接失败  {1}" -f $name, $first) -ForegroundColor Red
        ++$fail
        $rows += [pscustomobject]@{ 链接器 = $name; 链接 = '失败'; 运行 = '-'; 说明 = $first }
        continue
    }

    $dep = (& dumpbin /nologo /dependents $exe | Select-String '\.dll' | ForEach-Object { $_.Line.Trim() }) -join ','

    $work = Join-Path $run $name
    New-Item -ItemType Directory -Force $work | Out-Null
    $p = Start-Process -FilePath $exe -WorkingDirectory $work -PassThru -Wait `
         -RedirectStandardOutput (Join-Path $work 'out.txt') -RedirectStandardError (Join-Path $work 'err.txt')
    $code = $p.ExitCode
    $txt = ''
    foreach ($f in @('err.txt', 'out.txt')) {
        $p2 = Join-Path $work $f
        if (Test-Path $p2) { $txt += [IO.File]::ReadAllText($p2, [Text.Encoding]::GetEncoding(936)) }
    }
    $nOk = ([regex]::Matches($txt, '\[ OK \]')).Count
    $nNg = ([regex]::Matches($txt, '\[FAIL\]')).Count

    if ($code -eq 0) { ++$pass } else { ++$fail }
    $colour = if ($code -eq 0) { 'Green' } else { 'Red' }
    Write-Host ("{0,-8} 链接成功  退出码={1}  OK={2} FAIL={3}  依赖={4}" -f $name, $code, $nOk, $nNg, $dep) -ForegroundColor $colour
    $rows += [pscustomobject]@{ 链接器 = $name; 链接 = '成功'; 运行 = $code; 说明 = "OK=$nOk FAIL=$nNg 依赖=$dep" }
}

Write-Host ''
$rows | Format-Table -AutoSize | Out-String -Width 200 | Write-Host
Write-Host ("通过 {0} 个，失败 {1} 个" -f $pass, $fail)

if (-not $KeepObj) { }




