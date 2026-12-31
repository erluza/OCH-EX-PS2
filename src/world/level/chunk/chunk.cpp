
#include "world/level/dimension.h"
#include "world/level/chunk/chunk.h"
#include "world/level/tile/tiles.h"
#include <math.h>

#include <malloc.h>

unsigned int g_brightColor[16];
unsigned int g_brightRenderColor[16];

float g_brightRamp[16];
float g_brightRenderRamp[16];
float g_blockRamp[16];

float g_gameRamp[16];

float g_brightGamma = 0.0f;
float g_nightVision = 0.0f;

int g_legacyGamma = 0;

namespace {
float s_legacyGammaFloat[256];
unsigned char s_legacyGammaByte[256];
bool s_legacyGammaBuilt = false;
void legacyGammaBuild() {
    if (s_legacyGammaBuilt) return;
    for (int i = 0; i < 256; i++) {
        const float v = powf((float)i / 255.0f, 1.0f / 1.7f);
        s_legacyGammaFloat[i] = v;
        s_legacyGammaByte[i] = (unsigned char)(v * 255.0f + 0.5f);
    }
    s_legacyGammaBuilt = true;
}
}

float legacyGammaChannelF(float c) {
    if (!g_legacyGamma) return c;
    if (c <= 0.0f) return 0.0f;
    if (c >= 1.0f) return 1.0f;
    legacyGammaBuild();
    const float x = c * 255.0f;
    int i = (int)x;
    if (i >= 255) return 1.0f;
    const float f = x - (float)i;
    return s_legacyGammaFloat[i] + (s_legacyGammaFloat[i + 1] - s_legacyGammaFloat[i]) * f;
}

unsigned int legacyGammaABGR(unsigned int c) {
    if (!g_legacyGamma) return c;
    legacyGammaBuild();
    const unsigned int r = s_legacyGammaByte[ c        & 0xFF];
    const unsigned int g = s_legacyGammaByte[(c >> 8)  & 0xFF];
    const unsigned int b = s_legacyGammaByte[(c >> 16) & 0xFF];
    return (c & 0xFF000000u) | (b << 16) | (g << 8) | r;
}

void chunkInitBrightRamp(void) {
    const float amb = 0.05f;
    for (int i = 0; i <= 15; i++) {
        float v = 1.0f - i / 16.0f;
        float b = ((1.0f - v) / (v * 3.0f + 1.0f)) * (1.0f - amb) + amb * 3.0f;

        if (!dimIsNether() && !dimIsEnd()) {
            const float lv = 1.0f - i / 15.0f;
            b = ((1.0f - lv) / (lv * 3.0f + 1.0f)) * 0.96f + 0.03f;
        }

        if (dimIsNether()) {
            const float hv = 1.0f - i / 15.0f, hamb = 0.10f;
            const float rampB = ((1.0f - hv) / (hv * 3.0f + 1.0f)) * (1.0f - hamb) + hamb;
            const float sd = 0.2f, sky = hamb * (sd * 0.95f + 0.05f);
            const float block = rampB * 1.5f;
            float rgb[3] = {
                sky * (sd * 0.65f + 0.35f) + block,
                sky * (sd * 0.65f + 0.35f) + block * ((block * 0.6f + 0.4f) * 0.6f + 0.4f),
                sky + block * ((block * block) * 0.6f + 0.4f),
            };
            for (int k = 0; k < 3; k++) {
                float c = rgb[k] * 0.96f + 0.03f; if (c > 1.0f) c = 1.0f;
                c = c * 0.96f + 0.03f;            if (c > 1.0f) c = 1.0f;
                rgb[k] = c;
            }
            b = 0.299f * rgb[0] + 0.587f * rgb[1] + 0.114f * rgb[2];
        } else if (dimIsEnd()) {

            const float ev = 1.0f - i / 15.0f;
            const float rampB = (1.0f - ev) / (ev * 3.0f + 1.0f);
            const float block = rampB * 1.5f;
            float rgb[3] = {
                0.22f + block * 0.75f,
                0.28f + block * ((block * 0.6f + 0.4f) * 0.6f + 0.4f) * 0.75f,
                0.25f + block * ((block * block) * 0.6f + 0.4f) * 0.75f,
            };
            for (int k = 0; k < 3; k++) {
                float c = rgb[k]; if (c > 1.0f) c = 1.0f;
                c = c * 0.96f + 0.03f; if (c > 1.0f) c = 1.0f;
                rgb[k] = c;
            }
            b = 0.299f * rgb[0] + 0.587f * rgb[1] + 0.114f * rgb[2];
        }
        if (b > 1.0f) b = 1.0f;
        if (b < 0.0f) b = 0.0f;
        g_gameRamp[i] = b;

        const float block = dimIsNether() || dimIsEnd() ? b : lightBlockTerm(i, 0.03f);
        g_blockRamp[i] = brightGammaApply(block, g_brightGamma);
        b = brightGammaApply(b, g_brightGamma);

        if (g_nightVision > 0.0f && b > 0.0f) b = b * (1.0f - g_nightVision) + (b * (1.0f / b)) * g_nightVision;
        g_blockRamp[i] += (1.0f - g_blockRamp[i]) * g_nightVision;
        unsigned int c = (unsigned int)(b * 255.0f + 0.5f);
        g_brightColor[i] = 0xFF000000u | (c << 16) | (c << 8) | c;
        g_brightRamp[i] = b;
        const float rb = legacyGammaChannelF(b);
        const unsigned int rc = (unsigned int)(rb * 255.0f + 0.5f);
        g_brightRenderColor[i] = 0xFF000000u | (rc << 16) | (rc << 8) | rc;
        g_brightRenderRamp[i] = rb;
    }

    for (int k = 0; k < 256; k++)
        lightKeyNormal(g_brightRamp[k >> 4], g_blockRamp[k & 15], g_brightRamp[0], g_keyNormal[k]);
}

signed char g_keyNormal[256][3];

const signed char kFaceNeighbor[6][3] = {
    {-1,0,0}, {1,0,0}, {0,-1,0}, {0,1,0}, {0,0,-1}, {0,0,1},
};

const unsigned int kFaceShade[6] = {
    0xFF999999u,
    0xFF999999u,
    0xFF7F7F7Fu,
    0xFFFFFFFFu,
    0xFFCCCCCCu,
    0xFFCCCCCCu,
};

void tileForBlock(unsigned char id, unsigned char data, int f, int* col, int* row, unsigned int* tint) {
    Tile::tiles[id]->getTexture(data, f, col, row, tint);
}
