# Update log

## 0.4.0 — 2026-11-28 — screen artwork and the radio strip

**Fixed — wrong artwork per screen.** The background sprite is now taken from
`CMenuManager::DrawBackground`'s `GetSpriteId` (0x57B750) instead of guessed:
`back8` main menu / joypad, `back3` options and start game, `back4` stats,
language and the quit question, `back5` audio, `back7` display and display
advanced, `back6` controller and mouse settings, `back2` the save/load family.

**Fixed — wrong artwork placement.** `GetBackgroundRect` (same function) switches
on the sprite, and its case constants' values are the sprite indices
(`FRONTEND_SPRITE_BACK2` = 13 … `BACK8` = 19), so the rects are per sprite:

| Sprite | Screens | Rect |
|---|---|---|
| `back2`, `back3`, `back4`, `back6`, `back7` | save/load, options, start game, stats, language, quit ask, display, controller, mouse | `{640-256, 0, 640, 256}` |
| `back5` | audio setup | `{320-128, 0, 320+128, 256}` — **centred** |
| `back8` | main menu, joypad settings | `{320, 0, 640, 200}` — right half, 200 px tall |

The audio screen was drawn in the corner box before; it is centred like retail.

**Added — the radio station UI.** The audio screen was missing its whole
station section:
- `CMenuManager::PrintRadioStationList` (0x5746F0) — the strip of 12 station
  logos from `models/fronten1.txd` at y=300, dimmed to alpha 30, with the
  selected station drawn 60×60 and white above them (`x = 47*id - 15`)
- `CAERadioTrackManager::GetRadioStationNameKey` (0x4E8380) — the right column
  now reads `FEA_R0..FEA_R10` ("Playback FM", "K Rose", "K-DST", ...),
  `FEA_MP3` for user tracks and `FEA_NON` for radio off
- `CMenuManager::ScrollRadioStations` (0x573A00) — `←`/`→` walks the eRadioID
  order and wraps `CLASSIC_HIP_HOP ↔ OFF`, skipping `RADIO_EMERGENCY_AA`
- Radar mode labels corrected to the eRadarMode order (`MAP & BLIPS`,
  `BLIPS ONLY`, `OFF`)

## 0.3.0 — 2026-11-28 — the rest of the frontend

Every remaining frontend screen in the retail table is now ported, with the
option values the game actually stores.

**Ported**
- `SCREEN_START_GAME`, `SCREEN_STATS`, `SCREEN_AUDIO_SETTINGS`,
  `SCREEN_DISPLAY_SETTINGS`, `SCREEN_DISPLAY_ADVANCED`, `SCREEN_LANGUAGE`,
  `SCREEN_CONTROLLER_SETUP`, `SCREEN_MOUSE_SETTINGS`,
  `SCREEN_JOYPAD_SETTINGS` — item tables (labels, positions, alignment,
  targets), titles and parents taken from `MenuManager_Internal.h`
- Right-hand value column (`SCREEN_STRETCH_FROM_RIGHT(40)`, `ON`/`OFF`,
  `MAP & BLIPS`, `HIGH`, `640 x 480 x 16`, `Mouse + Keys`, `English`)
- `CMenuManager::DisplaySlider` — the 16-segment option bar with its 2px shadow,
  used by brightness / music / SFX / draw distance / mouse sensitivity
- Left/right (`←`/`→`) changes the focused option: sliders step, booleans
  toggle, enumerations cycle (`CMenuManager::ProcessUserInput`)
- `CMenuPrefs` — the state the screens read and write
- `CFont` handles `\n` hard breaks in GXT strings (previously a newline byte was
  drawn as a glyph, which is what truncated multi-paragraph text)

**Fixed**
- Right-justified text no longer word-wraps to one word per line (`RightJustifyWrap`
  of 0 means "single line anchored at x", not "wrap at nothing")

**Still not available** (reported in the page instead of faked)
- Save slots: `Start Game`, and the load/delete/stat screens that need them
- Radio station name, which comes from the audio engine

## 0.2.0 — 2026-11-28 — frontend main menu

After the loading screen fades to black, the game's own main menu comes up.

**Ported**
- `CMenuManager` — `SCREEN_MAIN_MENU`, `SCREEN_OPTIONS`, `SCREEN_QUIT_GAME_ASK`
  using the original screen tables (item positions, alignment, actions),
  title/item styling, arrow highlight and `ProcessUserInput` navigation
- `CFont` — atlas glyphs from `models/fonts.txd` (`font2`/`font1`), per-glyph
  proportional widths from `data/fonts.dat`, edge/drop shadow, word wrap,
  centre/right justification, HUD colours
- `CTheText` + `CKeyArray` — GXT parser for `text/american.gxt`, including the
  JAMCRC key hash used for the sorted key table
- Menu background artwork — `models/fronten2.txd` (`back8` for Main Menu,
  `back3` Options, `back4` Quit), drawn in the top-right 256×256 box as retail
  does (this is why "full menu background" mods exist for the PC version)
- Mouse cursor from `models/fronten_pc.txd`, hovering selects a row, left click
  activates it
- Software sub-rect sprite blitter for glyph cells

**Verified**
- `fronten1.txd` → 13 sprites, `fonts.txd` → 2 atlases (512×512),
  `american.gxt` → 5,428 keys, `fonts.dat` parsed
- GXT lookups match retail wording: `FEM_MM` "Main Menu", `FEP_STG`
  "Start Game", `FEP_OPT` "Options", `FEP_QUI` "Quit Game", `FEM_YES` "Yes"
- Navigation: Down → Options, Enter → Options screen ("Controller Setup"),
  Esc → back, Down×2 → Quit Game, Enter → confirm screen with the real question
  "Are you sure you want to quit? All progress since the last save game will be
  lost. Proceed?"
- Layout rendered to PNG and inspected (`test-out/menu-*.png`)

**Not yet**
- Save slots, so **Start Game** reports that the screen is unavailable
- Options sub-screens (controller / audio / display / language) and sliders
- Menu audio (theme + `AE_FRONTEND_*` hover/select/back sounds) and GXT `~`
  colour tags
- Loading audio, EAX/NVIDIA logo splashes
- Streaming world, entities, physics, 3D renderer

## 0.1.0 — 2026-11-28 — loading screen runs in WASM

First milestone. The game's own loading screen now runs as compiled WebAssembly,
driven by the player's own assets.

**Ported**
- `CLoadingScreen` — copyright screen, 5–6 shuffled splash selection, screen
  change timing, fade-in/fade-out, 140-chunk progress model
- `CSprite2d::DrawBarChart` — bar at (50, 440), 180×10, 2 px black border
- RenderWare TXD reader + DXT1/DXT3/DXT5 decode, bilinear sprite blit
- Software 640×480 RGBA framebuffer, presented by the page once per frame

**Added**
- Emscripten build (`build.sh` → `engine/sa-engine.{js,wasm}`)
- Dev server with a read-only `/game/...` route; game folder set by
  `SA_GAME_DIR` or defaulting to the repo's parent
- `run.sh` launcher, headless tests (`tools/test_wasm.mjs`, `tools/test_menu.mjs`),
  TXD/sprite/font dumpers
- Debug overlay (F1)

**Verified**
- `LOADSCS.txd` parses to 19 textures (`nvidia`, `eax`, `title_pc_US`,
  `loadsc0`…`loadsc14`)
- 3,200-frame headless run: copyright → 6 splashes, bar 26.9 / 50.4 / 80.7 / 100 %
  → fade to black → shutdown
- Browser: all assets 200, no console errors
