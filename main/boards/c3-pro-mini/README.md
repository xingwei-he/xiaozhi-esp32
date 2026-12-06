# C3 Pro Mini（OLED + I2S + VL53）

ESP32-C3 Pro Mini（4MB Flash）语音板：0.96" SSD1306 OLED、ICS43434 麦克风 +
MAX98357 功放（I2S 直连、双工共用 BCLK/WS）、VL53LXX-V2 测距模块。

完整接线与宏定义见根目录 `DevGuide.md` 第 5.4 节。

## 构建

```sh
source ~/.platformio/packages/framework-espidf/export.sh
python3 scripts/build.py c3-pro-mini --name c3-pro-mini --language zh-CN
python3 "$IDF_PATH/tools/idf.py" -p /dev/ttyACM0 flash monitor
```

- `config.json` 已固定 4MB Flash + `partitions/v2/4m.csv` + USB Serial/JTAG console。
- BOOT 按键默认 GPIO9；若实际板子 BOOT 在 GPIO0，改 `config.h` 的 `BOOT_BUTTON_GPIO`。
- 屏幕种类与镜像：`config.h` 的 `DISPLAY_SCREEN_TYPE` 可选 `OledScreenType::kDualColor`
  （上 16 行黄 + 下 48 行蓝，按区域分别镜像）或 `OledScreenType::kMono`（整屏镜像）；
  `DISPLAY_UPSIDE_DOWN` 控制是否开启上下镜像。
- VL53 目前只做 XSHUT 使能与 I2C 0x29 探测（日志可见），测距驱动/MCP 工具待后续实现。

## 表情控制 HTTP 服务器

板上运行 `HttpControlServer`（端口 `HTTP_CONTROL_PORT=8080`），用户可通过浏览器按钮
（或直接 `GET /api/emotion?expr=<name>`）挑选表情，使屏幕显示对应表情：

- `GET /` → 表情按钮页面（按情绪类别分组展示，每个按钮文案为 “英文 / 中文”，如 `happy / 开心`；按钮列表来自 `/api/emotions`）。
- `GET /api/emotions` → JSON 数组，如 `["neutral","happy",...]`.
- `GET /api/emotion?expr=cool` → 应用 `cool`；未知表情返回 `{"ok":false,"error":"unknown_emotion"}`。
