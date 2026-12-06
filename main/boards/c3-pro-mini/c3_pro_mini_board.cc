#include "wifi_board.h"
#include "codecs/no_audio_codec.h"
#include "display/oled_display.h"
#include "application.h"
#include "button.h"
#include "led/led.h"
#include "mcp_server.h"
#include "config.h"
#include "oled_screen.h"
#ifdef USE_ROBOEYES_EMOTION
#include "roboeyes_emotion.h"
#include "http_control_server.h"
#endif

#include <esp_log.h>
#include <esp_err.h>
#include <esp_lvgl_port.h>
#include <driver/gpio.h>
#include <driver/i2c_master.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_vendor.h>
#include <wifi_manager.h>

#include <string>
#include <vector>

#define TAG "C3ProMiniBoard"

#ifdef USE_ROBOEYES_EMOTION
class C3OledDisplay : public OledDisplay {
public:
    C3OledDisplay(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_handle_t panel, int width,
                  int height, bool mirror_x, bool mirror_y, RoboEyesEmotion* robo_eyes,
                  OledScreenType screen_type, bool upside_down)
        : OledDisplay(panel_io, panel, width, height, mirror_x, mirror_y),
          robo_eyes_(robo_eyes),
          panel_handle_(panel),
          screen_type_(screen_type),
          upside_down_(upside_down) {
        if (robo_eyes_ != nullptr) {
            robo_eyes_->SetStatusText("启动ing...");
        }

        // The stock lvgl_port flush writes the frame as-is. Replace it with a
        // board flush that applies the screen-type-aware vertical mirror before
        // handing the frame to the SSD1306.
        shadow_.assign(static_cast<size_t>(width) * (height / 8), 0);
        output_.assign(shadow_.size(), 0);
        lvgl_port_lock(0);
        lv_display_set_user_data(display_, this);
        lv_display_set_flush_cb(display_, &C3OledDisplay::FlushCallback);
        lvgl_port_unlock();
    }

    bool SetEmotion(const char* emotion) override {
        if (robo_eyes_ != nullptr) {
            robo_eyes_->SetEmotion(emotion);
        }
        return OledDisplay::SetEmotion(emotion);
    }

    void SetChatMessage(const char* role, const char* content) override {
        OledDisplay::SetChatMessage(role, content);
        if (content != nullptr) {
            last_content_ = content;
        }
        if (role != nullptr) {
            last_role_ = role;
        }
        RefreshStatusText();
    }

    void SetStatus(const char* status) override {
        OledDisplay::SetStatus(status);
        last_status_ = status ? status : "";
        RefreshStatusText();
    }

    void ShowNotification(const char* notification, int duration_ms = 3000) override {
        OledDisplay::ShowNotification(notification, duration_ms);
        last_notification_ = notification ? notification : "";
        RefreshStatusText();
    }

    void ShowNotification(const std::string& notification, int duration_ms = 3000) override {
        OledDisplay::ShowNotification(notification, duration_ms);
        last_notification_ = notification;
        RefreshStatusText();
    }

private:
    void RefreshStatusText() {
        if (robo_eyes_ == nullptr) {
            return;
        }
        const auto state = Application::GetInstance().GetDeviceState();
        std::string text;
        switch (state) {
            case kDeviceStateStarting:
                text = "启动ing...";
                break;
            case kDeviceStateWifiConfiguring: {
                // Build a compact two-line hint from the live AP info. The full
                // Alert sentence is too wide for the 128x48 blue region and
                // would be clipped.
                auto& wifi_manager = WifiManager::GetInstance();
                std::string ssid = wifi_manager.GetApSsid();
                std::string url = wifi_manager.GetApWebUrl();
                if (!ssid.empty() && !url.empty()) {
                    if (url.rfind("http://", 0) == 0) {
                        url = url.substr(7);
                    } else if (url.rfind("https://", 0) == 0) {
                        url = url.substr(8);
                    }
                    text = "热点 " + ssid + "\n浏览器 " + url;
                } else if (!last_content_.empty()) {
                    text = last_content_;
                } else {
                    text = "配网ing...\n请连接热点后配置";
                }
                break;
            }
            case kDeviceStateActivating:
                text = !last_content_.empty()
                           ? last_content_
                           : (!last_status_.empty() ? last_status_ : "激活ing...");
                break;
            case kDeviceStateUpgrading: {
                // Progress arrives via SetChatMessage; prefer it over the
                // stale "loading assets" status.
                std::string detail = !last_content_.empty() ? last_content_ : last_status_;
                text = detail.empty() ? "固件下载ing..." : "固件下载ing...\n" + detail;
                break;
            }
            case kDeviceStateNotifying:
                text = last_content_.empty() ? "通知/播报ing..." : last_content_;
                break;
            case kDeviceStateAudioTesting:
                text = "音频测试ing...\n可说话测试回声";
                break;
            case kDeviceStateFatalError:
                if (!last_content_.empty()) {
                    text = std::string("错误：") + last_content_ + "\n请检查网络/重试";
                } else if (!last_status_.empty()) {
                    text = std::string("错误：") + last_status_ + "\n请检查网络/重试";
                } else {
                    text = "错误\n请检查网络/重试";
                }
                break;
            default:
                break;
        }
        if (!text.empty()) {
            robo_eyes_->SetStatusText(text);
        }
    }

    static void FlushCallback(lv_display_t* disp, const lv_area_t* area, uint8_t* color_map);

    RoboEyesEmotion* robo_eyes_ = nullptr;
    esp_lcd_panel_handle_t panel_handle_ = nullptr;
    OledScreenType screen_type_ = OledScreenType::kDualColor;
    bool upside_down_ = false;
    std::vector<uint8_t> shadow_;
    std::vector<uint8_t> output_;
    std::string last_status_;
    std::string last_content_;
    std::string last_role_;
    std::string last_notification_;
};

void C3OledDisplay::FlushCallback(lv_display_t* disp, const lv_area_t* area, uint8_t* color_map) {
    auto* self = static_cast<C3OledDisplay*>(lv_display_get_user_data(disp));
    if (self == nullptr || area == nullptr || color_map == nullptr) {
        lv_display_flush_ready(disp);
        return;
    }

    const int hor = lv_display_get_horizontal_resolution(disp);
    const int ver = lv_display_get_vertical_resolution(disp);
    const size_t frame_bytes = static_cast<size_t>(hor) * (ver / 8);
    if (self->shadow_.size() != frame_bytes) {
        self->shadow_.assign(frame_bytes, 0);
    }
    if (self->output_.size() != frame_bytes) {
        self->output_.resize(frame_bytes);
    }

    const lv_color_format_t color_format = lv_display_get_color_format(disp);
    const uint8_t* src_i1 = color_map + 8;  // LVGL I1 palette header
    const auto* src_rgb565 = reinterpret_cast<const lv_color16_t*>(color_map);

    for (int y = area->y1; y <= area->y2; ++y) {
        uint8_t* row = self->shadow_.data() + static_cast<size_t>(hor) * (y >> 3);
        for (int x = area->x1; x <= area->x2; ++x) {
            bool lit;
            if (color_format == LV_COLOR_FORMAT_I1) {
                lit = (src_i1[((hor + 7) / 8) * y + (x >> 3)] &
                       (1u << (7 - (x & 7)))) != 0;
            } else {
                lit = src_rgb565[static_cast<size_t>(y) * hor + x].blue > 16;
            }
            if (lit) {
                row[x] &= static_cast<uint8_t>(~(1u << (y & 7)));
            } else {
                row[x] |= static_cast<uint8_t>(1u << (y & 7));
            }
        }
    }

    self->output_ = self->shadow_;
    if (self->upside_down_) {
        OledMirrorFrame(self->output_.data(), hor, ver, self->screen_type_);
    }

    esp_err_t err = esp_lcd_panel_draw_bitmap(self->panel_handle_, 0, 0, hor, ver,
                                              self->output_.data());
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Display flush failed: %s", esp_err_to_name(err));
        lv_display_flush_ready(disp);
    }
}
#endif

class C3ProMiniBoard : public WifiBoard {
private:
    i2c_master_bus_handle_t i2c_bus_ = nullptr;
    esp_lcd_panel_io_handle_t panel_io_ = nullptr;
    esp_lcd_panel_handle_t panel_ = nullptr;
    Display* display_ = nullptr;
    Button boot_button_;
#ifdef USE_ROBOEYES_EMOTION
    RoboEyesEmotion robo_eyes_;
    HttpControlServer* http_control_server_ = nullptr;
#endif

    void InitializeI2c() {
        i2c_master_bus_config_t bus_cfg = {
            .i2c_port = I2C_NUM_0,
            .sda_io_num = AUDIO_CODEC_I2C_SDA_PIN,
            .scl_io_num = AUDIO_CODEC_I2C_SCL_PIN,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .intr_priority = 0,
            .trans_queue_depth = 0,
            .flags = {
                .enable_internal_pullup = 1,
            },
        };
        ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &i2c_bus_));

        // VL53LXX-V2: XSHUT 低电平关断，这里拉高使能（非致命）
        gpio_config_t xshut_cfg = {
            .pin_bit_mask = 1ULL << VL53LXX_XSHUT_GPIO,
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        ESP_ERROR_CHECK(gpio_config(&xshut_cfg));
        gpio_set_level(VL53LXX_XSHUT_GPIO, 1);

        ESP_LOGI(TAG, "I2C devices: OLED(0x3C)=%s, VL53(0x29)=%s",
            i2c_master_probe(i2c_bus_, 0x3C, 1000) == ESP_OK ? "ok" : "missing",
            i2c_master_probe(i2c_bus_, 0x29, 1000) == ESP_OK ? "ok" : "missing");
    }

    void InitializeDisplay() {
        esp_lcd_panel_io_i2c_config_t io_config = {
            .dev_addr = 0x3C,
            .scl_speed_hz = 400 * 1000,
            .control_phase_bytes = 1,
            .dc_bit_offset = 6,
            .lcd_cmd_bits = 8,
            .lcd_param_bits = 8,
            .on_color_trans_done = nullptr,
            .user_ctx = nullptr,
            .flags = {
                .dc_low_on_data = 0,
                .disable_control_phase = 0,
            },
        };
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(i2c_bus_, &io_config, &panel_io_));

        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.reset_gpio_num = GPIO_NUM_NC;
        panel_config.bits_per_pixel = 1;
        esp_lcd_panel_ssd1306_config_t ssd1306_config = {
            .height = static_cast<uint8_t>(DISPLAY_HEIGHT),
        };
        panel_config.vendor_config = &ssd1306_config;
        ESP_ERROR_CHECK(esp_lcd_new_panel_ssd1306(panel_io_, &panel_config, &panel_));

        if (esp_lcd_panel_reset(panel_) != ESP_OK || esp_lcd_panel_init(panel_) != ESP_OK) {
            ESP_LOGE(TAG, "SSD1306 init failed, falling back to NoDisplay");
            display_ = new NoDisplay();
            return;
        }

        // Vertical-flip switch: DISPLAY_UPSIDE_DOWN=1 flips Y on top of DISPLAY_MIRROR_Y.
        // Do NOT use esp_lcd_panel_mirror() for Y: on a split-color SSD1306 it
        // flips the whole panel and moves content into the yellow strip.
        // OledDisplay/LVGL keeps the normal layout; RoboEyes flips its own buffer.
        const bool mirror_x = DISPLAY_MIRROR_X;
        const bool mirror_y = DISPLAY_MIRROR_Y;
        ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel_, true));
#ifdef USE_ROBOEYES_EMOTION
        display_ = new C3OledDisplay(panel_io_, panel_, DISPLAY_WIDTH, DISPLAY_HEIGHT,
                                     mirror_x, mirror_y, &robo_eyes_, DISPLAY_SCREEN_TYPE,
                                     DISPLAY_UPSIDE_DOWN != 0);
#else
        display_ = new OledDisplay(panel_io_, panel_, DISPLAY_WIDTH, DISPLAY_HEIGHT,
                                   mirror_x, mirror_y);
#endif
    }

    void InitializeButtons() {
        boot_button_.OnClick([this]() {
            auto& app = Application::GetInstance();
            if (app.GetDeviceState() == kDeviceStateStarting) {
                EnterWifiConfigMode();
                return;
            }
            app.ToggleChatState();
        });
    }

    void InitializeTools() {
        auto& mcp_server = McpServer::GetInstance();
        mcp_server.AddTool("self.system.reconfigure_wifi",
            "End the current conversation and enter WiFi configuration mode. "
            "Use when the user asks to reconfigure WiFi, switch networks or says 重新配网/更换 WiFi. "
            "**CAUTION** You must ask the user to confirm this action.",
            PropertyList(), [this](const PropertyList&) -> ReturnValue {
                // MCP callbacks may run outside the main task; schedule the state change.
                Application::GetInstance().Schedule([this]() {
                    EnterWifiConfigMode();
                });
                return true;
            });
    }

public:
    C3ProMiniBoard() : boot_button_(BOOT_BUTTON_GPIO, false, 0, 0, true) {
        InitializeI2c();
        InitializeDisplay();
#ifdef USE_ROBOEYES_EMOTION
        robo_eyes_.SetPanel(panel_);
        robo_eyes_.SetScreenType(DISPLAY_SCREEN_TYPE);
        robo_eyes_.SetUpsideDown(DISPLAY_UPSIDE_DOWN != 0);
        robo_eyes_.Begin(DISPLAY_WIDTH, DISPLAY_HEIGHT);
#endif
        InitializeButtons();
        InitializeTools();
    }

    void StartNetwork() override {
        WifiBoard::StartNetwork();
        vTaskDelay(pdMS_TO_TICKS(1000));
#ifdef USE_ROBOEYES_EMOTION
        http_control_server_ = new HttpControlServer(&robo_eyes_);
        http_control_server_->Start(HTTP_CONTROL_PORT);
#endif
    }

    virtual Display* GetDisplay() override {
        return display_;
    }

    virtual Led* GetLed() override {
        static NoLed led;
        return &led;
    }

    virtual AudioCodec* GetAudioCodec() override {
        static NoAudioCodecDuplex audio_codec(
            AUDIO_INPUT_SAMPLE_RATE, AUDIO_OUTPUT_SAMPLE_RATE,
            AUDIO_I2S_GPIO_BCLK, AUDIO_I2S_GPIO_WS,
            AUDIO_I2S_GPIO_DOUT, AUDIO_I2S_GPIO_DIN
#ifdef AUDIO_INPUT_DC_BLOCK
            , true
#endif
        );
        return &audio_codec;
    }

    virtual void SetPowerSaveLevel(PowerSaveLevel level) override {
        WifiBoard::SetPowerSaveLevel(level);
    }
};

DECLARE_BOARD(C3ProMiniBoard);
