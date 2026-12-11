# BUILD_AUDIT（自动构建审计）

> 文档性质：说明 `scripts/Invoke-BuildAudit.ps1` 的职责、检查项含义、判定标准与解读方法。

## 1. 脚本职责

- 脚本路径：`scripts/Invoke-BuildAudit.ps1`
- 只负责**审计**，不负责**构建**：不执行 cmake/ninja/gcc 编译，不修改构建产物，不执行 Git 写操作。
- 从真实构建产物采集证据：`CMakeCache.txt`、`build.ninja`、`compile_commands.json`、`VGT6.elf`、`VGT6.map`，以及 `arm-none-eabi-size/nm/objdump` 的输出。
- 每次执行生成一份**带时间戳、不覆盖**的 Markdown 报告：`new_car_build/audit/BUILD_AUDIT_yyyyMMdd_HHmmss.md`。

运行方式（PowerShell）：

```powershell
cd D:\NEW_STM\new_car
.\scripts\build\Invoke-BuildAudit.ps1
```

可选覆盖构建根目录（默认自动推导为仓库兄弟目录 `new_car_build`）：

```powershell
.\scripts\build\Invoke-BuildAudit.ps1 -BuildRoot "D:\NEW_STM\new_car_build"
```

## 2. 每项检查的含义

| # | 检查项 | 含义 | 证据来源 |
|---|---|---|---|
| 1 | Git 状态 | 当前 HEAD、分支、工作区是否有修改/未跟踪文件 | `git rev-parse` / `branch` / `status --porcelain` |
| 2 | 工具链环境 | Windows 版本、cmake/ninja/arm-none-eabi-gcc 版本与路径，size/nm/objdump 是否可用 | `cmake --version` 等 + `Get-Command` |
| 3 | 构建目录状态 | Debug/Release 的 CMakeCache/build.ninja/compile_commands.json 是否存在及时间 | 文件系统 |
| 4 | 编译参数 | Debug C/ASM 应为 `-O0 -g3`，Release C/ASM 应为 `-Os -g0`；ASM 不得含 C 专用参数；同一命令不得有冲突优化级别 | `compile_commands.json` 中真实命令 |
| 5 | 源码清单 | 两套配置源文件数量与列表、是否一致、关键业务文件是否进入清单 | `compile_commands.json` |
| 6 | ELF / MAP / 内存 | ELF/MAP 是否存在、大小/时间；`arm-none-eabi-size` 段统计；MAP 内存区；HEX/BIN 是否生成 | 文件系统 + `arm-none-eabi-size` + MAP |
| 7 | Application 接入 | application.c 是否进清单、obj 是否存在、是否作为链接输入、`Application_*` 符号是否保留、`.text.Application_*` 是否被 GC | compile_commands + 文件 + MAP + `nm` |
| 8 | 测试状态 | 仅报告测试 exe 存在与时间，**不执行** | 文件系统 |

## 3. PASS / WARN / FAIL / UNKNOWN 判定标准

| 结论 | 含义 | 触发条件（示例） |
|---|---|---|
| **PASS** | 有证据的检查项全部通过 | ELF/MAP/compile_commands 齐全、C/ASM 参数符合预期、Debug/Release 源清单一致 |
| **WARN** | 存在未验证项或非阻断性异常 | 某工具（nm/size）缺失导致某项跳过；HEX/BIN 未生成（仅报告） |
| **FAIL** | 关键构建产物缺失、配置不符合要求、或检查失败 | ELF/MAP/compile_commands 缺失；编译参数不符；Debug/Release 源清单不一致 |
| **UNKNOWN** | 证据不足 | Debug/Release 均无 compile_commands.json |

> **脚本成功运行 ≠ 构建 PASS**。结论只反映“证据是否支持各项检查通过”，不代表运行正确。

## 4. 自动审计不能证明的事情

- **不能证明运行时调用链**：`Application_*` 符号保留仅说明“代码未被 GC、被链接进 ELF”，不证明 `main.c` 运行时真的调用了 Application；符号被 GC 说明“链接阶段已被丢弃（未被引用）”。运行调用链需源码调用关系检查或运行测试。
- **不能证明硬件行为**：ELF 存在/链接成功 ≠ 上电运行正确、外设工作正常。
- **不能证明测试通过**：只报告测试 exe 存在，不执行、不判断对错。
- **不能替代人工审查**：脚本只做机械核对，不做语义正确性判断。

## 5. 如何解读报告

1. 先看报告顶部“本次结论”与第 9 节结论。
2. `FAIL` 优先处理“阻断项”列表；`WARN` 关注“非阻断警告”列表。
3. 第 4 节核对编译参数是否与预期一致（重点看 C/ASM 的 `-O`、`-g` 项）。
4. 第 7 节看 Application 是否“参与编译/链接”与“符号是否被保留/回收”，二者是不同结论。
5. 第 6 节看 ELF/MAP 大小与 `arm-none-eabi-size`，FLASH/RAM/CCMRAM 以 MAP 内存区与链接输出为准。
