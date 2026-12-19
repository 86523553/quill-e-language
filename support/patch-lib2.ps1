#  patch-lib2.ps1 —— 修补易语言 SDK 的 lib2.h，让现代 MSVC（VS2017+）能编过
#
#  背景：
#    易语言 5.9 自带的 sdk\cpp\elib\lib2.h 里，一批函数指针 typedef 带了默认参数，例如
#        typedef INT (WINAPI *PFN_ON_NOTIFY_UNIT)(INT nMsg, DWORD dwParam1 = 0, DWORD dwParam2 = 0);
#    C++ 标准不允许函数指针声明带默认实参，现代 cl 直接报：
#        error C2383: “PFN_ON_NOTIFY_UNIT”: 此符号中不允许有默认参数
#    VC6 时代的编译器容忍这种写法，所以老 SDK 一直没改。
#
#  做法：
#    把 typedef (*PFN_xxx)(...) 参数表里的 “= 默认值” 全部删掉。
#    头文件是 GBK 编码，全程按字节（Latin1）读写，中文注释不会被破坏。
#    幂等：已经是干净的头文件再跑一次不会有任何改动。
#
#  用法：
#    pwsh -File patch-lib2.ps1                     # 默认处理 .\include\lib2.h
#    pwsh -File patch-lib2.ps1 -Path D:\lib2.h     # 指定文件
#    pwsh -File patch-lib2.ps1 -Check              # 只检查，不改文件（发现默认参数则退出码 1）

param(
    [string]$Path = (Join-Path $PSScriptRoot 'include\lib2.h'),
    [switch]$Check
)

$ErrorActionPreference = 'Stop'

if (-not (Test-Path -LiteralPath $Path)) {
    Write-Host "找不到文件：$Path"
    Write-Host '请先把 <易语言安装目录>\sdk\cpp\elib\lib2.h 复制到 support\include\lib2.h'
    exit 2
}

# Latin1 = 每个字节映射一个字符，读写下来字节完全不变，适合处理 GBK 文件
$latin1 = [Text.Encoding]::GetEncoding(28591)
$text   = [IO.File]::ReadAllText((Resolve-Path -LiteralPath $Path), $latin1)

# 匹配 typedef INT (WINAPI *PFN_xxx) ( 参数表 )：把 “(WINAPI ” 这类前缀也一起捕获
$pattern = '(?<pre>\([^()]*?)\*\s*(?<name>PFN_\w+)\s*\)\s*\((?<args>[^)]*)\)'
$total   = 0

$patched = [regex]::Replace($text, $pattern, {
    param($m)
    $name = $m.Groups['name'].Value
    $args = $m.Groups['args'].Value
    # 去掉 “= 默认值”（直到下一个逗号为止）
    $clean = [regex]::Replace($args, '\s*=\s*[^,]*', '')
    if ($clean -ne $args) {
        Write-Host ("  修补 {0}：删除默认参数" -f $name)
        $script:total++
        return $m.Groups['pre'].Value + '*' + $name + ')(' + $clean + ')'
    }
    return $m.Value
})

if ($total -eq 0) {
    Write-Host '没有需要修补的地方（lib2.h 已经是可直接编译的版本）。'
    exit 0
}

if ($Check) {
    Write-Host "发现 $total 处带默认参数的函数指针 typedef，需要先修补。"
    exit 1
}

$backup = "$Path.orig"
if (-not (Test-Path -LiteralPath $backup)) {
    Copy-Item -LiteralPath $Path -Destination $backup -Force
    Write-Host "原文件已备份为：$backup"
}

[IO.File]::WriteAllText((Resolve-Path -LiteralPath $Path), $patched, $latin1)
Write-Host "已修补 $total 处，写回：$Path"
