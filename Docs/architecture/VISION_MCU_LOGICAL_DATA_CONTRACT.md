# 视觉识别端与 STM32 逻辑数据契约（草案）

> 建议文件名：`Docs/architecture/VISION_MCU_LOGICAL_DATA_CONTRACT.md`
> 文档状态：草案（Draft），待审查批准后入库
> 适用基线：`3eb5b00b322249ace0e5b78c466e1a8d05639bd2`（`main`）

## 1. 目的与适用范围

【源码事实】本契约定义**视觉识别端（二维码识别）与 STM32（VGT6）之间的逻辑数据交换**，即：STM32 如何向视觉端下发“读取二维码”的请求，视觉端如何向 STM32 回传“解码成功/失败”的结果。

【设计约定】本契约**只定义逻辑层字段语义与生命周期**，不定义任何字节级物理传输协议（无帧头、无长度域、无校验域），不定义通信方式（不预设 UART/CAN/USB）、波特率、引脚、视觉模块型号。

【待确认】物理通信接口与协议在视觉硬件和接口条件明确后再设计（见第 8 节）。

## 2. 双向消息定义

### 2.1 STM32 → 视觉端（请求）

| 项 | 内容 |
|---|---|
| 消息名 | `READ_QR` 请求 |
| 承载方式 | 复用 `TaskAction`，以 `TaskAction.id == TASK_ACTION_READ_QR` 标识【源码事实 `task_state.h:94`】 |
| 关联字段 | `session_id`、`request_id` |
| 请求参数 | 无（当前代码未为 READ_QR 设置任何额外参数）【源码事实 `task_state.c:293-297`】 |

### 2.2 视觉端 → STM32（响应）

| 项 | 内容 |
|---|---|
| 成功消息 | `QR_DECODED`：`ExecutorEvent.id == EXEC_EVT_QR_DECODED`，携带原始任务码【源码事实 `executor.h:33`】 |
| 失败消息 | `QR_FAILED`：`ExecutorEvent.id == EXEC_EVT_QR_FAILED`，不携带任务码【源码事实 `executor.h:34`】 |
| 关联字段 | `session_id`、`request_id`（原样回传） |

## 3. 字段约束

### 3.1 请求字段（`TaskAction`，STM32 → 视觉端）

| 字段 | 数据类型 | 方向 | 必填 | 合法范围 | 生成者 | 所有者 | 生命周期 | 失效条件 |
|---|---|---|---|---|---|---|---|---|
| `id` | `TaskActionId`（枚举） | STM32→视觉端 | 是 | `TASK_ACTION_READ_QR` | TaskState | TaskState（透传给执行器） | `emit_async` 创建 → `start_async` 下发 | 收到响应/超时/FAULT 清理 `outstanding` |
| `session_id` | `uint32_t` | STM32→视觉端 | 是 | 非 0 | 外部调用方（Application 校验非零后透传） | 外部调用方 | `Application_Init` 写入，会话内不变 | 会话重建（`Application_Init` 新 session） |
| `request_id` | `uint32_t` | STM32→视觉端 | 是 | 非 0；同一 session 内单调不复用 | TaskState（`request_seq` 自增） | TaskState | `emit_async` 分配 → 回执匹配 | 回执匹配成功/超时/FAULT 清理 |

**`session_id` 约束**：

| 约束 | 状态 |
|---|---|
| 由外部调用方生成 | 【源码事实】`application.h:13`、`application.c:381-383,412` |
| 非零 | 【源码事实】`session_id==0` 被拒绝（`application.c:381-383`、`task_state.c:176-178`） |
| 新会话递增 | 【设计约定】外部调用方负责保证单调（`application.h:13`） |
| 会话期间不变 | 【源码事实】`Application_Init` 写入后会话内不改写（`application.c:412`） |
| 不随意复用旧编号 | 【设计约定】单调递增即天然不复用旧编号 |
| `uint32_t` 溢出策略 | 【待确认】不自行设计，交由外部调用方/平台层决定 |

> 【源码事实】其余 `TaskAction` 字段（`batch/item/target_item/position_code/color/zone/display_kind/display_ms`，`task_state.h:180-187`）对 READ_QR **均无意义**（`make_action` 清零后未再设置）。本契约**不新增字段**。

### 3.2 响应字段（`ExecutorEvent`，视觉端 → STM32）

| 字段 | 数据类型 | 方向 | 必填 | 合法范围 | 生成者 | 所有者 | 生命周期 | 失效条件 |
|---|---|---|---|---|---|---|---|---|
| `id` | `ExecutorEventId`（枚举） | 视觉端→STM32 | 是 | `EXEC_EVT_QR_DECODED` 或 `EXEC_EVT_QR_FAILED` | 视觉端 | 视觉端 | 解码完成后创建 → poll 回传 | 被 `drain_queue` 消费 |
| `session_id` | `uint32_t` | 视觉端→STM32 | 是 | 与请求一致（回传原值） | 视觉端（回传） | 视觉端 | 与请求同生命周期 | 回传后失效 |
| `request_id` | `uint32_t` | 视觉端→STM32 | 是 | 与请求一致（回传原值） | 视觉端（回传） | 视觉端 | 与请求同生命周期 | 回传后失效 |
| `qr_code[16]` | `char[16]` | 视觉端→STM32 | 条件必填（仅 `QR_DECODED`） | 15 字符 `XXX+XXX+XXX+XXX` + `'\0'` | 视觉端（解码结果） | 视觉端 | 仅成功响应携带 | 回传后失效 |
| `action` | `TaskActionId` | 视觉端→STM32 | 否 | — | — | — | — | — |
| `reason` | `uint8_t` | 视觉端→STM32 | 否 | — | — | — | — | — |

> 【源码事实】当前 **QR 响应契约不要求提供 `action` 与 `reason`**，其具体值**不参与 QR 响应处理**：QR 响应的边界校验读取的是 STM32 内部 `app->state.outstanding_action == TASK_ACTION_READ_QR`（`application.c:269-270, 278-279`），不回读执行器回报的 `ee->action`；`reason` 在 QR 失败入队时恒为 `0u`（`application.c:283`）。此结论仅限 QR 响应，不扩展为整个 Executor 抽象对 `action`/`reason` 的要求。

## 4. 任务码数据约束

### 4.1 文本格式

| 项 | 约束 | 依据 |
|---|---|---|
| 格式 | `XXX+XXX+XXX+XXX` | `task_code.h:30-33` |
| 有效字符数 | 15 | `task_code.c:61-68` |
| 缓冲区大小 | 16 字节（含结尾 `'\0'`） | `TASKCODE_TEXT_BUF_LEN = 16`（`task_code.h:33`） |
| 字符编码 | ASCII；12 位数字 `'0'..'9'` + 3 个 `'+'`（固定 index 3/7/11） | `task_code.c:71-79` |

> 【设计约定】结尾 `'\0'` 是 **MCU 侧逻辑缓冲区**（`TaskCode_ParseResult.raw[16]`、`ExecutorEvent.qr_code[16]`）的字符串终止要求，**不代表未来物理协议必须传输该字节**。物理层是否传输终止符由 A2-R4 协议设计决定，本契约不规定。

### 4.2 四组语义

| 组（段） | 语义 | 校验规则 |
|---|---|---|
| 组 0（第 1 段） | 第一批颜色 | 数字 `1..6`，同批三位不重复【源码事实 `task_code.c:138-171`】 |
| 组 1（第 2 段） | 第一批位置原始编码 | 任意 `0..9`，原样保存，**不校验** |
| 组 2（第 3 段） | 第二批颜色 | 数字 `1..6`，同批三位不重复 |
| 组 3（第 4 段） | 第二批位置原始编码 | 任意 `0..9`，原样保存，**不校验** |

> 【源码事实】位置位当前只保存原始数字（`task_data.c:74-77`），其**合法范围、到圆环/坐标的映射、是否允许重复**均未确认，不代表语义已确定。

### 4.3 pending 规则及其对执行许可的影响

| pending 项 | 含义 | 状态 |
|---|---|---|
| `TASKCODE_PENDING_CROSS_BATCH_RELATION` | 两批颜色之间的关系 | 待确认 |
| `TASKCODE_PENDING_POSITION_RANGE` | 位置数字合法范围 | 待确认 |
| `TASKCODE_PENDING_POSITION_REPEAT` | 位置数字是否允许重复 | 待确认 |

【源码事实】三者合并为 `TASKCODE_PENDING_RULES_MASK = 0x07`（`task_code.h:45-53`）。

【源码事实】执行许可门控（`application.c:231-235`）：
- `pending_policy == BLOCK` 且 `pending != NONE` → 回传 `QR_REJECTED` → `FAULT(RULE_NOT_CONFIRMED)`（终态，不可重试）。
- `pending_policy == ALLOW` → 继续执行。

> 【待确认】以上 pending 规则**均不得当作已确认规则**；真实比赛运行时的 `pending_policy`（BLOCK/ALLOW）取值待确认。

## 5. 双方职责

### 5.1 视觉端职责

- 处理二维码识别（光学采集 + 解码）。
- 解码成功：回传 `QR_DECODED`，携带原始文本（15 字符 + `'\0'`）。
- 解码失败：回传 `QR_FAILED`。
- 原样回传请求关联编号 `session_id`、`request_id`。
- **不做**任务码语义校验、不做 pending 判断（这些由 STM32 负责）。

### 5.2 STM32 职责

- 检查请求关联编号（`session_id`/`request_id`/在途动作三重边界校验，`application.c:248-284`）。
- 解析任务码（`TaskCode_Parse`）。
- 校验任务码（`TaskCode_Validate`：颜色范围、同批去重）。
- 构建 `TaskData`（`TaskData_Build`）。
- 执行 pending 门控。
- 决定状态机后续行为（接受 → 转移；失败 → 重试/耗尽；拒绝 → FAULT）。

## 6. 请求生命周期与异常处理

> 标注【已实现】= 当前源码已覆盖；【设计约定】= 逻辑契约层面的约定，不涉及新增代码。

| 场景 | 处理 | 归属 |
|---|---|---|
| 正常响应 | `QR_DECODED` + 合法 + 门控通过 → `QR_READ_OK` → 状态机转移 `MOVE_TO_RAW1` | 【已实现】`task_state.c:395-424` |
| 解码失败 | `QR_FAILED` → `QR_READ_FAIL` → 重试 → 耗尽 `FAULT(QR_RETRY_EXHAUSTED)` | 【已实现】`application.c:277-284`、`task_state.c:427-443` |
| 格式错误 | 解码成功但 `TaskCode_Parse` 失败 → 折叠为 `QR_READ_FAIL` | 【已实现】`application.c:216-219` |
| 语义错误 | `TaskCode_Validate`/`TaskData_Build` 失败 → 折叠为 `QR_READ_FAIL` | 【已实现】`application.c:220-229` |
| 超时 | 见下方“超时分支核查” | 【已实现】`task_state.c:715-754` |
| 取消 | `ABORT`/`ITEM_DROPPED`/`EXECUTOR_ERROR` → `enter_fault` 清理 `outstanding` | 【已实现】`task_state.c:259-269, 68-83` |
| 迟到响应 | FAULT 后 `outstanding_request_id==0`，迟到回执在 Application 边界 stale 丢弃 | 【已实现】`application.c:249-251` |
| 重复响应 | 首次推进后 `outstanding` 已换，重复 `rid` stale 丢弃 | 【已实现】`application.c:269-270` |
| 旧 session 响应 | `sid != 当前 session` → stale 丢弃 | 【已实现】`application.c:249-251` |
| 旧 request 响应 | `rid != 当前在途` → stale 丢弃 | 【已实现】同上 |

**超时分支核查（`task_state.c:715-754`）**：

【源码事实】`TaskState_Tick` 存在**两条超时分支，均进入 FAULT**，无一例外：

1. **全局超时**（`task_state.c:740-744`）：条件 `run_started && global_timeout_ms != 0u && (now_ms - run_start_ms) >= global_timeout_ms` → `enter_fault(GLOBAL_TIMEOUT)`。
2. **阶段超时**（`task_state.c:746-751`）：条件 `timeout_ms[state] != 0u && (now_ms - state_enter_ms) >= timeout_ms[state]` → `enter_fault(STATE_TIMEOUT)`。

`enter_fault`（`task_state.c:68-83`）统一执行：清 `outstanding` → `state=FAULT` → 置 `fault` → 输出 `STOP + DISPLAY(FAULT)`。

补充边界【源码事实】：
- `timeout_ms[x] == 0` 表示该项超时**禁用**；全局超时还需 `run_started == 1`。
- 终态 `DONE`/`FAULT` 在超时检查**之前**即 no-op 返回（`task_state.c:735-737`），不再触发超时。
- 时间差用无符号差比较（`(uint32_t)(now_ms - start)`），间隔 `< 2^32 ms` 时正确。

> 【设计约定】契约层面约定“请求必答”：视觉端收到 `READ_QR` 后必须回传 `QR_DECODED` 或 `QR_FAILED`；不回传即由 STM32 超时兜底。是否需要在物理链路上增加重传/心跳/去重，属 A2-R4 通信协议范畴，**不在本契约**。

## 7. 分层边界

【源码事实】四个层次严格区分，本契约只涉及第 ② 层：

| 层 | 内容 | 与本契约关系 |
|---|---|---|
| ① Application 内部接口 | `TaskEvent`（`task_state.h:198-204`）、`TaskAction`（`task_state.h:176-188`）、`ApplicationQueuedEvent`（`application.h:66-74`） | 进程内事件队列，非跨链路 |
| ② Executor 抽象接口 | `ApplicationExecutor`（`executor.h:65-85`）、`ExecutorEvent`（`executor.h:40-47`） | **本契约的落点** |
| ③ 未来物理通信协议 | 尚未存在 | A2-R4 设计，不在本契约 |
| ④ 底层物理收发驱动 | 尚未存在（无 UART/CAN/USB 驱动） | 不在本契约 |

> 【源码事实】`TaskEvent`、`TaskAction`、`ExecutorEvent` 均为**进程内/抽象层数据结构**，**不是**已确定的物理通信帧。不得将其直接描述为通信帧。

## 8. 后续工作边界

A2-R3 完成后（【设计约定】）：

- **不**立即设计字节级通信帧。
- **不**新增通信驱动。
- **不**配置 CubeMX。
- **不**预设 UART、CAN、USB 等通信方式、波特率或引脚。
- **不**预设视觉模块型号。
- 等视觉硬件和接口条件明确后，再启动 A2-R4 物理协议设计（以本契约为输入）。

---

## 附：内容来源与说明

**（1）来自源码事实的内容**：全部字段名、类型、合法范围、生成者/所有者、生命周期、异常处理路径（第 2/3/4/6 节的【已实现】项、第 7 节分层）。关键依据：`task_state.h`、`task_state.c`、`application.c`、`executor.h`、`task_code.{h,c}`、`task_data.{h,c}`，行号已随文标注。

**（2）属于设计约定的内容**：文档的“只定义逻辑层、不定义物理协议”边界、第 8 节后续边界、第 6 节“请求必答”约定、职责划分的文字表述（第 5 节）、`session_id` 的“新会话递增”“不随意复用”表述、`'\0'` 为 MCU 侧逻辑缓冲终止符的说明。这些是对现有代码语义的整理，不改变任何代码。

**（3）仍待确认的问题**：
1. 位置位合法范围、映射、是否允许重复（pending `POSITION_RANGE`/`POSITION_REPEAT`）。
2. 两批颜色关系（pending `CROSS_BATCH_RELATION`）。
3. 真实比赛运行时 `pending_policy` 取值（BLOCK/ALLOW）。
4. `session_id` 的 `uint32_t` 溢出策略（不自行设计，交外部调用方/平台层）。
5. 物理通信方式、引脚、波特率、视觉模块型号（均未确定）。
6. 是否引入结果细分码（当前 STM32 把“格式错/语义错”统一折叠为 `QR_READ_FAIL`）——本草案**未**引入。

**（4）是否发现上一轮报告需要纠正的地方**：无需纠正的硬错误。本草案对三点做了精度收窄：`action`/`reason` 的结论限定在“QR 响应契约不要求、其值不参与 QR 响应处理”（不扩展到整个 Executor）；`'\0'` 明确为 MCU 侧逻辑缓冲要求而非物理传输要求；超时分支按 `task_state.c:715-754` 实际行为核实为“两条分支均进入 FAULT”。
