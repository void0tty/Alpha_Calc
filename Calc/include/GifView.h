#pragma once
#include <Arduino.h>
#include <AnimatedGIF.h>

// M5Canvas is `using M5Canvas = m5gfx::M5Canvas;` (see M5GFX.h), so it can't
// be forward-declared with `class M5Canvas`. Forward-declare the real class
// in its namespace instead and refer to it via the M5Canvas alias below.
namespace m5gfx { class M5Canvas; }
using M5Canvas = m5gfx::M5Canvas;

bool decodeGifToRgb565(const uint8_t* data, int len, uint16_t** outPixels,
                       int16_t* outW, int16_t* outH, int maxH);

// Same result, but reads the (already SD-cached) compressed GIF a few
// bytes at a time from the file instead of requiring the whole compressed
// blob resident in RAM alongside the decoded bitmap. Prefer this path
// whenever the GIF was successfully cached to SD — it roughly halves
// peak RAM use during decode, which matters a lot with no PSRAM.
bool decodeGifFileToRgb565(const char* path, uint16_t** outPixels,
                           int16_t* outW, int16_t* outH, int maxH);

// No-PSRAM path: decode GIF from SD into a raw RGB565 file (one scanline
// at a time). Result screen then blits only the visible rows.
bool gifFileToRaw(const char* gifPath, const char* rawPath, int maxH,
                  int16_t* outW, int16_t* outH);
// scrollX/scrollY pan the stored image under the viewport (viewW x viewH at
// destY) instead of squashing it to fit. zoom scales the image about the
// scroll origin (1.0 = natural size, >1 = zoomed in, <1 = zoomed out); both
// scrollX/scrollY and the viewport are in on-screen ("zoomed") pixels.
void blitRawToCanvas(M5Canvas* c, const char* rawPath, int16_t imgW, int16_t imgH,
                     int scrollX, int scrollY, int destY, int viewH, int viewW, uint16_t bg,
                     float zoom = 1.0f);

// Closes and drops blitRawToCanvas()'s cached SD read handle, if any. Call
// this whenever the file at that path is about to be deleted/rewritten
// (gifFileToRaw() does this itself) or when leaving the Result screen for
// good measure.
void invalidateRawViewCache();
