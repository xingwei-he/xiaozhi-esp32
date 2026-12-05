#pragma once

// Minimal Arduino compatibility layer for FluxGarage RoboEyes on ESP-IDF.
// Only the APIs actually used by FluxGarage_RoboEyes.h are provided.

#include <cstdint>
#include <esp_random.h>
#include <esp_timer.h>

// Arduino's `byte` type.
using byte = uint8_t;

// Arduino millis(): milliseconds since boot.
inline unsigned long millis() {
    return static_cast<unsigned long>(esp_timer_get_time() / 1000);
}

// Arduino random(max): pseudo-random value in [0, max).
inline long random(long max) {
    if (max <= 0) {
        return 0;
    }
    return static_cast<long>(esp_random() % static_cast<uint32_t>(max));
}
