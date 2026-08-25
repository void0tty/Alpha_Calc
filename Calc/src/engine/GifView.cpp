#include <Arduino.h>
#include <AnimatedGIF.h>
#include <M5GFX.h>
#include <SD.h>
#include <string.h>
#include <stdlib.h>
#include "GifView.h"

struct GifDecodeCtx {
    uint16_t* pix = nullptr;
    int16_t w = 0;
    int16_t h = 0;
};

static GifDecodeCtx gGif;

// AnimatedGIF's internal GIFIMAGE struct (LZW tables etc.) is several KB
// by itself. Declaring it as a *local* variable inside the decode
// functions below puts that whole struct on solveTask's stack on top of
// everything already there (HTTPClient/JSON locals, String objects, ...)
// and blows the stack guard — that's the "Stack canary watchpoint
// triggered" crash in AnimatedGIF::begin(). Static instead keeps it out
// of the stack entirely; decoding is always sequential (one at a time),
// so a single shared instance is safe.
static AnimatedGIF gGifDecoder;

static void GIFDraw(GIFDRAW* pDraw) {
    if (!gGif.pix) return;
    int y = pDraw->iY + pDraw->y;
    if (y < 0 || y >= gGif.h) return;

    uint8_t* s = pDraw->pPixels;
    uint16_t* d = gGif.pix + y * gGif.w + pDraw->iX;
    int w = pDraw->iWidth;
    if (pDraw->iX + w > gGif.w) w = gGif.w - pDraw->iX;
    if (w <= 0) return;

    if (pDraw->ucDisposalMethod == 2 && pDraw->ucTransparent == pDraw->ucBackground) {
        // keep existing pixels for transparent runs when possible
    }

    if (pDraw->ucHasTransparency) {
        uint8_t tp = pDraw->ucTransparent;
        for (int x = 0; x < w; x++) {
            uint8_t px = s[x];
            if (px != tp) d[x] = pDraw->pPalette[px];
        }
    } else {
        for (int x = 0; x < w; x++) d[x] = pDraw->pPalette[s[x]];
    }
}

bool decodeGifToRgb565(const uint8_t* data, int len, uint16_t** outPixels,
                       int16_t* outW, int16_t* outH, int maxH) {
    *outPixels = nullptr;
    *outW = 0;
    *outH = 0;
    AnimatedGIF& gif = gGifDecoder;
    gif.begin(LITTLE_ENDIAN_PIXELS);
    if (!gif.open((uint8_t*)data, len, GIFDraw)) return false;

    int w = gif.getCanvasWidth();
    int h = gif.getCanvasHeight();
    if (w <= 0 || h <= 0) {
        gif.close();
        return false;
    }
    if (h > maxH) h = maxH;
    if (w > 480) w = 480;

    size_t bytes = (size_t)w * (size_t)h * 2;
    bool psram = psramFound();
    size_t freeMem = psram ? ESP.getFreePsram() : ESP.getFreeHeap();
    if (bytes + 65536 > freeMem) {
        gif.close();
        return false;
    }
    // `bytes` was just checked against actual free heap above (with a
    // 64KB margin), so it's already safe to malloc() on a no-PSRAM board —
    // no need for (and no benefit to) an extra small-buffers-only cap.
    uint16_t* pix = psram ? (uint16_t*)ps_malloc(bytes) : (uint16_t*)malloc(bytes);
    if (!pix) {
        gif.close();
        return false;
    }
    memset(pix, 0, bytes);

    gGif.pix = pix;
    gGif.w = (int16_t)w;
    gGif.h = (int16_t)h;

    gif.playFrame(false, nullptr); // first frame only — graphs are static
    gif.close();

    gGif.pix = nullptr;
    *outPixels = pix;
    *outW = (int16_t)w;
    *outH = (int16_t)h;
    return true;
}

// --- SD file-based decode (see header for why this is preferred) ---------

static File gGifFile;

static void* GIFOpenFile(const char* fname, int32_t* pSize) {
    gGifFile = SD.open(fname, FILE_READ);
    if (gGifFile) {
        *pSize = (int32_t)gGifFile.size();
        return (void*)&gGifFile;
    }
    return nullptr;
}

static void GIFCloseFile(void* pHandle) {
    File* f = (File*)pHandle;
    if (f) f->close();
}

static int32_t GIFReadFile(GIFFILE* pFile, uint8_t* pBuf, int32_t iLen) {
    File* f = (File*)pFile->fHandle;
    int32_t avail = pFile->iSize - pFile->iPos;
    if (iLen > avail) iLen = avail;
    if (iLen <= 0) return 0;
    int32_t n = (int32_t)f->read(pBuf, iLen);
    if (n > 0) pFile->iPos += n;
    return n;
}

static int32_t GIFSeekFile(GIFFILE* pFile, int32_t iPosition) {
    File* f = (File*)pFile->fHandle;
    f->seek(iPosition);
    pFile->iPos = iPosition;
    return iPosition;
}

bool decodeGifFileToRgb565(const char* path, uint16_t** outPixels,
                           int16_t* outW, int16_t* outH, int maxH) {
    *outPixels = nullptr;
    *outW = 0;
    *outH = 0;
    AnimatedGIF& gif = gGifDecoder;
    gif.begin(LITTLE_ENDIAN_PIXELS);
    if (!gif.open(path, GIFOpenFile, GIFCloseFile, GIFReadFile, GIFSeekFile, GIFDraw)) {
        return false;
    }

    int w = gif.getCanvasWidth();
    int h = gif.getCanvasHeight();
    if (w <= 0 || h <= 0) {
        gif.close();
        return false;
    }
    if (h > maxH) h = maxH;
    if (w > 480) w = 480;

    size_t bytes = (size_t)w * (size_t)h * 2;
    bool psram = psramFound();
    size_t freeMem = psram ? ESP.getFreePsram() : ESP.getFreeHeap();
    // Only the decoded bitmap needs to be resident here (the compressed
    // source streams a few bytes at a time off SD), so a smaller margin
    // than the in-RAM path is fine.
    if (bytes + 32768 > freeMem) {
        gif.close();
        return false;
    }
    uint16_t* pix = psram ? (uint16_t*)ps_malloc(bytes) : (uint16_t*)malloc(bytes);
    if (!pix) {
        gif.close();
        return false;
    }
    memset(pix, 0, bytes);

    gGif.pix = pix;
    gGif.w = (int16_t)w;
    gGif.h = (int16_t)h;

    gif.playFrame(false, nullptr);
    gif.close();

    gGif.pix = nullptr;
    *outPixels = pix;
    *outW = (int16_t)w;
    *outH = (int16_t)h;
    return true;
}

// Hard cap on the stored/raw image width. Wider than the 240px screen on
// purpose — the result view scrolls horizontally now, so pod images are
// kept at a naturally readable size instead of being squeezed down to
// fit the panel (that squeeze was what made the text unreadable).
static constexpr int16_t kRawMaxW = 480;

static File sRawOut;
static int16_t sRawW = 0;      // stored width, <= kRawMaxW
static int16_t sRawFullW = 0;  // Wolfram's real canvas width, may be > sRawW
static int16_t sRawH = 0;
static int sRawMaxH = 0;

static void GIFDrawRaw(GIFDRAW* pDraw) {
    if (!sRawOut) return;
    int y = pDraw->y;
    if (y < 0 || y >= sRawH || y >= sRawMaxH) return;
    if (!pDraw->pPixels || !pDraw->pPalette) return;

    uint16_t line[kRawMaxW];
    int w = sRawW;
    for (int i = 0; i < w; i++) line[i] = 0xFFFF;

    int fw = pDraw->iWidth;
    int x0 = pDraw->iX;
    int fullW = sRawFullW;
    // When Wolfram's combined pod image is wider than the screen, scale
    // columns down to fit instead of dropping everything past x=240 —
    // that hard crop was silently deleting whatever pod content (e.g. the
    // "real part"/"imaginary part" labels) landed to the right of column
    // 240, which is the "image cut off on the side" bug.
    bool needScale = fullW > w;
    for (int x = 0; x < fw; x++) {
        int srcX = x0 + x;
        if (srcX < 0 || srcX >= fullW) continue;
        int dx = needScale ? (int)((int32_t)srcX * w / fullW) : srcX;
        if (dx < 0 || dx >= w) continue;
        uint8_t px = pDraw->pPixels[x];
        if (pDraw->ucHasTransparency && px == pDraw->ucTransparent) continue;
        line[dx] = pDraw->pPalette[px];
    }
    sRawOut.seek(4 + (uint32_t)y * (uint32_t)w * 2);
    sRawOut.write((uint8_t*)line, w * 2);
}

bool gifFileToRaw(const char* gifPath, const char* rawPath, int maxH,
                  int16_t* outW, int16_t* outH) {
    *outW = 0;
    *outH = 0;
    AnimatedGIF& gif = gGifDecoder;
#ifdef GIF_PALETTE_RGB565_LE
    gif.begin(GIF_PALETTE_RGB565_LE);
#else
    gif.begin(LITTLE_ENDIAN_PIXELS);
#endif
    if (!gif.open(gifPath, GIFOpenFile, GIFCloseFile, GIFReadFile, GIFSeekFile, GIFDrawRaw)) {
        return false;
    }

    int fullW = gif.getCanvasWidth();
    int h = gif.getCanvasHeight();
    if (fullW <= 0 || h <= 0) { gif.close(); return false; }
    int w = fullW;
    if (w > kRawMaxW) w = kRawMaxW;   // natural width, only capped as a safety ceiling
    if (h > maxH) h = maxH;

    // The raw file is about to be deleted and rewritten -- drop any
    // cached read handle blitRawToCanvas() may still be holding open on
    // the old contents, or the very next scroll frame would read through
    // a stale/half-truncated handle.
    invalidateRawViewCache();

    if (SD.exists(rawPath)) SD.remove(rawPath);
    sRawOut = SD.open(rawPath, FILE_WRITE);
    if (!sRawOut) { gif.close(); return false; }

    uint16_t hw = (uint16_t)w, hh = (uint16_t)h;
    sRawOut.write((uint8_t*)&hw, 2);
    sRawOut.write((uint8_t*)&hh, 2);
    uint16_t blank[kRawMaxW];
    for (int i = 0; i < kRawMaxW; i++) blank[i] = 0xFFFF;
    for (int y = 0; y < h; y++) sRawOut.write((uint8_t*)blank, w * 2);

    sRawW = (int16_t)w;
    sRawFullW = (int16_t)fullW;
    sRawH = (int16_t)h;
    sRawMaxH = maxH;
    int rc = gif.playFrame(false, nullptr);
    gif.close();
    sRawOut.close();
    sRawOut = File();
    if (rc < 0) return false;
    *outW = (int16_t)w;
    *outH = (int16_t)h;
    return true;
}

// Scrolling calls blitRawToCanvas() every render frame while a hold is in
// progress -- often 30-60+ times a second. Re-running SD.open() that often
// was the main source of the "stuck"/stuttery scroll feel: open() has to
// walk the FAT directory to find the file each time, which is far more
// expensive than the seek+read that follows it. Keep one read handle open
// across frames instead and only reopen when the path actually changes (or
// gifFileToRaw() invalidates it because it's about to rewrite the file).
static File sViewFile;
static String sViewPath;

void invalidateRawViewCache() {
    if (sViewFile) sViewFile.close();
    sViewFile = File();
    sViewPath = "";
}

static File& getRawViewFile(const char* rawPath) {
    if (!sViewFile || sViewPath != rawPath) {
        if (sViewFile) sViewFile.close();
        sViewFile = SD.open(rawPath, FILE_READ);
        sViewPath = sViewFile ? rawPath : "";
    }
    return sViewFile;
}

void blitRawToCanvas(M5Canvas* c, const char* rawPath, int16_t imgW, int16_t imgH,
                     int scrollX, int scrollY, int destY, int viewH, int viewW, uint16_t bg,
                     float zoom) {
    if (!c || imgW <= 0 || imgH <= 0) return;
    if (zoom < 0.1f) zoom = 0.1f;
    if (zoom > 8.0f) zoom = 8.0f;

    // Fast path: no zoom, same 1:1 row-copy as before (cheapest case, and
    // the common one since most results are viewed at natural size).
    if (zoom == 1.0f) {
        File& f = getRawViewFile(rawPath);
        if (!f) return;
        if (scrollX < 0) scrollX = 0;
        if (scrollX > imgW) scrollX = imgW;
        int w = imgW - scrollX;
        if (w > viewW) w = viewW;
        if (w > kRawMaxW) w = kRawMaxW;
        uint16_t line[kRawMaxW];
        for (int row = 0; row < viewH; row++) {
            int dy = destY + row;
            int srcY = scrollY + row;
            if (srcY < 0 || srcY >= imgH || w <= 0) {
                c->drawFastHLine(0, dy, viewW, bg);
                continue;
            }
            if (!f.seek(4 + ((uint32_t)srcY * (uint32_t)imgW + (uint32_t)scrollX) * 2)) {
                c->drawFastHLine(0, dy, viewW, bg);
                continue;
            }
            if (f.read((uint8_t*)line, w * 2) < w * 2) {
                c->drawFastHLine(0, dy, viewW, bg);
                continue;
            }
            c->pushImage(0, dy, w, 1, line);
            if (w < viewW) c->fillRect(w, dy, viewW - w, 1, bg);
        }
        // Deliberately not closed -- kept open in the cache above for the
        // next scroll frame. invalidateRawViewCache() closes it once the
        // underlying file is actually about to change.
        return;
    }

    // Zoomed path: bilinear-sample each destination pixel back into source
    // space, instead of nearest-neighbor picking a single source pixel.
    // Nearest-neighbor is what made zoomed-in text/plots look blocky —
    // each source pixel just got repeated as flat squares. Bilinear blends
    // the four nearest source pixels by fractional distance, which turns
    // those hard blocky edges into a smooth gradient — the same trick any
    // image viewer uses when you zoom in. scrollX/scrollY and the viewport
    // are in on-screen pixels, so the source position is (scroll+dest)/zoom.
    File& f = getRawViewFile(rawPath);
    if (!f) return;
    if (scrollX < 0) scrollX = 0;
    if (scrollY < 0) scrollY = 0;

    // Two source scanlines resident at once (the row above/below the
    // fractional sample point), reloaded only when the row pair changes —
    // consecutive destination rows very often map to the same source pair
    // when zoomed in, so this keeps SD reads down to roughly one seek+read
    // per *source* row rather than per destination row.
    static uint16_t line0[kRawMaxW];
    static uint16_t line1[kRawMaxW];
    static uint16_t outLine[kRawMaxW];
    int haveY0 = -2, haveY1 = -2;

    auto loadLine = [&](int y, uint16_t* dst) -> bool {
        if (y < 0 || y >= imgH) return false;
        return f.seek(4 + (uint32_t)y * (uint32_t)imgW * 2) &&
               f.read((uint8_t*)dst, imgW * 2) == (int)(imgW * 2);
    };

    for (int row = 0; row < viewH; row++) {
        int dy = destY + row;
        float fy = (scrollY + row) / zoom;
        int srcY0 = (int)fy;
        if (fy < 0) srcY0--; // floor for negatives (shouldn't occur, but be safe)
        float fracY = fy - (float)srcY0;
        int srcY1 = srcY0 + 1;

        if (srcY0 < 0 || srcY0 >= imgH) {
            c->drawFastHLine(0, dy, viewW, bg);
            continue;
        }
        if (srcY1 >= imgH) srcY1 = srcY0; // clamp at the bottom edge

        bool ok0 = true, ok1 = true;
        if (srcY0 != haveY0) { ok0 = loadLine(srcY0, line0); if (ok0) haveY0 = srcY0; else haveY0 = -2; }
        if (srcY1 != haveY1) {
            if (srcY1 == srcY0) { memcpy(line1, line0, sizeof(uint16_t) * imgW); ok1 = ok0; haveY1 = ok0 ? srcY1 : -2; }
            else { ok1 = loadLine(srcY1, line1); haveY1 = ok1 ? srcY1 : -2; }
        }
        if (!ok0 || !ok1) {
            c->drawFastHLine(0, dy, viewW, bg);
            continue;
        }

        int wy = (int)(fracY * 256.0f); // Q8 fixed-point vertical weight
        int w = 0;
        for (int x = 0; x < viewW && x < kRawMaxW; x++) {
            float fx = (scrollX + x) / zoom;
            int srcX0 = (int)fx;
            if (srcX0 < 0 || srcX0 >= imgW) break;
            int srcX1 = (srcX0 + 1 < imgW) ? srcX0 + 1 : srcX0;
            int wx = (int)((fx - (float)srcX0) * 256.0f);

            uint16_t c00 = line0[srcX0], c10 = line0[srcX1];
            uint16_t c01 = line1[srcX0], c11 = line1[srcX1];

            int r00 = (c00 >> 11) & 0x1F, g00 = (c00 >> 5) & 0x3F, b00 = c00 & 0x1F;
            int r10 = (c10 >> 11) & 0x1F, g10 = (c10 >> 5) & 0x3F, b10 = c10 & 0x1F;
            int r01 = (c01 >> 11) & 0x1F, g01 = (c01 >> 5) & 0x3F, b01 = c01 & 0x1F;
            int r11 = (c11 >> 11) & 0x1F, g11 = (c11 >> 5) & 0x3F, b11 = c11 & 0x1F;

            int rTop = r00 + (((r10 - r00) * wx) >> 8);
            int gTop = g00 + (((g10 - g00) * wx) >> 8);
            int bTop = b00 + (((b10 - b00) * wx) >> 8);
            int rBot = r01 + (((r11 - r01) * wx) >> 8);
            int gBot = g01 + (((g11 - g01) * wx) >> 8);
            int bBot = b01 + (((b11 - b01) * wx) >> 8);

            int r = rTop + (((rBot - rTop) * wy) >> 8);
            int g = gTop + (((gBot - gTop) * wy) >> 8);
            int b = bTop + (((bBot - bTop) * wy) >> 8);

            outLine[x] = (uint16_t)(((r & 0x1F) << 11) | ((g & 0x3F) << 5) | (b & 0x1F));
            w = x + 1;
        }
        if (w > 0) c->pushImage(0, dy, w, 1, outLine);
        if (w < viewW) c->fillRect(w, dy, viewW - w, 1, bg);
    }
    // Not closed here either -- see the fast path above.
}
