#include "oled_screen.h"

#include <cstring>

namespace {

uint8_t ReverseBits(uint8_t value) {
    value = static_cast<uint8_t>(((value & 0xF0) >> 4) | ((value & 0x0F) << 4));
    value = static_cast<uint8_t>(((value & 0xCC) >> 2) | ((value & 0x33) << 2));
    value = static_cast<uint8_t>(((value & 0xAA) >> 1) | ((value & 0x55) << 1));
    return value;
}

// Flip a run of SSD1306 pages vertically. page_count is in 8-row pages.
void FlipPages(uint8_t* buffer, int width, int first_page, int page_count) {
    for (int i = 0; i < page_count / 2; ++i) {
        const int top = first_page + i;
        const int bottom = first_page + page_count - 1 - i;
        for (int x = 0; x < width; ++x) {
            const uint8_t a = buffer[top * width + x];
            const uint8_t b = buffer[bottom * width + x];
            buffer[top * width + x] = ReverseBits(b);
            buffer[bottom * width + x] = ReverseBits(a);
        }
    }
    if (page_count & 1) {
        const int middle = first_page + page_count / 2;
        for (int x = 0; x < width; ++x) {
            buffer[middle * width + x] = ReverseBits(buffer[middle * width + x]);
        }
    }
}

}  // namespace

void OledPackPageFormat(const uint8_t* src, int width, int height, uint8_t* dst) {
    if (src == nullptr || dst == nullptr || width <= 0 || height <= 0) {
        return;
    }
    const int pages = height / 8;
    const int stride = (width + 7) / 8;
    std::memset(dst, 0, static_cast<size_t>(pages) * width);
    for (int page = 0; page < pages; ++page) {
        for (int x = 0; x < width; ++x) {
            uint8_t out = 0;
            for (int bit = 0; bit < 8; ++bit) {
                const int y = page * 8 + bit;
                if (src[y * stride + (x >> 3)] & (0x80u >> (x & 7))) {
                    out |= static_cast<uint8_t>(1u << bit);
                }
            }
            dst[page * width + x] = out;
        }
    }
}

void OledMirrorFrame(uint8_t* page_buffer, int width, int height, OledScreenType type) {
    if (page_buffer == nullptr || width <= 0 || height <= 0) {
        return;
    }
    const int pages = height / 8;
    if (pages <= 0) {
        return;
    }

    if (type == OledScreenType::kDualColor && height == kOledHeight) {
        // The yellow/blue boundary is physical: flip each region in place so
        // content stays in its own color area.
        const int top_pages = kOledDualColorTopLines / 8;
        FlipPages(page_buffer, width, 0, top_pages);
        FlipPages(page_buffer, width, top_pages, pages - top_pages);
        return;
    }

    FlipPages(page_buffer, width, 0, pages);
}
