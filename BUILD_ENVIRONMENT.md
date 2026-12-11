# BUILD_ENVIRONMENT（构建环境）

> 文档性质：说明本项目“源码仓库”与“构建产物目录”之间的关系、正式构建路径、工具链与历史目录职责，避免混淆源码与构建产物。

## 1. 仓库与构建目录的关系

| 路径 | 角色 | 说明 |
|---|---|---|
| `D:\NEW_STM\new_car\` | **源码仓库（Git）** | 只放源码、CMake 配置、文档、脚本、PC 测试源；不存放构建产物 |
| `D:\NEW_STM\new_car_build\` | **正式构建目录（Git 仓库外）** | 由 `VGT6/CMakePresets.json` 的 `binaryDir` 指向，存放 Debug / Release 构建产物与审计报告 |
| `D:\NEW_STM\new_car_build\audit\` | **自动审计报告目录** | 每次审计生成一份带时间戳的 Markdown 报告 |

> 关系：`new_car_build` 是仓库 `new_car` 的**兄弟目录**（都由 `VGT6/CMakePresets.json` 中 `${sourceDir}/../../new_car_build/VGT6/${presetName}` 推导得到），不在 Git 版本控制内。

## 2. Debug / Release 正式构建路径

| 配置 | 路径 |
|---|---|
| Debug | `D:\NEW_STM\new_car_build\VGT6\Debug` |
| Release | `D:\NEW_STM\new_car_build\VGT6\Release` |

构建命令（在 `VGT6/` 下执行，使用现有 CMake Presets）：

```powershell
cmake --preset Debug
cmake --build --preset Debug
cmake --preset Release
cmake --build --preset Release
```

## 3. 历史临时构建目录（只保留，不得清理）

以下目录是历史构建/验证产物，**只作为历史资料保留**，不得自动清理、移动或删除，也不得把其中的产物冒充正式构建结果：

| 路径 | 性质 |
|---|---|
| `D:\NEW_STM\_a2_build\` | A2 阶段临时构建/测试工作区（含手动 ARM 构建、PC 测试 exe、sizeof 探针、构建日志） |
| `D:\NEW_STM\build_verify\` | 早期构建验证目录（CMake/Ninja 构建日志 + 手动单文件构建） |

> 今后正式构建一律使用 `new_car_build`；临时验证目录仅作历史参照。

## 4. 工具链环境

| 工具 | 位置 / 版本 |
|---|---|
| CMake | `D:\gccmeizhaole\ucrt64\bin\cmake.exe`（在 PATH） |
| Ninja | `D:\gccmeizhaole\ucrt64\bin\ninja.exe` |
| ARM GCC | `arm-none-eabi-gcc`（前缀 `arm-none-eabi-`，在 PATH，位于 `D:\gccmeizhaole\ucrt64\bin`） |
| ARM GCC 版本 | 16.2.0（从 MAP/构建产物内嵌路径与 `cfg_debug.log` 记录） |
| 目标 MCU | STM32F407VGT6（cortex-m4 + fpv4-sp-d16 + hard float） |
| 工具链配置 | `VGT6/cmake/gcc-arm-none-eabi.cmake` |

> 工具链路径 `D:\gccmeizhaole\ucrt64\bin` 位于工作区之外，是当前机器的实际安装位置。脚本不写死该路径，而是通过 `arm-none-eabi-*` 前缀与 PATH 查找。

## 5. 哪些属于源码，哪些属于构建产物

| 类别 | 内容 | 是否纳入 Git |
|---|---|---|
| 源码 / 配置 / 文档 | `VGT6/`（`Core`、`Drivers`、`Modules`、`Application`、`cmake`、`CMakeLists.txt`、`CMakePresets.json`、链接脚本、启动文件）、`tests/`、`Docs/`、`scripts/`、根目录 `*.md` | 是 |
| 构建产物 | `VGT6/build/`、`new_car_build/`、`_a2_build/`、`build_verify/`、`*.elf`、`*.map`、`*.o`、`*.obj`、`*.hex`、`*.bin` 等 | 否（`.gitignore` 已忽略 `build/`、`*.elf`、`*.map`、`*.hex`、`*.bin`、`*.o`、`*.d`、`*.su`） |

## 6. 禁止事项

- 不得擅自清理、移动、删除 `_a2_build\`、`build_verify\` 等历史目录。
- 不得把临时目录产物当作正式构建结果。
- 不得在没有依据时新增 HAL 外设、硬件功能或 objcopy 规则。
