<#
.SYNOPSIS
    采集 Debug / Release 构建证据，生成带时间戳的 Markdown 审计报告。

.DESCRIPTION
    本脚本只负责"审计"，不负责"构建"。全部证据来自真实构建产物：
      - CMakeCache.txt / build.ninja / compile_commands.json
      - VGT6.elf / VGT6.map
      - arm-none-eabi-nm / objdump / size 的输出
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
$ObjdumpTool = $ToolPrefix + 'objdump'

# =====================================================================
# 状态收集：failures=阻断项；warnings=非阻断；notes=信息
# =====================================================================
$script:Failures = New-Object System.Collections.Generic.List[string]
$script:Warnings = New-Object System.Collections.Generic.List[string]
$script:Notes    = New-Object System.Collections.Generic.List[string]

function Add-Fail  { param([string]$m) $script:Failures.Add($m) }
function Add-Warn  { param([string]$m) $script:Warnings.Add($m) }
function Add-Note  { param([string]$m) $script:Notes.Add($m) }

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
$ObjdumpPath = Get-ToolPath $ObjdumpTool

if (-not $CmakeVer)  { Add-Fail 'cmake 不可用，无法确认构建工具链。' }
if (-not $NinjaVer)  { Add-Warn 'ninja 不可用（构建驱动缺失证据）。' }
if (-not $GccVer)    { Add-Fail 'arm-none-eabi-gcc 不可用。' }

# =====================================================================
# 辅助：解析 compile_commands.json
# =====================================================================
function Get-CompileCommands {
    param([string]$Dir)
    $f = Join-Path $Dir 'compile_commands.json'
    if (-not (Test-Path $f)) { return $null }
    try { return (Get-Content $f -Raw | ConvertFrom-Json) }
    catch { return $null }
}

# =====================================================================
# 3. 逐配置审计
# =====================================================================
function Test-BuildConfig {
    param([string]$Name, [string]$Dir)

    $r = [ordered]@{ Name = $Name; Dir = $Dir }

    $r.Cache   = Test-Path (Join-Path $Dir 'CMakeCache.txt')
    $r.Ninja   = Test-Path (Join-Path $Dir 'build.ninja')
    $r.Compile = Test-Path (Join-Path $Dir 'compile_commands.json')
    $r.Elf     = Join-Path $Dir 'VGT6.elf'
    $r.Map     = Join-Path $Dir 'VGT6.map'
    $r.ElfExists = Test-Path $r.Elf
    $r.MapExists = Test-Path $r.Map

    if (Test-Path (Join-Path $Dir 'CMakeCache.txt')) {
        $r.CacheTime = (Get-Item (Join-Path $Dir 'CMakeCache.txt')).LastWriteTime
    } else { $r.CacheTime = $null }
    if (Test-Path (Join-Path $Dir 'compile_commands.json')) {
        $r.CompileTime = (Get-Item (Join-Path $Dir 'compile_commands.json')).LastWriteTime
    } else { $r.CompileTime = $null }

    $r.CC = Get-CompileCommands $Dir

    # 编译参数（仅当 compile_commands.json 可解析）
    if ($r.CC) {
        $r.SrcCount = $r.CC.Count
        $r.SrcNames = @($r.CC | ForEach-Object { [System.IO.Path]::GetFileName($_.file) })
        $asm = $r.CC | Where-Object { $_.file -like '*.s' } | Select-Object -First 1
        $capp = $r.CC | Where-Object { $_.file -like '*application.c' } | Select-Object -First 1
        $c = $capp; if (-not $c) { $c = $r.CC | Where-Object { $_.file -like '*.c' } | Select-Object -First 1 }
        $r.AsmCmd = if ($asm) { $asm.command } else { '' }
        $r.CCmd   = if ($c)   { $c.command }   else { '' }
    } else {
        $r.SrcCount = 0
        $r.SrcNames = @()
        $r.AsmCmd = ''
        $r.CCmd   = ''
    }

    return $r
}

$cfgDebug   = Test-BuildConfig 'Debug'   $DebugDir
$cfgRelease = Test-BuildConfig 'Release' $ReleaseDir

# =====================================================================
# 4. 编译参数校验
# =====================================================================
function Get-OptLevels {
    param([string]$Cmd)
    $m = [regex]::Matches($Cmd, '-O[0-3sg]') | ForEach-Object { $_.Value }
    return @($m | Sort-Object -Unique)
}
function Test-Flags {
    param([string]$Name, [string]$Kind, [string]$Cmd, [string[]]$Need, [string[]]$Forbidden)
    # Need：必须全部出现；Forbidden：必须全部不出现
    foreach ($n in $Need) {
        if ($Cmd -notmatch ([regex]::Escape($n))) {
            Add-Fail "$Name $Kind 编译参数缺少预期项 $n。"
        }
    }
    foreach ($f in $Forbidden) {
        if ($Cmd -match ([regex]::Escape($f))) {
            Add-Fail "$Name $Kind 编译参数错误出现禁用项 $f。"
        }
    }
    $opts = Get-OptLevels $Cmd
    if ($opts.Count -gt 1) {
        Add-Fail "$Name $Kind 编译参数含多个冲突优化级别：$($opts -join ', ')。"
    }
}

$asmForbidden = @('-std=','-Wall','-fdata-sections','-ffunction-sections','-fstack-usage')

foreach ($cfg in @($cfgDebug, $cfgRelease)) {
    if (-not $cfg.CC) {
        Add-Fail "$($cfg.Name) compile_commands.json 缺失或无法解析。"
        continue
    }
    if ($cfg.Name -eq 'Debug')   { $cNeed = @('-O0','-g3'); $aNeed = @('-O0','-g3') }
    else                          { $cNeed = @('-Os','-g0'); $aNeed = @('-Os','-g0') }

    if (-not $cfg.CCmd)  { Add-Fail "$($cfg.Name) 无 C 编译命令可校验。" }
    else { Test-Flags $cfg.Name 'C' $cfg.CCmd $cNeed @() }
    if (-not $cfg.AsmCmd) { Add-Fail "$($cfg.Name) 无 ASM 编译命令可校验。" }
    else { Test-Flags $cfg.Name 'ASM' $cfg.AsmCmd $aNeed $asmForbidden }
}

# =====================================================================
# 5. 源码清单一致性
# =====================================================================
if ($cfgDebug.CC -and $cfgRelease.CC) {
    $d = @($cfgDebug.SrcNames | Sort-Object)
    $rel = @($cfgRelease.SrcNames | Sort-Object)
    if (($d -join '|') -ne ($rel -join '|')) {
        Add-Fail "Debug($($d.Count)) 与 Release($($rel.Count)) 源文件清单不一致。"
    }
    foreach ($must in @('application.c','task_code.c','task_data.c','task_state.c')) {
        if ($d -notcontains $must -or $rel -notcontains $must) {
            Add-Fail "关键源文件 $must 未进入构建清单。"
        }
    }
}

# =====================================================================
# 6. ELF / MAP 与内存统计
# =====================================================================
function Test-ElfMap {
    param($cfg)
    if (-not $cfg.ElfExists) { Add-Fail "$($cfg.Name) VGT6.elf 缺失。" }
    if (-not $cfg.MapExists) { Add-Fail "$($cfg.Name) VGT6.map 缺失。" }

    if ($cfg.ElfExists) {
        $cfg.ElfSize = (Get-Item $cfg.Elf).Length
        $cfg.ElfTime = (Get-Item $cfg.Elf).LastWriteTime
    }
    if ($cfg.MapExists) {
        $cfg.MapSize = (Get-Item $cfg.Map).Length
        $cfg.MapTime = (Get-Item $cfg.Map).LastWriteTime
    }

    # arm-none-eabi-size
    $cfg.SizeOut = ''
    if ($SizePath -and $cfg.ElfExists) {
        $cfg.SizeOut = (Invoke-Tool @($SizeTool, $cfg.Elf)).Trim()
    } elseif (-not $SizePath) {
        Add-Warn 'arm-none-eabi-size 不可用，跳过段统计。'
    }

    # HEX/BIN
    $cfg.Hex = Test-Path (Join-Path $cfg.Dir 'VGT6.hex')
    $cfg.Bin = Test-Path (Join-Path $cfg.Dir 'VGT6.bin')

    # MAP 内存区/段（辅助计算 Flash/RAM/CCMRAM 使用）
    $cfg.MapMem = @()
    if ($cfg.MapExists) {
        $lines = Get-Content $cfg.Map
        $cfg.MapMem = @($lines | Select-String -Pattern '^\s*(RAM|CCMRAM|FLASH)\s+0x[0-9a-fA-F]+\s+0x[0-9a-fA-F]+' | ForEach-Object { $_.Line.Trim() })
    }
}

Test-ElfMap $cfgDebug
Test-ElfMap $cfgRelease

# =====================================================================
# 7. Application 接入情况
# =====================================================================
function Test-ApplicationGc {
    param($cfg)
    $cfg.AppInList   = ($cfg.SrcNames -contains 'application.c')
    $cfg.AppObjExists = Test-Path (Join-Path $cfg.Dir 'CMakeFiles\VGT6.dir\Application\application.c.obj')
    $cfg.AppLoadInMap = 0
    $cfg.AppDiscarded = 0
    $cfg.AppSymCount  = -1
    if ($cfg.MapExists) {
        $cfg.AppLoadInMap = @(Select-String -Path $cfg.Map -Pattern 'LOAD .*application\.c\.obj').Count
        $cfg.AppDiscarded = @(Select-String -Path $cfg.Map -Pattern '\.text\.Application_').Count
    }
    if ($NmPath -and $cfg.ElfExists) {
        $cfg.AppSymCount = @(& $NmTool $cfg.Elf 2>$null | Select-String -Pattern 'Application_').Count
    } else {
        Add-Warn "$($cfg.Name)：arm-none-eabi-nm 不可用，无法检查 Application_ 符号。"
    }
}
Test-ApplicationGc $cfgDebug
Test-ApplicationGc $cfgRelease

# =====================================================================
# 8. 测试状态（只报告，不执行）
# =====================================================================
$testExes = @()
$testExes += Get-ChildItem -Path (Join-Path $BuildRoot 'tests') -Recurse -Filter 'test_*.exe' -ErrorAction SilentlyContinue
$testExes += Get-ChildItem -Path (Split-Path $RepoRoot) -Recurse -Depth 2 -Filter 'test_*.exe' -ErrorAction SilentlyContinue
$testExes = @($testExes | Sort-Object FullName -Unique)

# =====================================================================
# 9. 结论判定
# =====================================================================
if ($script:Failures.Count -gt 0) { $Verdict = 'FAIL' }
elseif ($script:Warnings.Count -gt 0) { $Verdict = 'WARN' }
elseif (-not $cfgDebug.CC -and -not $cfgRelease.CC) { $Verdict = 'UNKNOWN' }
else { $Verdict = 'PASS' }

# =====================================================================
# 10. 生成 Markdown 报告（不覆盖旧报告）
# =====================================================================
New-Item -ItemType Directory -Path $AuditDir -Force | Out-Null
$ts = Get-Date -Format 'yyyyMMdd_HHmmss'
$reportPath = Join-Path $AuditDir "BUILD_AUDIT_$ts.md"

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
Line "| objdump | $([bool]$ObjdumpPath)（``$ObjdumpPath``） |"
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
Line ""
Line "## 4. 编译参数（来自 compile_commands.json）"
Line ""
foreach ($cfg in @($cfgDebug, $cfgRelease)) {
    Line "### $($cfg.Name)"
    Line ""
    Line "- C 命令："
    Line ""
    Line '  ```'
    Line "  $($cfg.CCmd)"
    Line '  ```'
    Line ""
    Line "- ASM 命令："
    Line ""
    Line '  ```'
    Line "  $($cfg.AsmCmd)"
    Line '  ```'
    Line ""
}
Line "## 5. 源码清单"
Line ""
foreach ($cfg in @($cfgDebug, $cfgRelease)) {
    Line "### $($cfg.Name)（$($cfg.SrcCount) 个）"
    Line ""
    Line "- $($cfg.SrcNames -join ', ')"
    Line ""
}
if ($cfgDebug.SrcCount -eq $cfgRelease.SrcCount -and ($cfgDebug.SrcNames -join '|') -eq ($cfgRelease.SrcNames -join '|')) {
    Line "**Debug 与 Release 源清单一致。**"
} else {
    Line "**Debug 与 Release 源清单不一致！**"
}
Line ""
Line "## 6. ELF / MAP / 内存"
Line ""
Line "| 项 | Debug | Release |"
Line "|---|---|---|"
Line "| ELF 大小 / 时间 | $($cfgDebug.ElfSize) B / $($cfgDebug.ElfTime) | $($cfgRelease.ElfSize) B / $($cfgRelease.ElfTime) |"
Line "| MAP 大小 / 时间 | $($cfgDebug.MapSize) B / $($cfgDebug.MapTime) | $($cfgRelease.MapSize) B / $($cfgRelease.MapTime) |"
Line "| HEX 存在 | $($cfgDebug.Hex) | $($cfgRelease.Hex) |"
Line "| BIN 存在 | $($cfgDebug.Bin) | $($cfgRelease.Bin) |"
Line ""
foreach ($cfg in @($cfgDebug, $cfgRelease)) {
    Line "### $($cfg.Name) arm-none-eabi-size"
    Line ""
    if ($cfg.SizeOut) {
        Line '  ```'
        Line "  $($cfg.SizeOut)"
        Line '  ```'
    } else {
        Line "  （未取得）"
    }
    if ($cfg.MapMem.Count -gt 0) {
        Line ""
        Line "MAP 内存区："
        Line '  ```'
        foreach ($m in $cfg.MapMem) { Line "  $m" }
        Line '  ```'
    }
    Line ""
}
Line "## 7. Application 接入情况"
Line ""
Line "| 检查项 | Debug | Release |"
Line "|---|---|---|"
Line "| application.c 进入编译清单 | $($cfgDebug.AppInList) | $($cfgRelease.AppInList) |"
Line "| application.c.obj 存在 | $($cfgDebug.AppObjExists) | $($cfgRelease.AppObjExists) |"
Line "| MAP 中作为链接输入（LOAD） | $($cfgDebug.AppLoadInMap) | $($cfgRelease.AppLoadInMap) |"
Line "| ELF 中 Application_* 符号数 | $($cfgDebug.AppSymCount) | $($cfgRelease.AppSymCount) |"
Line "| MAP 中被 GC 的 .text.Application_* 段数 | $($cfgDebug.AppDiscarded) | $($cfgRelease.AppDiscarded) |"
Line ""
Line "**说明**：静态审计只能判断“代码是否被编译 / 是否作为链接输入 / 符号是否被保留或回收”，**无法证明运行时调用链**。"
Line "符号保留不等于运行时一定被调用；符号被 GC 说明链接阶段已被丢弃（未被引用）。运行调用链需源码调用关系检查或运行测试证实。"
Line ""
Line "## 8. 测试状态"
Line ""
if ($testExes.Count -gt 0) {
    Line "已存在的测试可执行文件（未执行）："
    foreach ($t in $testExes) {
        Line "- ``$($t.FullName)``（$($t.LastWriteTime.ToString('yyyy-MM-dd HH:mm:ss'))）"
    }
} else {
    Line "本次审计未发现测试可执行文件；本次审计未验证测试。"
}
Line ""
Line "## 9. 结论"
Line ""
Line "- **$Verdict**"
if ($script:Failures.Count -gt 0) {
    Line "- 阻断项："
    foreach ($f in $script:Failures) { Line "  - $f" }
}
if ($script:Warnings.Count -gt 0) {
    Line "- 非阻断警告："
    foreach ($w in $script:Warnings) { Line "  - $w" }
}
if ($script:Notes.Count -gt 0) {
    Line "- 备注："
    foreach ($n in $script:Notes) { Line "  - $n" }
}
if ($script:Failures.Count -eq 0 -and $script:Warnings.Count -eq 0) {
    Line "- 所有有证据的检查项均通过。"
}
Line ""

# 写入报告
[System.IO.File]::WriteAllLines($reportPath, $L, (New-Object System.Text.UTF8Encoding($false)))

# =====================================================================
# 11. 控制台摘要
# =====================================================================
Write-Output ""
Write-Output "================ 构建审计摘要 ================"
Write-Output "审计时间 : $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')"
Write-Output "Git HEAD : $GitHead"
Write-Output "结论     : $Verdict"
Write-Output "Debug    源文件 : $($cfgDebug.SrcCount) 个 | ELF=$($cfgDebug.ElfExists) MAP=$($cfgDebug.MapExists)"
Write-Output "Release  源文件 : $($cfgRelease.SrcCount) 个 | ELF=$($cfgRelease.ElfExists) MAP=$($cfgRelease.MapExists)"
Write-Output "Debug    C=$($cfgDebug.CCmd -match '-O0' -and $cfgDebug.CCmd -match '-g3')  ASM=$($cfgDebug.AsmCmd -match '-O0' -and $cfgDebug.AsmCmd -match '-g3')  (期望 C/ASM 均 -O0 -g3)"
Write-Output "Release  C=$($cfgRelease.CCmd -match '-Os' -and $cfgRelease.CCmd -match '-g0')  ASM=$($cfgRelease.AsmCmd -match '-Os' -and $cfgRelease.AsmCmd -match '-g0')  (期望 C/ASM 均 -Os -g0)"
Write-Output "Application 符号保留: Debug=$($cfgDebug.AppSymCount) Release=$($cfgRelease.AppSymCount)（0=已被 GC）"
Write-Output "阻断项   : $($script:Failures.Count)"
Write-Output "非阻断   : $($script:Warnings.Count)"
Write-Output "报告     : $reportPath"
Write-Output "=============================================="
