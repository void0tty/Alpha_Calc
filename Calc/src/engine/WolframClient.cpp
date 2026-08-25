#include "WolframClient.h"
#include "GifView.h"
#include "AppConfig.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <SD.h>
#include <cctype>

void freeSolveResult(SolveResult& r) {
    if (r.pixels) {
        free(r.pixels);
        r.pixels = nullptr;
    }
    r.w = r.h = 0;
}

static String urlEncode(const String& in) {
    String out;
    out.reserve(in.length() * 3);
    for (size_t i = 0; i < in.length(); i++) {
        uint8_t c = (uint8_t)in[i];
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += (char)c;
        } else if (c == ' ') {
            out += '+';
        } else {
            char buf[4];
            snprintf(buf, sizeof(buf), "%%%02X", c);
            out += buf;
        }
    }
    return out;
}

// Generic GET. If binOut is set, streams the body into a PSRAM buffer
// (used for the GIF). Otherwise returns the body as text (short answer /
// error diagnostics). Defensive against stalled/slow TLS reads: any single
// gap longer than `stallMs` aborts instead of hanging until the outer
// timeout, so a flaky Wi-Fi hop fails fast and the UI can say so.
static bool httpGet(const String& url, uint32_t timeoutMs,
                    int& code, String* textOut, uint8_t** binOut, int* binLen, size_t maxBin) {
    WiFiClientSecure client;
    client.setInsecure();
    client.setTimeout(timeoutMs / 1000);

    HTTPClient http;
    http.setTimeout(timeoutMs);
    http.setConnectTimeout(timeoutMs);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setUserAgent("CardputerAdvCalc/2.0");
    if (!http.begin(client, url)) {
        code = -1;
        if (textOut) *textOut = "begin() failed";
        return false;
    }

    code = http.GET();
    if (code <= 0) {
        if (textOut) *textOut = HTTPClient::errorToString(code);
        http.end();
        return false;
    }
    if (code != HTTP_CODE_OK) {
        if (textOut) *textOut = http.getString();
        http.end();
        return false;
    }

    if (textOut && !binOut) {
        *textOut = http.getString();
        http.end();
        return true;
    }

    if (binOut) {
        int len = http.getSize();
        WiFiClient* stream = http.getStreamPtr();
        size_t cap = (len > 0 && (size_t)len < maxBin) ? (size_t)len + 16 : maxBin;

        // Cardputer ADV has no PSRAM, so this buffer has to come out of
        // the ~320KB of internal SRAM shared with Wi-Fi/BT and the rest of
        // the app. `cap` gets shrunk below to whatever headroom actually
        // exists (with a safety margin) before we ever try to allocate it,
        // so it's always safe to hand straight to malloc() — there's no
        // need for (and no benefit to) an arbitrary small-buffers-only
        // ceiling on top of that; capping it lower than the size we just
        // proved fits was the bug that made every real-sized download fail.
        bool psram = psramFound();
        size_t freeMem = psram ? ESP.getFreePsram() : ESP.getFreeHeap();
        static constexpr size_t MARGIN = 24576;
        if (cap + MARGIN > freeMem) {
            if (freeMem > 40960) {
                cap = freeMem - MARGIN; // use whatever headroom exists
            } else {
                http.end();
                if (textOut) {
                    char buf[48];
                    snprintf(buf, sizeof(buf), "%s (%u KB free)",
                             psram ? "out of PSRAM" : "low on RAM",
                             (unsigned)(freeMem / 1024));
                    *textOut = buf;
                }
                return false;
            }
        }
        uint8_t* buf = psram ? (uint8_t*)ps_malloc(cap) : (uint8_t*)malloc(cap);
        if (!buf) {
            http.end();
            if (textOut) *textOut = psram ? "PSRAM allocation failed" : "RAM allocation failed";
            return false;
        }
        int n = 0;
        uint32_t start = millis();
        uint32_t lastData = millis();
        static constexpr uint32_t STALL_MS = 8000;
        while (http.connected() && (len < 0 || n < len) && (size_t)n < cap - 1) {
            uint32_t now = millis();
            if (now - start > timeoutMs) break;
            int avail = stream->available();
            if (avail <= 0) {
                if (now - lastData > STALL_MS) break;
                delay(8);
                continue;
            }
            int room = (int)(cap - 1 - (size_t)n);
            int want = (avail < room) ? avail : room;
            int got = stream->readBytes(buf + n, want);
            if (got > 0) {
                n += got;
                lastData = now;
            }
        }
        http.end();
        *binOut = buf;
        *binLen = n;
        return n > 16;
    }

    http.end();
    return true;
}

// outTruncated (optional) tells the caller whether the body was cut short
// (hit the byte ceiling, stalled past timeoutMs, or the server's declared
// Content-Length was never fully delivered) as opposed to a clean, complete
// download. A truncated file is a corrupt GIF — decoding it is expected to
// fail — so callers should treat truncation as failure and retry smaller,
// rather than handing a partial file to the decoder and only finding out
// it's broken several steps later.
static bool httpGetToFile(const String& url, const char* path, uint32_t timeoutMs,
                          int& code, int& bytesOut, bool* outTruncated = nullptr) {
    bytesOut = 0;
    if (outTruncated) *outTruncated = false;
    WiFiClientSecure client;
    client.setInsecure();
    client.setTimeout(timeoutMs / 1000);
    HTTPClient http;
    http.setTimeout(timeoutMs);
    http.setConnectTimeout(timeoutMs);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setUserAgent("CardputerAdvCalc/2.0");
    http.useHTTP10(true);
    if (!http.begin(client, url)) {
        code = -1;
        return false;
    }
    code = http.GET();
    if (code != HTTP_CODE_OK) {
        http.end();
        return false;
    }
    if (SD.exists(path)) SD.remove(path);
    File f = SD.open(path, FILE_WRITE);
    if (!f) {
        http.end();
        return false;
    }
    WiFiClient* stream = http.getStreamPtr();
    int remaining = http.getSize();
    uint8_t buf[512];
    uint32_t start = millis();
    int n = 0;
    bool truncated = false;
    while ((remaining > 0 || remaining == -1) && (http.connected() || stream->available())) {
        if (millis() - start > timeoutMs) { truncated = true; break; }
        int avail = stream->available();
        if (avail <= 0) { delay(5); continue; }
        int want = avail;
        if (want > (int)sizeof(buf)) want = sizeof(buf);
        if (remaining > 0 && want > remaining) want = remaining;
        int got = stream->readBytes(buf, want);
        if (got <= 0) break;
        f.write(buf, got);
        n += got;
        if (remaining > 0) remaining -= got;
        // SD-streamed download: the real ceiling is SD space and time, not
        // device RAM (see MAX_GIF_BYTES_SD). Still capped, generously, as a
        // sanity backstop against a runaway/misbehaving response.
        if (n > (int)App::MAX_GIF_BYTES_SD) { truncated = true; break; }
    }
    f.close();
    http.end();
    bytesOut = n;
    if (remaining > 0) truncated = true; // server told us more was coming and we stopped short
    if (outTruncated) *outTruncated = truncated;
    return n > 24 && !truncated;
}

bool WolframClient::solve(const String& appId, const String& query, const Palette& pal,
                          bool asPlot, SolveResult& out) {
    freeSolveResult(out);
    out = SolveResult{};

    if (WiFi.status() != WL_CONNECTED) {
        out.error = "No Wi-Fi connection";
        return false;
    }
    if (appId.length() < 4) {
        out.error = "Set API key in Settings";
        return false;
    }

    String q = query;
    q.trim();
    if (q.length() == 0) {
        out.error = "Empty expression";
        return false;
    }
    if (asPlot && q.indexOf("plot") < 0 && q.indexOf("graph") < 0) {
        q = "plot " + q;
    }
    out.queryUsed = q;
    String enc = urlEncode(q);

    // Short Answers API — free plaintext one-liner for the header/history row.
    String shortUrl = "https://api.wolframalpha.com/v1/result?appid=" + appId
                    + "&i=" + enc
                    + "&units=metric&timeout=12&reinterpret=true";
    String shortBody;
    int sc = 0;
    if (httpGet(shortUrl, 15000, sc, &shortBody, nullptr, nullptr, 0)) {
        shortBody.trim();
        if (shortBody.length() > 200) shortBody = shortBody.substring(0, 200);
        out.shortAnswer = shortBody;
    }

    // Simple API — free GIF of the full result page (pods, steps if the
    // AppID has them enabled, and any plot). reinterpret+translation make
    // the free-text parser far more forgiving of how the expression was
    // typed on a tiny keyboard. If the device is tight on PSRAM we retry
    // once with a smaller/lower-detail image rather than failing outright.
    // Always ask Wolfram for a plain white/black render, regardless of the
    // on-device theme (pal.wolframBg/wolframFg). Wolfram's image renderer
    // anti-aliases text and multi-color plot curves assuming a white
    // canvas; feeding it a dark theme background + accent foreground
    // breaks that blending and is what produced the garbled/"negative"
    // colors and half-unreadable text. The device's own theme still
    // colors everything else on screen — only the fetched pod image
    // itself needs to stay in Wolfram's native light rendering.
    // includeSteps=false drops the step-by-step podstate request, which
    // noticeably shrinks the response — used by the last-resort fallback
    // below so a genuinely huge multi-pod result (e.g. a 3D plot combined
    // with a contour plot) still has a real shot at fitting and decoding.
    auto buildSimpleUrl = [&](int width, int fontsize, bool includeSteps = true) -> String {
        String url = "https://api.wolframalpha.com/v1/simple?appid=" + appId
             + "&i=" + enc
             + "&width=" + String(width)
             + "&fontsize=" + String(fontsize) + "&units=metric&timeout=30"
             + "&layout=labelbar"
             + "&background=FFFFFF"
             + "&foreground=000000"
             + "&reinterpret=true&translation=true";
        if (includeSteps) url += "&podstate=" + urlEncode("Result__Step-by-step solution");
        return url;
    };
    (void)pal; // wolframBg/wolframFg intentionally unused now — see note above

    if (SD.exists(App::GRAPH_CACHE_DIR) == false) SD.mkdir(App::GRAPH_CACHE_DIR);
    uint8_t* gif = nullptr;
    int gifLen = 0;
    int code = 0;
    String errBody;
    bool havePsram = psramFound();
    // gifFileToRaw() streams to/from the SD card one scanline at a time
    // through a small fixed-size buffer, so — unlike the old RAM-based
    // decode this cap was originally sized for — taller images don't cost
    // proportionally more RAM here. Cap generously (SD space, not RAM, is
    // the real limit) so tall combined step-by-step + graph results don't
    // get their bottom silently cut off.
    int maxH = havePsram ? App::MAX_GIF_H : 4000;
    // Natural reading width, not screen width — see IMG_REQUEST_W. The
    // result view now scrolls horizontally, so this no longer needs to
    // fit inside 240px at request time.
    int firstWidth = App::IMG_REQUEST_W;
    int firstFont  = 13;
    int nbytes = 0;
    // The wider image is a bigger download than the old 240px one, and a
    // busy multi-pod result (e.g. a 3D plot combined with a contour plot)
    // can be bigger still, so this gets generous time before giving up.
    bool ok = httpGetToFile(buildSimpleUrl(firstWidth, firstFont), App::LAST_GIF_PATH, 90000, code, nbytes);
    if (!ok) {
        ok = httpGet(buildSimpleUrl(firstWidth, firstFont), 90000, code, &errBody, &gif, &gifLen,
                     havePsram ? App::MAX_GIF_BYTES : App::MAX_GIF_BYTES_NOPSRAM);
        if (ok && gif && gifLen > 24) {
            if (SD.exists(App::GRAPH_CACHE_DIR) == false) SD.mkdir(App::GRAPH_CACHE_DIR);
            File f = SD.open(App::LAST_GIF_PATH, FILE_WRITE);
            if (f) { f.write(gif, gifLen); f.close(); ok = true; }
        }
    }
    out.httpCode = code;

    if (!ok) {
        if (code == 403) out.error = "API key rejected";
        else if (code == 501) out.error = "Wolfram could not interpret this";
        else if (code == 400) out.error = "Bad request";
        else if (out.error.length() == 0) out.error = "Wolfram HTTP " + String(code);
        if (gif) free(gif);
        if (out.shortAnswer.length()) { out.ok = true; return true; }
        return false;
    }
    if (gif) { free(gif); gif = nullptr; }

    if (SD.exists(App::GRAPH_CACHE_DIR) == false) SD.mkdir(App::GRAPH_CACHE_DIR);
    bool decoded = gifFileToRaw(App::LAST_GIF_PATH, App::LAST_RAW_PATH, maxH, &out.w, &out.h);
    if (!decoded) {
        // The wider render can occasionally fail to decode — a truncated
        // or corrupted download on slow/flaky Wi-Fi — even though the
        // request itself succeeded. Rather than surface an error for
        // something that used to work fine, fall back to the narrower
        // 240px request this firmware used before and retry the decode
        // with that. This is the safety net: the wide image is a bonus
        // when it comes through cleanly, never a regression when it doesn't.
        int fbCode = 0, fbBytes = 0;
        bool fbOk = httpGetToFile(buildSimpleUrl(App::SCREEN_W, 12), App::LAST_GIF_PATH, 60000, fbCode, fbBytes);
        if (fbOk) decoded = gifFileToRaw(App::LAST_GIF_PATH, App::LAST_RAW_PATH, maxH, &out.w, &out.h);
    }
    if (!decoded) {
        // Last resort: drop the step-by-step pods and go small. This is
        // the smallest/leanest render this firmware will ever ask for, so
        // it's the best remaining chance of a genuinely huge result (dense
        // 3D/contour plots, long multi-pod answers) fitting and decoding
        // cleanly instead of surfacing an outright error.
        int lastCode = 0, lastBytes = 0;
        bool lastOk = httpGetToFile(buildSimpleUrl(200, 10, false), App::LAST_GIF_PATH, 45000, lastCode, lastBytes);
        if (lastOk) decoded = gifFileToRaw(App::LAST_GIF_PATH, App::LAST_RAW_PATH, maxH, &out.w, &out.h);
    }
    if (!decoded) {
        out.error = "Image decode failed";
        if (out.shortAnswer.length()) { out.ok = true; return true; }
        return false;
    }
    out.hasImage = true;
    out.ok = true;
    out.error = "";
    return true;
}
