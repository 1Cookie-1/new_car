# 智能搬运机器人电控工程进度

> 文件性质：实际工程进度记录，不替代工程规划。
> 所属仓库：`1Cookie-1/new_car`
> 工程目录：`VGT6/`
> 目标 MCU：STM32F407VGT6
> 主线规划：`ENGINEERING_WORKFLOW.md`
>
> **记录原则**
> - 本文件记录实际发生的工作，不把计划写成完成。
> - 每次更新采用追加记录，保留历史，不静默覆盖旧记录。
> - 状态至少区分：待开始、进行中、已完成、待硬件验证、待确认、受阻。
> - 软件配置完成、软件构建通过、硬件实测通过是不同状态，必须分开记录。
> - 引脚、外设、供电和器件信息按当前具体任务逐项核对；不要求在开发开始前一次性完成整车硬件清点。
> - 遇到某个功能确实需要特定引脚或硬件时，再检查对应原理图、板级占用、器件资料和实物；未核实前不猜测、不接线、不上电。
> - 本文件不代替 `hardware_inventory.md` 中的硬件事实记录，也不代替 `ENGINEERING_WORKFLOW.md` 中的计划路线。

---

## 1. 当前总体状态

**当前阶段：阶段 3——纯软件基础模块（进行中；任务码/任务数据/任务状态机/Application 层已实现，A2 至 A2-R2.2 已完成对应实现、审查与修复；仍有未解决问题）**

| 阶段 | 内容 | 当前状态 | 说明 |
|---|---|---|---|
| 阶段 0 | 资料与硬件事实核查 | 持续进行 | 已有硬件清单；后续按当前任务逐项补充，不要求一次性查完 |
| 阶段 1 | 最小 MCU 工程建立 | 已完成（软件侧） | VGT6 工程已建立，时钟配置完成，Debug/Release 构建通过 |
| 阶段 2 | 底层硬件验证 | 待硬件验证 | SWD 引脚的软件配置已检查；尚未完成实物接线、上电、下载和外设实测 |
| 阶段 3 | 纯软件基础模块 | 进行中 | TaskCode/TaskData/TaskState/Application+Executor(PC 模拟) 已实现并完成 A2~A2-R2.2 审查修复；仍未硬件验证、main.c 未接入运行期、真实执行器未实现 |
| 阶段 4 | 底盘闭环与车道约束 | 待开始 | 依赖真实底盘、电机和反馈器件确认 |
| 阶段 5 | 机械臂与本体承载流程 | 待开始 | 依赖实际机械结构和执行器确认 |
| 阶段 6 | 感知、定位与动态原料区 | 待开始 | 依赖实际视觉/传感器方案和标定条件 |
| 阶段 7 | 放置精度与码垛 | 待开始 | 规则细节和实际机构/感知能力需逐项确认 |
| 阶段 8 | 整机任务状态机与系统集成 | 待开始 | 依赖前序模块逐步验收 |
| 阶段 9 | 比赛条件压力测试 | 待开始 | 需要整机和真实场地测试条件 |

## 2. 当前已完成的工程基础

### 2.1 工程与软件配置

- [x] 创建独立的新工程仓库 `1Cookie-1/new_car`，旧仓库 `1Cookie-1/car` 保留为只读参考。
- [x] 目标 MCU 确认为 STM32F407VGT6。
- [x] 使用 STM32CubeMX + CMake + ARM GCC 的工程路线。
- [x] 配置 HSE 8 MHz、PLL，SYSCLK/HCLK 168 MHz，PCLK1 42 MHz，PCLK2 84 MHz。
- [x] Agent 检查了时钟配置生成代码；软件侧配置与预期一致。
- [x] Debug 和 Release 构建均通过（本记录依据此前构建报告；并非本次重新构建）。
- [x] PA13/PA14 配置为 SWDIO/SWCLK；Agent 完成软件侧只读检查。
- [x] 完成新旧工程 Core 结构只读比较；结论是当前结构合理，无需为了减少文件数量而重构。
- [ ] 首次在目标开发板上下载并运行固件：待硬件接口、供电和调试连接核对后进行。
- [ ] ARM GDB / VS Code 专用调试配置：暂缓，计划在首次构建/下载调试需要时检查，不作为当前阶段阻塞项。

### 2.2 硬件验证边界

- 开发板：立创·梁山派「天空星」STM32 版本，PCB V1.0；MCU 实物丝印为 STM32F407VGT6。
- 当前参考原理图为 VET6 版本，作为同系列板级设计参考，不得称为 VGT6 原版原理图。
- 已有 SWD 软件引脚配置检查结果，但调试接口物理针脚、方向、供电脚性质及 ST-LINK 接线仍待核实。
- 开发板供电输入规格和实际供电路径尚未完成确认；未确认前不接电。
- 当前没有完成硬件上电、下载、外设或整车功能实测。

## 3. 阶段 3 当前实施安排

阶段 3 按工程规划推进纯软件模块。采用**逐项实施、逐项审查、逐项测试**的方式，不预先创建完整框架，不要求一次性确定所有外设和引脚。

### 当前第一个模块：任务码解析与校验

状态：**首个模块（任务码）已实现；后续 TaskData/TaskState/Application+Executor(PC 模拟) 也已实现，并经 A2 至 A2-R2.2 审查与修复。Application 层已接入 TaskCode/TaskData/TaskState，但 Application 尚未接入 `main.c` 运行期；尚未进行硬件验证。**

计划步骤：
1. 阅读比赛规则和工程规划中任务码的正式描述。
2. 先核实当前规则能确定的字段格式、颜色编码和已知含义。
3. 将规则未明确的内容列为待确认，不自行推断或写死。
4. 设计纯 C 数据结构、解析接口和错误分类。
5. 已建立独立 PC 测试目标，测试代码不进入 MCU 正式构建。
6. 已实现最小纯 C 模块，并完成代码审查与一次针对性修复。
7. Agent 报告 PC 单元测试 102 项断言全部通过，MCU Debug/Release 构建均成功；这些执行结果尚未由本轮独立环境重新复跑。

已知规则边界：
- 任务码格式为四组三位数，以 `+` 分隔。
- 第一组表示第一批三个物料的颜色及搬运顺序。
- 第二组表示第一批物料在粗加工区和暂存区的放置位置。
- 第三组表示第二批三个物料的颜色及搬运顺序。
- 第四组表示第二批物料在粗加工区的放置位置。
- 颜色编码：1 红、2 黄、3 蓝、4 绿、5 黑、6 浅蓝。
- 位置编码合法范围及区域位置映射需要以正式规则和进一步确认结果为准。
- 第二批暂存区码垛没有明确的独立位置编码，不得擅自补充映射。

### 2026-12-06：任务码解析与校验模块实现及修复审查

**本次完成**
- 新增 `VGT6/Modules/task_code/task_code.h` 与 `task_code.c`，实现 `TaskCode_Parse()` 格式解析和 `TaskCode_Validate()` 已确认语义校验。
- 新增 `tests/task_code/test_task_code.c` 与独立 `tests/task_code/CMakeLists.txt`；测试目标与 MCU 固件构建分离。
- 修改 `VGT6/CMakeLists.txt`，显式将 `task_code.c` 加入固件目标并增加模块头文件搜索路径。
- 首轮代码审查发现输入/输出重叠检测只覆盖固定 16 字节的问题；随后修复为使用调用方声明的 `text_capacity` 检测整个输入缓冲区。
- 修复提交 `07bb05e` 增加了容量大于 16 且 `result` 在输入缓冲区第 16 字节之后重叠的测试场景。
- 修复后的代码 Diff 已审查：重叠检测发生在 `memset(result, ...)` 之前；覆盖范围与接口契约一致；本轮未发现新的阻塞性问题。

**测试与构建（依据 Agent 提供的执行报告）**
- PC 单元测试：`checks=102 failures=0 ALL TESTS PASSED`。
- MCU Debug：构建成功，`DEBUG_BUILD_EXIT=0`。
- MCU Release：构建成功，`RELEASE_BUILD_EXIT=0`。
- 本次审查读取了 GitHub 提交及实际 Diff，但未在独立环境重新运行测试和构建；因此将以上结果记录为 Agent 报告，不等同于本轮独立复测。

**当前边界与遗留事项**
- 位置组合法范围、位置重复规则、两批颜色关系仍待正式规则/组委会确认；对应规则继续保留在 pending 掩码中。
- 第二批暂存区码垛映射仍未定义，不得从第四组推断。
- 任务码模块目前是纯软件模块，尚未接入 Application，也没有二维码扫描硬件链路。
- 尚未进行开发板上电、下载、摄像头/扫码器接入或现场二维码识别验证。

**下一步**
- 暂不扩大到二维码扫描或 Application 集成；先按阶段 3 的依赖与实际需求决定下一个纯软件模块。
- 后续接入任务流程前，再明确调用方如何处理 Parse 错误、Validate 错误及 pending 规则，确保非法数据不会驱动机械动作。

---

### 后续候选模块

以下仅为阶段 3 规划中的候选项，不表示已经开始或完成；实际顺序按依赖关系和当前需要调整：
- 通信协议纯解析与校验逻辑。
- 不依赖具体底盘类型的通用数学部分。
- （已实现：任务码解析校验、任务数据模型、任务状态机与 PC 模拟测试 —— 见 A2 及 A2-R1/R2/R2.1 记录。）

## 4. 按需核对硬件与引脚的执行规则

硬件信息采用“任务驱动、按需核对”：

1. 开始某项功能前，先列出该功能实际需要的硬件资源。
2. 如果是纯软件模块，且不依赖硬件，可以先在 PC 上设计和测试，不要求提前分配 MCU 引脚。
3. 如果功能需要 GPIO、TIM、UART、CAN、DMA 或其他外设，再核对该功能对应的原理图网络、板载占用、MCU 复用功能和实物接口。
4. 如果涉及接线、供电、下载或执行器动作，必须先核对该操作所需的电气规格和物理连接；未核实不得操作。
5. 每次只记录本次任务相关的新事实和待确认项，避免提前制作一份未经需求约束的全引脚分配表。

## 5. 最近一次进度记录

### 2026-12-06：阶段 3 启动与推进方式确认

**本次确认**
- 正式以 `Docs/competition/ENGINEERING_WORKFLOW.md` 为阶段路线，开始阶段 3：纯软件基础模块。
- 第一项候选工作为任务码解析与校验。
- 新建本文件作为实际工程进度记录，路径为 `Docs/competition/PROJECT_PROGRESS.md`。
- 用户明确要求逐步推进：遇到具体功能时再核对所需引脚、外设和硬件资料；不在项目刚开始时试图一次性完成所有硬件引脚规划。
- 不为了文件数量精简而调整当前 Core 目录。
- ARM GDB / VS Code 调试配置暂缓，等首次构建/下载确有需要时再检查。

**本次尚未完成**
- 任务码模块尚未完成接口设计、代码实现或 PC 单元测试。
- 尚未完成任何新的硬件接线、上电、下载或外设实测。

**下一步**
- 针对任务码解析与校验，先进行规则边界和最小接口设计审查；审查通过后再开始实现。

---

### 2026-12-06：任务码解析与校验模块设计阶段记录

**本次完成**
- 已依据比赛规则确认任务码为四组三位数字，以 `+` 分隔。
- 已确认颜色编码：1红、2黄、3蓝、4绿、5黑、6浅蓝。
- 已确认四组字段含义：第一批颜色顺序、第一批粗加工区与暂存区共用位置、第二批颜色顺序、第二批粗加工区位置。
- 已完成任务码解析与校验模块的设计讨论；建议采用同一组 `.c/.h` 文件中的两个独立函数：`TaskCode_Parse()` 负责格式解析，`TaskCode_Validate()` 负责已确认语义校验。
- 设计采用调用方提供缓冲区、固定长度输入、原始任务码副本、无动态内存和无硬件依赖。
- 校验报告设计为分别记录已确认规则结果、首个语义错误及待确认规则集合；待确认规则不作为普通错误。
- 已明确第二批暂存区目标不在当前解析数据中生成，不根据第四组或颜色关系推断。

**本次尚未完成**
- Agent 提出的最后接口细节仍待确认：Validate 对解析对象完整性检查的具体边界、只报告第一个语义错误的约定，以及待确认规则集合属于软件版本规则覆盖信息。
- 任务码模块尚未创建源码文件，尚未编码。
- 独立 PC 单元测试目录和测试代码尚未创建、构建或运行。
- 位置编号合法范围、位置重复规则、颜色去重及两批颜色关系仍待正式规则确认。

**文件变更**
- 本次进度更新仅记录设计状态；任务码源码和测试文件未创建。

**下一步**
- 在新对话中先核对本记录与 Agent 最终设计回复。
- 确认上述三个接口细节后，再授权 Agent 实现任务码模块和独立 PC 单元测试。
- 实现后由用户与助手逐项审查数据结构、函数逻辑、错误处理和测试覆盖；不因测试通过就直接认定无逻辑漏洞。

---

## 6. 后续追加记录模板

后续每次完成一个明确工作项，在本节末尾追加新记录，不覆盖上面的历史。

### YYYY-MM-DD：工作项名称

- **目标：**
- **本次完成：**
- **文件变更：**
- **测试/构建：**
- **硬件验证：**未涉及 / 待验证 / 已验证（附证据）
- **遗留问题：**
- **下一步：**

---

### 2026-12-06：TaskCode P0 测试补充与对象布局修正

**目标**
- 补齐 TaskCode 测试体系审查中识别出的 P0 覆盖缺口。
- 修正相邻边界测试中将字符数组存储强制转换为 `TaskCode_ParseResult *` 的对象存储方式问题。
- 不修改 TaskCode 核心实现、CMake、比赛规则或硬件配置。

**本次完成**
- 在 `tests/task_code/test_task_code.c` 中补充 6 个测试函数、36 条断言，覆盖解析检查顺序、完整性错误优先级、重叠检测方向及相邻边界、颜色边界、去重分支和 ASCII 数字边界。
- 将两种相邻边界场景改为使用真实结构体对象：一种为 `text` 数组在前、`TaskCode_ParseResult` 在后；另一种顺序相反。
- 新增两个具名测试结构体，并使用 `offsetof` 与 `_Static_assert` 在编译期验证成员偏移，确保当前测试编译环境中的成员布局确实紧邻。
- 本轮远端提交 `ec647a73313d91cbb392b6caddd61ea68898d1f9`（提交说明：`原来的测试改动`）仅修改 `tests/task_code/test_task_code.c`；已核对 GitHub 提交 Diff，未发现超出授权范围的文件变更。
- 误操作产生的 `tatus--short` 文件已由用户手动删除；该文件未包含在本轮提交 Diff 中。

**测试与构建（依据 Agent 执行报告）**
- PC 测试源文件与 `task_code.c` 使用主机编译器直接编译、链接成功。
- PC 单元测试：`checks=138 failures=0 ALL TESTS PASSED`，进程退出码为 0。
- 本轮仍因当前沙箱中 Ninja 派生进程的管道捕获问题，使用与 CMake 配置一致的参数直接调用 `cc.exe`；没有完成通过 `cmake --build` / Ninja 执行的正式 PC 构建验证。
- MCU Debug/Release 本轮执行的是增量构建检查，返回 `ninja: no work to do`；这不代表本轮进行了完整重新编译或全量重建。
- 上述编译和测试结果来自 Agent 执行报告；助手核对了提交 Diff，但未在独立环境复跑。

**硬件验证**
- 未涉及硬件；任务码仍未接入二维码扫描设备、Application 或真实比赛数据链路。
- 未进行开发板上电、下载或现场识别验证。

**遗留事项**
- CMake/Ninja 正式 PC 测试构建仍待在适合的环境中补验。
- MCU Debug/Release 全量重建仍待后续适当时机执行；不能将本轮增量检查记为全量构建通过。
- 位置范围、位置重复规则、两批颜色关系仍待确认；pending 规则维持原设计，不因本轮测试补充而改变。
- 第二批暂存区码垛映射仍未定义。
- TaskCode 尚未接入 Application，二维码扫描硬件和协议也尚未调查或实现。

**下一步**
- 结束 TaskCode P0 测试补充工作。
- 进入阶段 3 下一个候选工作：任务数据模型与已确认颜色映射设计。先做规则边界、数据结构和模块职责的只读设计审查，再决定是否编码；不提前扩展到二维码扫描硬件接入。

---

### 2026-12-07：TaskData 模块实现与测试

**目标**
- 实现阶段 3 任务数据模型（TaskData）与已确认颜色映射，并建立独立 PC 测试。

**本次完成**
- 新增 TaskData 模块 `VGT6/Modules/task_data/task_data.{h,c}` 及独立 PC 测试 `tests/task_data/`（测试目标与 MCU 固件构建分离）。
- 明确六种颜色枚举（红/黄/蓝/绿/黑/浅蓝，数值 1..6）及数字到颜色的映射。
- 第一批、第二批数据结构已建立：第一批颜色 + 粗加工区/暂存区共用位置；第二批颜色 + 仅粗加工区位置（第二批暂存区码垛无独立编码，未建模）。
- `TaskData_Build()` 内部调用 `TaskCode_Validate()`，不接收外部校验报告，不重复实现校验。
- 位置数字只原样保存，未推断位置范围、重复规则或圆环映射。
- 接入 `VGT6/CMakeLists.txt`（追加 task_data 源文件与头文件搜索路径）。

**测试与构建（依据 Agent 报告）**
- 新增 88 项断言，全部通过（`checks=88 failures=0 ALL TESTS PASSED`）。
- 原有 TaskCode 测试 138 项断言，全部通过（`checks=138 failures=0 ALL TESTS PASSED`）。
- ARM 独立编译（task_data.c、task_code.c，`-Wall -Wextra`）通过且无警告。
- MCU 完整构建因 `VGT6/build/Debug` 写权限问题受阻，不能记录为构建通过。

**硬件验证**
- 尚未进行硬件验证；TaskData 仍未接入 Application、二维码扫描或真实比赛数据链路。

**遗留事项**
- MCU 完整构建（Debug/Release）因预存在构建目录写权限问题未完成，待环境具备后补验。
- 位置范围、位置重复规则、两批颜色关系、第二批暂存区码垛映射仍待正式规则确认。

**下一步**
- 等待人工审查本记录与代码修正。
- 后续按阶段 3 依赖顺序推进下一个候选模块。

---

### 2026-12-08：TaskState ERR_OVERLAP 测试覆盖补齐

- 覆盖 `Init`：`ctx↔cfg`。
- 覆盖 `Event`：`ctx↔ev`、`ctx↔out`、`ev↔out`。
- 覆盖 `QR_READ_OK`：`task↔ctx->task`。
- 覆盖 `Tick`：`ctx↔out`。
- 覆盖 `ranges_overlap()` 的 `ua<=ub` 和 `ua>ub` 两个分支。
- 修改文件：`tests/task_state/test_task_state.c`。
- 测试结果：2110 checks，0 failures，ALL TESTS PASSED。
- 硬件验证：未涉及。
- 记录性质：PC 单元测试验证，不代表硬件实测。

---

### 2026-12-09：TaskState MCU CMake 集成与官方构建验证

- `VGT6/CMakeLists.txt` 加入 `Modules/task_state/task_state.c`。
- 加入 `Modules/task_state` 头文件搜索目录。
- Debug 和 Release 官方 CMake configure 均通过。
- Debug 和 Release 均通过 `--clean-first` 全量构建。
- 两种配置均生成 `VGT6.elf` 和 `VGT6.map`。
- `task_state.c.obj` 已进入固件构建目标。
- Debug：Flash 5052 B，RAM 1584 B。
- Release：Flash 3524 B，RAM 1584 B。
- 硬件验证：未涉及。
- 当前 `main.c` 尚未调用模块，Application 层运行期集成尚未完成。
- 不得将构建通过表述为整车功能完成或硬件验证通过。

---

### 2026-12-10：阶段三 A2——Application 层、Executor 抽象与 PC 模拟执行器实现

**目标**
- 依据 A1-R3 设计实现纯软件 Application 层、Executor 抽象接口、PC 模拟执行器，完成 Application 层 PC 自动化测试，并把 TaskCode/TaskData/TaskState 接入 Application。
- 完成用户授权的 TaskState 最小扩展：`TASK_EVENT_QR_REJECTED` 与 `TASK_FAULT_RULE_NOT_CONFIRMED`。

**本次完成**
- 新增 `VGT6/Application/executor.h`：Executor 抽象接口（`ApplicationExecutor` 函数指针表、`ExecutorEvent`、`ExecutorPollStatus`、`ExecSelfTestResult`）。
- 新增 `VGT6/Application/application.h/.c`：Application 层（`Application_ContextInit/Init/PostEvent/Tick/GetStatus`；事件队列内嵌 TaskData 值载荷与原始码快照；session/request/action 三重边界校验；pending 门控；自检独立状态；错误观测计数）。
- 新增 `VGT6/Application/executor_pc_sim.h/.c`：PC 模拟执行器（无全局态、`start_async` 值拷贝、脚本化注入成功/失败/QR/自检三态/overflow/internal error/ITEM_DROPPED/ABORT、各类失败注入）。
- 新增 `tests/application/test_application.c` 与 `tests/application/CMakeLists.txt`：Application 层独立 PC 系统测试（独立构建，不进固件）。
- 修改 `VGT6/Modules/task_state/task_state.h/.c`：最小扩展（仅上述两个枚举项 + `QR_REJECTED` 的 `check_ack→READ_QR→clear_outstanding→enter_fault(RULE_NOT_CONFIRMED)` 处理）。
- 修改 `tests/task_state/test_task_state.c`：新增 `test_qr_rejected()`。
- 修改 `VGT6/CMakeLists.txt`：固件目标加入 `Application/application.c` 与 `Application` 头文件目录（`executor_pc_sim.c` 不进固件）。

**测试与构建（本轮实际执行）**
- Application PC 测试：`checks=350 failures=0 ALL TESTS PASSED`（主机 GCC 直接编译运行）。
- 既有 PC 测试：TaskCode `138`、TaskData `88`、TaskState `2138`，全部 `0 failures`。
- ARM 直接编译（`arm-none-eabi-gcc -mcpu=cortex-m4 -mfpu=fpv4-sp-d16 -mfloat-abi=hard -Wall -Wextra`）：`application.c`、`task_state.c`、`task_data.c`、`task_code.c` 均编译通过、无警告。
- MCU 官方 CMake 构建（Debug/Release）：**官方 CMake/Ninja 构建受阻**（预存在 `VGT6/build` 目录归另一账户 SID ...-1003 所有、ACL 陈旧，进程无法写入 `CMakeCache.txt`/`.ninja_lock`；全新出树 configure 卡在 CMake「Detecting C compiler ABI info」，属沙箱匿名管道捕获限制；ACL 诊断脚本因缺少 `WRITE_DAC/WRITE_OWNER` 拒绝修复）。
- **MCU 手动全量构建（等价验证）通过**：按工具链文件与 `cmake/stm32cubemx/CMakeLists.txt` 的完整源文件/头目录/宏，用 `arm-none-eabi-gcc` 直接编译全部源（24 个 .c + 1 个 .s）并链接，Debug/Release 均生成 `VGT6.elf` 与 `VGT6.map`；`application.o` 已进入链接（map 含 `Application_*` 符号）。
  - Debug：Flash 5052 B，RAM 1584 B（与 2026-12-09 记录一致）。
  - Release：Flash 3524 B，RAM 1584 B（与 2026-12-09 记录一致）。
  - 注：`main.c` 尚未调用 Application，`--gc-sections` 会回收未被引用的 Application 代码，故 Flash/RAM 与上一轮一致，属预期。
- `git diff --check` 通过（无空白错误）。

**sizeof 实测**
- host GCC：`TaskColor=4 TaskData=32 TaskEvent=24 TaskAction=24 TaskActionBatch=52 TaskStateCtx=208 ExecutorEvent=36 ApplicationQueuedEvent=64 ApplicationEventQueue=516 ApplicationContext=808 Application_Snapshot=84`。
- ARM GCC（`arm-none-eabi-nm -S`）：`TaskColor=1 TaskData=12 TaskEvent=20 TaskAction=24 TaskActionBatch=52 TaskStateCtx=156 ExecutorEvent=32 ApplicationQueuedEvent=44 ApplicationEventQueue=356 ApplicationContext=576 Application_Snapshot=68`。
- 关键差异：ARM EABI 默认短枚举（枚举按可容纳取值的最小整型分配，`TaskColor{1..6}` 为 1 字节），故 ARM 侧明显小于 host x86（枚举=int=4 字节）。A1-R3 报告中的静态推算按 x86 假设给出（如 TaskData=32），ARM 实测为 12；以本实测为准。

**硬件验证**
- 未涉及；未烧录、未上电、未进行任何真实硬件操作；未实现真实执行器、未接入 HAL。

**遗留问题**
- MCU 官方 CMake 链接构建因预存在 build 目录权限 + 沙箱管道限制受阻；本轮以「ARM 直接编译四个改动/新增源文件」作为 ARM 兼容性证据。
- 真实执行器 `executor_real`、BSP、启动按键引脚、真实自检均待硬件确认后实现。
- 真实比赛 pending 许可取值仍待用户/组委会确认（本轮实现为可配置 `ALLOW/BLOCK`，默认 fail-closed）。

**下一步**
- 等待用户审查本轮实现与 diff。
- 环境具备（build 目录权限修复或换构建目录）后补做 MCU Debug/Release 官方全量构建。
- 硬件确认后再实现真实执行器与运行期接入 `main.c`（本轮未改 `main.c`）。

---

### 2026-12-10：阶段三 A2-R1——Application 最小范围修复

**提交：`2475a48`**

**目标**
- 依据 A2 首轮审查，做最小范围修复，不重构 Application，不扩大硬件接入范围。

**本次完成**
- `Application_Init` 重叠检查顺序：app/cfg 重叠检查提前到解引用 `cfg->exec` / 执行器函数指针之前，重叠立即返回 `APPLICATION_ERR_CFG_INVALID`；保留原错误分类与 ContextInit/magic 机制。
- Poll 契约校验（max=1）：明确 count 合法范围；`count > max`、`OVERFLOW + count!=max`、未知状态码识别为执行器契约违反并请求安全停止；异常时记录错误；STOP 失败记录 `stop_fail_count`；不复制 TaskState 故障状态机。
- PC 模拟执行器在途生命周期：`start_async` 拒绝覆盖仍有效的在途动作；动作完成/失败/取消后清除在途簿记；session_id/request_id/action 原样回传；重复/迟到回执仍可由低层 `InjectRaw` 构造；不引入全局运行状态。
- 新增 ABORT 集成测试：在途 MOVE 时触发 ABORT → FAULT(ABORT)、STOP 被调用、在途清理语义、迟到完成事件不能推进、STOP 失败计数；明确“软件 STOP ≠ 物理急停”。

**文件变更**
- `VGT6/Application/application.c`、`executor_pc_sim.c`、`executor_pc_sim.h`、`tests/application/test_application.c`。

**测试与构建（依据 Agent 报告）**
- Application PC：`checks=455 failures=0`。
- 既有 PC：TaskState `2138`、TaskData `88`、TaskCode `138`，全部 0 failures。
- ARM 手动编译 application.c 等通过；官方 CMake 构建受环境限制未完成。

**硬件验证**
- 未涉及。

**下一步**
- 等待 A2-R2 审查（不可恢复 Poll 异常须进入 TaskState 正式 FAULT）。

---

### 2026-12-10：阶段三 A2-R2——不可恢复执行器异常统一进入 TaskState FAULT

**提交：`b2fd525`**

**目标**
- 修复 A2-R1 审查问题：Application 检测到 Poll 契约违反/不可恢复错误后只调用 `stop()`，未进入 TaskState 正式故障、未阻止后续 START。本轮统一由 TaskState 管理故障。

**本次完成**
- TaskState 最小扩展：新增 `TASK_EVENT_EXECUTOR_ERROR` 与 `TASK_FAULT_EXECUTOR_ERROR`（与 ABORT、QR_RETRY_EXHAUSTED、RULE_NOT_CONFIRMED 区分，不复用）。
- 新增事件处理：`enter_fault(TASK_FAULT_EXECUTOR_ERROR)` → 清 outstanding、置 FAULT、输出 STOP + DISPLAY(FAULT)。
- Application：poll 异常统一经新增 `raise_executor_error()` 注入 `TASK_EVENT_EXECUTOR_ERROR`，由 TaskState 进入正式 FAULT，动作经 `dispatch_actions` 分发；删除 `request_safe_stop`；保留 `poll_error_count`/`contract_error_count` 分类；STOP 失败记 `stop_fail_count`。
- 终态语义：FAULT 下 START 被拒、迟到完成回执 stale、重复错误事件不覆盖故障信息、后续 Tick 不解除故障。Application 未另建故障状态机。

**文件变更**
- `VGT6/Modules/task_state/task_state.h/.c`、`VGT6/Application/application.c`、`tests/task_state/test_task_state.c`、`tests/application/test_application.c`。

**测试与构建（依据 Agent 报告）**
- TaskState `2183`、Application `541`、TaskData `88`、TaskCode `138`，全部 0 failures。
- ARM 手动编译 application.c/task_state.c/task_data.c/task_code.c 通过；手动全量链接 Debug/Release 均产出 `VGT6.elf`。

**硬件验证**
- 未涉及。

**下一步**
- 等待 A2-R2.1（在途 MOVE 期间 Poll 异常集成测试 + ARG/INTERNAL count 契约检查）。

---

### 2026-12-10：阶段三 A2-R2.1——测试加固

**提交：`0dc1772`**

**目标**
- 处理 A2-R2 审查发现的两个问题：缺在途 MOVE 期间 Poll 异常集成测试；ARG/INTERNAL 未检查 count==0。

**本次完成**
- 新增在途 MOVE 期间 Poll 异常 Application 集成测试（`test_poll_anomaly_during_move` 等）：MOVE_TO_QR 在途时注入 INTERNAL/契约异常，验证 FAULT(EXECUTOR_ERROR)、outstanding 清理、STOP、STOP 失败计数、后续 START 拒绝、后续 Tick 不解除、迟到 MOVE_DONE 被 stale 拒绝。
- Poll count 契约：ARG/INTERNAL 必须 count==0，非 0 视为契约违反；计数规则固定——ARG/INTERNAL 本身 → `poll_error_count++`，count 违反契约 → `contract_error_count++`（优先级 count>max → ARG/INTERNAL count!=0 → OVERFLOW count!=max → 未知状态码），同一异常只计一次；异常 poll 数据不入队、不当普通事件处理。
- PC 模拟执行器新增 `poll_force_event` 注入载荷（用于“异常 poll 数据不被处理”测试）。

**文件变更**
- `VGT6/Application/application.c`、`executor_pc_sim.c`、`executor_pc_sim.h`、`tests/application/test_application.c`。

**测试与构建（依据 Agent 报告）**
- Application `693`、TaskState `2183`、TaskData `88`、TaskCode `138`，全部 0 failures。
- ARM 手动编译 application.c（Debug/Release）通过、无警告；官方 CMake 构建未完成。

**硬件验证**
- 未涉及。

**下一步**
- 等待用户审查；后续按阶段 3 计划推进。

---

### 仍未解决事项（截至 A2-R2.1）

以下事项未被 A2-R2.1 审查通过所解决，不得据此将整个 A2 或阶段三标记为完成：

1. 官方 CMake Debug/Release 完整构建尚未在正常工程环境中完成验证（本轮及此前多轮均受环境限制，仅有手动 ARM 编译/链接作为等价验证）。
2. `main.c` 尚未完成 Application 的运行期接入；`application.c` 虽已进入固件构建目标，但 `main.c` 未调用 Application（已按实际源码核对）。
3. 真实执行器 `executor_real` 尚未实现；PC simulator 不能替代真实执行器。
4. BSP、HAL 外设接入和真实硬件自检尚待硬件资料与实物验证。
5. `classify_state_status()` 默认分支直接调用 `stop()`，没有检查返回值并累计 `stop_fail_count`。这是独立遗留问题，不属于 A2-R2.1 已修复范围（A2-R2.1 只修复了 Poll 异常路径）。
6. pending 真实比赛执行许可仍须按已确认规则处理，默认安全策略（BLOCK）不能擅自放宽。
7. 硬件引脚、时钟、器件和接口未知项，继续按实际证据维护。

**测试结果性质说明**：上表（Application 693 / TaskState 2183 / TaskData 88 / TaskCode 138）及 ARM 手动编译结果均为本轮 Agent 报告，不代表独立审查者亲自运行的结果；PC 测试不等同于硬件验证，手动 ARM 单文件/全量编译链接不等同于官方 CMake 构建通过。


---

### 2026-12-10：阶段三 A2-R2.2——契约异常路径 STOP 失败统计修复

**提交：`a18cf232f2f68e0ced2c99812e45078f819d288c`**

**目标**
- 修复 `classify_state_status()` 默认分支调用 Executor `stop()` 时未检查返回值、未累计 `stop_fail_count` 的问题。
- 严格限定为 Application 单文件最小修复，不改变 TaskState、Executor 接口或其他 STOP 路径。

**本次完成**
- 在 `VGT6/Application/application.c` 的 `classify_state_status()` 默认分支中，将无返回值检查的 `stop()` 调用改为检查返回值。
- 当 `app->exec->stop(app->exec_ctx) != 0` 时，增加 `app->err.stop_fail_count`。
- 保留 `app->err.contract_error_count++` 和原有 fail-closed 停止调用。
- `classify_state_status()` 继续保持 `static`；未新增测试缝，未改变其他 STOP 路径。
- 本次提交仅修改 `VGT6/Application/application.c`。

**测试与构建（依据 Agent 执行报告）**
- Application PC 测试：693 checks，0 failures。
- TaskState PC 测试：2183 checks，0 failures。
- TaskData PC 测试：88 checks，0 failures。
- TaskCode PC 测试：138 checks，0 failures。
- 主机 GCC 直接编译运行，报告称使用 `-Wall -Wextra` 且无警告。
- 本轮未执行 ARM 编译；官方 CMake Debug/Release 构建也未在本轮执行。
- 上述测试结果来自 Agent 执行报告，助手审查了所提供的完整 Diff，但未在独立环境重新运行。

**测试覆盖边界**
- `classify_state_status()` 默认分支在当前 Application 公开 API 下没有直接单元测试覆盖；本轮没有为此引入测试缝。
- 现有测试通过不代表该防御性分支已被直接覆盖，也不代表 STOP 在真实硬件上必然成功。

**硬件验证**
- 未涉及；未烧录、未上电、未进行真实执行器或硬件安全停止验证。

**遗留事项状态修订**
- 原“仍未解决事项（截至 A2-R2.1）”第 5 项：`classify_state_status()` 默认分支未检查 STOP 返回值并累计 `stop_fail_count`，现已由 A2-R2.2 修复。该历史记录保留，用于准确反映 A2-R2.1 当时的状态。
- 其余事项继续有效：官方 CMake Debug/Release 完整构建仍待正常工程环境补验；`main.c` 尚未接入 Application 运行期；真实执行器、BSP、HAL 外设接入和真实硬件自检仍待硬件资料与实物确认；pending 真实比赛执行许可仍须按已确认规则处理；硬件引脚、时钟、器件和接口未知项继续按证据维护。

**下一步**
- 阶段 3 继续推进纯软件模块。建议先设计视觉/二维码识别端到 MCU 的逻辑数据契约，再根据审查通过的数据契约设计通信协议纯解析与校验；物理通信接口、引脚和外设选择暂不预设。

---

### 2026-12-15：Application / Executor / main.c 最小架构审查

**审查范围**
- 只读检查当前默认分支中的 `VGT6/Application/application.c/.h`、`VGT6/Application/executor.h`、`VGT6/Application/executor_pc_sim.c`、`VGT6/Core/Src/main.c`，并对照本文件与 `Docs/competition/ENGINEERING_WORKFLOW.md`。
- 本次未修改固件源码、CubeMX 生成文件或构建配置。

**当前已具备**
- TaskCode、TaskData、TaskState 已接入 Application；Application 负责任务数据解析/构建、事件队列、状态机调用、动作分发和状态快照。
- Executor 抽象接口已定义；Application 通过函数指针接口与具体执行器隔离，不直接依赖 HAL。
- PC 模拟执行器与 Application 独立测试目标已存在，PC 模拟执行器不进入 MCU 固件目标。
- Application 已加入 MCU CMake 固件目标；此前进度记录的 ARM 手动全量编译/链接结果仍作为已有构建证据。本次未重新运行测试或构建。

**审查发现**
- `main.c` 当前仍只有 HAL 初始化、系统时钟配置、GPIO 初始化和空主循环；没有调用 `Application_ContextInit()`、`Application_Init()` 或 `Application_Tick()`。
- 因此，Application 目前是已实现并纳入固件构建的模块，但尚未形成 MCU 运行期调用链；不能称为整套固件应用已运行。
- 真实执行器、BSP/HAL 外设驱动和真实自检尚未实现。Application 的运行期接入需要一个符合 Executor 契约的实际 MCU 执行器，不能把 PC simulator 直接当作真实硬件实现。
- Executor 的 `stop()` 是软件停止请求，不等于物理断电或硬件急停；真实安全策略仍须由具体驱动器、供电和硬件方案验证。
- pending 规则的真实比赛执行许可仍须保持默认 BLOCK，未获得规则确认前不得放宽。

**完成度判断**
- 纯软件基础模块与 Application/Executor 抽象：已实现；历史 PC 测试报告为 Application 693、TaskState 2183、TaskData 88、TaskCode 138 checks，均为 0 failures（依据此前 Agent 执行报告，本次未复测）。
- 软件架构边界审查：本次已完成最小范围审查，未发现需要立即推翻现有分层的证据。
- MCU 运行期集成：未完成（main.c 尚未接入）。
- 真实执行器、BSP/HAL、硬件自检和整车闭环：未完成，依赖实物与器件资料。
- 不给整个项目编造单一百分比：软件模块实现、固件运行期集成、硬件实测和整车验收是不同维度，当前没有统一可量化的分母。

**硬件事实补充**
- 用户说明开发板此前已测试过，电脑能够连接；本记录将其作为用户报告的连接事实。
- 该信息不等于已验证当前固件下载运行、外设功能或电机驱动；本轮不重复安排 ST-LINK 连通性测试。

**下一步**
1. 暂停扩大纯软件架构设计，不新增没有当前硬件需求支撑的空模块。
2. 从实际底盘执行链路开始：先核对一个电机与对应驱动器的型号、接口和电气规格，再决定所需 PWM/方向/编码器资源。
3. 根据已确认的电机驱动方案实现第一个真实执行器功能单元；之后再把该执行器接入 Application，并完成 main.c 运行期集成。
4. 每次只按当前功能核对所需原理图、引脚和器件资料；接线与上电前先核对供电、极性和逻辑电平。



---

### 2026-12-16：电机 A 通道硬件准备与 TIM2 PWM 配置

**目标**
- 为底盘第一个电机控制通道建立最小硬件连接和 MCU 外设配置；优先推进软件工程，不因暂时没有示波器验证而停止其他工作。

**本次完成**
- 已确认当前控制对象为 JGB37-520 电机（产品规格记录：12 V、30:1 档；额定电流 0.65 A，堵转电流 2.4 A）。
- 用户已完成电机 A 通道与 TB6612 模块的控制侧接线：
  - 电机两根动力线接 TB6612 的 AO1/AO2。
  - PWMA → 开发板 A00（对应 PA0 / TIM2_CH1）。
  - AIN1 → B00（对应 PB0）；AIN2 → B01（对应 PB1）。
  - STBY → B12（对应 PB12）。
  - TB6612 逻辑 VCC → 开发板 3.3 V；逻辑 GND → 开发板 GND。
  - VM 动力电源暂未连接；B 通道和编码器信号暂未接入。
- VGT6.ioc 已配置 PA0 为 TIM2_CH1 PWM Generation CH1，PB0/PB1/PB12 为 GPIO 输出；相关用户标签为 MOTOR_A_PWM、MOTOR_A_IN1、MOTOR_A_IN2、MOTOR_DRIVER_STBY。
- TIM2 配置：APB1 定时器时钟按当前时钟树为 84 MHz，PSC=83、ARR=49、向上计数、PWM mode 1、CH1、初始 Pulse=0、极性 High、Clock Division DIV1。理论 PWM 频率为 20 kHz；该值是根据软件时钟配置计算的预期值，不是示波器实测值。
- tim.c 中已生成 TIM2 PWM 初始化和 PA0 复用推挽输出配置；gpio.c 中 PB0/PB1/PB12 初始化为低电平、推挽输出、无上下拉、低速。
- 用户在 VS Code 中完成 VGT6 Debug 构建，日志报告 VGT6.elf 链接成功，退出码为 0；报告的占用为 Flash 9236 B、RAM 1656 B。此项记录为用户提供的构建日志结果，本次进度更新未重新执行构建。
- 已检查当前 main.c：目前只调用 MX_GPIO_Init() 和 MX_TIM2_Init()，没有调用 HAL_TIM_PWM_Start()，也没有设置非零比较值。因此目前属于“CubeMX 配置与构建完成”，尚未启动 PWM 输出。
- 用户决定将示波器实际波形检查列为后续事项，当前不为学习示波器操作投入大量时间；这不影响先推进软件接口和其他可独立完成的工作。

**文件变更**
- 本次仅更新 Docs/competition/PROJECT_PROGRESS.md；未修改固件源码、CubeMX 配置或构建文件。

**测试/构建**
- Debug 构建：依据用户提供的 VS Code 构建日志，构建和链接成功。
- PWM 实际输出：未验证；当前代码尚未启动 PWM。
- 硬件动力测试：未进行；VM 未连接，电机未运行。

**电气风险与边界**
- 用户提供的电机规格中，堵转电流为 2.4 A；TB6612FNG 芯片资料给出的单通道绝对最大输出电流为 1.2 A。堵转电流高于芯片绝对最大值，不能据此认定该驱动器可安全承受电机堵转或启动异常电流。
- 额定电流 0.65 A 与芯片工作范围参数的比较不能单独证明整块模块在实际散热、启动和机械负载条件下安全可用。
- 在驱动器适配、供电限流和接线回流路径完成必要核对前，VM 保持断开，不进行带负载动力测试或堵转测试。
- PWM 的示波器/逻辑分析仪实测暂缓，后续在需要进行驱动器硬件联调前补做；不得将理论频率或编译成功写成实测通过。

**遗留事项**
- 尚未调用 HAL_TIM_PWM_Start()，尚未设置测试占空比，PA0 当前没有由本程序主动输出 PWM。
- PWM 实际频率、占空比和电平尚未通过仪器测量。
- TB6612 模块与该电机的启动/堵转电流适配、动力电源限流和实际模块散热条件仍待评估。
- 电机方向控制、BSP 电机接口、真实 Executor 适配和 Application 运行期集成尚未实现。
- 编码器 A/B 相尚未接线或配置；速度反馈、闭环控制和 PID 均未开始。

**下一步**
- 先推进软件侧：依据现有 ApplicationExecutor 契约，审查并设计最小电机 BSP/真实执行器接口，避免把 HAL 细节或比赛业务塞入不合适的层；先完成可独立审查和构建的软件部分。
- 将 PWM 实际波形检查保留为后续硬件联调事项，在接入驱动器动力电源前完成必要验证。
- 在任何电机动力测试前，先解决 TB6612 与电机峰值/堵转电流的适配和供电保护问题。
