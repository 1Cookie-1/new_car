<#
.SYNOPSIS
    采集 Debug / Release 构建证据，生成带时间戳的 Markdown 审计报告。

.DESCRIPTION
    本脚本只负责"审计"，不负责"构建"。全部证据来自真实构建产物：
      - CMakeCache.txt / build.ninja / compile_commands.json
      - VGT6.elf / VGT6.map
      - arm-none-eabi-nm / size 的输出
    不执行任何构建命令，不修改任何构建产物，不执行任何 Git 写操作。

.PARAMETER BuildRoot
    构建根目录（含 VGT6\Debug、VGT6\Release、audit）。
    默认从脚本位置推导：仓库根目录的兄弟目录 new_car_build。
    例：仓库为 D:\xxx\new_car，则默认 BuildRoot = D:\xxx\new_car_build。

.EXAMPLE
    .\Invoke-BuildAudit.ps1
    .\Invoke-BuildAudit.ps1 -BuildRoot "D:\NEW_STM\new_car_build"
#>
[CmdletBinding()]
param(
    [string]$BuildRoot = ""
)

$ErrorActionPreference = 'Continue'

# =====================================================================
# 路径推导（尽量用相对关系，不写死机器路径）
# =====================================================================
$RepoRoot   = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$VGT6Dir    = Join-Path $RepoRoot 'VGT6'
if (-not $BuildRoot) {
    $BuildRoot = Join-Path (Split-Path $RepoRoot) 'new_car_build'
}
$DebugDir   = Join-Path $BuildRoot 'VGT6\Debug'
$ReleaseDir = Join-Path $BuildRoot 'VGT6\Release'
$AuditDir   = Join-Path $BuildRoot 'audit'

# =====================================================================
# 工具前缀（与 gcc-arm-none-eabi.cmake 的 TOOLCHAIN_PREFIX 一致）
# =====================================================================
$ToolPrefix = 'arm-none-eabi-'
$GccTool    = $ToolPrefix + 'gcc'
$SizeTool   = $ToolPrefix + 'size'
$NmTool     = $ToolPrefix + 'nm'

# =====================================================================
# 状态收集：failures=阻断项；unknown=证据不足无法确认；warnings=非阻断；notes=信息
# 判定优先级：FAIL > UNKNOWN > WARN > PASS
# =====================================================================
$script:Failures = New-Object System.Collections.Generic.List[string]
$script:Unknown  = New-Object System.Collections.Generic.List[string]
$script:Warnings = New-Object System.Collections.Generic.List[string]
$script:Notes    = New-Object System.Collections.Generic.List[string]

function Add-Fail    { param([string]$m) $script:Failures.Add($m) }
function Add-Unknown { param([string]$m) $script:Unknown.Add($m) }
function Add-Warn    { param([string]$m) $script:Warnings.Add($m) }
function Add-Note    { param([string]$m) $script:Notes.Add($m) }

# 安全执行外部命令，返回 stdout 字符串（空则 ''），异常返回 ''
function Invoke-Tool {
    param([string[]]$ArgList)
    try {
        $out = & $ArgList[0] @($ArgList[1..($ArgList.Count-1)]) 2>$null
        return ($out -join "`n")
    } catch {
        return ''
    }
}
function Get-ToolPath {
    param([string]$Name)
    $c = Get-Command $Name -ErrorAction SilentlyContinue
    if ($c) { return $c.Source } else { return '' }
}

# 将文件路径规范化为仓库相对路径（正斜杠）；不在仓库内的原样返回
function Get-RelPath {
    param([string]$Path)
    if (-not $Path) { return '' }
    $p = $Path.Replace('\', '/')
    $root = $RepoRoot.Replace('\', '/').TrimEnd('/')
    if ($p.StartsWith($root + '/', [System.StringComparison]::OrdinalIgnoreCase)) {
        return $p.Substring($root.Length + 1)
    }
    if ([string]::Equals($p.TrimEnd('/'), $root, [System.StringComparison]::OrdinalIgnoreCase)) {
        return ''
    }
    return $p
}

# 取文件最后写入时间；不存在返回 $null
function Get-FileTime {
    param([string]$Path)
    if (-not $Path) { return $null }
    $p = $Path.Replace('/', '\')
    if (Test-Path -LiteralPath $p -PathType Leaf) {
        return (Get-Item -LiteralPath $p).LastWriteTime
    }
    return $null
}

# 解析 compile_commands 条目的 output 路径：缺失返回 $null；相对路径按 directory 字段（否则回退 FallbackDir）解析
function Resolve-OutputPath {
    param($Entry, [string]$FallbackDir)
    if (-not $Entry) { return $null }
    $out = $Entry.output
    if (-not $out) { return $null }
    if ([System.IO.Path]::IsPathRooted($out)) { return $out }
    $base = $Entry.directory
    if (-not $base) { $base = $FallbackDir }
    return (Join-Path $base $out)
}

# 解析编译参数中的优化级别 / 调试级别（按空白切分为 token 后精确匹配，避免路径或其它参数误报）
# 优化：-O、-O0、-O1、-O2、-O3、-Os、-Og、-Ofast
# 调试：-g、-g0、-g1、-g2、-g3、-ggdb（及 -ggdb0..-ggdb3）
function Get-OptLevels {
    param([string]$Cmd)
    $tokens = @([regex]::Split($Cmd, '\s+') | Where-Object { $_ -ne '' })
    $found = New-Object System.Collections.Generic.List[string]
    foreach ($t in $tokens) {
        if ($t -cmatch '^-O([0-3]|s|g|fast)?$') { $found.Add($t) }
    }
    return @($found | Sort-Object -Unique)
}
function Get-GLevels {
    param([string]$Cmd)
    $tokens = @([regex]::Split($Cmd, '\s+') | Where-Object { $_ -ne '' })
    $found = New-Object System.Collections.Generic.List[string]
    foreach ($t in $tokens) {
        if ($t -cmatch '^-g(gdb)?[0-3]?$') { $found.Add($t) }
    }
    return @($found | Sort-Object -Unique)
}

# 解析 compile_commands.json（缺失或无法解析均返回 $null）
function Get-CompileCommands {
    param([string]$Dir)
    $f = Join-Path $Dir 'compile_commands.json'
    if (-not (Test-Path -LiteralPath $f)) { return $null }
    try { return @(Get-Content -LiteralPath $f -Raw | ConvertFrom-Json) }
    catch { return $null }
}

# 解析 MAP 文件，返回关键信息（可追溯到 MAP 内容）
function Read-MapInfo {
    param([string]$MapPath)
    $m = [ordered]@{
        Regions          = @()
        Sections         = @{}
        MinHeap          = $null
        MinStack         = $null
        DiscardIdx       = -1
        MemCfgIdx        = -1
        LayoutIdx        = -1
        DiscardedAppText = @()
        LoadAppCount     = 0
    }
    if (-not $MapPath -or -not (Test-Path -LiteralPath $MapPath)) { return $m }
    $lines = @(Get-Content -LiteralPath $MapPath)
    for ($i = 0; $i -lt $lines.Count; $i++) {
        $t = $lines[$i].Trim()
        if ($m.DiscardIdx -lt 0 -and $t -eq 'Discarded input sections') { $m.DiscardIdx = $i }
        if ($m.MemCfgIdx  -lt 0 -and $t -eq 'Memory Configuration')      { $m.MemCfgIdx  = $i }
        if ($m.LayoutIdx  -lt 0 -and $t -eq 'Linker script and memory map') { $m.LayoutIdx = $i }
    }

    # 内存区定义（仅 Memory Configuration 表格）
    if ($m.MemCfgIdx -ge 0) {
        $end = if ($m.LayoutIdx -ge 0) { $m.LayoutIdx } else { $lines.Count }
        for ($i = $m.MemCfgIdx + 1; $i -lt $end; $i++) {
            $ln = $lines[$i]
            if ($ln -match '^\s*(RAM|CCMRAM|FLASH)\s+(0x[0-9a-fA-F]+)\s+(0x[0-9a-fA-F]+)') {
                $m.Regions += $ln.Trim()
            }
        }
    }

    # 被 GC 的 .text.Application_*（仅限真正的 Discarded input sections 区域）
    if ($m.DiscardIdx -ge 0) {
        $end = if ($m.MemCfgIdx -ge 0) { $m.MemCfgIdx } else { $lines.Count }
        for ($i = $m.DiscardIdx + 1; $i -lt $end; $i++) {
            $ln = $lines[$i]
            if ($ln -match '^\s*\.text\.(Application_\S*)') {
                $m.DiscardedAppText += ".text.$($Matches[1])"
            }
        }
    }

    # 链接布局区域的区段尺寸 + 堆/栈预留 + application.c.obj 链接输入
    if ($m.LayoutIdx -ge 0) {
        for ($i = $m.LayoutIdx + 1; $i -lt $lines.Count; $i++) {
            $ln = $lines[$i]
            if ($ln -match '^\s*\.(isr_vector|text|rodata|ccmram|data|bss)\s+(0x[0-9a-fA-F]+)\s+(0x[0-9a-fA-F]+)') {
                $name = $Matches[1]
                $size = [Convert]::ToInt64($Matches[3], 16)
                if (-not $m.Sections.ContainsKey($name)) { $m.Sections[$name] = $size }
            }
            if ($ln -match '_Min_Heap_Size\s*=\s*(0x[0-9a-fA-F]+)')  { $m.MinHeap  = [Convert]::ToInt64($Matches[1], 16) }
            if ($ln -match '_Min_Stack_Size\s*=\s*(0x[0-9a-fA-F]+)') { $m.MinStack = [Convert]::ToInt64($Matches[1], 16) }
        }
        for ($i = $m.LayoutIdx + 1; $i -lt $lines.Count; $i++) {
            if ($lines[$i] -match '^LOAD\s+\S*application\.c\.obj') { $m.LoadAppCount++ }
        }
    }

    return $m
}

# 取 MAP 区段尺寸（字节），未取到返回 $null
function Get-SectionSize {
    param($MapInfo, [string]$Name)
    if ($MapInfo -and $MapInfo.Sections -and $MapInfo.Sections.ContainsKey($Name)) {
        return [int64]$MapInfo.Sections[$Name]
    }
    return $null
}

# =====================================================================
# 1. Git 状态
# =====================================================================
$GitHead    = (Invoke-Tool @('git','-C',$RepoRoot,'rev-parse','HEAD')).Trim()
$GitBranch  = (Invoke-Tool @('git','-C',$RepoRoot,'branch','--show-current')).Trim()
$GitStatus  = (Invoke-Tool @('git','-C',$RepoRoot,'status','--porcelain')).Trim()
$GitModified = @($GitStatus -split "`n" | Where-Object { $_ -ne '' }).Count

if (-not $GitHead) { Add-Warn '无法读取 Git HEAD（git 不可用或非仓库）。' }

# =====================================================================
# 2. 工具链环境
# =====================================================================
$WinVer    = ''
try { $WinVer = [System.Environment]::OSVersion.VersionString } catch { $WinVer = $env:OS }
$cmakeRaw  = Invoke-Tool @('cmake','--version')
$CmakeVer  = ($cmakeRaw -split "`r?`n")[0].Trim()
$ninjaRaw  = Invoke-Tool @('ninja','--version')
$NinjaVer  = ($ninjaRaw -split "`r?`n")[0].Trim()
$gccRaw    = Invoke-Tool @($GccTool,'--version')
$GccVer    = ($gccRaw -split "`r?`n")[0].Trim()
$GccPath   = Get-ToolPath $GccTool
$SizePath  = Get-ToolPath $SizeTool
$NmPath    = Get-ToolPath $NmTool

if (-not $CmakeVer)  { Add-Fail 'cmake 不可用，无法确认构建工具链。' }
if (-not $NinjaVer)  { Add-Warn 'ninja 不可用（构建驱动缺失证据）。' }
if (-not $GccVer)    { Add-Fail 'arm-none-eabi-gcc 不可用。' }

# =====================================================================
# 3. 逐配置采集原始事实
# =====================================================================
function Test-BuildConfig {
    param([string]$Name, [string]$Dir)

    $r = [ordered]@{ Name = $Name; Dir = $Dir }

    $r.CachePath   = Join-Path $Dir 'CMakeCache.txt'
    $r.NinjaPath   = Join-Path $Dir 'build.ninja'
    $r.CompilePath = Join-Path $Dir 'compile_commands.json'
    $r.Elf         = Join-Path $Dir 'VGT6.elf'
    $r.Map         = Join-Path $Dir 'VGT6.map'

    $r.Cache     = Test-Path -LiteralPath $r.CachePath
    $r.Ninja     = Test-Path -LiteralPath $r.NinjaPath
    $r.Compile   = Test-Path -LiteralPath $r.CompilePath
    $r.ElfExists = Test-Path -LiteralPath $r.Elf
    $r.MapExists = Test-Path -LiteralPath $r.Map

    $r.CacheTime   = Get-FileTime $r.CachePath
    $r.NinjaTime   = Get-FileTime $r.NinjaPath
    $r.CompileTime = Get-FileTime $r.CompilePath

    # 构建配置最新时间（CMakeCache/build.ninja/compile_commands.json）
    $r.CfgNewest = [datetime]::MinValue
    foreach ($t in @($r.CacheTime, $r.NinjaTime, $r.CompileTime)) {
        if ($t -and $t -gt $r.CfgNewest) { $r.CfgNewest = $t }
    }

    $r.CC       = Get-CompileCommands $Dir
    $r.CCExists = $r.Compile

    $r.SrcCount    = 0
    $r.SrcRelPaths = @()
    $r.CCmds       = @()
    $r.CFiles      = @()
    $r.AsmCmds     = @()
    $r.AsmFiles    = @()
    $r.CCmd        = ''
    $r.AsmCmd      = ''
    $r.SrcNewest   = [datetime]::MinValue

    if ($r.CC) {
        $r.SrcCount = @($r.CC).Count
        foreach ($e in @($r.CC)) {
            $rel = Get-RelPath $e.file
            $r.SrcRelPaths += $rel
            $ft = Get-FileTime $e.file
            if ($ft -and $ft -gt $r.SrcNewest) { $r.SrcNewest = $ft }
            if ($e.file -like '*.s') {
                $r.AsmCmds  += $e.command
                $r.AsmFiles += $rel
            } else {
                $r.CCmds  += $e.command
                $r.CFiles += $rel
            }
        }
        $appIdx = [System.Array]::IndexOf([string[]]$r.CFiles, 'VGT6/Application/application.c')
        if ($appIdx -ge 0) { $r.CCmd = $r.CCmds[$appIdx] }
        elseif ($r.CCmds.Count -gt 0) { $r.CCmd = $r.CCmds[0] }
        if ($r.AsmCmds.Count -gt 0) { $r.AsmCmd = $r.AsmCmds[0] }
    }
    $r.CCmdCount  = @($r.CCmds).Count
    $r.AsmCmdCount = @($r.AsmCmds).Count

    # 将构建配置脚本（CMakeLists/链接脚本/工具链）纳入"源码新鲜度"
    foreach ($relCfg in @('VGT6\CMakeLists.txt','VGT6\CMakePresets.json','VGT6\cmake\gcc-arm-none-eabi.cmake','VGT6\STM32F407XX_FLASH.ld','VGT6\cmake\stm32cubemx\CMakeLists.txt')) {
        $t = Get-FileTime (Join-Path $RepoRoot $relCfg)
        if ($t -and $t -gt $r.SrcNewest) { $r.SrcNewest = $t }
    }

    $r.ElfSize = $null; $r.ElfTime = $null
    $r.MapSize = $null; $r.MapTime = $null
    if ($r.ElfExists) { $r.ElfSize = (Get-Item -LiteralPath $r.Elf).Length; $r.ElfTime = (Get-Item -LiteralPath $r.Elf).LastWriteTime }
    if ($r.MapExists) { $r.MapSize = (Get-Item -LiteralPath $r.Map).Length; $r.MapTime = (Get-Item -LiteralPath $r.Map).LastWriteTime }

    $r.Hex = Test-Path -LiteralPath (Join-Path $Dir 'VGT6.hex')
    $r.Bin = Test-Path -LiteralPath (Join-Path $Dir 'VGT6.bin')

    $r.MapInfo = Read-MapInfo $r.Map

    return $r
}

$cfgDebug   = Test-BuildConfig 'Debug'   $DebugDir
$cfgRelease = Test-BuildConfig 'Release' $ReleaseDir

# =====================================================================
# 3.5 关键构建配置文件缺失状态（CMakeCache.txt / build.ninja / compile_commands.json）
#     CMakeCache.txt 与 build.ninja 是 CMake 配置后必须存在的核心文件，缺失视为 FAIL；
#     compile_commands.json 缺失在"编译参数校验"阶段记为 UNKNOWN（无法校验，但非构建失败）。
# =====================================================================
foreach ($cfg in @($cfgDebug, $cfgRelease)) {
    if (-not $cfg.Cache) { Add-Fail "$($cfg.Name) CMakeCache.txt 缺失（关键配置缓存缺失，构建目录不完整）。" }
    if (-not $cfg.Ninja) { Add-Fail "$($cfg.Name) build.ninja 缺失（关键构建驱动缺失，构建目录不完整）。" }
}

# =====================================================================
# 4. 编译参数校验（全部 C / 全部 ASM 命令）
# =====================================================================
function Test-OneCommandFlags {
    param([string]$Name, [string]$Kind, [string]$File, [string]$Cmd, [string[]]$Need, [string[]]$Forbidden)
    $probs = New-Object System.Collections.Generic.List[string]
    foreach ($n in $Need) {
        if ($Cmd -notmatch [regex]::Escape($n)) { $probs.Add("缺少预期项 $n") }
    }
    foreach ($f in $Forbidden) {
        if ($Cmd -match [regex]::Escape($f)) { $probs.Add("错误出现 C 专用项 $f") }
    }
    $opts = Get-OptLevels $Cmd
    if ($opts.Count -gt 1) { $probs.Add("冲突优化级别 $($opts -join ',')") }
    $gs = Get-GLevels $Cmd
    if ($gs.Count -gt 1) { $probs.Add("冲突调试级别 $($gs -join ',')") }
    if ($probs.Count -gt 0) {
        Add-Fail "$Name $Kind 编译参数异常 [$File]：$($probs -join '；')"
    }
}

$asmForbidden = @('-std=','-Wall','-fdata-sections','-ffunction-sections','-fstack-usage')

foreach ($cfg in @($cfgDebug, $cfgRelease)) {
    if (-not $cfg.CC) {
        if (-not $cfg.CCExists) {
            Add-Unknown "$($cfg.Name) compile_commands.json 缺失，无法校验编译参数与源清单。"
        } else {
            Add-Unknown "$($cfg.Name) compile_commands.json 无法解析，无法校验编译参数与源清单。"
        }
        continue
    }

    if ($cfg.Name -eq 'Debug') { $cNeed = @('-O0','-g3'); $aNeed = @('-O0','-g3') }
    else                        { $cNeed = @('-Os','-g0'); $aNeed = @('-Os','-g0') }

    if ($cfg.CCmdCount -eq 0) { Add-Fail "$($cfg.Name) 无 C 编译命令可校验。" }
    else {
        for ($i = 0; $i -lt $cfg.CCmdCount; $i++) {
            Test-OneCommandFlags $cfg.Name 'C' $cfg.CFiles[$i] $cfg.CCmds[$i] $cNeed @()
        }
    }
    if ($cfg.AsmCmdCount -eq 0) { Add-Fail "$($cfg.Name) 无 ASM 编译命令可校验。" }
    else {
        for ($i = 0; $i -lt $cfg.AsmCmdCount; $i++) {
            Test-OneCommandFlags $cfg.Name 'ASM' $cfg.AsmFiles[$i] $cfg.AsmCmds[$i] $aNeed $asmForbidden
        }
    }
}

# =====================================================================
# 5. 源文件清单比较（规范化完整仓库相对路径）
# =====================================================================
if ($cfgDebug.CC -and $cfgRelease.CC) {
    $dRel = @($cfgDebug.SrcRelPaths | Sort-Object)
    $rRel = @($cfgRelease.SrcRelPaths | Sort-Object)
    $diff = @(Compare-Object -ReferenceObject $dRel -DifferenceObject $rRel)
    if ($diff.Count -gt 0) {
        Add-Fail "Debug($($dRel.Count)) 与 Release($($rRel.Count)) 源文件清单不一致。"
        foreach ($d in $diff) {
            $side = if ($d.SideIndicator -eq '<=') { '仅 Debug' } else { '仅 Release' }
            Add-Note "源清单差异：$($d.InputObject)（$side）"
        }
    }
    foreach ($must in @('VGT6/Application/application.c','VGT6/Modules/task_code/task_code.c','VGT6/Modules/task_data/task_data.c','VGT6/Modules/task_state/task_state.c')) {
        if ($dRel -notcontains $must -or $rRel -notcontains $must) {
            Add-Fail "关键源文件 $must 未进入构建清单。"
        }
    }
} elseif (-not $cfgDebug.CC -and -not $cfgRelease.CC) {
    Add-Unknown 'Debug 与 Release 均无可用 compile_commands.json，无法比较源文件清单。'
} else {
    Add-Unknown '仅一套配置有可用 compile_commands.json，无法比较 Debug/Release 源文件清单。'
}

# =====================================================================
# 6. ELF / MAP 与内存统计
# =====================================================================
function Test-Size {
    param($cfg)
    $cfg.SizeOut  = ''
    $cfg.SizeText = $null
    $cfg.SizeData = $null
    $cfg.SizeBss  = $null
    if ($SizePath -and $cfg.ElfExists) {
        $cfg.SizeOut = (Invoke-Tool @($SizeTool, $cfg.Elf)).Trim()
        foreach ($l in @($cfg.SizeOut -split "`r?`n")) {
            if ($l -match '^\s*([0-9]+)\s+([0-9]+)\s+([0-9]+)\s+[0-9]+\s+[0-9a-fA-F]+\s+') {
                $cfg.SizeText = [int]$Matches[1]
                $cfg.SizeData = [int]$Matches[2]
                $cfg.SizeBss  = [int]$Matches[3]
                break
            }
        }
    } elseif (-not $SizePath) {
        Add-Warn 'arm-none-eabi-size 不可用，跳过段统计。'
    }
}

foreach ($cfg in @($cfgDebug, $cfgRelease)) {
    if (-not $cfg.ElfExists) { Add-Fail "$($cfg.Name) VGT6.elf 缺失。" }
    if (-not $cfg.MapExists) { Add-Fail "$($cfg.Name) VGT6.map 缺失。" }
    Test-Size $cfg
}

# 产物新鲜度（分别比较 ELF 与 MAP；仅时间戳，不含 .h 头文件依赖）
function Get-Freshness {
    param($Name, $Kind, $CfgNewest, $SrcNewest, $ProductTime)
    if (-not $ProductTime) { return 'UNKNOWN' }
    if ($CfgNewest -gt [datetime]::MinValue -and $CfgNewest -gt $ProductTime) {
        Add-Warn "$Name $Kind 构建配置时间（$($CfgNewest.ToString('yyyy-MM-dd HH:mm:ss'))）晚于 $Kind 时间（$($ProductTime.ToString('yyyy-MM-dd HH:mm:ss'))）：疑似重新 configure 后未重新 build，无法证明 $Kind 为最新。"
        return 'STALE'
    }
    if ($SrcNewest -gt [datetime]::MinValue -and $SrcNewest -gt $ProductTime) {
        Add-Warn "$Name 源码/构建脚本时间（$($SrcNewest.ToString('yyyy-MM-dd HH:mm:ss'))）晚于 $Kind 时间（$($ProductTime.ToString('yyyy-MM-dd HH:mm:ss'))），$Kind 可能过期。"
        return 'STALE'
    }
    Add-Note "$Name $Kind 时间不早于源码与构建配置，时间戳关系一致（不含 .h 头文件依赖，非完整新鲜度证明）。"
    return 'OK'
}

foreach ($cfg in @($cfgDebug, $cfgRelease)) {
    $cfg.ElfFresh = Get-Freshness $cfg.Name 'ELF' $cfg.CfgNewest $cfg.SrcNewest $cfg.ElfTime
    $cfg.MapFresh = Get-Freshness $cfg.Name 'MAP' $cfg.CfgNewest $cfg.SrcNewest $cfg.MapTime
    if ($cfg.ElfFresh -eq 'STALE' -or $cfg.MapFresh -eq 'STALE') { $cfg.Fresh = 'STALE' }
    elseif ($cfg.ElfFresh -eq 'OK' -and $cfg.MapFresh -eq 'OK') { $cfg.Fresh = 'OK' }
    else { $cfg.Fresh = 'UNKNOWN' }
    Add-Note "$($cfg.Name) 头文件(.h)依赖新鲜度：未检查（UNKNOWN）——本审计不解析 .d 依赖文件，无法证明头文件未过期。"
}

# =====================================================================
# 7. Application 接入情况（区分已编译 / 已链接 / ELF 保留符号 / 运行调用关系）
# =====================================================================
function Test-Application {
    param($cfg)
    $cfg.AppCompiled       = $false
    $cfg.AppObjExists      = $false
    $cfg.AppLoadInMap      = 0
    $cfg.AppDefinedCount   = -1
    $cfg.AppDefinedNames   = @()
    $cfg.AppUndefinedCount = -1
    $cfg.AppDiscardedCount = 0
    $cfg.AppDiscardedNames = @()

    if ($cfg.CC) {
        foreach ($e in @($cfg.CC)) {
            if ((Get-RelPath $e.file) -ieq 'VGT6/Application/application.c') {
                $cfg.AppCompiled = $true
                $obj = Resolve-OutputPath $e $cfg.Dir
                if ($obj) {
                    $cfg.AppObjExists = Test-Path -LiteralPath ($obj.Replace('/', '\'))
                } else {
                    $cfg.AppObjExists = $false
                    Add-Note "$($cfg.Name) application.c 编译条目缺少 output 字段，无法确认 .obj 是否存在。"
                }
                break
            }
        }
    }

    $cfg.AppLoadInMap = [int]$cfg.MapInfo.LoadAppCount

    if ($NmPath -and $cfg.ElfExists) {
        $defined = @(& $NmTool --defined-only $cfg.Elf 2>$null)
        $cfg.AppDefinedNames = @($defined | ForEach-Object { ($_ -split '\s+')[-1] } | Where-Object { $_ -like 'Application_*' })
        $cfg.AppDefinedCount = $cfg.AppDefinedNames.Count
        $undef = @(& $NmTool --undefined-only $cfg.Elf 2>$null)
        $cfg.AppUndefinedCount = @($undef | ForEach-Object { ($_ -split '\s+')[-1] } | Where-Object { $_ -like 'Application_*' }).Count
    } elseif (-not $NmPath) {
        Add-Warn "$($cfg.Name)：arm-none-eabi-nm 不可用，无法检查 Application_ 符号。"
    }

    $cfg.AppDiscardedNames = @($cfg.MapInfo.DiscardedAppText)
    $cfg.AppDiscardedCount = $cfg.AppDiscardedNames.Count
}
Test-Application $cfgDebug
Test-Application $cfgRelease

# =====================================================================
# 8. 测试状态（仅仓库内明确的 tests/ 目录，只报告，不执行）
# =====================================================================
$testExes = @(Get-ChildItem -LiteralPath (Join-Path $RepoRoot 'tests') -Recurse -Filter 'test_*.exe' -ErrorAction SilentlyContinue | Sort-Object FullName -Unique)

# =====================================================================
# 9. 结论判定（FAIL > UNKNOWN > WARN > PASS）
# =====================================================================
if ($script:Failures.Count -gt 0)     { $Verdict = 'FAIL' }
elseif ($script:Unknown.Count -gt 0)  { $Verdict = 'UNKNOWN' }
elseif ($script:Warnings.Count -gt 0) { $Verdict = 'WARN' }
else                                  { $Verdict = 'PASS' }

# =====================================================================
# 10. 生成 Markdown 报告（毫秒时间戳 + GUID，绝不覆盖既有文件）
# =====================================================================
New-Item -ItemType Directory -Path $AuditDir -Force | Out-Null

$L = New-Object System.Collections.Generic.List[string]
function Line { param([string]$s='') $L.Add($s) }

Line "# 构建审计报告"
Line ""
Line "| 项 | 值 |"
Line "|---|---|"
Line "| 审计时间 | $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss') |"
Line "| Git commit | ``$GitHead`` |"
Line "| 分支 | ``$GitBranch`` |"
Line "| 工作区修改文件数 | $GitModified |"
Line "| Debug 构建目录 | ``$DebugDir`` |"
Line "| Release 构建目录 | ``$ReleaseDir`` |"
Line "| 本次结论 | **$Verdict** |"
Line ""
Line "## 1. Git 状态"
Line ""
Line "- HEAD：``$GitHead``"
Line "- 分支：``$GitBranch``"
Line "- 工作区修改（porcelain）项数：$GitModified"
if ($GitStatus) {
    Line "- 修改明细："
    foreach ($g in ($GitStatus -split "`n" | Where-Object { $_ -ne '' })) {
        Line "  - ``$g``"
    }
} else {
    Line "- 修改明细：无"
}
Line ""
Line "## 2. 工具链环境"
Line ""
Line "| 工具 | 版本 / 路径 |"
Line "|---|---|"
Line "| Windows | $WinVer |"
Line "| cmake | $CmakeVer |"
Line "| ninja | $NinjaVer |"
Line "| arm-none-eabi-gcc | $GccVer |"
Line "| gcc 路径 | ``$GccPath`` |"
Line "| size | $([bool]$SizePath)（``$SizePath``） |"
Line "| nm | $([bool]$NmPath)（``$NmPath``） |"
Line ""
Line "## 3. 构建目录状态"
Line ""
Line "| 项 | Debug | Release |"
Line "|---|---|---|"
Line "| CMakeCache.txt | $($cfgDebug.Cache) | $($cfgRelease.Cache) |"
Line "| build.ninja | $($cfgDebug.Ninja) | $($cfgRelease.Ninja) |"
Line "| compile_commands.json | $($cfgDebug.Compile) | $($cfgRelease.Compile) |"
Line "| VGT6.elf | $($cfgDebug.ElfExists) | $($cfgRelease.ElfExists) |"
Line "| VGT6.map | $($cfgDebug.MapExists) | $($cfgRelease.MapExists) |"
Line "| ELF 时间 | $($cfgDebug.ElfTime) | $($cfgRelease.ElfTime) |"
Line "| MAP 时间 | $($cfgDebug.MapTime) | $($cfgRelease.MapTime) |"
Line "| 构建配置最新时间 | $($cfgDebug.CfgNewest) | $($cfgRelease.CfgNewest) |"
Line "| 源码/构建脚本最新时间 | $($cfgDebug.SrcNewest) | $($cfgRelease.SrcNewest) |"
Line "| ELF 新鲜度 | $($cfgDebug.ElfFresh) | $($cfgRelease.ElfFresh) |"
Line "| MAP 新鲜度 | $($cfgDebug.MapFresh) | $($cfgRelease.MapFresh) |"
Line "| 新鲜度判定（合并） | $($cfgDebug.Fresh) | $($cfgRelease.Fresh) |"
Line ""
Line "> 新鲜度分别比较 ELF 与 MAP 的时间戳：任一产物晚于源码或构建配置即判 STALE（无法证明产物最新）。"
Line "> OK 仅表示时间戳关系一致（仅比较 .c/.s 源码与构建脚本），**不含 .h 头文件依赖**，不是完整构建新鲜度证明；头文件新鲜度未检查，标记 UNKNOWN。"
Line ""
Line "## 4. 编译参数（来自 compile_commands.json，全部命令校验）"
Line ""
foreach ($cfg in @($cfgDebug, $cfgRelease)) {
    if ($cfg.Name -eq 'Debug') { $exp = '-O0 -g3' } else { $exp = '-Os -g0' }
    Line "### $($cfg.Name)（期望 C/ASM 均为 $exp）"
    Line ""
    if (-not $cfg.CC) {
        Line "- compile_commands.json 不可用，无法校验编译参数。"
        Line ""
        continue
    }
    Line "- C 编译命令：$($cfg.CCmdCount) 条（已逐条校验）"
    Line "- ASM 编译命令：$($cfg.AsmCmdCount) 条（已逐条校验）"
    Line ""
    Line "代表 C 命令（application.c）："
    Line ""
    Line '  ```'
    Line "  $($cfg.CCmd)"
    Line '  ```'
    Line ""
    Line "ASM 命令："
    Line ""
    Line '  ```'
    Line "  $($cfg.AsmCmd)"
    Line '  ```'
    Line ""
}
Line "## 5. 源码清单（规范化仓库相对路径）"
Line ""
foreach ($cfg in @($cfgDebug, $cfgRelease)) {
    Line "### $($cfg.Name)（$($cfg.SrcCount) 个）"
    Line ""
    if ($cfg.SrcRelPaths.Count -gt 0) {
        Line "- $($cfg.SrcRelPaths -join ', ')"
    } else {
        Line "- （无可读清单）"
    }
    Line ""
}
if ($cfgDebug.CC -and $cfgRelease.CC) {
    if (@(Compare-Object -ReferenceObject @($cfgDebug.SrcRelPaths | Sort-Object) -DifferenceObject @($cfgRelease.SrcRelPaths | Sort-Object)).Count -eq 0) {
        Line "**Debug 与 Release 源清单（按完整相对路径比较）一致。**"
    } else {
        Line "**Debug 与 Release 源清单不一致！**（详见第 9 节差异）"
    }
} else {
    Line "**无法比较 Debug/Release 源清单（compile_commands.json 不可用）。**"
}
Line ""
Line "## 6. ELF / MAP / 内存"
Line ""
Line "| 项 | Debug | Release |"
Line "|---|---|---|"
Line "| ELF 大小 | $($cfgDebug.ElfSize) B | $($cfgRelease.ElfSize) B |"
Line "| MAP 大小 | $($cfgDebug.MapSize) B | $($cfgRelease.MapSize) B |"
Line "| HEX 存在 | $($cfgDebug.Hex) | $($cfgRelease.Hex) |"
Line "| BIN 存在 | $($cfgDebug.Bin) | $($cfgRelease.Bin) |"
Line ""
foreach ($cfg in @($cfgDebug, $cfgRelease)) {
    Line "### $($cfg.Name)"
    Line ""
    Line "arm-none-eabi-size："
    Line ""
    if ($cfg.SizeOut) {
        Line '  ```'
        foreach ($sl in @($cfg.SizeOut -split "`r?`n")) { Line "  $sl" }
        Line '  ```'
    } else {
        Line "  （未取得）"
    }
    Line ""
    $dataB = Get-SectionSize $cfg.MapInfo 'data'
    $bssB  = Get-SectionSize $cfg.MapInfo 'bss'
    $ccmB  = Get-SectionSize $cfg.MapInfo 'ccmram'
    Line "MAP 内存区定义："
    Line '  ```'
    foreach ($m in $cfg.MapInfo.Regions) { Line "  $m" }
    Line '  ```'
    Line ""
    Line "| 内存项 | 值 |"
    Line "|---|---|"
    if ($null -ne $cfg.SizeText) {
        Line "| FLASH 使用（size text） | $($cfg.SizeText) B |"
    } else {
        Line "| FLASH 使用（size text） | UNKNOWN |"
    }
    if ($null -ne $dataB -and $null -ne $bssB) {
        Line "| SRAM 静态变量（MAP .data + .bss） | $($dataB + $bssB) B（.data=$dataB，.bss=$bssB） |"
    } else {
        Line "| SRAM 静态变量（MAP .data + .bss） | UNKNOWN |"
    }
    if ($null -ne $cfg.MapInfo.MinHeap) {
        Line "| SRAM 堆预留（_Min_Heap_Size） | $($cfg.MapInfo.MinHeap) B |"
    } else {
        Line "| SRAM 堆预留（_Min_Heap_Size） | UNKNOWN |"
    }
    if ($null -ne $cfg.MapInfo.MinStack) {
        Line "| SRAM 栈预留（_Min_Stack_Size） | $($cfg.MapInfo.MinStack) B |"
    } else {
        Line "| SRAM 栈预留（_Min_Stack_Size） | UNKNOWN |"
    }
    if ($null -ne $ccmB) {
        Line "| CCMRAM 使用（MAP .ccmram） | $ccmB B |"
    } else {
        Line "| CCMRAM 使用（MAP .ccmram） | UNKNOWN |"
    }
    Line "| 运行期实际栈/堆使用 | UNKNOWN（仅知预留值，非实际使用） |"
    Line ""
    Line '> 说明：`size` 的 bss 已包含堆+栈预留段 `._user_heap_stack`，故上述 SRAM 静态变量单独按 MAP `.data + .bss` 计算，避免与堆/栈重复累加。'
    Line '> CCMRAM（`0x10000000`，64K）是 STM32F407 的内核紧耦合 RAM，**DMA 不可访问**；普通 SRAM（`0x20000000`，128K）供 `.data/.bss/堆/栈` 使用。二者用途不同，不得混为一个"实际 RAM 使用量"。'
    Line ""
}
Line "## 7. Application 接入情况"
Line ""
Line "| 检查项 | Debug | Release |"
Line "|---|---|---|"
Line "| 已编译（进入 compile_commands 清单） | $($cfgDebug.AppCompiled) | $($cfgRelease.AppCompiled) |"
Line "| 编译产物 application.c.obj 存在 | $($cfgDebug.AppObjExists) | $($cfgRelease.AppObjExists) |"
Line "| 已参与链接（MAP 中作为 LOAD 输入） | $($cfgDebug.AppLoadInMap) | $($cfgRelease.AppLoadInMap) |"
Line "| ELF 保留的已定义 Application_* 符号数 | $($cfgDebug.AppDefinedCount) | $($cfgRelease.AppDefinedCount) |"
Line "| ELF 中未定义引用 Application_* 符号数 | $($cfgDebug.AppUndefinedCount) | $($cfgRelease.AppUndefinedCount) |"
Line "| MAP「Discarded input sections」中被 GC 的 .text.Application_* 段数 | $($cfgDebug.AppDiscardedCount) | $($cfgRelease.AppDiscardedCount) |"
Line "| 运行时调用关系 | UNKNOWN | UNKNOWN |"
Line ""
foreach ($cfg in @($cfgDebug, $cfgRelease)) {
    Line "### $($cfg.Name) 符号/回收明细"
    Line ""
    if ($cfg.AppDefinedNames.Count -gt 0) {
        Line "- ELF 保留的已定义符号：$($cfg.AppDefinedNames -join ', ')"
    } else {
        Line "- ELF 保留的已定义符号：（无）"
    }
    if ($cfg.AppDiscardedNames.Count -gt 0) {
        Line "- MAP「Discarded input sections」中被 GC 的段：$($cfg.AppDiscardedNames -join ', ')"
    } else {
        Line "- MAP「Discarded input sections」中被 GC 的段：（无）"
    }
    Line ""
}
Line "**说明**："
Line "- 已编译 ≠ 已链接 ≠ 最终保留：application.c 被编译、obj 进入链接输入后，其函数仍可能因未被引用而在链接阶段被 GC。"
Line "- 符号保留不代表运行时一定被调用；符号被 GC 说明链接阶段已被丢弃（未被引用）。"
Line "- 运行时调用链无法由静态审计证明，标记 UNKNOWN；需源码调用关系检查或运行测试证实。"
Line ""
Line "## 8. 测试状态（仅仓库内 tests/ 目录）"
Line ""
if ($testExes.Count -gt 0) {
    Line "已存在的测试可执行文件（未执行）："
    foreach ($t in $testExes) {
        Line "- ``$($t.FullName)``（$($t.LastWriteTime.ToString('yyyy-MM-dd HH:mm:ss'))）"
    }
} else {
    Line "本次审计未发现仓库内 tests/ 目录下的测试可执行文件；本次审计未验证测试。"
}
Line ""
Line "## 9. 结论"
Line ""
Line "- **$Verdict**"
if ($script:Failures.Count -gt 0) {
    Line "- 阻断项（FAIL）："
    foreach ($f in $script:Failures) { Line "  - $f" }
}
if ($script:Unknown.Count -gt 0) {
    Line "- 无法确认（UNKNOWN）："
    foreach ($u in $script:Unknown) { Line "  - $u" }
}
if ($script:Warnings.Count -gt 0) {
    Line "- 非阻断警告（WARN）："
    foreach ($w in $script:Warnings) { Line "  - $w" }
}
if ($script:Notes.Count -gt 0) {
    Line "- 备注："
    foreach ($n in $script:Notes) { Line "  - $n" }
}
if ($script:Failures.Count -eq 0 -and $script:Unknown.Count -eq 0 -and $script:Warnings.Count -eq 0) {
    Line "- 所有有证据的检查项均通过。"
}
Line ""

# 写入报告：使用 FileMode.CreateNew 真正保证不覆盖既有文件（名称冲突时换新名重试）
$reportPath   = $null
$enc          = New-Object System.Text.UTF8Encoding($false)
$content      = ($L -join "`r`n") + "`r`n"
$contentBytes = $enc.GetBytes($content)
for ($attempt = 1; $attempt -le 100 -and -not $reportPath; $attempt++) {
    $stamp = Get-Date -Format 'yyyyMMdd_HHmmss_fff'
    $guid  = [guid]::NewGuid().ToString('N').Substring(0, 8)
    $candidate = Join-Path $AuditDir "BUILD_AUDIT_${stamp}_$guid.md"
    try {
        $fs = [System.IO.File]::Open($candidate, [System.IO.FileMode]::CreateNew, [System.IO.FileAccess]::Write, [System.IO.FileShare]::None)
        try {
            $fs.Write($contentBytes, 0, $contentBytes.Length)
            $reportPath = $candidate
        } finally {
            $fs.Dispose()
        }
    } catch [System.IO.IOException] {
        $reportPath = $null   # 名称冲突：CreateNew 不覆盖，换新名重试
    } catch {
        Write-Output "错误：审计报告写入失败：$($_.Exception.Message)"
        break
    }
}

# =====================================================================
# 11. 控制台摘要
# =====================================================================
Write-Output ""
Write-Output "================ 构建审计摘要 ================"
Write-Output "审计时间 : $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')"
Write-Output "Git HEAD : $GitHead"
Write-Output "结论     : $Verdict"
Write-Output "Debug    : 源 $($cfgDebug.SrcCount) 个 | ELF=$($cfgDebug.ElfExists) MAP=$($cfgDebug.MapExists) 新鲜度=$($cfgDebug.Fresh)"
Write-Output "Release  : 源 $($cfgRelease.SrcCount) 个 | ELF=$($cfgRelease.ElfExists) MAP=$($cfgRelease.MapExists) 新鲜度=$($cfgRelease.Fresh)"
Write-Output "Debug    C 命令=$($cfgDebug.CCmdCount) 条  ASM 命令=$($cfgDebug.AsmCmdCount) 条"
Write-Output "Release  C 命令=$($cfgRelease.CCmdCount) 条  ASM 命令=$($cfgRelease.AsmCmdCount) 条"
Write-Output "Application 已定义符号: Debug=$($cfgDebug.AppDefinedCount) Release=$($cfgRelease.AppDefinedCount)（0=最终 ELF 未保留，可能已被 GC）"
Write-Output "阻断项   : $($script:Failures.Count)"
Write-Output "无法确认 : $($script:Unknown.Count)"
Write-Output "非阻断   : $($script:Warnings.Count)"
Write-Output "报告     : $reportPath"
Write-Output "=============================================="
