#pragma once

#include <cstdint>

// Extensible description of the 0.96" 128x64 SSD1306 panel variants used by
// this board. Keep new variants here so mirror handling stays in one place.
enum class OledScreenType {
    kMono,       // Single-color panel: the whole 128x64 area is one region.
    kDualColor,  // Dual-color panel: top 16 rows yellow, bottom 48 rows blue.
};

constexpr int kOledWidth = 128;
constexpr int kOledHeight = 64;
constexpr int kOledDualColorTopLines = 16;

constexpr int OledTopLines(OledScreenType type) {
    return type == OledScreenType::kDualColor ? kOledDualColorTopLines : 0;
}

constexpr int OledBottomLines(OledScreenType type) {
    return kOledHeight - OledTopLines(type);
}

// Convert a row-major, MSB-first 1bpp buffer to SSD1306 page format.
// dst layout: width bytes per 8-row page, bit 0 = top row of the page.
// height must be a multiple of 8.
void OledPackPageFormat(const uint8_t* src, int width, int height, uint8_t* dst);

// Vertically mirror a page-format 1bpp frame in place.
// - kMono: the whole frame is flipped as one region.
// - kDualColor + full 64-row frame: top 16 rows and bottom 48 rows are flipped
//   independently so content never crosses the physical color boundary.
// - Any other height (e.g. a 48-row blue-only buffer): flip that buffer as a
//   whole.
void OledMirrorFrame(uint8_t* page_buffer, int width, int height, OledScreenType type);
