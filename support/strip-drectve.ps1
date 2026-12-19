# strip-drectve.ps1 —— 把 COFF 目标文件里 .drectve 段的内容全部抹成空格。
#
# 为什么需要：
#   现代 MSVC 编译出来的 .obj 会在 .drectve 里塞一堆链接器指令
#   （/FAILIFMISMATCH:_ITERATOR_DEBUG_LEVEL=0、/FAILIFMISMATCH:RuntimeLibrary=...、
#    /alternatename:... 等）。VC98 的 LINK 6.0 不认识它们，每条都会打一条
#   warning LNK4044；几百条警告会让易语言弹出
#   “可能某个(些)支持库有问题……是否中止链接？”并判定静态编译失败。
#   我们的静态库编译时用了 /Zl，本来就不需要 .drectve 里的任何指令，
#   因此直接把该段内容抹平（保持长度不变，LINK 读到空格会忽略）。
#
# 用法：pwsh -File strip-drectve.ps1 <obj1> [obj2 ...]

param([Parameter(ValueFromRemainingArguments = $true)][string[]]$Objs)

$ErrorActionPreference = 'Stop'

foreach ($obj in $Objs) {
    $path = (Resolve-Path -LiteralPath $obj).Path
    $bytes = [IO.File]::ReadAllBytes($path)
    if ($bytes.Length -lt 0x40 -or $bytes[0] -ne 0x4C -or $bytes[1] -ne 0x01) {
        throw "不是有效的 COFF 目标文件：$path"
    }

    # COFF 目标文件头（20 字节）：Machine(2) NumberOfSections(2) TimeDateStamp(4)
    # PointerToSymbolTable(4) NumberOfSymbols(4) SizeOfOptionalHeader(2) Characteristics(2)
    $numSec = [BitConverter]::ToUInt16($bytes, 2)
    $optSize = [BitConverter]::ToUInt16($bytes, 16)
    $secOff = 20 + $optSize

    $patched = $false
    for ($i = 0; $i -lt $numSec; $i++) {
        $h = $secOff + $i * 40
        if ($h + 40 -gt $bytes.Length) { break }
        $name = [Text.Encoding]::ASCII.GetString($bytes, $h, 8).TrimEnd([char]0)
        if ($name -ne '.drectve') { continue }

        $size = [BitConverter]::ToInt32($bytes, $h + 16)
        $ptr = [BitConverter]::ToInt32($bytes, $h + 20)
        if ($size -le 0 -or $ptr -le 0 -or ($ptr + $size) -gt $bytes.Length) { continue }

        for ($b = $ptr; $b -lt $ptr + $size; $b++) { $bytes[$b] = 0x20 }
        $bytes[$ptr + $size - 1] = 0x00
        $patched = $true
        Write-Host ("  .drectve 已抹平：{0} ({1} 字节)" -f [IO.Path]::GetFileName($path), $size)
    }

    if ($patched) { [IO.File]::WriteAllBytes($path, $bytes) }
}
