#pragma once
#include <Arduino.h>
#include "Theme.h"

struct SolveResult {
    bool ok = false;
    int httpCode = 0;
    String error;
    String shortAnswer;
    String queryUsed;
    uint16_t* pixels = nullptr;
    bool hasImage = false;
    int16_t w = 0;
    int16_t h = 0;
};

void freeSolveResult(SolveResult& r);

class WolframClient {
public:
    // Uses Simple API (GIF result page, includes plots) plus optional
    // Short Answers API for a one-line history string. Both are the free
    // AppID endpoints — not Full Results.
    bool solve(const String& appId, const String& query, const Palette& pal,
               bool asPlot, SolveResult& out);
};
