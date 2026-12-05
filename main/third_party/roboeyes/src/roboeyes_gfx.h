#pragma once

// A tiny Adafruit-GFX-compatible 1-bit framebuffer for RoboEyes.
// It implements only the primitives used by FluxGarage_RoboEyes.h:
//   clearDisplay(), display(), fillRoundRect(), fillTriangle()
// and lets the caller supply the final flush to any OLED panel.

#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include "roboeyes_idf.h"

class RoboEyesGfx {
public:
    // Called by display() with the packed 1-bit framebuffer (MSB first).
    // Buffer is mutable so callers can apply lightweight post-processing.
    using FlushCallback = std::function<void(uint8_t* buffer, int width, int height)>;

    bool Begin(int width, int height);
    void SetFlushCallback(FlushCallback cb) { flush_ = std::move(cb); }

    // Adafruit-GFX compatible API used by RoboEyes.
    void clearDisplay();
    void display();
    void fillRect(int x, int y, int w, int h, uint8_t color);
    void fillRoundRect(int x, int y, int w, int h, int r, uint8_t color);
    void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, uint8_t color);

    const uint8_t* GetBuffer() const { return buffer_.data(); }
    int width() const { return width_; }
    int height() const { return height_; }

private:
    void SetPixel(int x, int y, uint8_t color);

    std::vector<uint8_t> buffer_;
    int width_ = 0;
    int height_ = 0;
    int stride_ = 0;
    FlushCallback flush_;
};
