# AGENTS.md

## 项目

小智（XiaoZhi）是基于 ESP-IDF 的 C/C++ 语音助手固件，支持多种芯片、开发板、显示屏、音频设备和网络传输。一次构建只会选中一块开发板的实现。

尽量使用 ESP-IDF `release/v6.1` 分支；最低支持 SDK 为 v6.0.1，不支持 IDF 5.x。优先使用该分支而不是 `v6.1` 标签（ESP32-C3 Wi-Fi 初始化失败问题，issue #2344）。切换 SDK 版本后，在 ESP-IDF 目录执行 `git submodule update --init --recursive`，source 其 `export.sh`，并在本项目执行 `idf.py fullclean` 后再构建。

## 架构

- `main/application.*`：主事件循环、协议生命周期和高层行为。
- `main/device_state_machine.*`：合法的运行时状态转换。
- `main/boards/common/`：`Board` 接口（`board.h`）、`DECLARE_BOARD`、可复用的硬件/网络辅助代码。
- `main/boards/**/`：各开发板的引脚、初始化和构建变体。
- `main/audio/`：编解码器、音频任务、音频引擎、唤醒词和队列。
- `main/protocols/`：与传输无关的 API，以及 WebSocket 和 MQTT/UDP 实现。
- `main/display/`、`main/led/`：可复用的 UI 实现。
- `main/mcp_server.*`：设备侧 MCP 工具与分发。
- `main/Kconfig.projbuild`：开发板与功能配置；`main/CMakeLists.txt`：源码、开发板目录、语言、字体和资源选择；`scripts/build.py`：构建的标准入口。

添加新实现前先阅读最接近的现有实现。把板级特有行为留在板级代码，不要放进核心模块。

## 必须遵守的规则

- 保留无关的 worktree 改动，让补丁保持聚焦。
- 一次构建必须通过 `DECLARE_BOARD(...)` 导出且只导出一个开发板工厂。
- 开发板 `config.json` 的 `type` 和每个构建的 `name` 属于 OTA 兼容性 API：保持唯一且发布后稳定，只能使用小写字母、数字、`.` 和 `-`（`scripts/build.py` 与 CMake 都会校验）。不要为了适配不同硬件修改现有开发板的引脚；应新增开发板或变体。
- 核心代码依赖 `Board` 接口，不能依赖具体开发板类或开发板的 `config.h`。
- 摄像头、背光、显示屏、LED、电池等能力都应视为可选。
- 通过 `Application::SetDeviceState()` 改变运行时状态；回调中修改应用状态要用 `Application::Schedule()`，因为回调可能不在主任务执行。
- 不要阻塞主事件循环或音频任务。使用有界队列，避免音频路径中反复进行大块内存分配。
- 共享消息语义放在 `Protocol` 中；修改其契约时要同时验证两种传输（WebSocket 与 MQTT/UDP）。
- 校验网络输入，维护 `cJSON` 的所有权。NVS key 属于持久化 API，修改时需要迁移。
- 目标芯片相关功能要用 Kconfig/组件规则保护；不要假设所有目标都有 PSRAM 或 S3/P4 资源。
- `main/` 使用 GNU C++23，关闭异常与 RTTI：禁止 `throw`、`try`/`catch`、`dynamic_cast`、`typeid`。可恢复的失败返回 `std::expected<T, E>`，调用 `value()` 前先检查。函数栈帧上限为 1536 字节（`-Werror=frame-larger-than=1536`），VLA 和 `alloca` 会报错。详见 `docs/code_style.md`。
- 不要手工编辑生成/第三方产物：`build/`、`releases/`、`managed_components/`、`components/`、`sdkconfig`、`sdkconfig.old`、`dependencies.lock`、`main/assets/lang_config.h`、`mmap_generate_*.h`。已跟踪的 `sdkconfig.defaults*`、板级 `sdkconfig.*` 文件和 `main/sdkconfig.rename` 属于源码。
- 只用仓库的 `.clang-format` 格式化改动过的 C/C++ 文件，不要对无关文件做大范围格式化。

## 开发板与配置

开发板选择是一条相互关联的链：

`main/boards/<board>/config.json` -> `scripts/build.py` -> `main/Kconfig.projbuild` -> `main/CMakeLists.txt`（`BOARD_DIR` 分支）-> 板级源码和 `config.h`。

新增开发板或变体时，更新链路上的每一环：Kconfig 条目、CMake `BOARD_DIR` 分支、唯一标识、芯片目标、flash/分区设置、唯一一个 `DECLARE_BOARD`，以及开发板文档。参照 `docs/custom-board.md`。

## 命令

先 source 目标 ESP-IDF 环境；构建需要 `IDF_PATH`。仓库里没有 `platformio.ini`，`pio run` 不可用，请使用 `scripts/build.py`。

```sh
source /path/to/esp-idf/export.sh
idf.py --version

python3 scripts/build.py --list-boards                    # 查看准确的开发板/变体名；可加 --json
python3 scripts/build.py <board-dir> --name <variant>     # 自动化中务必传 --name
python3 scripts/build.py <board-dir> --name <variant> --zip  # 同时生成 releases/v<version>_<full_name>.zip
python3 scripts/build.py all                              # 构建所有变体（很慢，通常由 CI 执行）

python3 -m unittest discover -s scripts/tests -v          # 主机侧测试
python3 -m unittest discover -s scripts/tests -p test_build.py -v  # 运行单个测试文件
clang-format -i <files>
clang-format --dry-run -Werror <files>
```

不传 `--name` 时，多变体开发板会在 TTY 下交互选择，非交互运行会以退出码 2 失败。`--language` 默认 `en-US`，与上次构建使用的语言无关；默认唤醒词随之决定，可用 `--wake-word <model>` 固定。发现/控制参数还有：`--list-languages`、`--list-wake-words`、`--list-boards --json`（同时列出可用的 `--build-options-json` 键）；CI 用 `--select-changed < changed-files.txt` 选择受影响的变体。

`--list-boards` 没有 ESP-IDF 也能运行，但会警告并假定 IDF 6.0 默认值。`--list-wake-words` 读取已解析的 ESP-SR 组件，因此若 `managed_components/` 为空，先执行 `idf.py reconfigure`。`test_mcp_server.py` 在主机上编译真实的 `main/mcp_server.cc`、`mcp_tools.cc` 和 `press_to_talk_mcp_tool.cc`；只有具备 C++23 编译器以及 cJSON、mbedTLS 头文件/库时才会运行，否则跳过（`MCP_CJSON_CFLAGS`/`MCP_CJSON_LIBS` 可覆盖默认路径和库）。

`build.py` 会重写 `sdkconfig`（旧文件移到 `sdkconfig.old`），且仅在芯片目标变化时清理。不要假定 `build/` 仍代表上一次构建的目标。

## 验证

- 仅改开发板：构建受影响的变体，并对改动过的硬件做冒烟测试。
- 修改核心、通用板级代码、音频、协议、显示、依赖、Kconfig 或 CMake：运行主机侧测试，并构建有代表性的芯片/网络路径。
- 修改协议：共享行为变更时同时验证 WebSocket 和 MQTT/UDP。
- 修改音频：验证采集、播放、唤醒/VAD、打断、重连以及适用的 AEC 模式。
- 修改 UI/资源：验证适用的无屏/OLED/LVGL 路径和分区大小。
- 始终说明测试过什么、哪些仍需要物理硬件。构建成功不等于硬件验证。

## 权威文档

- 概览与 SDK 策略：`README.md`
- 开发指南：`DevGuide.md`
- 开发板指南：`docs/custom-board.md`
- 音频设计：`main/audio/README.md`
- 代码风格与 C++ 运行时规则：`docs/code_style.md`
- 协议：`docs/websocket.md`、`docs/mqtt-udp.md`、`docs/mcp-protocol.md`
- 发布流程：`docs/releasing.md`（版本号来自 `PROJECT_VER`，`scripts/release.py` 已废弃）
- OTA/激活 HTTP 协议：`docs/ota.md`
- CI 矩阵：`.github/workflows/build.yml`

详细或易变的信息放在这些文件中，不要放进本文。只有某个子系统确实需要专门指引时，才添加嵌套的 `AGENTS.md`。
