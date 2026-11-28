// Port of CLoadingScreen - see LoadingScreen.hpp for provenance.
#include "LoadingScreen.hpp"

#include "Sprite2d.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace frontend {

namespace {

// HUD_COLOUR_LIGHT_GRAY (CHudColours::Initialise: SetRGBAValue(HUD_COLOUR_LIGHT_GRAY, 225, 225, 225, 255))
constexpr CRGBA kLoadingBarColour{ 225, 225, 225, 255 };
constexpr CRGBA kTransparent{ 0, 0, 0, 0 };

constexpr float SCREEN_WIDTH  = 640.0f;
constexpr float SCREEN_HEIGHT = 480.0f;

// Small deterministic RNG; the original seeds from QueryPerformanceCounter and
// shuffles with std::mt19937. We only need the same *distribution* of orders.
struct Rng {
    uint32_t s;
    explicit Rng(uint32_t seed) : s(seed ? seed : 0x9E3779B9u) {}
    uint32_t Next() {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return s;
    }
    uint32_t Below(uint32_t n) { return n ? Next() % n : 0; }
};

} // namespace

void CLoadingScreen::Init(Surface& surface, const TxdDictionary& txd, uint32_t seed) {
    if (m_bActive) {
        return;
    }

    m_Surface = &surface;
    m_Txd = &txd;

    LoadSplashes(seed);

    m_currDisplayedSplash = eDisplayedSplash::NONE;
    m_Clock = 0.0f;
    m_timeSinceLastScreen = 0.0f;
    m_numChunksLoaded = -1;
    m_chunkBarAppeared = -1;
    m_PercentLoaded = 0.0f;
    m_ChunkAccumulator = 0.0f;
    m_bDone = false;
    m_bActive = true;

    DoPCTitleFadeIn();
}

// CLoadingScreen::LoadSplashes (0x5900B0)
void CLoadingScreen::LoadSplashes(uint32_t seed) {
    for (auto& splash : m_aSplashes) {
        splash = nullptr;
    }

    // The original loads MODELS\TXD\loadscs.txd and shuffles indices 1..6
    // (std::array<uint8, COUNT> iota'd, then std::shuffle(begin()+1, end())).
    // Index 0 is the copyright/title screen ("title_pc_US").
    int indices[kNumSplashes];
    for (int i = 0; i < kNumSplashes; i++) {
        indices[i] = i;
    }

    Rng rng(seed);
    for (int i = kNumSplashes - 1; i > 0; i--) {
        const int j = 1 + int(rng.Below(uint32_t(i))); // shuffle only 1..COUNT-1
        std::swap(indices[i], indices[j]);
    }

    for (int i = int(eDisplayedSplash::COPYRIGHT); i < kNumSplashes; i++) {
        char texName[20];
        if (i != 0) {
            snprintf(texName, sizeof(texName), "loadsc%d", indices[i]);
        } else {
            snprintf(texName, sizeof(texName), "title_pc_US");
        }

        m_aSplashes[i] = m_Txd->Find(texName);
        if (!m_aSplashes[i]) {
            printf("[loading] missing splash texture '%s'\n", texName);
        }
    }
}

// CLoadingScreen::DoPCTitleFadeIn (0x590860)
void CLoadingScreen::DoPCTitleFadeIn() {
    m_bFadeInNextSplashFromBlack = true;
    m_currDisplayedSplash = eDisplayedSplash::COPYRIGHT;
    m_bFading = true;
    m_bFadeOutCurrSplashToBlack = false;
    m_FadeAlpha = 0;
    m_FadeStep = 0;
    m_FadeDelayFrames = 0; // DoPCTitleFadeIn draws 50 steps with no pre-delay
}

// CLoadingScreen::DoPCScreenChange (0x590AC0)
void CLoadingScreen::DoPCScreenChange(bool isLastOne) {
    m_bFading = true;
    m_bFadeInNextSplashFromBlack = true;
    m_bFadeOutCurrSplashToBlack = isLastOne;
    m_FadeAlpha = 0;
    m_FadeStep = 0;
    m_FadeDelayFrames = kFadeDelayFrames;

    if (!isLastOne) {
        // FIX_BUGS behaviour from the reversed source: wrap within 1..SPLASH6,
        // never back onto the copyright screen.
        const int next = (int(m_currDisplayedSplash) + 1) % kNumSplashes;
        m_currDisplayedSplash = eDisplayedSplash(std::max(next, 1));
    }
}

// CLoadingScreen::NewChunkLoaded (0x590D00)
void CLoadingScreen::NewChunkLoaded() {
    if (!IsActive()) {
        return;
    }

    ++m_numChunksLoaded;

    if (m_chunkBarAppeared != -1) {
        const int loadedSinceAppeared = m_numChunksLoaded - m_chunkBarAppeared;
        const int totalChunksRemaining = kNumChunksToLoad - m_chunkBarAppeared;
        if (totalChunksRemaining > 0) {
            m_PercentLoaded = float(loadedSinceAppeared * 100) / float(totalChunksRemaining);
        }
    }

    if (m_numChunksLoaded >= kNumChunksToLoad) {
        m_PercentLoaded = 100.0f;
        DoPCScreenChange(true);
        return;
    }

    const float delta = m_Clock - m_timeSinceLastScreen;

    const bool keepCurrentScreen =
        (m_currDisplayedSplash > eDisplayedSplash::COPYRIGHT && delta < kScreenChangeTime) ||
        (m_currDisplayedSplash == eDisplayedSplash::COPYRIGHT && delta < kCopyrightTime);

    if (!keepCurrentScreen && !m_bFading) {
        DoPCScreenChange(false);
        m_timeSinceLastScreen = m_Clock;

        if (m_chunkBarAppeared == -1) {
            m_chunkBarAppeared = m_numChunksLoaded;
        }
    }
}

// NOTSA (port): there is no CStreaming yet, so pace the 140 chunks over
// ~30s - the same budget the vanilla screen was designed around (6 splashes
// x 5s). Each tick funnels into NewChunkLoaded exactly like the real loader.
void CLoadingScreen::TickStagingLoader(float dt) {
    constexpr float kLoadSeconds = 30.0f;
    constexpr float kChunksPerSecond = float(kNumChunksToLoad) / kLoadSeconds;

    if (m_numChunksLoaded >= kNumChunksToLoad) {
        return;
    }

    m_ChunkAccumulator += kChunksPerSecond * dt;
    while (m_ChunkAccumulator >= 1.0f && m_numChunksLoaded < kNumChunksToLoad) {
        m_ChunkAccumulator -= 1.0f;
        NewChunkLoaded();
    }
}

void CLoadingScreen::Update(float dt) {
    m_Clock += dt;

    if (!m_bActive) {
        return;
    }

    if (m_bFading) {
        // The original advances one DisplayPCScreen per presented frame:
        // DoPCScreenChange holds 20 frames at alpha 0, then 50 frames of +5.
        if (m_FadeStep < m_FadeDelayFrames) {
            m_FadeAlpha = 0;
        } else {
            m_FadeAlpha = uint8_t(std::min(255, (m_FadeStep - m_FadeDelayFrames) * 5));
        }

        ++m_FadeStep;

        const int totalSteps = m_FadeDelayFrames + kFadeFrames + 1;
        if (m_FadeStep >= totalSteps) {
            m_FadeAlpha = 255;
            m_bFading = false;
            m_bFadeInNextSplashFromBlack = false;

            if (m_bFadeOutCurrSplashToBlack) {
                m_bFadeOutCurrSplashToBlack = false;
                m_bDone = true;
                m_bActive = false; // CLoadingScreen::Shutdown
            }
        }
    } else {
        m_FadeAlpha = 255;
        TickStagingLoader(dt);
    }
}

// CLoadingScreen::RenderSplash (0x58FF60)
void CLoadingScreen::RenderSplash() {
    constexpr float SCREEN_MARGIN = 5.0f;

    const CRect screenRect{
        -SCREEN_MARGIN,
        -SCREEN_MARGIN,
        SCREEN_WIDTH + SCREEN_MARGIN,
        SCREEN_HEIGHT + SCREEN_MARGIN
    };

    CRGBA colour{ 255, 255, 255, 255 };

    const auto* current = (m_currDisplayedSplash >= eDisplayedSplash::COPYRIGHT && int(m_currDisplayedSplash) < kNumSplashes)
        ? m_aSplashes[int(m_currDisplayedSplash)]
        : nullptr;

    if (m_bFading) {
        if (current) {
            m_Surface->DrawSprite(*current, screenRect, colour);
        }

        if (m_bFadeInNextSplashFromBlack || m_bFadeOutCurrSplashToBlack) {
            const uint8_t overlayAlpha = m_bFadeInNextSplashFromBlack
                ? uint8_t(255 - m_FadeAlpha)
                : m_FadeAlpha;
            CSprite2d::DrawRect(*m_Surface, screenRect, CRGBA{ 0, 0, 0, overlayAlpha });
        } else {
            colour.a = uint8_t(255 - m_FadeAlpha);
            const int prev = int(m_currDisplayedSplash) - 1;
            if (prev >= 0 && prev < kNumSplashes && m_aSplashes[prev]) {
                m_Surface->DrawSprite(*m_aSplashes[prev], screenRect, colour);
            }
        }
    } else if (!m_bDone && current) {
        m_Surface->DrawSprite(*current, screenRect, colour);
    }
}

// CLoadingScreen::RenderLoadingBar (0x590370)
void CLoadingScreen::RenderLoadingBar() {
    if (m_PercentLoaded <= 0.0f || m_PercentLoaded >= 100.0f) {
        return;
    }

    CSprite2d::DrawBarChart(
        *m_Surface,
        50.0f,                       // SCREEN_STRETCH_X(50.0f)
        480.0f - 40.0f,              // SCREEN_STRETCH_FROM_BOTTOM(40.0f)
        180,                         // SCREEN_STRETCH_X(180.0f)
        10,                          // SCREEN_STRETCH_Y(10.0f)
        m_PercentLoaded,
        0,
        false,
        true,
        kLoadingBarColour,
        kTransparent
    );
}

// CLoadingScreen::DisplayPCScreen (0x590570)
void CLoadingScreen::DisplayPCScreen() {
    RenderSplash();
    if (m_currDisplayedSplash > eDisplayedSplash::COPYRIGHT &&
        (!m_bFading || m_currDisplayedSplash != eDisplayedSplash::SPLASH_1_NO_BAR)) {
        RenderLoadingBar();
    }
}

void CLoadingScreen::Render() {
    if (!m_Surface) return;

    m_Surface->Clear(CRGBA{ 0, 0, 0, 255 }); // RwCameraBeginUpdate clears to black
    if (m_bActive || m_bFading || !m_bDone) {
        DisplayPCScreen();
    }
}

const char* CLoadingScreen::DisplayedTextureName() const {
    const int idx = int(m_currDisplayedSplash);
    if (idx < 0 || idx >= kNumSplashes || !m_aSplashes[idx]) return "";
    return m_aSplashes[idx]->name.c_str();
}

} // namespace frontend
