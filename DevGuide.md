# XiaoZhi-ESP32 二次开发指南

> 基于项目 `78/xiaozhi-esp32` v2.6.0（commit `71add187`）源码通读整理  
> 目标：以 **ESP32-C3 Pro Mini** 为例，讲清楚"从零到能改功能"的完整路径  
> 适用框架：ESP-IDF 6.1 / C++ / MCP 架构的 AI 语音固件

---

## 目录

1. [项目全景：这套代码是怎么组织的](#1-项目全景)
2. [核心机制：一套代码跑 138 种板子](#2-核心机制)
3. [第一阶段：环境搭建与第一次编译](#3-第一阶段环境搭建与第一次编译)
4. [第二阶段：为你的板子建立板型目录](#4-第二阶段为你的板子建立板型目录)
5. [第三阶段：引脚定义与接线配置](#5-第三阶段引脚定义与接线配置)
6. [第四阶段：功能开发——代码应该写在哪里](#6-第四阶段功能开发代码应该写在哪里)
7. [第五阶段：编译、烧录、调试（完整命令集）](#7-第五阶段编译烧录调试完整命令集)
8. [第六阶段：常见问题与解决办法](#8-常见问题与解决办法)
9. [附录：路径速查表](#9-附录)

---

## 1. 项目全景

### 1.1 一句话理解

这是一个 **基于 MCP 协议的 AI 语音对话固件**：ESP32 采集麦克风音频 → 通过 WebSocket/MQTT 发给云端大模型 → 收到回复后 TTS 播放；同时设备端暴露一组 **MCP 工具**（Tool）给大模型调用，实现"让 AI 控制硬件"（音量、屏幕、LED、GPIO、电机……）。

### 1.2 顶层目录

```
xiaozhi-esp32/
├── main/                      ← 全部应用源码（1697 文件，核心）
│   ├── main.cc                ← 程序入口 app_main()
│   ├── application.cc/.h      ← 应用主流程、状态机、事件循环（56KB）
│   ├── mcp_server.cc/.h       ← MCP 工具服务器（工具注册/调用）
│   ├── mcp_tools.cc           ← 通用 MCP 工具的实现
│   ├── boards/                ← 板型层（138 个板型目录 + common 基类）
│   ├── audio/                 ← 音频：codec、引擎（AFE/Lite）、唤醒词、demuxer
│   ├── display/               ← 显示：OLED / LCD / LVGL / EPD / 表情
│   ├── led/                   ← LED：单色 / GPIO / 灯环
│   ├── protocols/             ← 通信协议：WebSocket / MQTT+UDP
│   ├── notify/                ← 通知音播放器
│   ├── assets/                ← 内嵌资源（提示音、语言配置）
│   ├── settings.cc / ota.cc / system_info.cc / device_state_machine.cc
│   ├── CMakeLists.txt         ← 源文件清单（哪些 .cc 参与编译）
│   └── Kconfig.projbuild      ← 板型/功能选择菜单
├── partitions/                ← 分区表（v1/、v2/，含 4m/8m/16m）
├── scripts/                   ← 构建/资源生成脚本
├── docs/                      ← 文档与图片
├── sdkconfig.defaults*        ← 各芯片的默认配置
└── CMakeLists.txt             ← 工程入口（project(xiaozhi)）
```

### 1.3 技术栈要点

| 项    | 值                                               |
| ---- | ----------------------------------------------- |
| SDK  | ESP-IDF 6.0.1+（推荐 6.1，5.x 不再支持）                 |
| 语言   | C++17（`std::expected`、`std::variant`）           |
| 通信   | WebSocket / MQTT + UDP，Opus 音频流                 |
| 语音   | ESP-SR 离线唤醒、AEC、声纹识别                            |
| 显示   | OLED(SSD1306)、LCD、LVGL、电子纸、RoboEyes 表情          |
| 扩展   | 设备端 MCP + 云端 MCP                                |
| 支持芯片 | ESP32 / C3 / C5 / C6 / S3 / P4 / S31（171 个编译变体） |

---

## 2. 核心机制

理解这三件事，就理解了整个项目。**这是二次开发的基础。**

### 2.1 板型 = 一个目录 + 一个宏

- 每个板型在 `main/boards/<厂商>/<板型>/` 下放 3~4 个文件
- `Kconfig.projbuild` 里用 `choice BOARD_TYPE` 列出所有板型，每个对应一个 `CONFIG_BOARD_TYPE_xxx`
- `main/CMakeLists.txt` 里用 `if(CONFIG_BOARD_TYPE_xxx) set(BOARD_DIR "...")`，然后：
  ```cmake
  file(GLOB BOARD_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/boards/${BOARD_DIR}/*.cc)
  ```
  **只编译被选中板型的源码**——这是"留着其他板型不影响固件"的原因。

### 2.2 抽象基类 + 注册宏（关键设计）

- `main/boards/common/board.h` 定义抽象基类 `Board`，内含纯虚函数：  
  `GetAudioCodec()` / `GetDisplay()` / `GetNetwork()` / `StartNetwork()` / `GetLed()` / `SetPowerSaveLevel()` / `GetBoardJson()` …
- 每个板型实现一个子类（如 `XminiC3Board : public WifiBoard`），在文件末尾用宏注册：
  ```cpp
  DECLARE_BOARD(XminiC3Board);   // 展开成 void* create_board() { return new XminiC3Board(); }
  ```
- 上层 `application.cc` 只通过 `Board::GetInstance()` 拿接口，**完全不知道底层是什么板子**。

这就是"应用与硬件解耦"的核心：**你在板型目录里提供硬件，在公共层写应用逻辑。**

### 2.3 启动流程

```
app_main()                          main/main.cc:14
  └─ nvs_flash_init()               初始化存储
  └─ Application::Initialize()      application.cc:66
       ├─ Board::GetInstance()      创建你的板级对象 → 构造函数初始化所有外设
       ├─ board.GetDisplay() → SetupUI()
       ├─ board.GetAudioCodec() → audio_service_.Initialize/Start()
       ├─ mcp_server.AddCommonTools()   注册通用工具
       ├─ board.SetNetworkEventCallback(...)
       └─ board.StartNetwork()
  └─ Application::Run()             application.cc:195，事件循环，永不返回
```

### 2.4 设备状态机

状态定义在 `main/device_state.h`，合法转换由 `main/device_state_machine.cc` 的 `IsValidTransition()` 统一约束；`Application::SetDeviceState()` 实际调用 `DeviceStateMachine::TransitionTo()`。同状态转换是 no-op，不合法转换会被拒绝并打日志。

| 状态 | 含义 |
|---|---|
| `unknown` | 初始/未知 |
| `starting` | 启动中 |
| `wifi_configuring` | Wi-Fi 配网中 |
| `activating` | 激活中 |
| `upgrading` | 升级中 |
| `idle` | 空闲待命 |
| `connecting` | 连接音频通道中 |
| `listening` | 监听/上行语音中 |
| `speaking` | 播放 TTS 回复中 |
| `notifying` | 播放通知中 |
| `audio_testing` | 音频测试中（配网模式下） |
| `fatal_error` | 致命错误（终态） |

合法转换：

| From | To |
|---|---|
| `unknown` | `starting` |
| `starting` | `wifi_configuring`, `activating` |
| `wifi_configuring` | `activating`, `audio_testing` |
| `audio_testing` | `wifi_configuring` |
| `activating` | `upgrading`, `idle`, `wifi_configuring` |
| `upgrading` | `idle`, `activating` |
| `idle` | `connecting`, `listening`, `speaking`, `notifying`, `activating`, `upgrading`, `wifi_configuring` |
| `connecting` | `idle`, `listening` |
| `listening` | `speaking`, `idle` |
| `speaking` | `listening`, `idle` |
| `notifying` | `idle` |
| `fatal_error` | （无，终态） |

常见运行路径（`main/application.cc`）：

- **启动**：`unknown -> starting -> wifi_configuring/activating -> ... -> idle`
- **语音唤醒（idle 中说“你好小智”）**：`idle -> connecting -> listening`。`HandleWakeWordDetectedEvent()` 在 idle 时先进入 `connecting`，通道就绪后 `SetListeningMode()` 进入 `listening`。
- **手动开始监听**：`idle -> connecting -> listening`（通道未开时）；或通道已开时直接进入 `listening`。
- **服务端开始回复**：收到 `tts start` 后 `listening -> speaking`。
- **回复结束**：`speaking -> listening`（自动/实时模式）或 `speaking -> idle`（手动停模式）；AEC 关闭时默认 `AutoStop`。
- **停止监听**：`listening -> idle`（发送 `StopListening`）。
- **配网/音频测试**：`wifi_configuring <-> audio_testing`。
- **通知播放**：`idle -> notifying -> idle`。
- **升级**：`idle/activating -> upgrading -> activating/idle`。

---

## 3. 第一阶段：环境搭建与第一次编译

### 3.1 ESP-IDF 环境（你已配好，此处为备忘）

PlatformIO 自带的 IDF 6.1 在 `~/.platformio/packages/framework-espidf/`，每次新终端：

```bash
source ~/.platformio/packages/framework-espidf/export.sh
cd /home/hexw/workbench/xiaozhi-esp32
idf.py --version    # 应显示 6.1.x
```

### 3.2 用现有 C3 板型做第一次编译

仓库里已有 `xmini/c3-v3`，是 C3 裸板的最小模板，也是 C3 Pro Mini 的推荐起点。

```bash
rm -f sdkconfig
idf.py set-target esp32c3        # Kconfig 默认自动选 XMINI_C3_V3
idf.py menuconfig                # 改 Flash=4MB、分区表=partitions/v2/4m.csv
idf.py build
```

> ⚠️ 原版 `sdkconfig.defaults` 写死 16MB + `16m.csv`；C3 Pro Mini 是 4MB，必须改这两处，否则分区越界。  
> S3 N8R8 则是 8MB + `8m.csv`，其 PSRAM（OCT/80M）在 `sdkconfig.defaults.esp32s3` 已配好。

编译产物：`build/xiaozhi.bin`（主固件）+ bootloader + partition-table + ota_data_initial。

---

## 4. 第二阶段：为你的板子建立板型目录

你要在 C3 Pro Mini 上开发，有两种做法：

| 做法                     | 适用场景              | 操作                                    |
| ---------------------- | ----------------- | ------------------------------------- |
| **A. 直接改 xmini/c3-v3** | 快速验证、引脚与 xmini 接近 | 直接编辑该目录的 4 个文件                        |
| **B. 新建板型目录**          | 正式项目、要长期维护、与上游同步  | 复制 xmini/c3-v3 为新目录，注册到 Kconfig/CMake |

**推荐 B**（不污染上游板型，方便 `git rebase` 同步）。步骤：

1. 复制模板：
   ```bash
   cp -r main/boards/xmini/c3-v3 main/boards/xmini/c3-pro-mini
   ```
2. 新建 `main/boards/xmini/c3-pro-mini/` 四个文件（见第 5 节）：
   - `config.h` — 引脚宏
   - `config.json` — target 与编译追加项
   - `c3_pro_mini_board.cc` — 板级类（改类名、`DECLARE_BOARD`）
   - `README.md`
3. 在 `main/Kconfig.projbuild` 的 `choice BOARD_TYPE` 里加一项：
   ```
   config BOARD_TYPE_XMINI_C3_PRO_MINI
       bool "xmini C3 Pro Mini"
   ```
   并把 C3 的 default 改为它（或保持 c3-v3，编译时手动选）。
4. 在 `main/CMakeLists.txt` 的板型选择段加分支：
   ```cmake
   elseif(CONFIG_BOARD_TYPE_XMINI_C3_PRO_MINI)
       set(BOARD_DIR "xmini/c3-pro-mini")
   ```
5. `idf.py menuconfig` → Xiaozhi Assistant → Board Type 选中你的板型。

---

## 5. 第三阶段：引脚定义与接线配置

**所有硬件接线信息集中在这个目录的两个文件里。**

### 5.1 `config.h` —— 引脚定义（改接线主要改这里）

当前 xmini-c3-v3 的定义（`main/boards/xmini/c3-v3/config.h`，28 行）：

```c
#define AUDIO_INPUT_SAMPLE_RATE  24000
#define AUDIO_OUTPUT_SAMPLE_RATE 24000

// I2S 音频引脚
#define AUDIO_I2S_GPIO_MCLK GPIO_NUM_8
#define AUDIO_I2S_GPIO_WS   GPIO_NUM_5
#define AUDIO_I2S_GPIO_BCLK GPIO_NUM_7
#define AUDIO_I2S_GPIO_DIN  GPIO_NUM_6
#define AUDIO_I2S_GPIO_DOUT GPIO_NUM_4

// ES8311 音频编解码器
#define AUDIO_CODEC_PA_PIN       GPIO_NUM_10   // 功放使能
#define AUDIO_CODEC_I2C_SDA_PIN  GPIO_NUM_0
#define AUDIO_CODEC_I2C_SCL_PIN  GPIO_NUM_1
#define AUDIO_CODEC_ES8311_ADDR  ES8311_CODEC_DEFAULT_ADDR

#define BUILTIN_LED_GPIO  GPIO_NUM_2
#define BOOT_BUTTON_GPIO  GPIO_NUM_9

#define DISPLAY_WIDTH 128
#define DISPLAY_HEIGHT 64
#define DISPLAY_MIRROR_X true
#define DISPLAY_MIRROR_Y true
```

**注意与项目2（小车）的差异**：项目2 是 BOOT=0、OLED SDA=9/SCL=8；xmini-c3-v3 是 BOOT=9、I2C SDA=0/SCL=1。移植外设时按你的实际接线改这里。

### 5.2 `xmini_c3_board.cc` —— 接线初始化 + 板级功能（201 行）

定义 `XminiC3Board : public WifiBoard`，结构如下：

| 区段                           | 行号      | 内容                                                                  |
| ---------------------------- | ------- | ------------------------------------------------------------------- |
| 成员变量                         | 24–32   | I2C 句柄、Display、Button、PowerSaveTimer、电池、PTT 工具                      |
| `InitializePowerManager()`   | 34      | 电池 ADC（GPIO12，分压 100k/100k）                                         |
| `InitializePowerSaveTimer()` | 45      | 160s 无操作休眠，唤醒回调                                                     |
| `InitializeCodecI2c()`       | 56      | 建 I2C 总线（SDA/SCL 来自 config.h），探测 ES8311 地址 0x18                     |
| `InitializeSsd1306Display()` | 81      | OLED 初始化（地址 0x3C、400kHz、128×64），失败降级 `NoDisplay`                    |
| `InitializeButtons()`        | 128     | BOOT 单击：启动配网/切换对话；长按：PTT 对讲                                         |
| `InitializeTools()`          | 155     | 注册板级 MCP 工具（当前只有 PTT）                                               |
| 构造函数                         | 161     | 按序调用上面所有 Initialize                                                 |
| `override` 接口                | 170–198 | `GetLed/GetDisplay/GetAudioCodec/GetBatteryLevel/SetPowerSaveLevel` |
| `DECLARE_BOARD`              | 201     | 注册板型                                                                |

**分工原则**：`config.h` 只放"数字"（引脚宏），`board.cc` 负责"怎么用这些数字初始化硬件并暴露给框架"。

### 5.3 `config.json` —— 编译配置

```json
{
  "manufacturer": "xmini",
  "type": "xmini-c3-v3",
  "target": "esp32c3",
  "builds": [{
    "name": "xmini-c3-v3",
    "sdkconfig_append": [
      "CONFIG_PM_ENABLE=y",
      "CONFIG_FREERTOS_USE_TICKLESS_IDLE=y",
      "CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y"   // 原生 USB，匹配 Pro Mini
    ]
  }]
}
```

`target` 决定能编哪个芯片；`sdkconfig_append` 是板型专属的编译配置（不影响其他板型）。

### 5.4 本项目实际硬件：C3 Pro Mini + OLED + I2S + VL53（接线定稿）

#### 5.4.1 设备清单与接口

| 设备 | 接口 | 关键参数 / 约束 |
| --- | --- | --- |
| ESP32-C3 Pro Mini | 主控 | 可用 IO：0、1、2、3、4、5、6、7、8、9、10、20、21；GPIO18/19 是 USB D-/D+，不可用；GPIO20/21 默认 UART console，用作 I2S 前须切到 USB Serial/JTAG |
| 0.96" OLED | I2C，4 脚（GND/VCC/SCL/SDA） | SSD1306，128×64，地址 0x3C；模块自带 4.7k 上拉，VCC 接 3V3（先确认模块支持 3.3V） |
| ICS43434 + MAX98357 音频模块 | I2S | 麦克风 SD → MCU；功放 DIN ← MCU；BCLK/SCK 与 LRCLK/WS 两模块共用；模块标 5V 供电，但 I2S 电平须与 3.3V 兼容，否则加电平转换 |
| VL53LXX-V2 激光测距 | I2C + 2 根控制脚 | VIN 接 3V3；地址默认 0x29，与 OLED 不冲突；XSHUT 低电平关断/复位，GPIO1 为测距完成中断（开漏，需上拉） |

#### 5.4.2 引脚连接表（推荐）

| 模块引脚 | 接到 C3 Pro Mini | 说明 |
| --- | --- | --- |
| OLED GND / VCC | GND / **3V3** | 全系统共地；不要接 5V |
| OLED SCL | **GPIO2** | I2C0 SCL，4.7k 上拉到 3V3；GPIO2 是 strapping 脚，上拉保证启动时为高 |
| OLED SDA | **GPIO3** | I2C0 SDA，4.7k 上拉到 3V3 |
| VL53 VIN / GND | **3V3** / GND | 与 OLED 共用电源地 |
| VL53 SCL / SDA | **GPIO2 / GPIO3** | 与 OLED 同一条 I2C 总线；OLED=0x3C、VL53=0x29，地址不冲突 |
| VL53 XSHUT | **GPIO4** | 输出，低电平复位/关断；可用于重新分配地址 |
| VL53 GPIO1（INT） | **GPIO1** | 输入，测距完成中断；开漏需 4.7k 上拉，不用中断时也可悬空并改轮询 |
| 音频模块 VCC / GND | **5V** / GND | 按模块标注接 5V；确认 I2S 信号是 3.3V 逻辑，否则加电平转换；与主控共地 |
| 麦克风 SCK | **GPIO6** | 与功放 BCLK 共用 |
| 麦克风 WS | **GPIO5** | 与功放 LRCLK 共用 |
| 麦克风 SD | **GPIO7** | 麦克风数据 → MCU（对应 `AUDIO_I2S_GPIO_DIN`） |
| 功放 BCLK | **GPIO6** | 同麦克风 SCK |
| 功放 LRCLK | **GPIO5** | 同麦克风 WS |
| 功放 DIN | **GPIO10** | MCU → 功放数据（对应 `AUDIO_I2S_GPIO_DOUT`） |
| BOOT 按键 | **GPIO9** | 多数 C3 Pro Mini 的 BOOT 硬接 GPIO9；若你的板子 BOOT 在 GPIO0，把宏改为 GPIO0，GPIO9 保持空闲 |
| GPIO8（未用） | 悬空或 10k 上拉到 3V3 | strapping 脚，建议上拉，避免启动模式误判 |

接线注意：

1. 所有设备**共地**；I2C 总线只保留一对 4.7k 上拉即可（两个模块都带时并联约 2.4k，也能工作）。
2. I2S 采用**双工模式**：麦克风和功放共用 BCLK(WS) 两根时钟线，再加两根数据线，共 4 个 IO，比项目2 的 Simplex 6 线方案省 2 个脚。
3. **避开 GPIO9 作 I2C**：若 BOOT 硬接 GPIO9，按下按键会把 SDA 拉到 GND，导致整条 I2C 总线（含 OLED 和 VL53）锁死。
4. 音频模块接 5V 时务必确认逻辑电平：MAX98357 多数板卡在 5V 供电下仍接受 3.3V I2S，但 ICS43434 只能用 3.3V；不确定就查模块原理图。
5. 4MB Flash 必须在 `config.json` 里覆盖 defaults 的 16MB 配置，否则分区越界（见 5.4.4）。
6. 这套 ICS43434+MAX98357 组合模块的麦克风数据带直流偏置，**必须**在 `NoAudioCodecDuplex` 打开 `dc_block`（见 5.4.3/5.4.4），否则唤醒词会一直收不到有效波形。
7. 双工模式下 `AUDIO_INPUT_SAMPLE_RATE` 要和 `AUDIO_OUTPUT_SAMPLE_RATE` 一致（都是 24000）；写成 16000 会让唤醒模型拿到被加速 1.5 倍的音频。项目会在 AudioService 里重采样到 16k。

#### 5.4.3 对应的 `config.h`（放在新板型目录）

```c
#define AUDIO_INPUT_SAMPLE_RATE  24000    // 双工 RX 与 TX 共 BCLK/WS，硬件实际 24k
#define AUDIO_OUTPUT_SAMPLE_RATE 24000    // AudioService 会把输入重采样到 16k 供唤醒词使用

// 该组合模块麦克风数据带较大直流偏置，开启一阶高通（去直流）；
// 否则 WakeNet 收到的是恒定的直流电平，喊不醒。通过构造参数传给 NoAudioCodecDuplex。
#define AUDIO_INPUT_DC_BLOCK

// I2S 双工：麦克风与功放共用 BCLK / WS
#define AUDIO_I2S_GPIO_WS   GPIO_NUM_5    // 麦克风 WS + 功放 LRCLK
#define AUDIO_I2S_GPIO_BCLK GPIO_NUM_6    // 麦克风 SCK + 功放 BCLK
#define AUDIO_I2S_GPIO_DIN  GPIO_NUM_7    // 麦克风 SD → MCU
#define AUDIO_I2S_GPIO_DOUT GPIO_NUM_10   // MCU → 功放 DIN

// I2C0：OLED 与 VL53 共用（模块自带上拉）
#define AUDIO_CODEC_I2C_SCL_PIN GPIO_NUM_2
#define AUDIO_CODEC_I2C_SDA_PIN GPIO_NUM_3
#define DISPLAY_SCL_PIN GPIO_NUM_2
#define DISPLAY_SDA_PIN GPIO_NUM_3

// VL53LXX-V2 控制脚
#define VL53LXX_XSHUT_GPIO GPIO_NUM_4
#define VL53LXX_INT_GPIO   GPIO_NUM_1

#define DISPLAY_WIDTH   128
#define DISPLAY_HEIGHT  64
#define DISPLAY_MIRROR_X true
#define DISPLAY_MIRROR_Y true

// 屏幕种类：kDualColor（上 16 行黄 + 下 48 行蓝）或 kMono（整块单色）
#define DISPLAY_SCREEN_TYPE OledScreenType::kDualColor
// 上下镜像开关：1=开启，按屏幕种类分区处理
#define DISPLAY_UPSIDE_DOWN 1

#define BOOT_BUTTON_GPIO GPIO_NUM_9       // BOOT 在 GPIO0 的板子改这里
```

#### 5.4.4 `board.cc` 与 `config.json` 要点

- 建一条 I2C 总线（`I2C_NUM_0`，SCL=GPIO2、SDA=GPIO3），OLED 和 VL53 驱动都挂在它上面。
- 音频用 `NoAudioCodecDuplex`，构造参数顺序是 `(输入采样率, 输出采样率, bclk, ws, dout, din)`：
  ```cpp
  audio_codec_ = new NoAudioCodecDuplex(
      AUDIO_INPUT_SAMPLE_RATE, AUDIO_OUTPUT_SAMPLE_RATE,
      AUDIO_I2S_GPIO_BCLK, AUDIO_I2S_GPIO_WS,
      AUDIO_I2S_GPIO_DOUT, AUDIO_I2S_GPIO_DIN
  #ifdef AUDIO_INPUT_DC_BLOCK
      , true
  #endif
  );
  ```
- VL53 驱动（XSHUT 复位、读 `MODEL_ID` 0xEE、测距）写在板型目录；把测距暴露给 AI 用 `McpServer::AddTool("self.sensor.get_distance", ...)`，注册在 `InitializeTools()`（见 6.2），不要在 `application.cc` 里加逻辑。
- 本接线对应的板型名是 `c3-pro-mini`（目录 `main/boards/c3-pro-mini/`）：
  ```sh
  python3 scripts/build.py c3-pro-mini --name c3-pro-mini --language zh-CN
  ```
- `config.json` 覆盖 4MB 配置（仓库默认 `sdkconfig.defaults.esp32c3` 是 `16m_c3.csv`）：
  ```json
  "sdkconfig_append": [
    "CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y",
    "CONFIG_PARTITION_TABLE_CUSTOM_FILENAME=\"partitions/v2/4m.csv\"",
    "CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y"
  ]
  ```

#### 5.4.5 与项目2（小车）接线的差异

| 项 | 项目2（小车） | 本项目 |
| --- | --- | --- |
| I2S | Simplex 6 线，麦克风/功放各自时钟 | Duplex 4 线，共用 BCLK/WS |
| I2C | SCL=GPIO8、SDA=GPIO9，BOOT=GPIO0 | SCL=GPIO2、SDA=GPIO3，BOOT=GPIO9（避免按键拉低 SDA） |
| 电机 | 占 GPIO1/2/3/7 | 无电机，这些脚释放给 I2C/VL53 |
| OTA | 无 OTA 分区 | 按 4m.csv 配置（同样无 OTA 分区，只能 USB 刷） |

#### 5.4.6 RoboEyes 表情显示（`c3-pro-mini`）

本板 OLED 为双色 SSD1306：上方 16 行黄色、下方 48 行蓝色。RoboEyes 与状态文字都只显示在**下方蓝色区**（`OledDisplayRegion::BottomBlue`，y=16，高 48）；原 OLED UI 在所有状态下都隐藏。

状态显示规则（`main/boards/c3-pro-mini/roboeyes_emotion.cc`）：

| 设备状态 | 显示 | mood/动画/文本 |
|---|---|---|
| `listening` | RoboEyes | 强制 `DEFAULT`，居中，只随机眨眼（不游走） |
| `idle` / `connecting` / `unknown` | RoboEyes | `DEFAULT`，游走 + 随机眨眼（保持原规则） |
| `speaking` | RoboEyes | 读取 `llm/emotion` 映射 mood，游走 + 随机眨眼 |
| `starting` | 蓝区文字 | `启动ing...` |
| `wifi_configuring` | 蓝区文字 | `热点 <SSID>` + `浏览器 <IP>`（两行紧凑显示） |
| `activating` | 蓝区文字 | 激活提示（含激活码）；检查阶段显示当前状态 |
| `upgrading` | 蓝区文字 | `固件下载ing...` + 进度/状态 |
| `notifying` | 蓝区文字 | 通知/播报内容 |
| `audio_testing` | 蓝区文字 | `音频测试ing...\n可说话测试回声` |
| `fatal_error` | 蓝区文字 | `错误：...\n请检查网络/重试` |

文字由蓝区居中的 LVGL label 渲染，`C3OledDisplay` 拦截 `SetStatus/SetChatMessage/ShowNotification` 后按当前状态推送。文字放在 128x48 的裁剪容器内：能放下时垂直居中；超过 3 行时自动上下滚动，保证内容不被截断。注意该 OLED 走反相单色，LVGL 中**黑色才是点亮像素**，label 必须用 `lv_color_black()`，用白色会黑屏。

#### 5.4.7 屏幕种类与上下镜像

`config.h` 用枚举区分屏幕种类，方便后续扩展：

```cpp
// oled_screen.h
enum class OledScreenType {
    kMono,       // 单色：整块 128x64 一个区域
    kDualColor,  // 双色：上 16 行黄 + 下 48 行蓝
};

#define DISPLAY_SCREEN_TYPE OledScreenType::kDualColor
#define DISPLAY_UPSIDE_DOWN 1
```

镜像规则：

| 屏幕种类 | 区域划分 | `DISPLAY_UPSIDE_DOWN=1` 时的处理 |
|---|---|---|
| `kDualColor` | 上 16 行黄、下 48 行蓝 | 两个区域**分别原地**上下翻转，内容不跨黄色/蓝色边界 |
| `kMono` | 整块 128x64 | 整体上下翻转 |

实现位置：

- `oled_screen.cc`：`OledMirrorFrame()` 负责按屏幕种类翻转 SSD1306 page 格式帧；双色屏翻 2 页（16 行）+ 6 页（48 行），单色屏翻 8 页（64 行）。
- `c3_pro_mini_board.cc`：`C3OledDisplay` 用板级 flush 回调替换 `lvgl_port` 默认 flush，LVGL 文本/原 UI 也按同样规则镜像。
- `roboeyes_emotion.cc`：RoboEyes 缓冲先转 page 格式，再调用同一个 `OledMirrorFrame()`；双色屏会合成完整 64 行帧（黄色区留空）后统一处理。

注意：`DISPLAY_UPSIDE_DOWN` 是编译期开关，改完需重新编译烧录；不要再额外调用 `esp_lcd_panel_mirror()` 做这个开关，否则整屏翻转会把蓝区内容映射到黄色区。

`llm/emotion -> RoboEyes` 1:1 映射（`RoboEyesEmotion::SetEmotion()` / `ApplyExpression()`）：

| LLM emotion | 表情样式 |
|---|---|
| `neutral` | 默认圆眼，居中 |
| `happy` | 开心（下眼睑上扬） |
| `laughing` | 开心 + 笑抖动 |
| `funny` | 开心 + 笑抖动 + 偏右上 |
| `sad` | 下垂眼睑 + 看下 |
| `angry` | 怒眉（内侧下压） |
| `crying` | 悲伤 + 泪滴 |
| `loving` | 心形眼 |
| `embarrassed` | 小眼 + 看左下 + 腮红点 |
| `surprised` | 大眼睁开（`curious`） |
| `shocked` | 超大眼 + 轻微震动 |
| `thinking` | 小眼 + 看右上 + 慢眨眼 |
| `winking` | 眨单眼（右眼闭合线） |
| `cool` | 半闭平眼 + 墨镜线 |
| `relaxed` | 开心半闭眼 |
| `delicious` | 开心 + 小口水点 |
| `kissy` | 开心小眼 + 小嘴点 |
| `confident` | 半闭上眼睑 + 看上 |
| `sleepy` | 低垂眼睑 + 慢眨眼 |
| `silly` | 大小眼圆角（左大右小） |
| `confused` | 左右摇摆（confused 动画） |
| 其它/未识别 | 按 `neutral` |

说明：RoboEyes 原生仅有 `DEFAULT/TIRED/ANGRY/HAPPY` 等基础能力；新增样式通过参数预设 + 帧缓冲后处理（心形/泪滴/眨单眼/墨镜线等）实现。speaking 前收到的 emotion 会先记录，进入 speaking 时应用。

#### 5.4.8 表情控制 HTTP 服务器（表情按钮）

`c3-pro-mini` 板上新增 `HttpControlServer`（`boards/c3-pro-mini/http_control_server.{h,cc}`），在 `StartNetwork()` 时随网络一起启动（端口 `HTTP_CONTROL_PORT=8080`）。

| 端点 | 方法 | 说明 |
|---|---|---|
| `/` | GET | 表情按钮 HTML 页面（按情绪类别分组展示，每个按钮文案为 “英文 / 中文”，如 `happy / 开心`；按钮列表来自 `/api/emotions`） |
| `/api/emotions` | GET | JSON 数组：支持的表情名 |
| `/api/emotion?expr=<name>` | GET | 应用指定表情；成功返回 `{"ok":true,"emotion":"<name>"}`，未知名返回 `{"ok":false,"error":"unknown_emotion"}` |

用户通过页面按钮（或直接 `GET /api/emotion?expr=<name>`）挑选表情后，`RoboEyesEmotion::SetExpressionNow()`
写入手动表情覆盖（`external_emotion_`），LVGL 定时器（~40ms）下一帧 `ApplyExpression()` 应用，
不再走状态机默认的表情选择。

注意：HTTP 回调线程只更新表情标记/状态，实际帧绘制仍在 LVGL 定时器任务里完成。

---

## 6. 第四阶段：功能开发——代码应该写在哪里

**这是本指南的核心。** 按"功能影响范围"决定代码放哪：

### 6.1 决策表

| 你要开发的功能                          | 代码放哪里                                                                 | 依据              |
| -------------------------------- | --------------------------------------------------------------------- | --------------- |
| **某块板子的特有外设初始化**（电机、测距、特定屏幕）     | `main/boards/<你的板型>/` 下新增驱动 + 在 `board.cc` 的构造函数调用                    | 硬件相关，不污染其他板型    |
| **让 AI 能调用的新能力**（控制电机、查传感器、执行动作） | 在板型 `InitializeTools()` 里 `McpServer::AddTool(...)`；复杂实现可放公共目录        | MCP 是 AI 与硬件的桥梁 |
| **所有板型通用的应用逻辑**（对话流程、状态、协议）      | `main/application.cc` / `application.h`                               | 全局单例，只此一份       |
| **通用 MCP 工具**（音量、亮度、主题、拍照、状态）    | `main/mcp_tools.cc`（`McpServer::AddCommonTools()`，141 行）              | 启动时统一注册         |
| **显示/表情/UI**                     | `main/display/`（`oled_display.cc`、`lvgl_display/`、`emote_display.cc`） | 按屏幕类型选择         |
| **音频处理/编解码/唤醒词**                 | `main/audio/`（`codecs/`、`engines/`、`wake_words/`）                     | 音频管线            |
| **LED 效果**                       | `main/led/`（`single_led`、`gpio_led`、`circular_strip`）                 | 灯效              |
| **通信协议修改**                       | `main/protocols/`（`websocket_protocol.cc`、`mqtt_protocol.cc`）         | 一般不动            |
| **系统设置/OTA/设备信息**                | `settings.cc` / `ota.cc` / `system_info.cc`                           | 全局服务            |


### 6.2 新增 MCP 工具：完整流程

MCP 工具是"让大模型调用你的硬件"的标准方式：设备连接服务器时上报工具清单，大模型根据用户意图选择工具并下发参数，回调在设备端执行。**加功能优先用 MCP 工具，不要改 `application.cc`。**

#### 6.2.1 先决定代码放哪

| 场景 | 代码位置 |
| --- | --- |
| 板级硬件能力（测距、电机、屏幕、重新配网） | `main/boards/<你的板型>/`，在 `InitializeTools()` 里注册 |
| 所有板型通用（音量、亮度、主题、状态） | `main/mcp_tools.cc` 的 `McpServer::AddCommonTools()` |
| 实现较复杂（驱动 + 工具） | 板型目录新增 `.cc/.h`，并加入 `main/CMakeLists.txt` 的 `SOURCES` |

#### 6.2.2 API 与关键参数

`main/mcp_server.h` 提供三种注册方式：

```cpp
void AddTool(const std::string& name, const std::string& description,
             const PropertyList& properties, ToolCallback callback);
void AddTool(const std::string& name, const std::string& description,
             const PropertyList& properties, ContextToolCallback callback);
void AddUserOnlyTool(...);   // 不暴露给大模型，只给用户侧控制
```

- **工具名**：建议 `self.<类别>.<动作>`，如 `self.system.reconfigure_wifi`，必须唯一且稳定。
- **描述**：是给大模型看的提示词，写清"何时调用"并直接包含中文触发语；危险操作加 `**CAUTION** You must ask the user to confirm this action.`
- **参数**：`PropertyList({Property("volume", kPropertyTypeInteger, 0, 100)})`，回调里用 `properties["volume"].value<int>()`，用前先校验范围。
- **返回值**：`ReturnValue`（`bool/int/string/cJSON*/ImageContent*`）或 `ToolResult`（`std::expected<ReturnValue, std::string>`，失败时返回字符串错误）。

带参数的通用工具示例（`main/mcp_tools.cc`）：

```cpp
AddTool("self.audio_speaker.set_volume", "Set the volume of the audio speaker. ...",
    PropertyList({Property("volume", kPropertyTypeInteger, 0, 100)}),
    [&board](const PropertyList& properties) -> ReturnValue {
        auto codec = board.GetAudioCodec();
        codec->SetOutputVolume(properties["volume"].value<int>());
        return true;
    });
```

#### 6.2.3 实施步骤（真实示例：`self.system.reconfigure_wifi`）

**1. 加头文件**：板级文件引入 `mcp_server.h`（通常还需要 `application.h`）。

**2. 在板级类里写 `InitializeTools()`**，完整代码如下（实际位于 `main/boards/c3-pro-mini/c3_pro_mini_board.cc:104`）：

```cpp
void InitializeTools() {
    auto& mcp_server = McpServer::GetInstance();
    mcp_server.AddTool("self.system.reconfigure_wifi",
        "End the current conversation and enter WiFi configuration mode. "
        "Use when the user asks to reconfigure WiFi, switch networks or says 重新配网/更换 WiFi. "
        "**CAUTION** You must ask the user to confirm this action.",
        PropertyList(), [this](const PropertyList&) -> ReturnValue {
            // MCP 回调可能不在主任务；把状态变更投递回主循环
            Application::GetInstance().Schedule([this]() {
                EnterWifiConfigMode();
            });
            return true;
        });
}
```

**3. 在构造函数里调用**（同文件第 124 行）：

```cpp
C3ProMiniBoard() : boot_button_(BOOT_BUTTON_GPIO, false, 0, 0, true) {
    InitializeI2c();
    InitializeDisplay();
    InitializeButtons();
    InitializeTools();   // ← 注册板级工具
}
```

**4. 若新增了源文件**，把它加入 `main/CMakeLists.txt` 的 `SOURCES`，否则不会编译。

**5. 编译烧录**：

```bash
source ~/.platformio/packages/framework-espidf/export.sh
python3 scripts/build.py c3-pro-mini --name c3-pro-mini --language zh-CN
python3 "$IDF_PATH/tools/idf.py" -p /dev/ttyACM0 flash monitor
```

**6. 验证注册**：启动日志应出现工具名和注册数量：

```
I (153) MCP: Add tool: self.system.reconfigure_wifi
I (283) MCP: 9 tools registered: 4 visible to the model, 5 user-only
```

**7. 语音测试**：唤醒后说「重新配网」，模型应先向你确认，然后调用工具；设备进入 `Xiaozhi-xxxx` 配网热点模式。

#### 6.2.4 容易踩的坑

- **回调可能不在主任务**：修改设备状态、网络、协议的调用要用 `Application::Schedule()` 投递回主循环；不要在回调里做耗时阻塞操作。小车的电机/测距工具也是这个模式。
- **描述不要太长**：所有描述都会上报给服务端，C3 无 PSRAM、TLS 缓冲有限，描述过长会撑大 `tools/list` 响应。
- **名字唯一**：板级工具和 `main/mcp_tools.cc` 的通用工具重名会冲突。
- **危险动作要确认**：配网、重启、升级、清配置等，在描述里写明必须向用户确认，避免误触发。
- **`cJSON*` 返回值要注意所有权**，不要重复释放。
- 小车项目的 8 个工具（电机、测距、屏幕等）都写在 `compact_wifi_board.cc` 的 `InitializeTools()` 里，移植到 C3 时照搬这个模式即可。

### 6.3 修改主流程（慎用）

`Application::Initialize()`（`application.cc:66`）和 `Application::Run()`（195 行）是全局主循环。除非要改对话状态机、唤醒逻辑，否则**不要动**——加功能优先用 MCP 工具或板级回调，保持与上游兼容。

### 6.4 添加新源文件

在 `main/CMakeLists.txt` 的 `set(SOURCES ...)`（第 2 行起）里加入你的 `.cc` 路径，否则不会被编译。

---

## 7. 第五阶段：编译、烧录、调试（完整命令集）

> 本章汇总整个开发过程中实际用到的命令，按"环境 → 编译 → 烧录 → 调试"顺序排列。  
> 所有命令均在 **WSL 终端**执行，路径 `/home/hexw/workbench/xiaozhi-esp32`。

### 7.1 环境激活（每次新开终端必做）

```bash
source ~/.platformio/packages/framework-espidf/export.sh
idf.py --version          # 验证：应显示 6.1.x
```

一劳永逸（可选，写入后新终端自动激活）：

```bash
echo 'source ~/.platformio/packages/framework-espidf/export.sh' >> ~/.bashrc
```

### 7.2 编译（C3 / S3 切换）

**C3 Pro Mini（4MB）：**

```bash
cd /home/hexw/workbench/xiaozhi-esp32
rm -f sdkconfig                    # 删旧配置，避免沿用别的目标芯片
idf.py set-target esp32c3          # 自动选 XMINI_C3_V3 板型
idf.py menuconfig                  # Flash size → 4MB；分区表 → partitions/v2/4m.csv
idf.py build
cp build/xiaozhi.bin ~/xiaozhi-c3-4m.bin    # 备份，S3 编译会覆盖
```

**S3 N8R8（8MB + 8MB PSRAM）：**

```bash
rm -f sdkconfig
idf.py set-target esp32s3          # 自动选 BREAD_COMPACT_WIFI；PSRAM 已由 defaults 配好
idf.py menuconfig                  # Flash size → 8MB；分区表 → partitions/v2/8m.csv
idf.py build
cp build/xiaozhi.bin ~/xiaozhi-s3-8m.bin
```

> ⚠️ `set-target` 会重置 `sdkconfig` 并重建 `build/`，所以它会**覆盖上一次的固件**——务必先备份。  
> ⚠️ `idf.py` 必须在**项目根目录**运行，不能在 `build/` 子目录里（见 8.7）。

### 7.3 编译产物

| 文件                                          | 作用                      | 烧录地址      |
| ------------------------------------------- | ----------------------- | --------- |
| `build/xiaozhi.bin`                         | **主固件**（最重要）            | `0x10000` |
| `build/bootloader/bootloader.bin`           | 引导程序                    | `0x1000`  |
| `build/partition_table/partition-table.bin` | 分区表                     | `0x8000`  |
| `build/ota_data_initial.bin`                | OTA 配置                  | `0xd000`  |
| `build/generated_assets.bin`                | 内嵌资源（字体/表情）             | —         |
| `build/xiaozhi.elf`                         | 带调试符号，`addr2line` 定位崩溃用 | —         |

产物名固定叫 `xiaozhi.bin`（来自根 `CMakeLists.txt` 的 `project(xiaozhi)`），与芯片无关。C3 约 2.1MB，S3 约 2.4MB。

打包成单个固件（像项目2 那样一个 bin 直接烧）：

```bash
idf.py merge-bin -o merged.bin
# 然后 esptool.py write_flash 0x0 merged.bin
```

### 7.4 烧录（WSL2 需 usbipd 透传串口）

WSL2 不能直接用 Windows 串口，必须 usbipd 透传。

**Windows PowerShell（管理员）：**

```powershell
usbipd list                          # 查设备 BUSID，如 1-4
usbipd bind --busid 1-4              # 首次绑定，之后自动
usbipd attach --wsl --busid 1-4
```

**WSL：**

```bash
ls /dev/ttyACM* /dev/ttyUSB*         # C3 原生 USB 通常是 /dev/ttyACM0
idf.py -p /dev/ttyACM0 flash monitor # 烧录+监听；按端口实际改
```

权限不足时把用户加入 dialout 组（需重开终端）：

```bash
sudo usermod -aG dialout $USER
```

拔板子：`usbipd detach --busid 1-4`

### 7.5 monitor 快捷键

| 按键                   | 功能             |
| -------------------- | -------------- |
| `Ctrl+]`             | **退出 monitor** |
| `Ctrl+T` 然后 `Ctrl+R` | 复位芯片           |
| `Ctrl+T` 然后 `Ctrl+H` | 显示帮助           |

### 7.6 调试要点

- **I2C 探测失败**：`InitializeCodecI2c()` 探测 0x18（ES8311）失败会死循环打日志——先查 SDA/SCL 接线
- **OLED 不亮**：`InitializeSsd1306Display()` 失败会降级 `NoDisplay`，看日志确认 0x3C 探测
- **编译报 `BOARD_DIR` 未定义**：sdkconfig 的 `CONFIG_BOARD_TYPE_*` 与 CMake 分支不匹配，删 sdkconfig 重新 `set-target` + `menuconfig`（见 8.6）
- **看启动日志**：`idf.py monitor`，板名/版本在 `Board::Board()` 构造函数打印

---

## 8. 常见问题与解决办法

> 按开发过程中实际遇到的顺序整理，每条含"现象 / 原因 / 解决"。

### 8.1 `idf.py: command not found`

- **现象**：终端输入 `idf.py` 提示找不到命令
- **原因**：ESP-IDF 环境变量未加载（PlatformIO 内置 IDF 不会自动进 PATH）
- **解决**：`source ~/.platformio/packages/framework-espidf/export.sh`（见 7.1），或写入 `.bashrc`

### 8.2 `source export.sh` 报 Python 虚拟环境不存在

```
ERROR: ESP-IDF Python virtual environment
"/home/hexw/.espressif/python_env/idf6.1_py3.12_env/bin/python" not found
```

- **原因**：PlatformIO 自带的 IDF 从没建过 ESP-IDF 专用 venv（PlatformIO 用自己的包管理）
- **解决**：跑官方安装脚本，一次装齐 venv + 工具链：
  ```bash
  bash ~/.platformio/packages/framework-espidf/install.sh esp32c3 esp32s3
  ```

### 8.3 找不到 install.sh，只有 install.bat

- **原因**：在 Windows 资源管理器（`\\wsl$\...` 视图）里看，可执行脚本显示不全
- **解决**：在 **WSL 终端**里操作：`ls -la ~/.platformio/packages/framework-espidf/install.sh` 确认存在，用 `bash install.sh` 显式调用绕开可执行位问题

### 8.4 工具链下载卡死（GitHub 连不上）

```
Downloading https://github.com/espressif/binutils-gdb/releases/...
Destination: /home/hexw/.espressif/dist/....tar.gz.tmp
```

- **现象**：卡在下载不动，`dist/` 目录始终为空（一个字节都没下，不是慢，是卡死）
- **原因**：`tools.json` 里工具链全是 GitHub 直链，国内直连不通
- **解决**（按优先级）：
  ```bash
  export IDF_GITHUB_ASSETS="dl.espressif.com/github_assets"      # 官方国内镜像，首选
  export IDF_MIRROR_PREFIX_MAP="https://github.com/espressif/=>https://dl.espressif.com/github_assets/"  # 备选
  export http_proxy=http://127.0.0.1:7890; export https_proxy=$http_proxy  # 有代理时
  ```

|                                                                                  |                    |
| -------------------------------------------------------------------------------- | ------------------ |
| 代理跑在 Windows 时，WSL2 里 `127.0.0.1` 指向 WSL 自己，要用 Windows IP（\`cat /etc/resolv.conf | grep nameserver\`） |

### 8.5 `env: 'idf.py': Permission denied`

- **现象**：`source export.sh` 末尾报 `env: 'idf.py': Permission denied`
- **原因**：`idf.py` 的 shebang 是 `#!/usr/bin/env python`，但系统只有 `python3`，`env` 找不到 `python`（误导性报错）
- **解决**：
  ```bash
  sudo apt install python-is-python3          # 推荐
  # 或 sudo ln -sf /usr/bin/python3 /usr/bin/python
  ```
  注意：`export.sh` 激活后 venv 的 bin 在最前 PATH，`env python` 实际会用 venv 的 python，不会冲突

### 8.6 `idf.py --version` 报 `Permission denied`

- **现象**：`bash: .../tools/idf.py: Permission denied`（和 8.5 不同，这是文件本身不可执行）
- **原因**：PlatformIO 的 IDF 文件从 Windows 侧解压来，复制过程丢了 Unix 执行位
- **解决**：
  ```bash
  chmod +x ~/.platformio/packages/framework-espidf/tools/idf.py
  ```
  若仍不行，用 venv 的 python 显式调用（一定能用，绕过 shebang 和权限）：
  ```bash
  ~/.espressif/python_env/idf6.1_py3.12_env/bin/python \
    ~/.platformio/packages/framework-espidf/tools/idf.py --version
  ```

### 8.7 编译报 `The selected board does not define BOARD_DIR`

```
CMake Error at main/CMakeLists.txt:107 (message):
The selected board does not define BOARD_DIR
```

- **原因**：`sdkconfig` 是旧的（如锁定 `CONFIG_IDF_TARGET="esp32"`），板型宏一个都匹配不上
- **解决**：删旧配置重建
  ```bash
  rm -f sdkconfig sdkconfig.old
  idf.py set-target esp32c3
  idf.py menuconfig     # 确认选中板型
  idf.py build
  ```

### 8.8 `CMakeLists.txt not found in project directory .../build`

- **原因**：当前目录在 `build/` 子目录里，`idf.py` 要求在有 `CMakeLists.txt` 的项目根目录运行
- **解决**：`cd /home/hexw/workbench/xiaozhi-esp32` 回到根目录再编译

### 8.9 `git status` 显示一堆 modified（但内容没变）

- **现象**：十几个文件显示 `M`，但 `git diff --stat` 全是 `0 insertions/deletions`，只有 mode change `100755 => 100644`
- **原因**：Windows 挂载视图（`//wsl$/...`）访问 WSL 文件时丢失可执行位；`core.autocrlf=true` 也会干扰二进制
- **解决**：
  ```bash
  git config core.filemode false    # 让 git 忽略权限位变化
  ```
  验证内容真的没变：`git hash-object <file>` 对比 `git rev-parse HEAD:<file>`，hash 相同即只是权限问题

### 8.10 恢复仓库到与远端完全一致

```bash
git status --short                          # 先看状态
git restore .                               # 恢复所有跟踪文件（改动未提交时）
git reset --hard origin/hexw-dev            # 强制重置到远端
git clean -fd                               # 删除未跟踪文件
git status --short                          # 应为空
git rev-list --left-right --count HEAD...origin/hexw-dev   # 应显示 0  0
```

### 8.11 Flash 容量在哪里配置

- **配置层级**：`sdkconfig` = Kconfig 菜单 → `sdkconfig.defaults`（通用，写死 16MB）→ `sdkconfig.defaults.<target>`（芯片专用，覆盖通用）→ menuconfig 微调 → 固化结果
- **4MB**：`sdkconfig.defaults.esp32c3` + `partitions/v2/4m.csv`
- **8MB**：`sdkconfig.defaults.esp32s3` + `partitions/v2/8m.csv`（PSRAM OCT/80M 已配好）
- **图形化改**：menuconfig → Serial flasher config → Flash size；Partition Table → Custom CSV
- ⚠️ 改 defaults 后必须 `rm -f sdkconfig` 再 `set-target` 才生效——`build` 只认已有 `sdkconfig`，不会重读 defaults

### 8.12 `set-target` 到底做了什么

它**换芯片平台**，推倒旧配置重建，而不是改一个参数：

1. 删除旧 `sdkconfig` 和 build 缓存（覆盖上次配置）
2. 读 `sdkconfig.defaults` + `sdkconfig.defaults.<target>` 生成新 `sdkconfig`
3. 按 Kconfig default 自动选板型
4. 切换编译器（C3 → RISC-V `riscv32-esp-elf-gcc`；S3 → Xtensa `xtensa-esp-elf-gcc`）
5. **到此为止，不编译**——`xiaozhi.bin` 要等 `idf.py build` 才有

### 8.13 编译出来的是 C3 还是 S3 的固件

查 `sdkconfig` 即可：

```bash
grep '^CONFIG_IDF_TARGET=' sdkconfig
grep '^CONFIG_BOARD_TYPE_' sdkconfig | grep '=y'
```

两次产物同名，**切芯片会覆盖**——别拿 C3 的 bin 刷到 S3，务必备份（见 7.2）。

---

## 9. 附录

### 9.1 路径速查表

| 需求         | 文件                                             |
| ---------- | ---------------------------------------------- |
| 程序入口       | `main/main.cc`                                 |
| 应用主流程/状态机  | `main/application.cc/.h`                       |
| 板级抽象基类     | `main/boards/common/board.h`                   |
| 你的板子（C3）   | `main/boards/xmini/c3-v3/`                     |
| 引脚定义       | `main/boards/xmini/c3-v3/config.h`             |
| 板级初始化      | `main/boards/xmini/c3-v3/xmini_c3_board.cc`    |
| MCP 工具服务器  | `main/mcp_server.cc/.h`                        |
| 通用 MCP 工具  | `main/mcp_tools.cc`                            |
| 显示模块       | `main/display/`                                |
| 音频模块       | `main/audio/`                                  |
| LED 模块     | `main/led/`                                    |
| 通信协议       | `main/protocols/`                              |
| 源文件清单      | `main/CMakeLists.txt`                          |
| 板型菜单       | `main/Kconfig.projbuild`                       |
| 分区表        | `partitions/v2/{4m,8m,16m}.csv`                |
| Flash 默认配置 | `sdkconfig.defaults` / `.esp32c3` / `.esp32s3` |

### 9.2 C3 Pro Mini 关键参数

| 项       | 值                                               |
| ------- | ----------------------------------------------- |
| 芯片      | ESP32-C3（RISC-V）                                |
| Flash   | 4MB → `partitions/v2/4m.csv`                    |
| USB     | 原生 USB Serial/JTAG（无 CH340），端口 `/dev/ttyACM0`   |
| 推荐板型模板  | `xmini/c3-v3`                                   |
| BOOT 按键 | GPIO9（xmini 模板；BOOT 在 GPIO0 的板子改宏）            |
| 分区表     | factory + assets（4m.csv 无 OTA，比 16m 少两个 ota 分区） |
| 本项目接线定稿 | OLED/VL53/I2S/OLED 的完整引脚表见 [5.4](#54-本项目实际硬件c3-pro-mini--oled--i2s--vl53接线定稿) |


### 9.3 推荐开发流程（TL;DR）

```
① 环境 → source export.sh
② 选板型 → 复制 xmini/c3-v3 建自己的板型目录，注册 Kconfig/CMake
③ 配引脚 → 改 config.h（I2C/I2S/BUTTON/LED）+ board.cc 初始化
④ 配编译 → config.json + menuconfig 改 Flash 4MB
⑤ 写功能 → 硬件放板型目录，AI 能力用 MCP AddTool，通用逻辑放 application
⑥ 编译烧录 → idf.py build / flash monitor
⑦ 迭代 → 用 monitor 看日志，I2C 探测失败先查接线
```

### 9.4 与上游同步的注意事项

- 二次开发改动尽量集中在**新建的板型目录** + **新增的 MCP 工具文件**，少改 `application.cc` 等核心文件
- 这样 `git rebase upstream/main` 时冲突最少
- 上游更新后用 `git log HEAD..upstream/main` 看变更，选择性 cherry-pick，不整体覆盖
