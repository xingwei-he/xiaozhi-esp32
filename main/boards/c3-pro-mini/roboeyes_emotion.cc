#include "roboeyes_emotion.h"

#include <application.h>
#include <device_state.h>
#include <esp_log.h>
#include <esp_lvgl_port.h>
#include <algorithm>
#include <cstring>

#define TAG "RoboEyesEmotion"

namespace {

enum EyeEmotion : int {
    EYE_NEUTRAL = 0,
    EYE_HAPPY,
    EYE_LAUGHING,
    EYE_FUNNY,
    EYE_SAD,
    EYE_ANGRY,
    EYE_CRYING,
    EYE_LOVING,
    EYE_EMBARRASSED,
    EYE_SURPRISED,
    EYE_SHOCKED,
    EYE_THINKING,
    EYE_WINKING,
    EYE_COOL,
    EYE_RELAXED,
    EYE_DELICIOUS,
    EYE_KISSY,
    EYE_CONFIDENT,
    EYE_SLEEPY,
    EYE_SILLY,
    EYE_CONFUSED,
};

struct EyePreset {
    uint8_t mood;        // RoboEyes mood macro
    bool curious;
    bool laugh;
    bool confused;
    bool hflicker;
    bool vflicker;
    bool sweat;
    int width;           // -1 keep default
    int height;          // -1 keep default
    int radius;          // -1 keep default
    int space;           // -1 keep default
    uint8_t position;    // DEFAULT/N/NE...
    bool center;
};

struct EmotionEntry {
    const char* name;
    int emotion;
};

const EmotionEntry kEmotionTable[] = {
    {"neutral", EYE_NEUTRAL},
    {"happy", EYE_HAPPY},
    {"laughing", EYE_LAUGHING},
    {"funny", EYE_FUNNY},
    {"sad", EYE_SAD},
    {"angry", EYE_ANGRY},
    {"crying", EYE_CRYING},
    {"loving", EYE_LOVING},
    {"embarrassed", EYE_EMBARRASSED},
    {"surprised", EYE_SURPRISED},
    {"suprised", EYE_SURPRISED},
    {"shocked", EYE_SHOCKED},
    {"thinking", EYE_THINKING},
    {"winking", EYE_WINKING},
    {"cool", EYE_COOL},
    {"relaxed", EYE_RELAXED},
    {"delicious", EYE_DELICIOUS},
    {"kissy", EYE_KISSY},
    {"confident", EYE_CONFIDENT},
    {"sleepy", EYE_SLEEPY},
    {"silly", EYE_SILLY},
    {"confused", EYE_CONFUSED},
};

bool LookupEmotion(const char* name, int& emotion) {
    if (name == nullptr) {
        return false;
    }
    for (const auto& entry : kEmotionTable) {
        if (strcmp(name, entry.name) == 0) {
            emotion = entry.emotion;
            return true;
        }
    }
    return false;
}

EyeEmotion EmotionFromName(const char* name) {
    int emotion = EYE_NEUTRAL;
    LookupEmotion(name, emotion);
    return static_cast<EyeEmotion>(emotion);
}

EyePreset PresetFor(EyeEmotion e) {
    // Defaults: neutral open eyes.
    EyePreset p{DEFAULT, false, false, false, false, false, false, 36, 36, 8, 10, DEFAULT, true};
    switch (e) {
        case EYE_NEUTRAL: break;
        case EYE_HAPPY:      p.mood = HAPPY; break;
        case EYE_LAUGHING:   p.mood = HAPPY; p.laugh = true; break;
        case EYE_FUNNY:      p.mood = HAPPY; p.laugh = true; p.position = NE; p.center = false; break;
        case EYE_SAD:        p.mood = TIRED; p.position = S; p.center = false; break;
        case EYE_ANGRY:      p.mood = ANGRY; break;
        case EYE_CRYING:     p.mood = TIRED; p.position = S; p.center = false; p.sweat = true; break;
        case EYE_LOVING: {
            // Loving: heart eyes on neutral-style centred geometry; blinking
            // follows the neutral autoblinker behaviour (one blink at a time).
            p.mood = HAPPY;
            p.curious = false;
            p.width = 36;
            p.height = 36;
            p.radius = 8;
            p.position = DEFAULT;
            p.center = true;
            break;
        }
        case EYE_EMBARRASSED:p.mood = DEFAULT; p.position = SW; p.center = false; p.width = 30; p.height = 28; break;
        case EYE_SURPRISED:  p.mood = DEFAULT; p.curious = true; p.width = 44; p.height = 44; p.radius = 10; break;
        case EYE_SHOCKED:    p.mood = DEFAULT; p.curious = true; p.width = 46; p.height = 46; p.radius = 10; p.hflicker = true; break;
        case EYE_THINKING:   p.mood = DEFAULT; p.position = NE; p.center = false; p.width = 30; p.height = 28; break;
        case EYE_WINKING:    p.mood = DEFAULT; break;
        case EYE_COOL:       p.mood = DEFAULT; p.height = 20; p.radius = 4; break;
        case EYE_RELAXED:    p.mood = HAPPY; p.height = 28; break;
        case EYE_DELICIOUS:  p.mood = HAPPY; break;
        case EYE_KISSY:      p.mood = HAPPY; p.width = 32; p.height = 30; break;
        case EYE_CONFIDENT:  p.mood = DEFAULT; p.height = 26; p.position = N; p.center = false; break;
        case EYE_SLEEPY:     p.mood = TIRED; p.height = 24; break;
        case EYE_SILLY:      p.mood = DEFAULT; p.curious = true; p.position = NW; p.center = false; break;
        case EYE_CONFUSED:   p.mood = DEFAULT; p.confused = true; break;
        default: break;
    }
    return p;
}

inline void PSet(uint8_t* buf, int w, int h, int x, int y, uint8_t color) {
    if (x < 0 || y < 0 || x >= w || y >= h) return;
    const int stride = (w + 7) / 8;
    uint8_t& b = buf[y * stride + x / 8];
    const uint8_t mask = static_cast<uint8_t>(0x80u >> (x & 7));
    if (color) b |= mask; else b &= static_cast<uint8_t>(~mask);
}

void DrawHLine(uint8_t* buf, int w, int h, int x, int y, int len, uint8_t color) {
    for (int i = 0; i < len; ++i) PSet(buf, w, h, x + i, y, color);
}
void FillRectBuf(uint8_t* buf, int w, int h, int x, int y, int rw, int rh, uint8_t color) {
    for (int yy = y; yy < y + rh; ++yy)
        for (int xx = x; xx < x + rw; ++xx)
            PSet(buf, w, h, xx, yy, color);
}

void DrawHeart(uint8_t* buf, int w, int h, int cx, int cy, int s, uint8_t color) {
    // Small pixel heart, s is half-size.
    // Rows relative to cy-s.
    static const char* rows[] = {
        ".##.##.",
        "#######",
        "#######",
        ".#####.",
        "..###..",
        "...#...",
    };
    const int rh = 6;
    const int rw = 7;
    int x0 = cx - rw / 2;
    int y0 = cy - rh / 2;
    for (int ry = 0; ry < rh; ++ry) {
        for (int rx = 0; rx < rw; ++rx) {
            if (rows[ry][rx] == '#') {
                // scale by s (1 or 2)
                for (int sy = 0; sy < s; ++sy)
                    for (int sx = 0; sx < s; ++sx)
                        PSet(buf, w, h, x0 + rx * s + sx, y0 + ry * s + sy, color);
            }
        }
    }
}

void DrawTear(uint8_t* buf, int w, int h, int x, int y) {
    // Simple 3x5 tear drop.
    PSet(buf,w,h,x+1,y,1);
    PSet(buf,w,h,x,y+1,1); PSet(buf,w,h,x+1,y+1,1); PSet(buf,w,h,x+2,y+1,1);
    PSet(buf,w,h,x,y+2,1); PSet(buf,w,h,x+1,y+2,1); PSet(buf,w,h,x+2,y+2,1);
    PSet(buf,w,h,x,y+3,1); PSet(buf,w,h,x+1,y+3,1); PSet(buf,w,h,x+2,y+3,1);
    PSet(buf,w,h,x+1,y+4,1);
}

}  // namespace

int RoboEyesEmotion::RegionY(OledDisplayRegion region) const {
    if (region == OledDisplayRegion::TopYellow || region == OledDisplayRegion::Full) {
        return 0;
    }
    return OledTopLines(screen_type_);
}

int RoboEyesEmotion::RegionHeight(OledDisplayRegion region) const {
    if (region == OledDisplayRegion::TopYellow) {
        return OledTopLines(screen_type_);
    }
    if (region == OledDisplayRegion::BottomBlue) {
        return height_ - OledTopLines(screen_type_);
    }
    return height_;
}

void RoboEyesEmotion::SetScreenType(OledScreenType type) {
    screen_type_ = type;
    // A dual-color panel only owns the lower blue region; a mono panel can use
    // the whole 128x64 area.
    region_ = (type == OledScreenType::kDualColor) ? OledDisplayRegion::BottomBlue
                                                   : OledDisplayRegion::Full;
}

bool RoboEyesEmotion::DrawRegion(OledDisplayRegion region, const uint8_t* buffer, int w, int h) {
    if (panel_ == nullptr || buffer == nullptr || w <= 0 || h <= 0) {
        return false;
    }
    const int y0 = RegionY(region);
    const int region_h = std::min(RegionHeight(region), h);
    const int pages = region_h / 8;
    if (pages <= 0) {
        return false;
    }

    // A dual-color panel has a physical yellow/blue boundary. RoboEyes only
    // draws in the blue region, but the mirror rule is defined for the whole
    // panel, so compose a full frame (yellow area blank) and flip each region
    // independently. This keeps the color split intact.
    const bool compose_full_frame =
        (screen_type_ == OledScreenType::kDualColor &&
         region == OledDisplayRegion::BottomBlue && height_ > region_h);

    if (compose_full_frame) {
        const int full_pages = height_ / 8;
        const int top_pages = OledTopLines(screen_type_) / 8;
        panel_buffer_.assign(static_cast<size_t>(full_pages) * w, 0);
        OledPackPageFormat(buffer, w, region_h,
                           panel_buffer_.data() + static_cast<size_t>(top_pages) * w);
        if (upside_down_) {
            OledMirrorFrame(panel_buffer_.data(), w, height_, screen_type_);
        }
        lvgl_port_lock(1000);
        esp_lcd_panel_draw_bitmap(panel_, 0, 0, w, height_, panel_buffer_.data());
        lvgl_port_unlock();
        return true;
    }

    panel_buffer_.resize(static_cast<size_t>(pages) * w);
    OledPackPageFormat(buffer, w, region_h, panel_buffer_.data());
    if (upside_down_) {
        OledMirrorFrame(panel_buffer_.data(), w, region_h, screen_type_);
    }

    lvgl_port_lock(1000);
    esp_lcd_panel_draw_bitmap(panel_, 0, y0, w, y0 + region_h, panel_buffer_.data());
    lvgl_port_unlock();
    return true;
}

bool RoboEyesEmotion::ClearRegion(OledDisplayRegion region) {
    if (panel_ == nullptr || width_ <= 0) {
        return false;
    }
    const int y0 = RegionY(region);
    const int region_h = RegionHeight(region);
    if (region_h <= 0) {
        return false;
    }
    panel_buffer_.assign(static_cast<size_t>(region_h / 8) * width_, 0);
    lvgl_port_lock(1000);
    esp_lcd_panel_draw_bitmap(panel_, 0, y0, width_, y0 + region_h, panel_buffer_.data());
    lvgl_port_unlock();
    return true;
}

void RoboEyesEmotion::DrawOverlay(uint8_t* buffer, int w, int h, int emotion) const {
    if (buffer == nullptr) return;
    const int e = emotion;
    // Compute approximate eye centers from current geometry.
    const int left_cx = eyes_.eyeLx + eyes_.eyeLwidthCurrent / 2;
    const int right_cx = eyes_.eyeRx + eyes_.eyeRwidthCurrent / 2;
    const int eye_cy = eyes_.eyeLy + eyes_.eyeLheightCurrent / 2;

    if (e == EYE_CRYING) {
        DrawTear(buffer, w, h, left_cx - 10, eye_cy + 6);
        DrawTear(buffer, w, h, right_cx + 8, eye_cy + 6);
    } else if (e == EYE_LOVING) {
        // Replace eyes with hearts.
        FillRectBuf(buffer, w, h, eyes_.eyeLx - 4, eyes_.eyeLy - 4, eyes_.eyeLwidthCurrent + 8, eyes_.eyeLheightCurrent + 8, 0);
        FillRectBuf(buffer, w, h, eyes_.eyeRx - 4, eyes_.eyeRy - 4, eyes_.eyeRwidthCurrent + 8, eyes_.eyeRheightCurrent + 8, 0);
        DrawHeart(buffer, w, h, left_cx, eye_cy, 2, 1);
        DrawHeart(buffer, w, h, right_cx, eye_cy, 2, 1);
    } else if (e == EYE_EMBARRASSED) {
        // Blush dots
        FillRectBuf(buffer, w, h, left_cx - 14, eye_cy + 8, 2, 2, 1);
        FillRectBuf(buffer, w, h, left_cx - 10, eye_cy + 9, 2, 2, 1);
        FillRectBuf(buffer, w, h, right_cx + 10, eye_cy + 8, 2, 2, 1);
        FillRectBuf(buffer, w, h, right_cx + 14, eye_cy + 9, 2, 2, 1);
    } else if (e == EYE_COOL) {
        // Glasses bridge + top bars (only over eyes).
        const int y = eye_cy - 2;
        DrawHLine(buffer, w, h, eyes_.eyeLx, y, eyes_.eyeLwidthCurrent, 1);
        DrawHLine(buffer, w, h, eyes_.eyeRx, y, eyes_.eyeRwidthCurrent, 1);
        DrawHLine(buffer, w, h, eyes_.eyeLx + eyes_.eyeLwidthCurrent, y, eyes_.eyeRx - (eyes_.eyeLx + eyes_.eyeLwidthCurrent), 1);
    } else if (e == EYE_WINKING) {
        // Force right eye as a closed line.
        FillRectBuf(buffer, w, h, eyes_.eyeRx - 2, eyes_.eyeRy - 2, eyes_.eyeRwidthCurrent + 4, eyes_.eyeRheightCurrent + 6, 0);
        DrawHLine(buffer, w, h, eyes_.eyeRx + 2, eye_cy, eyes_.eyeRwidthCurrent - 4, 1);
    } else if (e == EYE_SLEEPY) {
        // Extra droop: trim a bit more from top of eyes for sleepy look.
        FillRectBuf(buffer, w, h, eyes_.eyeLx - 1, eyes_.eyeLy - 1, eyes_.eyeLwidthCurrent + 2, 4, 0);
        FillRectBuf(buffer, w, h, eyes_.eyeRx - 1, eyes_.eyeRy - 1, eyes_.eyeRwidthCurrent + 2, 4, 0);
    } else if (e == EYE_DELICIOUS) {
        PSet(buffer, w, h, right_cx + 10, h - 6, 1);
        PSet(buffer, w, h, right_cx + 10, h - 5, 1);
        PSet(buffer, w, h, right_cx + 11, h - 5, 1);
        PSet(buffer, w, h, right_cx + 10, h - 4, 1);
    } else if (e == EYE_KISSY) {
        const int mx = (left_cx + right_cx) / 2 + 10;
        const int my = h - 8;
        PSet(buffer, w, h, mx, my, 1);
        PSet(buffer, w, h, mx + 1, my + 1, 1);
        PSet(buffer, w, h, mx, my + 2, 1);
    } else if (e == EYE_CONFIDENT) {
        // Flat top lids (narrow the top slightly).
        FillRectBuf(buffer, w, h, eyes_.eyeLx - 1, eyes_.eyeLy - 1, eyes_.eyeLwidthCurrent + 2, 4, 0);
        FillRectBuf(buffer, w, h, eyes_.eyeRx - 1, eyes_.eyeRy - 1, eyes_.eyeRwidthCurrent + 2, 4, 0);
    } else if (e == EYE_THINKING) {
        // small brow dots
        PSet(buffer, w, h, right_cx + 18, eye_cy - 14, 1);
        PSet(buffer, w, h, right_cx + 20, eye_cy - 15, 1);
        PSet(buffer, w, h, right_cx + 22, eye_cy - 14, 1);
    }
}

void RoboEyesEmotion::ApplyExpression(int emotion) {
    const EyeEmotion e = static_cast<EyeEmotion>(emotion);
    const EyePreset p = PresetFor(e);

    // Reset animation/toggles.
    eyes_.setHFlicker(false, 0);
    eyes_.setVFlicker(false, 0);
    eyes_.setSweat(false);
    eyes_.laugh = false;
    eyes_.confused = false;
    eyes_.curious = p.curious;
    eyes_.cyclops = false;

    // Base mood.
    eyes_.tired = (p.mood == TIRED);
    eyes_.angry = (p.mood == ANGRY);
    eyes_.happy = (p.mood == HAPPY);

    // Geometry.
    const int w = (p.width > 0) ? p.width : 36;
    const int h = (p.height > 0) ? p.height : 36;
    const int r = (p.radius > 0) ? p.radius : 8;
    const int s = (p.space > 0) ? p.space : 10;
    eyes_.eyeLwidthDefault = w;  eyes_.eyeLwidthCurrent = w;  eyes_.eyeLwidthNext = w;
    eyes_.eyeRwidthDefault = w;  eyes_.eyeRwidthCurrent = w;  eyes_.eyeRwidthNext = w;
    eyes_.eyeLheightDefault = h; eyes_.eyeLheightCurrent = h; eyes_.eyeLheightNext = h;
    eyes_.eyeRheightDefault = h; eyes_.eyeRheightCurrent = h; eyes_.eyeRheightNext = h;
    eyes_.eyeLborderRadiusDefault = r; eyes_.eyeLborderRadiusCurrent = r; eyes_.eyeLborderRadiusNext = r;
    eyes_.eyeRborderRadiusDefault = r; eyes_.eyeRborderRadiusCurrent = r; eyes_.eyeRborderRadiusNext = r;
    eyes_.spaceBetweenDefault = s; eyes_.spaceBetweenCurrent = s; eyes_.spaceBetweenNext = s;

    eyes_.setAutoblinker(true, (e == EYE_SLEEPY || e == EYE_THINKING) ? 3 : 2,
                         (e == EYE_SLEEPY || e == EYE_THINKING) ? 4 : 3);
    eyes_.setIdleMode(false);
    eyes_.open();

    if (p.center) {
        eyes_.setPosition(DEFAULT);
    } else {
        eyes_.setPosition(p.position);
    }

    if (p.laugh) {
        eyes_.anim_laugh();
    }
    if (p.confused) {
        eyes_.anim_confused();
    }
    if (p.hflicker) {
        eyes_.setHFlicker(true, 2);
    }
    if (p.vflicker) {
        eyes_.setVFlicker(true, 2);
    }
    if (p.sweat) {
        eyes_.setSweat(true);
    }

    // Special: sleepy starts half-closed.
    if (e == EYE_SLEEPY) {
        eyes_.eyeLheightCurrent = 10; eyes_.eyeLheightNext = 10;
        eyes_.eyeRheightCurrent = 10; eyes_.eyeRheightNext = 10;
    }
    // Silly: big/small rounded eyes.
    if (e == EYE_SILLY) {
        eyes_.eyeLwidthDefault = 40; eyes_.eyeLwidthCurrent = 40; eyes_.eyeLwidthNext = 40;
        eyes_.eyeLheightDefault = 40; eyes_.eyeLheightCurrent = 40; eyes_.eyeLheightNext = 40;
        eyes_.eyeLborderRadiusDefault = 10; eyes_.eyeLborderRadiusCurrent = 10; eyes_.eyeLborderRadiusNext = 10;
        eyes_.eyeRwidthDefault = 24; eyes_.eyeRwidthCurrent = 24; eyes_.eyeRwidthNext = 24;
        eyes_.eyeRheightDefault = 24; eyes_.eyeRheightCurrent = 24; eyes_.eyeRheightNext = 24;
        eyes_.eyeRborderRadiusDefault = 6; eyes_.eyeRborderRadiusCurrent = 6; eyes_.eyeRborderRadiusNext = 6;
    }
}

bool RoboEyesEmotion::Begin(int width, int height) {
    if (width <= 0 || height <= OledTopLines(screen_type_)) {
        return false;
    }
    width_ = width;
    height_ = height;

    // RoboEyes only owns the lower blue region; generate frames at that size
    // so no part of the animation is clipped.
    const int eyes_height = RegionHeight(region_);
    if (!gfx_.Begin(width_, eyes_height)) {
        return false;
    }
    gfx_.SetFlushCallback([this](uint8_t* buffer, int w, int h) {
        DrawOverlay(buffer, w, h, requested_emotion_);
        DrawRegion(region_, buffer, w, h);
    });
    eyes_.begin(width_, eyes_height, 25);
    eyes_.setAutoblinker(true, 2, 3);
    eyes_.setIdleMode(true, 3, 4);
    ApplyExpression(EYE_NEUTRAL);

    // Hide the original UI lazily: OledDisplay::SetupUI() runs after the board
    // constructor, so do this on the first timer tick.
    timer_ = lv_timer_create(TimerCallback, 40, this);  // ~25 fps
    return timer_ != nullptr;
}

void RoboEyesEmotion::HideOriginalUi() {
    if (original_ui_hidden_) {
        return;
    }
    original_ui_.clear();
    lv_obj_t* screen = lv_screen_active();
    const uint32_t count = lv_obj_get_child_count(screen);
    for (uint32_t i = 0; i < count; ++i) {
        lv_obj_t* child = lv_obj_get_child(screen, i);
        if (child == nullptr || child == text_container_ || child == text_label_) {
            continue;
        }
        original_ui_.emplace_back(child, lv_obj_has_flag(child, LV_OBJ_FLAG_HIDDEN));
        lv_obj_add_flag(child, LV_OBJ_FLAG_HIDDEN);
    }
    if (original_ui_.empty()) {
        // OledDisplay::SetupUI() may not have created the widgets yet. Retry on
        // the next tick instead of latching "hidden" with nothing recorded.
        return;
    }
    original_ui_hidden_ = true;
    ESP_LOGI(TAG, "Hid %u original UI objects", original_ui_.size());
}

void RoboEyesEmotion::RestoreOriginalUi() {
    if (!original_ui_hidden_) {
        return;
    }
    original_ui_hidden_ = false;
    for (auto& [obj, was_hidden] : original_ui_) {
        if (obj == nullptr) {
            continue;
        }
        if (was_hidden) {
            lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
        }
    }
    original_ui_.clear();
}

void RoboEyesEmotion::SetEmotion(const char* emotion) {
    requested_emotion_ = static_cast<int>(EmotionFromName(emotion));

    // Apply immediately only where this emotion is visible.
    const auto state = Application::GetInstance().GetDeviceState();
    if (state == kDeviceStateSpeaking) {
        ApplyExpression(requested_emotion_);
        eyes_.setIdleMode(true, 3, 4);  // speaking keeps wandering per rule
    } else if (state == kDeviceStateListening) {
        ApplyExpression(EYE_NEUTRAL);
        eyes_.setIdleMode(false);
        eyes_.setPosition(DEFAULT);
    }
    // idle/connecting keep previous rule (neutral/default expression).
}

bool RoboEyesEmotion::IsSupportedEmotion(const char* name) {
    int emotion = EYE_NEUTRAL;
    return LookupEmotion(name, emotion);
}

const std::vector<std::string>& RoboEyesEmotion::SupportedEmotionNames() {
    static const std::vector<std::string> kNames = {
        "neutral", "happy", "laughing", "funny", "sad", "angry", "crying", "loving",
        "embarrassed", "surprised", "shocked", "thinking", "winking", "cool", "relaxed",
        "delicious", "kissy", "confident", "sleepy", "silly", "confused",
    };
    return kNames;
}

void RoboEyesEmotion::SetExpressionNow(const char* emotion) {
    int requested = EYE_NEUTRAL;
    if (!LookupEmotion(emotion, requested)) {
        return;
    }
    requested_emotion_ = requested;
    // An expression picked from the control UI overrides the state-driven rule;
    // the LVGL timer tick applies it on the next frame.
    external_emotion_ = true;
}

void RoboEyesEmotion::EnsureTextLabel() {
    if (text_container_ != nullptr) {
        return;
    }
    lvgl_port_lock(0);
    lv_obj_t* screen = lv_screen_active();

    // Clip the text to the blue region so wrapped/oversized content never
    // spills into the yellow strip or outside the panel.
    text_container_ = lv_obj_create(screen);
    lv_obj_set_size(text_container_, width_, RegionHeight(region_));
    lv_obj_set_pos(text_container_, 0, RegionY(region_));
    lv_obj_set_style_bg_opa(text_container_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(text_container_, 0, 0);
    lv_obj_set_style_radius(text_container_, 0, 0);
    lv_obj_set_style_pad_all(text_container_, 0, 0);
    lv_obj_remove_flag(text_container_, LV_OBJ_FLAG_SCROLLABLE);

    text_label_ = lv_label_create(text_container_);
    lv_obj_set_width(text_label_, width_);
    lv_obj_set_style_text_align(text_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_all(text_label_, 0, 0);
    lv_obj_set_style_text_line_space(text_label_, 0, 0);
    lv_label_set_long_mode(text_label_, LV_LABEL_LONG_WRAP);
    // The OLED is driven in inverted monochrome mode: LVGL black maps to a
    // lit pixel (white), LVGL white maps to an unlit pixel (black).
    lv_obj_set_style_text_color(text_label_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(text_label_, LV_OPA_TRANSP, 0);
    lv_obj_set_pos(text_label_, 0, 0);
    lv_label_set_text(text_label_, status_text_.c_str());

    lv_obj_add_flag(text_container_, LV_OBJ_FLAG_HIDDEN);
    lvgl_port_unlock();
}

void RoboEyesEmotion::UpdateTextLayout() {
    if (text_label_ == nullptr) {
        return;
    }
    lv_anim_delete(text_label_, nullptr);
    lv_obj_update_layout(text_label_);

    const int region_h = RegionHeight(region_);
    const int text_h = lv_obj_get_height(text_label_);
    if (text_h <= region_h) {
        // Fits: center vertically inside the blue region.
        lv_obj_set_y(text_label_, (region_h - text_h) / 2);
        return;
    }

    // Too tall to fit: scroll from top to bottom and back so every line is
    // eventually visible instead of being clipped.
    lv_obj_set_y(text_label_, 0);
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, text_label_);
    lv_anim_set_exec_cb(&anim, [](void* var, int32_t value) {
        lv_obj_set_y(static_cast<lv_obj_t*>(var), value);
    });
    lv_anim_set_values(&anim, 0, -(text_h - region_h));
    lv_anim_set_duration(&anim, 2500);
    lv_anim_set_reverse_duration(&anim, 2500);
    lv_anim_set_reverse_delay(&anim, 700);
    lv_anim_set_repeat_delay(&anim, 700);
    lv_anim_set_repeat_count(&anim, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&anim);
    ESP_LOGI(TAG, "Status text overflow: %d > %d, scrolling", text_h, region_h);
}

void RoboEyesEmotion::ShowTextLabel(bool show) {
    if (text_container_ == nullptr || text_label_ == nullptr) {
        return;
    }
    lvgl_port_lock(0);
    if (show) {
        if (std::strcmp(lv_label_get_text(text_label_), status_text_.c_str()) != 0) {
            lv_label_set_text(text_label_, status_text_.c_str());
        }
        lv_obj_remove_flag(text_container_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(text_container_);
        UpdateTextLayout();
    } else {
        lv_anim_delete(text_label_, nullptr);
        lv_obj_add_flag(text_container_, LV_OBJ_FLAG_HIDDEN);
    }
    lvgl_port_unlock();
}

void RoboEyesEmotion::SetStatusText(const std::string& text) {
    status_text_ = text;
    if (text_label_ != nullptr && text_mode_) {
        ShowTextLabel(true);
    }
}

void RoboEyesEmotion::UpdateVisibilityAndDraw() {
    const auto state = Application::GetInstance().GetDeviceState();
    const bool show_roboeyes =
        panel_ != nullptr &&
        (state == kDeviceStateIdle || state == kDeviceStateConnecting ||
         state == kDeviceStateListening || state == kDeviceStateSpeaking ||
         state == kDeviceStateUnknown);
    const bool show_text = panel_ != nullptr && !show_roboeyes;

    if (show_roboeyes || show_text) {
        HideOriginalUi();
        EnsureTextLabel();
    }

    if (show_text != text_mode_) {
        text_mode_ = show_text;
        if (text_mode_) {
            // Stop drawing roboeyes into the blue region before showing text.
            ClearRegion(region_);
            ShowTextLabel(true);
        } else {
            ShowTextLabel(false);
        }
    }

    if (show_roboeyes != visible_) {
        visible_ = show_roboeyes;
        if (!visible_) {
            applied_state_ = -1;
        }
        ESP_LOGI(TAG, "visible=%d text=%d state=%d", visible_, text_mode_, static_cast<int>(state));
    }

    if (show_roboeyes) {
        if (external_emotion_) {
            // Expression picked from the control UI (e.g. HTTP button): override
            // the state-driven expression until the next pick.
            ApplyExpression(static_cast<EyeEmotion>(requested_emotion_));
            external_emotion_ = false;
        } else if (applied_state_ != static_cast<int>(state)) {
            applied_state_ = static_cast<int>(state);
            if (state == kDeviceStateListening) {
                // Rule 1: listening -> neutral DEFAULT, centered, blink only.
                ApplyExpression(EYE_NEUTRAL);
                eyes_.setIdleMode(false);
                eyes_.setAutoblinker(true, 2, 3);
                eyes_.setPosition(DEFAULT);
            } else if (state == kDeviceStateSpeaking) {
                // Rule 3: speaking -> mapped LLM emotion, wandering + blinking.
                ApplyExpression(requested_emotion_);
                eyes_.setIdleMode(true, 3, 4);
            } else {
                // Rule 2: idle/connecting/unknown -> previous rule (DEFAULT, wandering + blinking).
                ApplyExpression(EYE_NEUTRAL);
                eyes_.setAutoblinker(true, 2, 3);
                eyes_.setIdleMode(true, 3, 4);
            }
        }
        eyes_.update();
    }
}

void RoboEyesEmotion::TimerCallback(lv_timer_t* timer) {
    auto* self = static_cast<RoboEyesEmotion*>(lv_timer_get_user_data(timer));
    if (self != nullptr) {
        self->UpdateVisibilityAndDraw();
    }
}
