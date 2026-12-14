# BUILD_AUDIT（自动构建审计）

> 文档性质：说明 `scripts/Invoke-BuildAudit.ps1` 的职责、检查项含义、判定标准与解读方法。

## 1. 脚本职责

- 脚本路径：`scripts/Invoke-BuildAudit.ps1`
- 只负责**审计**，不负责**构建**：不执行 cmake/ninja/gcc 编译，不修改构建产物，不执行 Git 写操作，不执行测试。
- 从真实构建产物采集证据：`CMakeCache.txt`、`build.ninja`、`compile_commands.json`、`VGT6.elf`、`VGT6.map`，以及 `arm-none-eabi-size/nm` 的输出。
- 每次执行生成一份**带毫秒时间戳 + GUID、绝不覆盖既有文件**的 Markdown 报告：`new_car_build/audit/BUILD_AUDIT_yyyyMMdd_HHmmss_fff_<guid>.md`。写入使用 `FileMode.CreateNew`（文件已存在则换新名重试），从根本上避免覆盖。

运行方式（PowerShell，在仓库根目录执行）：

```powershell
cd D:\NEW_STM\new_car
.\scripts\Invoke-BuildAudit.ps1
```

可选覆盖构建根目录（默认自动推导为仓库兄弟目录 `new_car_build`）：

```powershell
.\scripts\Invoke-BuildAudit.ps1 -BuildRoot "D:\NEW_STM\new_car_build"
```

## 2. 每项检查的含义

| # | 检查项 | 含义 | 证据来源 |
|---|---|---|---|
| 1 | Git 状态 | 当前 HEAD、分支、工作区是否有修改/未跟踪文件 | `git rev-parse` / `branch` / `status --porcelain` |
| 2 | 工具链环境 | Windows 版本、cmake/ninja/arm-none-eabi-gcc 版本与路径，size/nm 是否可用 | `cmake --version` 等 + `Get-Command` |
| 3 | 构建目录状态 | Debug/Release 的 CMakeCache/build.ninja/compile_commands.json 是否存在（**CMakeCache.txt / build.ninja 缺失记为 FAIL**，compile_commands.json 缺失记为 UNKNOWN）；ELF 与 MAP **分别**做新鲜度比较（源码与配置时间 vs 产物时间，仅时间戳） | 文件系统时间戳 |
| 4 | 编译参数 | **全部** C 命令与**全部** ASM 命令逐条校验：Debug C/ASM 应为 `-O0 -g3`，Release C/ASM 应为 `-Os -g0`；ASM 不得含 C 专用参数（`-std=`/`-Wall`/`-fdata-sections`/`-ffunction-sections`/`-fstack-usage`）；同一命令不得有冲突的优化级别或调试级别（识别 `-O`/`-O0`~`-O3`/`-Os`/`-Og`/`-Ofast` 与 `-g`/`-g0`~`-g3`/`-ggdb`） | `compile_commands.json` 中真实命令 |
| 5 | 源码清单 | 两套配置源文件按**规范化完整仓库相对路径**比较是否一致（非 basename）；关键业务文件是否进入清单 | `compile_commands.json` |
| 6 | ELF / MAP / 内存 | ELF/MAP 是否存在、大小/时间；`arm-none-eabi-size` 段统计；MAP 内存区定义；**区分** SRAM 静态变量 / CCMRAM / 堆预留 / 栈预留 | 文件系统 + `arm-none-eabi-size` + MAP |
| 7 | Application 接入 | 区分**已编译 / 已参与链接 / 最终 ELF 保留符号 / 运行时调用关系**四态；被 GC 的 `.text.Application_*` 仅统计 MAP「Discarded input sections」区域 | compile_commands + 文件 + MAP + `nm --defined-only` / `--undefined-only` |
| 8 | 测试状态 | 仅扫描仓库内 `tests/` 目录，报告测试 exe 存在与时间，**不执行** | 文件系统 |

## 3. PASS / WARN / FAIL / UNKNOWN 判定标准

判定优先级（先到先得）：**FAIL > UNKNOWN > WARN > PASS**。

| 结论 | 含义 | 触发条件（示例） |
|---|---|---|
| **FAIL** | 关键构建产物或关键配置缺失，或已执行的检查项明确不通过 | ELF/MAP 缺失；CMakeCache.txt / build.ninja 缺失；编译参数不符/冲突；Debug 与 Release 源清单不一致；关键源文件未进入清单 |
| **UNKNOWN** | 关键证据不足，无法得出 PASS/FAIL 结论 | 任一配置缺少/无法解析 `compile_commands.json`（无法校验编译参数与源清单）；构建目录完全不存在 |
| **WARN** | 存在非阻断性异常或无法证明的项 | ELF 或 MAP 时间早于源码或构建配置（无法证明产物最新）；nm/size 缺失导致某项跳过 |
| **PASS** | 所有有证据的检查项均通过，且无任何 UNKNOWN/WARN/FAIL | ELF/MAP/compile_commands 齐全且新鲜、C/ASM 参数符合预期、Debug/Release 源清单一致 |

> **脚本成功运行 ≠ 构建 PASS**。结论只反映“证据是否支持各项检查通过”，不代表运行正确。
> 不允许在缺少关键证据时得出 PASS；对无法确认的情况保持 UNKNOWN，不得为得到 PASS 而降低标准。

## 4. 自动审计不能证明的事情

- **不能证明运行时调用链**：`Application_*` 符号保留仅说明“代码未被 GC、被链接进 ELF”，不证明 `main.c` 运行时真的调用了 Application；符号被 GC 说明“链接阶段已被丢弃（未被引用）”。运行调用链需源码调用关系检查或运行测试。
- **不能证明硬件行为**：ELF 存在/链接成功 ≠ 上电运行正确、外设工作正常。
- **不能证明测试通过**：只报告仓库内 `tests/` 的测试 exe 存在，不执行、不判断对错。
- **不能替代人工审查**：脚本只做机械核对，不做语义正确性判断。
- **新鲜度仅基于时间戳，且不含头文件**：仅比较 ELF/MAP 与 `.c/.s` 源码及构建脚本的时间戳，**不解析 `.d` 依赖文件**，因此无法证明 `.h` 头文件依赖的新鲜度（该部分标记 UNKNOWN）。时间戳一致不代表产物绝对最新。

## 5. 如何解读报告

1. 先看报告顶部“本次结论”与第 9 节结论，结论优先级为 FAIL > UNKNOWN > WARN > PASS。
2. `FAIL` 优先处理“阻断项”列表；`UNKNOWN` 关注证据不足项；`WARN` 关注“非阻断警告”列表。
3. 第 3 节看 Debug/Release 的 ELF 与 MAP 新鲜度（分别判定 STALE/OK）；STALE 说明无法证明产物为最新；OK 仅表示时间戳一致（不含头文件依赖，不是完整新鲜度证明）。
4. 第 4 节核对编译参数（重点看 C/ASM 的 `-O`、`-g` 项），已逐条校验全部命令。
5. 第 6 节区分看待 SRAM 静态变量、CCMRAM、堆预留、栈预留，不把它们混为一个“实际 RAM 使用量”；CCMRAM 是内核紧耦合 RAM，DMA 不可访问。
6. 第 7 节看 Application 的“已编译 / 已参与链接 / 最终 ELF 保留符号 / 运行时调用关系”四态，四者含义不同。
