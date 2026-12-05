# RoboEyes ESP-IDF 移植说明

## 来源

- 上游项目：`FluxGarage/RoboEyes`（github.com/FluxGarage/RoboEyes），版本 1.1.1
- 本目录内容来自 `RoboEyes-main.zip`，保留上游 `LICENSE.txt`（GPL-3.0-or-later）、`README.md`、`library.properties`、`keywords.txt` 和 `src/FluxGarage_RoboEyes.h`
- Arduino 示例（`.ino`）未收录：它们依赖 Arduino/Adafruit 环境，在本项目中无法编译

## 为什么放在 `main/third_party/`

这是**公用第三方库**，不属于任何板型。`main/CMakeLists.txt` 已把 `src/` 加入 include 路径并编译 `roboeyes_gfx.cc`，任何板型都可以使用，不需要在自己的板级目录里复制库代码。

## 相对上游做的改动（仅限 ESP-IDF 适配）

1. `src/roboeyes_idf.h`（新增）：提供 Arduino 风格的最小兼容层
   - `byte` → `uint8_t`
   - `millis()` → `esp_timer_get_time() / 1000`
   - `random(max)` → `esp_random() % max`
2. `src/FluxGarage_RoboEyes.h`（小幅修改，均带 `ESP-IDF port` 注释）
   - 引入 `roboeyes_idf.h`
   - `BGCOLOR` / `MAINCOLOR` 改为 `static`，避免多翻译单元重复定义
   - 修正上游字段初始化缺陷：原代码用尚未声明的 `spaceBetweenDefault` 计算眼睛坐标，现改为在构造函数里计算默认几何
3. `src/roboeyes_gfx.{h,cc}`（新增）：最小 1-bit 帧缓冲，实现 RoboEyes 用到的 4 个 GFX 原语：`clearDisplay()` / `display()` / `fillRoundRect()` / `fillTriangle()`，并支持注册 flush 回调把画面送到任意 OLED。`roboeyes_gfx.cc` 里做了 `template class RoboEyes<RoboEyesGfx>;` 显式实例化，保证移植在构建时就被验证。

## 使用方式

```cpp
#include "roboeyes_gfx.h"
#include "FluxGarage_RoboEyes.h"

RoboEyesGfx gfx;
RoboEyes<RoboEyesGfx> eyes(gfx);

gfx.Begin(128, 64);
gfx.SetFlushCallback([](uint8_t* buf, int w, int h) {
    // 把 1-bit 帧缓冲写到 SSD1306 / SH1106（每字节 8 个像素，MSB 在前）
    esp_lcd_panel_draw_bitmap(panel, 0, 0, w, h, buf);
});
eyes.begin(128, 64, 25);   // 宽度、高度、最大帧率
eyes.update();             // 按帧率绘制；眼睛状态用 eyes.tired/angry/happy 等设置
```

注意：`display()` 调用 flush 回调时是 1-bit 打包格式。如果屏幕驱动需要 RGB565，请在回调里先做 1bit→像素转换（参考 `main/display/oled_display.cc` 的单色屏处理）。

## 验证

本项目构建时会编译 `roboeyes_gfx.cc`，模板完整实例化，因此任何兼容性错误会在 `idf.py build` 阶段暴露。
