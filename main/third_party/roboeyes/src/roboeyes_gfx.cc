#include "roboeyes_gfx.h"

#include <algorithm>
#include <cstring>
#include <utility>

// Force the full RoboEyes template to be compiled once for this display shim,
// so the ESP-IDF port is verified at build time rather than only when a board
// happens to include the header.
#include "FluxGarage_RoboEyes.h"
template class RoboEyes<RoboEyesGfx>;

bool RoboEyesGfx::Begin(int width, int height) {
    if (width <= 0 || height <= 0) {
        return false;
    }
    width_ = width;
    height_ = height;
    stride_ = (width + 7) / 8;
    buffer_.assign(static_cast<size_t>(stride_) * height, 0);
    return true;
}

void RoboEyesGfx::SetPixel(int x, int y, uint8_t color) {
    if (x < 0 || y < 0 || x >= width_ || y >= height_) {
        return;
    }
    uint8_t& byte_ref = buffer_[static_cast<size_t>(y) * stride_ + x / 8];
    const uint8_t mask = static_cast<uint8_t>(0x80u >> (x & 7));
    if (color) {
        byte_ref |= mask;
    } else {
        byte_ref &= static_cast<uint8_t>(~mask);
    }
}

void RoboEyesGfx::clearDisplay() {
    std::fill(buffer_.begin(), buffer_.end(), 0);
}

void RoboEyesGfx::display() {
    if (flush_) {
        flush_(buffer_.data(), width_, height_);
    }
}

void RoboEyesGfx::fillRect(int x, int y, int w, int h, uint8_t color) {
    for (int yy = y; yy < y + h; ++yy) {
        for (int xx = x; xx < x + w; ++xx) {
            SetPixel(xx, yy, color);
        }
    }
}

void RoboEyesGfx::fillRoundRect(int x, int y, int w, int h, int r, uint8_t color) {
    fillRect(x, y, w, h, color);
    if (r <= 0 || w <= 0 || h <= 0) {
        return;
    }
    r = std::min(r, std::min(w / 2, h / 2));
    // Round the corners: keep pixels whose distance from the corner's arc
    // center (x+r, y+r) is <= r. dx/dy are measured from the rectangle corner,
    // so the distance to that center is (r-dx, r-dy). The old condition
    // dx²+dy² > r² inverted this and produced concave (inward) corners.
    const uint8_t corner_color = 0;
    const int rr = r * r;
    for (int dy = 0; dy <= r; ++dy) {
        for (int dx = 0; dx <= r; ++dx) {
            const int ax = r - dx;
            const int ay = r - dy;
            if (ax * ax + ay * ay > rr) {
                SetPixel(x + dx, y + dy, corner_color);                 // top-left
                SetPixel(x + w - 1 - dx, y + dy, corner_color);         // top-right
                SetPixel(x + dx, y + h - 1 - dy, corner_color);         // bottom-left
                SetPixel(x + w - 1 - dx, y + h - 1 - dy, corner_color); // bottom-right
            }
        }
    }
}

void RoboEyesGfx::fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, uint8_t color) {
    const long area = static_cast<long>(x1 - x0) * (y2 - y0) -
                      static_cast<long>(x2 - x0) * (y1 - y0);
    if (area == 0) {
        return;
    }
    const int min_x = std::min({x0, x1, x2});
    const int max_x = std::max({x0, x1, x2});
    const int min_y = std::min({y0, y1, y2});
    const int max_y = std::max({y0, y1, y2});

    for (int y = min_y; y <= max_y; ++y) {
        for (int x = min_x; x <= max_x; ++x) {
            const long w0 = static_cast<long>(x1 - x0) * (y - y0) -
                            static_cast<long>(x - x0) * (y1 - y0);
            const long w1 = static_cast<long>(x2 - x1) * (y - y1) -
                            static_cast<long>(x - x1) * (y2 - y1);
            const long w2 = static_cast<long>(x0 - x2) * (y - y2) -
                            static_cast<long>(x - x2) * (y0 - y2);
            if ((w0 >= 0 && w1 >= 0 && w2 >= 0) || (w0 <= 0 && w1 <= 0 && w2 <= 0)) {
                SetPixel(x, y, color);
            }
        }
    }
}
