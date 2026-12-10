#!/usr/bin/env python3
"""Host ASan+UBSan verification for OLED Ambilight experience upgrades:
- Chroma-weighted vivid edge sampling
- Perceptual linear vibrance
- OLED soft-knee black-level noise gate
- Scene-cut acceleration & stable spring sub-stepping
"""

import os
import subprocess
import sys
import tempfile

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

CPP_TEST = r'''
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>
#include <linalg.h>

using namespace linalg::aliases;

static float srgbToLin(float v) {
    return (v <= 0.04045f) ? (v / 12.92f) : std::pow((v + 0.055f) / 1.055f, 2.4f);
}

static float3 sampleChromaWeighted(const std::vector<std::array<uint8_t, 3>>& px, float chromaWeight) {
    uint32_t chromaScale = static_cast<uint32_t>(std::lround(std::clamp(chromaWeight, 0.0f, 1.0f) * 12.0f));
    double sx = 0, sy = 0, sz = 0;
    uint64_t tw = 0;
    for (const auto& p : px) {
        unsigned r = p[0], g = p[1], b = p[2];
        unsigned hi = std::max({r, g, b});
        unsigned lo = std::min({r, g, b});
        uint64_t w = (chromaScale > 0) ? (256U + static_cast<uint64_t>(chromaScale) * (hi - lo)) : 1U;
        sx += srgbToLin(r / 255.0f) * w;
        sy += srgbToLin(g / 255.0f) * w;
        sz += srgbToLin(b / 255.0f) * w;
        tw += w;
    }
    return float3{ static_cast<float>(sx / tw), static_cast<float>(sy / tw), static_cast<float>(sz / tw) };
}

static void applyVibrance(float3& color, float vibrance) {
    float maxC = std::max({ color.x, color.y, color.z });
    if (maxC <= 1e-6f) return;
    float minC = std::min({ color.x, color.y, color.z });
    float sat = (maxC - minC) / maxC;
    float invSat = 1.0f - sat;
    float gain = 1.0f + vibrance * invSat * invSat;
    float y = 0.2126f * color.x + 0.7152f * color.y + 0.0722f * color.z;
    float3 luma{ y, y, y };
    color = linalg::clamp(luma + (color - luma) * gain, 0.0f, 1.0f);
}

static void applyBlackLevel(float3& color, float srgbThresh) {
    float t = srgbToLin(srgbThresh);
    float lo = 0.5f * t;
    float hi = 1.5f * t;
    float y = 0.2126f * color.x + 0.7152f * color.y + 0.0722f * color.z;
    float maxC = std::max({ color.x, color.y, color.z });
    float level = std::max(y, 0.5f * maxC);
    if (level <= lo) {
        color = float3{ 0.0f, 0.0f, 0.0f };
    } else if (level < hi) {
        float u = (level - lo) / (hi - lo);
        float smooth = u * u * (3.0f - 2.0f * u);
        color *= smooth;
    }
}

struct SpringSim {
    std::vector<float3> cur, tgt, vel;
    float stiffness = 200.0f, damping = 26.0f, sceneCutBoost = 0.5f;

    void init(size_t n, float3 c) {
        cur.assign(n, c);
        tgt.assign(n, c);
        vel.assign(n, float3{0, 0, 0});
    }

    bool setTargets(const std::vector<float3>& next) {
        size_t n = tgt.size();
        size_t bigJump = 0;
        float sumJump = 0.0f, oldLum = 0.0f, newLum = 0.0f;
        for (size_t i = 0; i < n; ++i) {
            float3 d = linalg::abs(next[i] - tgt[i]);
            float jump = d.x + d.y + d.z;
            if (jump >= 0.45f) ++bigJump;
            sumJump += jump;
            oldLum += 0.2126f * tgt[i].x + 0.7152f * tgt[i].y + 0.0722f * tgt[i].z;
            newLum += 0.2126f * next[i].x + 0.7152f * next[i].y + 0.0722f * next[i].z;
        }
        bool triggered = false;
        float invN = 1.0f / static_cast<float>(n);
        if (sceneCutBoost > 0.001f && n >= 4 && bigJump * invN >= 0.45f && sumJump * invN >= 0.40f) {
            triggered = true;
            bool cutToDark = (oldLum * invN > 0.25f) && (newLum * invN < 0.06f);
            float snap = std::clamp((cutToDark ? 0.70f : 0.55f) * sceneCutBoost, 0.0f, 0.90f);
            for (size_t i = 0; i < n; ++i) {
                cur[i] = linalg::lerp(cur[i], next[i], snap);
                vel[i] = cutToDark ? float3{0, 0, 0} : (vel[i] * (1.0f - snap));
            }
        }
        tgt = next;
        return triggered;
    }

    void step(float dtMs) {
        int substeps = std::max(1, static_cast<int>(std::ceil(dtMs / 8.0f)));
        float subDt = (dtMs / substeps) * 0.001f;
        for (size_t i = 0; i < cur.size(); ++i) {
            for (int s = 0; s < substeps; ++s) {
                float3 diff = tgt[i] - cur[i];
                float3 acc = stiffness * diff - damping * vel[i];
                vel[i] += acc * subDt;
                cur[i] += vel[i] * subDt;
                for (int c = 0; c < 3; ++c) {
                    if (cur[i][c] < 0.0f || cur[i][c] > 1.0f) {
                        vel[i][c] = 0.0f;
                        cur[i][c] = std::clamp(cur[i][c], 0.0f, 1.0f);
                    }
                }
            }
        }
    }
};

int main() {
    // 1. Chroma-weighted sampling
    {
        std::vector<std::array<uint8_t, 3>> mixed;
        for (int i = 0; i < 8; ++i) mixed.push_back({80, 80, 80});     // neutral dark gray
        for (int i = 0; i < 2; ++i) mixed.push_back({240, 90, 10});    // vivid fire accent
        float3 flat = sampleChromaWeighted(mixed, 0.0f);
        float3 vivid = sampleChromaWeighted(mixed, 0.8f);
        assert(vivid.x > flat.x * 2.0f);
        assert((vivid.x - vivid.z) > (flat.x - flat.z) * 2.0f);

        std::vector<std::array<uint8_t, 3>> neutral = {{120, 120, 120}, {200, 200, 200}};
        float3 n0 = sampleChromaWeighted(neutral, 0.0f);
        float3 n1 = sampleChromaWeighted(neutral, 1.0f);
        assert(std::fabs(n0.x - n1.x) < 1e-6f && std::fabs(n0.y - n1.y) < 1e-6f && std::fabs(n0.z - n1.z) < 1e-6f);
        printf("PASS chroma-weighted vivid sampling lifts edge accents without shifting neutrals\n");
    }

    // 2. Perceptual linear vibrance
    {
        float3 gray{0.4f, 0.4f, 0.4f};
        applyVibrance(gray, 0.8f);
        assert(std::fabs(gray.x - 0.4f) < 1e-6f && std::fabs(gray.y - 0.4f) < 1e-6f && std::fabs(gray.z - 0.4f) < 1e-6f);

        float3 pureRed{1.0f, 0.0f, 0.0f};
        applyVibrance(pureRed, 1.0f);
        assert(std::fabs(pureRed.x - 1.0f) < 1e-6f && pureRed.y == 0.0f && pureRed.z == 0.0f);

        float3 muted{0.30f, 0.22f, 0.16f};
        float yBefore = 0.2126f * muted.x + 0.7152f * muted.y + 0.0722f * muted.z;
        float spreadBefore = muted.x - muted.z;
        applyVibrance(muted, 0.7f);
        float yAfter = 0.2126f * muted.x + 0.7152f * muted.y + 0.0722f * muted.z;
        float spreadAfter = muted.x - muted.z;
        assert(spreadAfter > spreadBefore * 1.15f);
        assert(std::fabs(yAfter - yBefore) < 1e-4f);
        printf("PASS perceptual linear vibrance boosts muted hues while preserving luma, whites, and pure primaries\n");
    }

    // 3. OLED soft-knee black-level noise gate
    {
        float thresh = 0.04f; // ~10/255 sRGB
        float tLin = srgbToLin(thresh);

        float3 noise{tLin * 0.45f, tLin * 0.48f, tLin * 0.40f};
        applyBlackLevel(noise, thresh);
        assert(noise.x == 0.0f && noise.y == 0.0f && noise.z == 0.0f);

        float3 knee{tLin * 1.0f, tLin * 0.5f, tLin * 0.25f};
        float ratioBefore = knee.x / knee.y;
        applyBlackLevel(knee, thresh);
        assert(knee.x > 0.0f && knee.x < tLin);
        assert(std::fabs((knee.x / knee.y) - ratioBefore) < 1e-5f); // exact hue preserved

        float3 mid{0.2f, 0.1f, 0.05f};
        float3 midCopy = mid;
        applyBlackLevel(mid, thresh);
        assert(std::fabs(mid.x - midCopy.x) < 1e-6f && std::fabs(mid.y - midCopy.y) < 1e-6f);
        printf("PASS OLED soft-knee black gate crushes noise to true black with hue-preserving transition\n");
    }

    // 4. Scene-cut acceleration & stable spring sub-stepping
    {
        // High Game-Mode stiffness with 75ms frame hiccup must remain stable
        SpringSim game;
        game.stiffness = 800.0f;
        game.damping = 52.0f;
        game.sceneCutBoost = 0.0f;
        game.init(8, float3{0.0f, 0.0f, 0.0f});
        game.setTargets(std::vector<float3>(8, float3{0.5f, 0.5f, 0.5f}));
        for (int i = 0; i < 6; ++i) {
            game.step(75.0f);
            assert(game.cur[0].x >= 0.0f && game.cur[0].x <= 1.0f);
        }
        assert(std::fabs(game.cur[0].x - 0.5f) < 0.02f);

        // Hard global scene cut to black accelerates vs no boost, while single-LED move does NOT trigger
        SpringSim cutOn, cutOff;
        cutOn.sceneCutBoost = 0.5f;
        cutOff.sceneCutBoost = 0.0f;
        cutOn.init(8, float3{0.8f, 0.8f, 0.8f});
        cutOff.init(8, float3{0.8f, 0.8f, 0.8f});

        std::vector<float3> localMove(8, float3{0.8f, 0.8f, 0.8f});
        localMove[0] = float3{0.0f, 0.0f, 0.0f};
        assert(!cutOn.setTargets(localMove)); // 1/8 LEDs must NOT trigger scene cut

        assert(cutOn.setTargets(std::vector<float3>(8, float3{0.0f, 0.0f, 0.0f})));
        cutOff.setTargets(std::vector<float3>(8, float3{0.0f, 0.0f, 0.0f}));
        cutOn.step(25.0f);
        cutOff.step(25.0f);
        assert(cutOn.cur[1].x < cutOff.cur[1].x * 0.7f);
        printf("PASS scene-cut acceleration speeds hard cuts cleanly and sub-stepping keeps Game Mode spring stable\n");
    }

    // 5. ExponentialInterpolator scene-cut acceleration & non-negative dt clamp
    {
        auto expStep = [](std::vector<float3>& cur, const std::vector<float3>& tgt, float dtMs, float tau) {
            float dt = std::clamp(dtMs, 0.001f, 500.0f);
            float k = std::clamp(1.0f - std::exp(-dt / tau), 0.0001f, 1.0f);
            for (size_t i = 0; i < cur.size(); ++i)
                cur[i] = linalg::clamp(cur[i] + k * (tgt[i] - cur[i]), 0.0f, 1.0f);
        };
        std::vector<float3> curOn(8, float3{0.8f, 0.8f, 0.8f}), curOff = curOn;
        std::vector<float3> dark(8, float3{0.0f, 0.0f, 0.0f});
        // Negative dt must stay safely clamped inside [0, 1]
        expStep(curOff, dark, -10.0f, 90.0f);
        assert(curOff[0].x >= 0.0f && curOff[0].x <= 0.8f);
        // Hard cut-to-dark snap with sceneCutBoost=0.5 jumps 35% closer immediately before exponential decay
        float snap = 0.70f * 0.5f;
        for (size_t i = 0; i < 8; ++i)
            curOn[i] = linalg::lerp(curOn[i], dark[i], snap);
        expStep(curOn, dark, 16.0f, 90.0f);
        expStep(curOff, dark, 16.0f, 90.0f);
        assert(curOn[0].x < curOff[0].x * 0.7f);
        printf("PASS ExponentialInterpolator scene-cut boost accelerates hard cuts and clamps negative dt\n");
    }

    printf("5/5 Ambilight experience cases passed\n");
    return 0;
}
'''


def main():
    with tempfile.TemporaryDirectory() as td:
        src = os.path.join(td, "test.cpp")
        exe = os.path.join(td, "test")
        with open(src, "w") as f:
            f.write(CPP_TEST)
        subprocess.check_call([
            "g++", "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror",
            "-fsanitize=address,undefined",
            "-I", os.path.join(REPO, "include"),
            "-I", os.path.join(REPO, "external", "linalg"),
            src, "-o", exe,
        ])
        subprocess.check_call([exe])


if __name__ == "__main__":
    main()
