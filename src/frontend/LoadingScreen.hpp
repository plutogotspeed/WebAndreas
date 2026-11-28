// Port of CLoadingScreen (source/game_sa/LoadingScreen.cpp in gta-reversed).
//
// State machine, splash selection, fade steps, bar geometry and the 140-chunk
// progress model are carried over from the reversed native code. The only thing
// that differs is the driver: instead of CStreaming calling NewChunkLoaded() as
// models stream in, the milestone staging loader below reports chunks over time
// (world streaming is not ported yet).
#pragma once

#include "../gfx/Surface.hpp"
#include "../rw/txd.hpp"

namespace frontend {

enum class eDisplayedSplash : int32_t {
    NONE = -1,

    COPYRIGHT = 0,
    SPLASH_1_NO_BAR = 1,
    SPLASH2,
    SPLASH3,
    SPLASH4,
    SPLASH5,
    SPLASH6,

    COUNT
};

class CLoadingScreen {
public:
    static constexpr int kNumSplashes       = int(eDisplayedSplash::COUNT);      // 7
    static constexpr int kNumChunksToLoad   = 140;                              // CLoadingScreen::m_numChunksLoaded target
    static constexpr float kScreenChangeTime = 5.0f;                             // g_FastLoaderConfig.ScreenChangeTime
    static constexpr float kCopyrightTime   = 5.5f;
    static constexpr int kFadeDelayFrames   = 20;                                // DoPCScreenChange's pre-fade loop
    static constexpr int kFadeFrames        = 50;                                // 50 steps of 5 alpha

    void Init(Surface& surface, const TxdDictionary& txd, uint32_t seed);

    // CLoadingScreen::LoadSplashes - picks the 6 `loadscN` sprites from the TXD.
    void LoadSplashes(uint32_t seed);

    void DoPCTitleFadeIn();      // 0x590860
    void DoPCScreenChange(bool isLastOne); // 0x590AC0
    void NewChunkLoaded();       // 0x590D00
    void Update(float dt);       // per-frame driver, replaces the game's render loops
    void Render();               // replaces DisplayPCScreen's camera update

    bool IsActive() const { return m_bActive; }
    bool IsDone() const { return m_bDone; }
    float PercentLoaded() const { return m_PercentLoaded; }
    int DisplayedSplash() const { return int(m_currDisplayedSplash); }
    const char* DisplayedTextureName() const;

private:
    void RenderSplash();
    void RenderLoadingBar();
    void DisplayPCScreen();

    // NOTSA (port): stands in for CStreaming until world streaming exists.
    void TickStagingLoader(float dt);

    Surface*            m_Surface = nullptr;
    const TxdDictionary* m_Txd = nullptr;

    const RwTexture* m_aSplashes[kNumSplashes] = {};

    eDisplayedSplash m_currDisplayedSplash = eDisplayedSplash::NONE;
    bool m_bActive = false;
    bool m_bFading = false;
    bool m_bFadeInNextSplashFromBlack = false;
    bool m_bFadeOutCurrSplashToBlack = false;
    uint8_t m_FadeAlpha = 255;

    float m_PercentLoaded = 0.0f;
    int   m_numChunksLoaded = -1;
    int   m_chunkBarAppeared = -1;

    float m_Clock = 0.0f;
    float m_timeSinceLastScreen = 0.0f;

    // Fade driver (the original advances one step per rendered/presented frame).
    int  m_FadeStep = 0;
    int  m_FadeDelayFrames = 0;
    bool m_bDone = false;

    // Staging loader state
    float m_ChunkAccumulator = 0.0f;
};

} // namespace frontend
