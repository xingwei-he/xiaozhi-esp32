#ifndef _BOARD_CONFIG_H_
#define _BOARD_CONFIG_H_

#include <driver/gpio.h>

#include "oled_screen.h"

// ICS43434 麦克风输入 / MAX98357 功放输出
#define AUDIO_INPUT_SAMPLE_RATE  24000    // 双工 I2S 与 TX 共用 BCLK/WS，硬件实际采样率 24k；AudioService 重采样到 16k
#define AUDIO_OUTPUT_SAMPLE_RATE 24000

// ICS43434 + MAX98357 combo module feeds a large DC offset on the mic slot;
// enable a one-pole high-pass in NoAudioCodec::Read() so WakeNet sees zero-mean audio.
#define AUDIO_INPUT_DC_BLOCK

// Show vendored FluxGarage RoboEyes on the OLED while the device is idle.
#define USE_ROBOEYES_EMOTION

// I2S 双工：麦克风与功放共用 BCLK / WS
#define AUDIO_I2S_GPIO_WS   GPIO_NUM_5    // 麦克风 WS + 功放 LRCLK
#define AUDIO_I2S_GPIO_BCLK GPIO_NUM_6    // 麦克风 SCK + 功放 BCLK
#define AUDIO_I2S_GPIO_DIN  GPIO_NUM_7    // 麦克风 SD -> MCU
#define AUDIO_I2S_GPIO_DOUT GPIO_NUM_10   // MCU -> 功放 DIN

// I2C0：SSD1306 OLED 与 VL53LXX-V2 共用总线（模块自带 4.7k 上拉）
#define AUDIO_CODEC_I2C_SCL_PIN GPIO_NUM_2
#define AUDIO_CODEC_I2C_SDA_PIN GPIO_NUM_3
#define DISPLAY_SCL_PIN GPIO_NUM_2
#define DISPLAY_SDA_PIN GPIO_NUM_3

// VL53LXX-V2 控制脚
#define VL53LXX_XSHUT_GPIO GPIO_NUM_4
#define VL53LXX_INT_GPIO   GPIO_NUM_1

// 0.96" SSD1306 128x64
#define DISPLAY_WIDTH   128
#define DISPLAY_HEIGHT  64
#define DISPLAY_MIRROR_X true
#define DISPLAY_MIRROR_Y true

// 屏幕种类（枚举便于后续扩展）：
//   OledScreenType::kDualColor — 上方 16 行黄色 + 下方 48 行蓝色，镜像时两个
//                                 区域分别处理，内容不跨色区；
//   OledScreenType::kMono      — 整块 128x64 单色屏，镜像时整体处理。
#define DISPLAY_SCREEN_TYPE OledScreenType::kDualColor

// 上下镜像开关：1=开启，按 DISPLAY_SCREEN_TYPE 的规则做上下镜像。
#ifndef DISPLAY_UPSIDE_DOWN
#define DISPLAY_UPSIDE_DOWN 1
#endif

// 表情控制 HTTP 服务器端口（浏览器 /api/emotion 接口）。
#define EMOTION_HTTP_PORT 8080

// BOOT 按键（若你的板子 BOOT 在 GPIO0，改这里）
#define BOOT_BUTTON_GPIO GPIO_NUM_9

#endif // _BOARD_CONFIG_H_
