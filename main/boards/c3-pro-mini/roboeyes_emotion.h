#pragma once

// Board-level integration of the vendored FluxGarage RoboEyes library.
// The 0.96" OLED is a dual-color panel: top 16 rows yellow, bottom 48 rows
// blue. All writes are selected by display region.

#include <esp_lcd_panel_ops.h>
#include <lvgl.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "FluxGarage_RoboEyes.h"
#include "oled_screen.h"
#include "roboeyes_gfx.h"

// 1 = upper yellow strip, 2 = lower blue area, 3 = whole screen.
enum class OledDisplayRegion {
    TopYellow = 1,
    BottomBlue = 2,
    Full = 3,
};

class RoboEyesEmotion {
public:
    bool Begin(int width, int height);
    void SetPanel(esp_lcd_panel_handle_t panel) { panel_ = panel; }
    void SetScreenType(OledScreenType type);
    void SetRegion(OledDisplayRegion region) { region_ = region; }
    void SetUpsideDown(bool on) { upside_down_ = on; }
    // Map an LLM/display emotion name to a RoboEyes expression.
    void SetEmotion(const char* emotion);
    // Instantly switch to an expression picked from the control UI (HTTP button).
    void SetExpressionNow(const char* emotion);
    // Whether the given LLM/display emotion name is a supported RoboEyes expression.
    static bool IsSupportedEmotion(const char* name);
    // Names of all supported expressions.
    static const std::vector<std::string>& SupportedEmotionNames();
    // Show centered status text in the blue region (replaces original UI).
    void SetStatusText(const std::string& text);

    // Generic row-major 1-bit buffer -> SSD1306 page-format write to a region.
    bool DrawRegion(OledDisplayRegion region, const uint8_t* buffer, int w, int h);
    bool ClearRegion(OledDisplayRegion region);

private:
    static void TimerCallback(lv_timer_t* timer);
    void HideOriginalUi();
    void RestoreOriginalUi();
    void EnsureTextLabel();
    void ShowTextLabel(bool show);
    void UpdateTextLayout();
    void UpdateVisibilityAndDraw();
    void ApplyExpression(int emotion);
    void DrawOverlay(uint8_t* buffer, int w, int h, int emotion) const;
    int RegionY(OledDisplayRegion region) const;
    int RegionHeight(OledDisplayRegion region) const;

    esp_lcd_panel_handle_t panel_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    OledScreenType screen_type_ = OledScreenType::kDualColor;
    OledDisplayRegion region_ = OledDisplayRegion::BottomBlue;
    std::vector<uint8_t> panel_buffer_;
    std::vector<std::pair<lv_obj_t*, bool>> original_ui_;
    bool original_ui_hidden_ = false;
    bool upside_down_ = false;
    bool external_emotion_ = false;  // user-picked expression overrides state-driven rule
    lv_obj_t* text_container_ = nullptr;
    lv_obj_t* text_label_ = nullptr;
    std::string status_text_;
    bool text_mode_ = false;

    RoboEyesGfx gfx_;
    RoboEyes<RoboEyesGfx> eyes_{gfx_};
    lv_timer_t* timer_ = nullptr;
    bool visible_ = false;
    int applied_state_ = -1;
    int requested_emotion_ = 0;  // EyeEmotion::EYE_NEUTRAL
};
