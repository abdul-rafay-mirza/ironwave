# IRONWAVE — Gameplay / QA Playtest Report

**Author:** gameplay/QA subagent
**Date:** 2026-12-16 (evening session)
**Snapshots reviewed:**
- `src/main.c` — 226,356 bytes, mtime 2026-12-16 23:03:56 (+0500), 5,072 lines (line numbers below refer to this snapshot; the lead is editing it concurrently, so re-check line numbers before patching).
- `web/shell.html` — 24,538 bytes, mtime 2026-12-16 23:18:41 (+0500) (touch version; the lead was still editing this file, so web-shell line numbers are approximate and findings must be re-checked against the final shell).
- Existing artifacts only: `tests/out/01_title.png`, `tests/out/02_title_howto_selected.png`, `tests/out/03_howto.png`, `tests/out/04_title_back.png`, `tests/out/game.log`, `/tmp/ironwave_play.log`, `/tmp/ironwave_play_title.png`.

## Evidence basis and honest limitations

> **I did not launch any game window, bot run, `xdotool` or `import` session in this session.** Partway through the task the lead instructed all subagents to stop opening visible windows on `DISPLAY :0` because the user was actively using the machine (no Xvfb available). Everything below is therefore:
> - **Static review** of every function in `src/main.c`, `src/font.h`, `web/shell.html`, `tests/qa_*.sh`, `README.md`, `AGENTS.md`; plus
> - **Deterministic arithmetic** derived from the game's own formulas (text widths using `TextWidthPx()` = `len*6-1`, the exact word-wrap algorithm, wave rosters, HP/DPS curves, grid math for the touch overlay);
> - **Pre-existing evidence** from earlier runs (the `tests/out/*` screenshots/log and `/tmp/ironwave_play.*`) which I inspected but did not produce.
>
> Anything that needs a live window or a real browser to confirm is explicitly labelled **"needs runtime verification"**. In particular I could not measure actual wave-clear timings, boss fight durations, or frame rate. The numbers in the balance section are analytical estimates from source, not stopwatch measurements.

---

## Executive summary

### Top 5 things to fix / improve first

1. **[P0 — Web blocker] `WebLoadSave` / `WebStoreSave` are called but never defined** (`src/main.c:789` and `:810`). The Emscripten build cannot compile/link (implicit declarations → errors under C11 / undefined symbols) until these `EM_JS` helpers exist. This is the single hard blocker for the web port.
2. **[P1 — Mobile] Touch overlay is always active and covers game UI.** `#stick-zone` is `pointer-events:auto` over the bottom-left 42% × 64% of the stage at all times (menus, upgrade screen, game over). At 16:9 it covers virtual `x 0..269, y 130..360`, i.e. **79% of upgrade card 1 (the left card)** and the centre of the game-over **RETRY** button. Taps there drive the joystick instead of selecting/pressing (shell stops propagation, so no `synthClick` reaches the canvas). Move the touch overlay behind a "playing" state class and reflow the HUD/controls.
3. **[P1 — QA flag] `IRONWAVE_BOT=1 IRONWAVE_BOT_PICK=0` deadlocks the upgrade overlay.** `UpdateUpgrade()` returns before keyboard/mouse handling whenever `bot.enabled` (`src/main.c:2824-2837`), so the documented "press 1/2/3 to pick" workflow does nothing. Any screenshot/QA script using this combo hangs on the first upgrade screen.
4. **[P1 — Touch/game logic] Stale touch pulses leak across states.** The pause pulse is only consumed in `ST_PLAYING`/`ST_PAUSED`, so tapping pause on the title, upgrade or game-over screen makes the next wave start paused; dash/pickup/swap pulses set on overlays fire on the first frame of play. Clear pulses on every state transition (or consume them in every state).
5. **[P1 — UX] Pressing `Q` on the pause screen instantly abandons the run** (`src/main.c:2858`), even though `Q` is the swap-guns key in play (`:2538`). The abandoned run's score/wave is also not recorded. Require a confirm/combo or move quit off `Q`.

### What already works well (keep it)

- **Clean virtual-canvas pipeline:** fixed 640×360 render target, nearest filtering, letterbox math in `GameFrame()` (`:4933-4944`), cursor mapping via viewport + scale, dt capped at 0.05 s.
- **Robust pool handling:** every pool spawn (`SpawnBullet`, `SpawnDrop`, `SpawnEnemyNow`, `AddRift`, `QueueAdd`) null-checks or bounds-checks; no crashes expected when pools fill.
- **No wave-clear traps:** clear condition counts alive enemies + rifts + pending queue (`:2956`), leftover scrap is vacuumed at wave clear (`:2213-2225`), so missed pickups cannot block progression; spawn gating (`pending >= 4`, `alive + pending >= cap`, `:2171-2178`) prevents rift flooding.
- **Telegraphed, readable combat:** every wind-up has a floor telegraph (line/ring/cone), elite auras, boss enrage ring, 0.28 s dash i-frames, 5.5 px player hurtbox, off-screen boss arrow, minimap, hit flashes, damage numbers, wave banner.
- **Asset/audio hygiene:** all sprites/audio load in earlier logs (`sfx=23/23 music=3/3`), all UI draws with `DrawTextPx*`; every upgrade card name/description and every How-To description fits its box at 640×360 (checked with the exact wrap algorithm — no truncation).
- **State hygiene:** cursor Show/Hide per state, `fsConsumedEnter` prevents Shift+Enter from starting a run, pause pauses/resumes the current music stream, upgrade ducks and restores music, save has magic + load clamping.

---

## Confirmed bugs (static review, with line-level references)

Severity scale: **P0** = blocks shipping/compiles or hard-locks; **P1** = player-facing softlock/broken feature/major UX hazard; **P2** = minor correctness/consistency issue.

### P0 — Web build cannot compile/link: missing save bridge

- **Where:** `src/main.c:786-793` (`LoadSave`) and `:807-817` (`SaveGameData`); uses at `:789` (`WebLoadSave`) and `:810` (`WebStoreSave`).
- **Evidence:** `grep -rn "WebLoadSave\|WebStoreSave"` finds only the comment at `:758`, the two call sites, and `AGENTS.md:120`. No definition or declaration exists anywhere in the repo (no other headers, no shell JS function exported under those names).
- **Repro (static):** compile with `-DPLATFORM_WEB` (e.g. `./web/build.sh`) → implicit declaration of `WebLoadSave`/`WebStoreSave` (C11 error) and undefined symbols at link.
- **Proposed fix:** under `#if defined(PLATFORM_WEB)`, add `EM_JS(int, WebLoadSave, (char *dst, int len), {...})` and `EM_JS(void, WebStoreSave, (const char *src, int len), {...})` that base64- or hex-encode/decode the 20-byte `SaveData` to/from `localStorage` under a versioned key (e.g. `"ironwave_save_v1"` — bump with `SAVE_MAGIC`). Wrap `localStorage` access in `try/catch` (Safari private mode throws) and return 0 / no-op on failure. Return the decoded byte count when magic matches (or let C validate `d.magic`). Web save is only ever written on death (`SaveRunBest` → `SaveGameData`) and on boot read (`LoadSave`), so no other call sites need changes.
- **Status:** needs runtime verification in a browser after `emcc` build; the missing symbols are certain from static grep.

### P1 — `IRONWAVE_BOT_PICK=0` hold mode cannot be dismissed manually

- **Where:** `UpdateUpgrade()` at `src/main.c:2810-2838`, specifically:
  ```c
  if (bot.enabled) {
      if (!bot.autoPick) return; /* QA screenshot mode: hold the upgrade overlay */
      ...
      return;
  }
  if (IsKeyPressed(KEY_ONE) ...) PickUpgrade(0);
  ```
  (`:2824-2837`)
- **Repro:** `IRONWAVE_BOT=1 IRONWAVE_GOD=1 IRONWAVE_MUTE=1 IRONWAVE_BOT_PICK=0 ./build/ironwave`; let wave 1 clear; press `1`/`2`/`3` or click a card → nothing happens, overlay stays forever (no Escape/pause route from `ST_UPGRADE` either).
- **Evidence:** code path above; `PickUpgrade` is only reachable from the keyboard/mouse branch that is skipped when `bot.enabled`.
- **Proposed fix:** replace the early return with "if `bot.enabled && bot.autoPick` do the auto-pick block and return; otherwise fall through to the manual keyboard/mouse handling". i.e.:
  ```c
  if (bot.enabled && bot.autoPick) { ... PickUpgrade(0); return; }
  if (IsKeyPressed(KEY_ONE) ...) ...
  ```
  Then the documented QA flow works for screenshots.

### P1 — Web/touch overlay blocks upgrade card 1, game-over Retry, and title buttons

- **Where (shell):** `web/shell.html` CSS `#touch` / `#stick-zone` / `#touch-buttons` (current snapshot `:137-166`), always shown under `body.touch-mode`; `#stick-zone` listens to `touchstart` and calls `preventDefault()/stopPropagation()` (`:402-411`, `:427-430`); action buttons `:452-461`; canvas tap → synthetic mouse click `:463-500`.
- **Geometry (16:9 stage, 1280×720 CSS → virtual 640×360, factor 0.5):**
  - `#stick-zone`: left 0, bottom 0, width 42%, height 64% → virtual **x 0..269, y 130..360**.
  - Upgrade cards (`DrawUpgradeOverlay`, `src/main.c:4463`): `{46,86,176,208}`, `{232,86,176,208}`, `{418,86,176,208}`.
    - Card 1 (`x 46..222, y 86..294`): fully inside stick-zone horizontally and for y 130..294 → **164/208 px (79%) of the left card is covered**; touching it moves the joystick and never reaches the canvas `touchend` synth-click.
    - Card 2 (`232..408`): left 37 px covered. Card 3 (`418..594`): bottom 6 px overlapped by touch buttons (`x 502..626, y 288..348`).
  - Game over (`DrawGameOverOverlay`, `:4565-4566`): Retry button `{176,214,140,26}` → x 176..316; stick-zone covers x 176..269, **including the centre (x=246)**; only tapping its rightmost 47 px works. Main Menu `{328,214,140,26}` is clear of stick-zone.
  - Title (`DrawMainMenu`, `:4678-4680`): Start Run `{226,156,188,30}` left 43 px covered; How To Play `{250,192,140,21}` left 19 px covered (centres still free).
  - HUD coverage while playing: stick base sits over the left of the weapons panel (`x 14..78, y 284..348` vs weapons panel `10..224, 310..352`); action buttons sit over the entire minimap (`548..630, 298..352`) and the hint strip's right edge.
- **Repro (on phone or desktop with `?touch=1`):** reach upgrade screen, tap the left card → joystick nub moves, no upgrade picked. Die, tap RETRY in the middle → joystick moves, no restart. Also visible on title: drag on left side of the screen instead of clicking buttons.
- **Proposed fix (low risk):** only show/enable `#touch` while the game is actually accepting touch gameplay input. E.g. in `GameFrame()` write `EM_ASM({ if (window.__iwTouch) window.__iwTouch.playing = ($0 == 1) ? 1 : 0; }, gameState == ST_PLAYING);` (or a body class toggled by shell) and CSS `body.touch-mode #touch { display:none } body.touch-mode #touch.on { display:block }`. Overlay states (upgrade/pause/game over/title) should get pure canvas taps. Also move the mobile HUD or touch anchors so the bottom-left weapons panel and minimap are not permanently hidden (e.g. hide minimap in touch mode, or raise touch buttons/stick to only cover decorative corners).
- **Status:** geometry is exact from CSS + source; needs one real-device tap test to confirm end-to-end.

### P1 — Stale touch pulses leak between states (auto-pause on retry, ghost swaps/dashes/pickups)

- **Where:**
  - shell sets pulses on any `.tbtn` touch regardless of game state: `web/shell.html:443-451` (`iwTouch.dash/pickup/swap/pause = 1`).
  - C consumes: pause only in `UpdatePlaying` (`src/main.c:2966`) and `UpdatePaused` (`:2842`); dash/pickup only inside `if (touchMode)` in `UpdatePlayer` (`:2495-2498`); swap via `IsKeyPressed(KEY_Q) || WebTouchPulse(3)` (`:2538`).
  - None of `ST_MENU`, `ST_UPGRADE`, `ST_GAMEOVER` consumes or clears pulses; `StartRun`/`StartWave`/`EnterUpgradeState`/`GoToMenu` do not clear them either.
- **Repro (mobile/touch mode):** on the game-over screen (or upgrade screen, or title) tap the `II` (pause) button → pulse stays `1`; tap RETRY → `StartRun()` → first `UpdatePlaying` frame consumes the stale pause pulse and the game **immediately pauses on wave 1**. Likewise, tapping `GUN` on an overlay leaves `pickup=1`, which is consumed on the first playing frame (takes a nearby crate if within 27 px); tapping `SWAP` leaves `swap=1` (shows "NO SPECIAL GUN" toast / toggles later).
- **Proposed fix:** clear pulses at state boundaries. Simplest: at the top of `StartRun`, `EnterUpgradeState`, `GoToMenu` and in `Die`, call `WebTouchConsume(1..4)` (or add a `WebTouchClearPulses()` helper); alternatively gate `.tbtn` handlers in shell on `iwTouch.playing` and drop stale pulses in `GameFrame` for non-playing states. Do both for safety.

### P1 — Touch upgrade selection has no direct C input path (softlock risk) + wrong hint text

- **Where:** `UpdateUpgrade` only accepts `KEY_ONE/TWO/THREE`/keypad or `IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && upgradeHover >= 0` (`src/main.c:2834-2837`). `upgradeHover` is computed from `virtualMouse` vs `uiCardRect` (`:2817-2822`). Shell's workaround is synthetic DOM mouse events (`mousemove` → 15 ms → `mousedown` → 90 ms → `mouseup`, `web/shell.html:463-500`), which requires raylib/Emscripten GLFW to update its cursor position from the synthetic `mousemove` and register the synthetic `mousedown` as a fresh press. Even if it works, tapping during the 0.42 s `upgradeInputDelay` is silently ignored, and the card hint says `PRESS [1]` / `CLICK TO TAKE` (`:4441`).
- **Risk:** if synthetic mouse events are not honoured (Safari/iOS, or if Emscripten GLFW binds mousemove on `window`/`document` and canvas-dispatched bubbling events are fine but canvas CSS scaling changes `clientX` mapping), tapping a card never sets `upgradeHover`, and the upgrade screen is a **hard softlock on mobile** (no Escape path, no other button). Combined with the overlay bug above, only the top strip of card 1 is currently tappable at all.
- **Proposed fix:** add an explicit tap channel to `window.__iwTouch`: shell records `tapX`, `tapY` (in canvas-client coordinates, or normalized 0..1 of the canvas rect) and `tap = 1` on canvas `touchend`; in C expose `WebTouchGet(3..4/5)` and in `UpdateUpgrade` hit-test `uiCardRect[i]` against the tap point (converting client coords → virtual coords via canvas rect scaling) and `PickUpgrade(i)`. Keep synthetic clicks as fallback. Change the card hint to `TAP TO TAKE` when `WebTouchMode()`. This is also the AGENTS.md backlog item "touch upgrade buttons fallback if canvas taps are unreliable".
- **Status:** needs real-device/browser verification; the lack of a native touch path is certain.

### P1 — `Q` on pause immediately quits to menu (and abandons the run without recording it)

- **Where:** `UpdatePaused` `src/main.c:2858`: `else if ((IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && m == 3) || IsKeyPressed(KEY_Q))` → stops music, sets `currentMusic = -1`, `GoToMenu()`. Most players press Esc/P to pause and Q is the in-game swap key (`:2538`), so a mis-tap during a tense moment silently discards the run.
- **Secondary effect:** `GoToMenu()` (`:2628-2637`) does not call `SaveRunBest()` (`:1572-1580`), and `SaveGameData()` at exit writes `saveData` (unchanged), so the abandoned run's score/best wave are lost even if it was a record.
- **Proposed fix:** require confirmation (e.g. Q only on the highlighted Quit button via Enter, or press Q twice within ~1.5 s with a warning label), and/or move the shortcut to `Backspace`. Also record best score/wave (and increment run counters) when quitting from pause via a `SaveRunBest()` call, or rename the label to "ABANDON RUN".

### P2 — Existing `tests/qa_ui.sh` aborted; `03_howto.png` is still the title screen; Return key did not register

- **Where/evidence (pre-existing artifacts, not reproduced by me):**
  - `tests/out/01_title.png` md5 `73a6a5…`, `02_title_howto_selected.png`, `03_howto.png`, `04_title_back.png` all md5 `a52086…` (02/03/04 byte-identical, 69,270 bytes). Reading `03_howto.png` shows the title screen with **HOW TO PLAY** highlighted, not the manual.
  - `tests/out/game.log` ends at `IRONWAVE: music track -> music_menu` — no later launch logged, and `qa_ui.sh`'s final message `"UI QA driver finished"` was never printed, so the script exited at the `"Quit did not exit the game"` check (`tests/qa_ui.sh:48`).
  - `tests/out/02` shows selection moved from Start Run to How To Play (so `s` was processed), yet `Return` neither opened How-To (`:44`) nor later quit the game.
- **Interpretation:** either `xdotool key --window "$WID" Return` (XSendEvent synthetic event, `tests/qa_ui.sh:27`) is not delivered as a normal key press to GLFW, or Enter handling in `UpdateMenu` is broken. Code inspection of `UpdateFullscreenHotkeys` (`:2711-2730`) and `UpdateMenu` (`:2776-2795`) shows no logic error (Enter is read via `IsKeyPressed`, `fsConsumedEnter` is false unless Shift/Alt held), and `s` worked, which points at the test harness / X11 key delivery. **Needs runtime verification** in a normal focused window using `xdotool key Return` without `--window`.
- **Fix:** change `qa_ui.sh` `key()` to `xdotool key "$1"` after `windowfocus --sync`, add an assertion that each screenshot's md5 changes, and re-run.

### P2 — Test scripts back up the wrong save path (can clobber the player's real save)

- **Where:** `tests/qa_bot.sh:11-17` and `tests/qa_ui.sh:9-14` back up/restore only `$ROOT/ironwave.sav`. The game actually saves to `$XDG_DATA_HOME/ironwave/ironwave.sav` or `$HOME/.local/share/ironwave/ironwave.sav` via `InitSavePath()` (`src/main.c:760-784`). `~/.local/share/ironwave/ironwave.sav` (20 bytes) exists on this machine, and the repo-root `ironwave.sav` is never used when `HOME` is set.
- **Impact:** a bot run that dies calls `SaveRunBest()` → `SaveGameData()` (`:1572-1580`, `:807-817`) and overwrites the real save; the script then restores the unused `./ironwave.sav`, so the player's high score/best wave is silently replaced by the bot's. README also documents the wrong location (`README.md:131-132`, `:209`).
- **Proposed fix:** back up `${XDG_DATA_HOME:-$HOME/.local/share}/ironwave/ironwave.sav` (and root `ironwave.sav` only if present) in both scripts, restore on EXIT trap, and fix README.

### P2 — Wave-clear log mislabels run kills as "enemies"

- **Where:** `EnterUpgradeState()` `src/main.c:2250`: `TraceLog(LOG_INFO, "IRONWAVE: wave %d cleared (enemies=%d scrap=%d score=%d hp=%.0f)", wave, kills, scrapAll, score, player.hp);`
- **Impact:** `enemies=` prints cumulative run kills (`kills`), not the wave's enemy count; any automated balance analysis parsing this log gets wrong per-wave data. There is also no wave start timestamp or wave elapsed time in logs, making timing analysis impossible from logs alone.
- **Fix:** pass/log wave-local kill count (track `killsAtWaveStart`) and add elapsed `runTime` (or `waveTime`) to wave start/clear logs.

### P2 — Spitter bullet speed leaks `bossTier` across waves

- **Where:** `UpdateEnemySpitter()` `src/main.c:1826`: `float bspeed = 132.0f + (float)bossTier * 4.0f + fminf(30.0f, (float)wave * 0.8f);` `bossTier` is a global last set by the most recent boss (`:1284`, `:2307`; reset to 1 in `StartRun` at `:2338`). On waves 11–14 `bossTier == 2`, on 16–19 it is 3, etc., so spitters fire 4–8+ px/s faster than the formula implies; after a boss-tier change the speed never drops back.
- **Fix:** use a wave-derived local tier (`(wave / 5)` or `wave >= 20 ? 4 : (wave / 5)`) or store tier on the enemy/boss only and don't read the global in spitter code.

### P2 — Boss summon behavior contradicts README / How-To text for the first boss

- **Where:** `UpdateEnemyBoss()` enrage block (`src/main.c:1902-1917`) calls `SpawnBossAdds(e)` at line 1916 unconditionally, including tier 1 (wave 5), spawning `2 + bossTier = 3` adds. README says "from the second boss on" for summons (`README.md:102`); How-To lists "SUMMONS" for THE FOREMAN without a tier caveat (`src/main.c:4790`). The telegraph path for `aiState == 5` also draws rings at `e->radius + 34` (`:3507-3516`) while `SpawnBossAdds` actually spawns rifts `52..86` px from the boss clamped to arena, and includes a pointless `RandF(0.0f, 0.0f)` at `:3513` — so the summon telegraph positions don't match the spawns.
- **Fix:** decide intended behavior: either gate the enrage adds on `bossTier >= 2` (matches README rotation comment at `:1931-1932`) or update README/How-To to say the first boss also calls 3 adds at 50%. Make the `aiState == 5` telegraph rings use the same offsets `52..86` and remove `RandF(0,0)`. Also note `SpawnBossAdds` clamps add positions and falls back to `boss->pos` when a spot is invalid (`:1400-1402`), which can stack adds on the boss near pillars/corners; use `FindOpenSpot`-style nearby search instead.

### P2 — Upgrade card text vs implementation mismatches

- **Quick Dash:** card says `DASH COOLDOWN -15%` (`:359`); code is `1.10f * powf(0.85f, lv)` (`:829`) — compounding. Actual cooldowns: L0 1.10 s, L1 0.94, L2 0.79, L3 0.68, L4 0.57 s (L4 total −47.6%, not −60%; additive wording would be 1.10, 0.94, 0.77, 0.61, 0.44). Fix text to `DASH COOLDOWN X0.85 PER LEVEL` or make the formula linear. (Also HUD `dashCdMax` only refreshes on the next human dash, `:2567`; cosmetic bar lag after picking this card; the bot path sets `player.dashCd` without updating `dashCdMax` at `:2443`.)
- **Nanite Repair:** `NANITE REPAIR — REGEN 0.5 HP/S, +12 WAVE HEAL` (`:363`); wave heal is `12 * regenLv` (`:2228`) and regen is `0.5 * regenLv` (`:834`). Per-level scaling for the wave heal is not stated; suggest `REGEN 0.5 HP/S, +12 WAVE HEAL PER LEVEL`.
- **Magnet Coil:** `SCRAP PULL +40%, VALUE +10%` (`:360`) is additive per level (`58*(1+0.4lv)`, `1+0.1lv`, `:830-831`), not multiplicative; wording is ambiguous. Low impact since scrap is score-only (see balance).
- **Fallback duplicate:** when every upgrade is maxed (or only 1 remains), `EnterUpgradeState` maps out-of-pool slots as `-1 - (i - n)` clamped to `-2` (`:2241-2245`): for `n == 0` the three cards are FIELD REPAIR, SCRAP CACHE, **SCRAP CACHE** (duplicate); for `n == 1` they are [upgrade], FIELD REPAIR, SCRAP CACHE. Fix the fallback fill loop to cycle distinct `-1`/`-2` (or offer alternative fallbacks like +25% score/heal).

### P2 — Title footer strings visually merge

- **Where:** `DrawMainMenu` `src/main.c:4723-4724`: `DrawTextPx("ESC PAUSE // M MUTE // F11 OR SHIFT+ENTER FULLSCREEN", 34, 332, 1, C_DIM)` width = `(52*6-1)` = 311 → x 34..345; `DrawTextPx("C + RAYLIB V1.0", 352, 332, 1, C_DIM)` width 89 → x 352..441. Gap = **7 px**, while normal inter-glyph gap is 1 px, so it renders as one sentence `…FULLSCREEN C + RAYLIB V1.0`. Confirmed visually in `tests/out/01_title.png` (1280×720).
- **Fix:** shorten the left string (e.g. `ESC PAUSE // M MUTE // F11 FULLSCREEN` = 36 chars, width 215, ends at x=249) and/or move `C + RAYLIB V1.0` to right-align near x=606 (but stay clear of the FULLSCREEN button at x 498..604, y 328..342 — move to the first line's right end or drop the build tag). Add a `//` separator.

### P2 — Crate prompt can hide under bottom HUD on mobile/desktop; off-screen boss arrow safe-rect incomplete

- **Where:** `DrawCratePrompt()` (`:3821-3840`) clamps `py < 52` (below top HUD) but not against the bottom HUD; if the crate is near the bottom of the viewport `py = screenY - 56` reaches ~304, overlapping weapons panel (y 310..352) / minimap (298..352); prompt is drawn before HUD (`DrawGame` `:4889-4891`) so the HUD paints over it. It also always says `[E] TAKE …`, even in touch mode (should say `TAP GUN` or similar).
- **Off-screen boss indicator:** `DrawOffscreenBossIndicator` (`:4828-4867`) only rejects the centre rect and clamps the label to `y <= VH-72`; the arrow ellipse (hw=254, hh=116 around `(320,175)`) reaches `(574, ~291..305)` which can clip the minimap/hint-strip corner (`x 548..630, y 298..352`) and the bottom-left tip can touch the weapons panel. Minor.
- **Fix:** clamp `py` to `<= 360 - 8 - 36 - 28` and swap the key label for touch mode; shrink the boss-arrow bounds to avoid HUD rects.

### P2 — Hidden global cheat, hard-coded developer path, atomic-save nit

- **Ctrl+Shift+G toggles invulnerability in every build including web** (`:2972`: `if (IsKeyPressed(KEY_G) && IsKeyDown(KEY_LEFT_CONTROL) && IsKeyDown(KEY_LEFT_SHIFT)) bot.god = !bot.god;`). No visible feedback unless the F3 debug overlay is on. Gate behind `#ifndef NDEBUG` / a debug env flag, or add a toast/log.
- **`PROJECT_FALLBACK_DIR` hard-codes `/home/rafay/Projects/ironwave/`** (`:547`, used at `:597`, only compiled out for `PLATFORM_WEB`). It ships in Linux/Windows release binaries (privacy/portability smell). Guard with `#if defined(IRONWAVE_DEV_BUILD)` or an env var; the executable-relative/system searches are sufficient for release installs.
- **Save write is non-atomic** (`fopen(..., "wb")` + `fwrite`, `:812-815`): a crash/power loss mid-write truncates the save to 0 bytes. Write to `ironwave.sav.tmp` then `rename()`. Low risk, easy.

### P2 — Minor code smells / dead code / edge cases (low priority)

- `SpawnWeaponCrate()` (`:1023-1032`) has no callers (dead code; `-Wno-unused-function` hides it).
- `BotThink()`'s `gameState == ST_UPGRADE` branch (`:2447-2450`) is unreachable because `BotThink` is only called from `UpdatePlayer` while `ST_PLAYING`.
- `DrawWrappedCenteredPx()` uses `linesBuf[4][96]` (`:3892`) but has no clamp if called with `maxLines > 4`; only called with 3 today — clamp for safety.
- `Explode()` (`:1431-1455`) ignores pillars/walls: player explosive splash hits enemies behind cover (and for future enemy explosions would hit the player through pillars). Radius is small; optional line-of-sight or at least skip targets separated by a pillar.
- `SpawnEnemyNow(EN_BOSS)` deactivates a previous boss without death handling (`:1278-1282`) — unreachable in normal flow; fine as defensive code.
- SaveData `totalRuns`/`totalKills` are maintained but never shown; README doesn't mention them in UI. Either surface on title/game over or drop.
- `DrawCrosshair()` still renders in touch mode (`:4157-4159` only skips for bot); on phones the crosshair sits at the last virtualMouse position (initially 320,180) even under auto-aim. Hide or draw a target ring around the auto-aim target instead.

---

## Balance & fun findings

All numbers are **derived from the source formulas** (`WEAPONS[]` `:342-349`, `UPGRADES[]` `:351-365`, enemy tables `:1171-1242`, scaling `:1161-1169`, `BuildWave` `:1324-1371`, drop logic `:1458-1479`, `:1140`) — not measured timings.

### Weapons: specials are barely upgrades over the infinite pistol

| Weapon | Base DPS (no upgrades) | Ammo / burn time | Notes |
|---|---|---|---|
| Rivet Pistol | **43.2** (9 × 4.8) | infinite | Always available, accurate |
| Scattergun | **55.8** point-blank (6×6 × 1.55) | 20 / 12.9 s | Falls off fast with range; 0.36 rad cone |
| Rattler SMG | **49.5** (4.5 × 11) | 120 / 10.9 s | Only +14.6% over pistol, with 0.14 spread |
| Rail Driver | **57.6** single-target (48 × 1.2) | 14 / 11.7 s | Pierce 3; best boss weapon |
| Boom Lobber | **55.2** (14+34 × 1.15) | 9 / 7.8 s | AoE; direct+splash assumed |
| *(maxed pistol, single target)* | ~**909** DPS | infinite | Sharp5+Oiled5+Twin2+Crit5+Volatile4 ≈ 2.0×1.75×3×1.5×1.336 |

- The player must walk to a crate and press E (27 px range), only to get a gun that does 15–33% more damage than the pistol for ~8–13 seconds, then auto-reverts with "OUT OF AMMO!". The SMG is particularly unrewarding (49.5 DPS ≈ pistol + spray).
- **Suggested tuning** (aim for 1.4–1.6× pistol DPS so crates feel like a power moment): SMG damage `4.5 → 5.6` (61.6 DPS) and/or fire rate `11 → 12.5`, ammo `120 → 150`; Scattergun pellet `6 → 7` (65.1 DPS point-blank); Rail `48 → 56` (67.2 DPS) or ammo `14 → 16`; Cannon splash `34 → 42` (64.4 DPS). Consider keeping full ammo on pickup (already does) and showing ammo as "9 shots" instead of raw rounds.
- Weapon swap on Q has no cycling indicator besides the left HUD highlight; fine, but the crate prompt "REPLACES X" is good.

### Wave pacing and enemy scaling (source-derived)

`EnemyHpScale = 1 + 0.10·(w−1) + 0.0085·(w−1)²`, `EnemyDmgScale = min(2.6, 1 + 0.045·(w−1))`, `spawnInterval = max(0.40, 1.06 − 0.035·n)`.

| Wave | Enemies | Elite % | Spawn int (s) | HP scale | Dmg × | Total enemy HP | Boss HP | Pistol-only TTK (s) | Spawn phase ~s |
|---|---|---|---|---|---|---|---|---|---|
| 1 | 6 | 0% | 1.03 | 1.00 | 1.00 | 132 | – | 3.1 | 5.3 |
| 2 | 10 | 0% | 0.99 | 1.11 | 1.04 | 211 | – | 4.9 | 7.7 |
| 3 | 14 | 0% | 0.96 | 1.23 | 1.09 | 350 | – | 8.1 | 10.0 |
| 4 | 17 | 11% | 0.92 | 1.38 | 1.14 | 548 | – | 12.7 | 11.4 |
| 5 | 12 | 12% | 0.89 | 1.54 | 1.18 | 1,555 | 1,167 | 36.0 | 12.0 |
| 6 | 24 | 14% | 0.85 | 1.71 | 1.23 | 1,248 | – | 28.9 | 12.1 |
| 7 | 27 | 16% | 0.82 | 1.91 | 1.27 | 1,555 | – | 36.0 | 12.9 |
| 8 | 30 | 17% | 0.78 | 2.12 | 1.31 | 1,926 | – | 44.6 | 13.7 |
| 9 | 33 | 18% | 0.74 | 2.34 | 1.36 | 2,349 | – | 54.4 | 14.3 |
| 10 | 17 | 20% | 0.71 | 2.59 | 1.41 | 3,468 | 2,066 | 80.3 | 13.4 |
| 12 | 43 | 23% | 0.64 | 3.13 | 1.50 | 4,631 | – | 107.2 | 15.8 |
| 15 | 22 | 27% | 0.54 | 4.07 | 1.63 | 6,929 | 3,399 | 160.4 | 13.1 |
| 20 | 27 | 30% | 0.40 | 5.97 | 1.85 | 12,287 | 5,216 | 284.4 | 12.2 |
| 25 | 32 | 30% | 0.40 | 8.30 | 2.08 | 19,878 | 7,566 | 460.1 | 14.2 |

Boss HP = `760 × hpScale × (1 + 0.05·(tier−1))`: wave 5 = 1,167; wave 10 = 2,066; wave 15 = 3,399; wave 20 = 5,216; wave 25 = 7,566; wave 30 = 10,496. Enemy HP scale reaches 11.05× at wave 30, 17.8× at wave 40, 26.3× at wave 50. Enemy damage caps at 2.6× around wave 36.

Observations / likely pain points:
- **Wave 1–3 ramp is good** (6/10/14 enemies, only grunts → runners → spitters). Wave 4 introduces splitters **and** elites (11%) in the same wave (17 enemies, 548 HP) — acceptable but the first real difficulty step.
- **Wave 5 boss is the big spike:** total HP jumps from 548 (wave 4) to 1,555 (boss 1,167 + 388 adds) with only 4 upgrades collected. Even with ~3–4 damage/rate upgrades a first-time player is looking at roughly a 20–30 s boss DPS check plus adds, with 100–125 HP and 26-damage boss contact (EnemyDmgScale 1.18 → `22 × 1.18 = 26`). Suggested tune: reduce base boss HP `760 → 660–680` for tier 1 (≈ 1,014–1,045 HP), or make tier-1 boss take +15% damage / remove the enrage adds (see P2 bug). Also consider lowering wave-4 elite chance slightly (`0.05 + 0.015n` → `0.03 + 0.012n`) so wave 4 is a cleaner splitter introduction.
- **Boss HP scaling outpaces early builds** at waves 10/15 (2,066 / 3,399 HP before maxed damage). If bot timing later shows >35–40 s boss fights, drop base HP to ~680 and/or tier scaling `+5% → +3%` per tier, or add a guaranteed extra upgrade choice before each boss wave.
- **HP scaling is quadratic while player damage hard-caps at wave ~51** (total upgrade levels 50 → all maxed earliest at wave 51). Past wave ~45–55, the game becomes an HP-sponge slog with no further power growth (wave 50 grunt = 579 HP vs maxed pistol ~909 DPS, and there are ~70+ enemies). That's fine for an "endless" finish line, but consider: cap quadratic term after wave 30, or convert overflow waves into an "overdrive" score mode, or add repeatable fallback upgrades (e.g., Field Repair / Scrap Cache replaced by small repeatable +5% damage/HP at max).
- **Upgrade pick order is mostly solved:** Sharp Rounds (+20%/lvl, +100% at L5), Oiled Trigger (+15%/lvl, +75%), Twin Barrel (+1 projectile/lvl, up to 3× pistol pellets), Volatile Core (up to 48% chance for +70% AoE on the same target and neighbors) and Vampiric Gear dominate. Weak/trap picks:
  - **Tungsten Tips** (`+20% bullet speed/lvl`, max 3, `:364`): bullet lifetime already gives pistol 320 px range; pure velocity is nearly invisible. Buff to `+20% bullet speed AND +10% range/lifetime per level` or replace with `+8% damage + 15% bullet speed`.
  - **Lucky Lens** (`+10% crit/lvl`, ×2 dmg): +50% average damage at L5 vs Sharp Rounds +100% — strictly worse at equal level (only value is stacking both). Bump to `+12%` per level or crit ×2.25.
  - **AP Core** (`+1 pierce/lvl`): niche, mostly useful with Rail (already 3 pierce) and only in lines. Add a small secondary effect (e.g., `+1 pierce and +5% damage per level`) or raise pierce to +1 and +10% projectile speed.
  - **Magnet Coil** (scrap pull/value): see next item — score-only, so effectively a non-combat card.
  - **Vampiric Gear** (6% heal 3 per **hit**): with multishot/scatter/explosions every pellet rolls separately; at L3 with SMG (~11 hits/s) or 8-pellet scatter it's ~5–7 HP/s, stronger than Nanite Repair. Consider 5%/lvl or once-per-shot.

### Scrap has no economic function

- Every scrap pickup only does `score += gain; scrapAll += d->value` (`src/main.c:1115-1120`), and wave clear vacuums the rest into score (`:2214-2225`). There is no shop, reroll, or spend anywhere. Yet the How-To says "SURVIVE EACH WAVE. GRAB THE SCRAP.", the upgrade screen shows a "SCRAP CACHE (+500 SCORE)" card and "Scrap Recovered" on game over, and Magnet Coil is an upgrade slot dedicated to it. New players will assume scrap is currency.
- **Options (pick one):**
  1. Make scrap a real currency at the upgrade screen: e.g., `[R] reroll cards — 100 scrap` (or "Field Repair costs 80 scrap" as a 4th option). Keeps the vacuum-at-clear and gives Magnet Coil real value.
  2. Keep score-only but rename to "SCORE BOLTS"/"SALVAGE" and retheme Magnet Coil to also pull health drops and give `+10% fire rate?` no — simplest: Magnet Coil adds `+5% score` and `+50% pickup radius` but also heals 5 on pickup; Scrap Cache gives `+500 score AND +20 HP`.

### Health drops / sustain

- Drop chance: 5.5% per kill, +15% elite, +34% brute (`:1472-1478`); heal = 20 HP (`:1140`); max 5 active health drops (`:1004-1012`, excess becomes 3 scrap); 30 s lifetime, blinks last 6 s; auto-homes within 68 px only when player is hurt (`:1133-1137`). Boss always drops 2 health (40 HP) at death (`:1461-1467`).
- Expected drops per wave (derived): wave 1 0.33 (6.6 HP), wave 4 ≈ 1.2 (25 HP), wave 6 ≈ 1.6 + elites (~32 HP), boss wave 5 = 2 guaranteed (40 HP). Enemy contact damage at wave 5+ ranges 8–26 (grunt 12, runner 8.3, spitter 9.4, brute 21, boss 26), so 100 HP is 4–8 hits.
- **Suggestion:** raise base drop chance `0.055 → 0.07` (≈ 10 HP/wave more) or heal `20 → 25`; add a pity mechanic (guarantee 1 health drop per wave if player ends below 50% and no drop occurred). Boss-wave sustain is fine.
- Health drops that the player walks past at full HP sit for 30 s and expire; could "bank" them (pick up to overheal? no) or at least show remaining life more clearly (blink only in last 6 s is fine).

### Crate flow

- 2 crates per normal wave, 3 on boss waves, 3 on the wave after a boss (`bossBonusCrate`, `:1466`, `:2314`); all old weapon crates are wiped at each wave start (`:1034-1037`). Crates spawn 105–360 px from the player, 95 px apart, clear of pillars/walls (`:1044-1061`). Good.
- Ammo burn 8–13 s means you often carry a gun into the next wave and refill; special auto-discard at 0 is clearly announced with "OUT OF AMMO!". Consider letting the player drop a special with Q-hold or a dedicated key? Not necessary; note that at wave start the crates are respawned so there's always an opportunity to swap.

---

## UI / UX / accessibility findings (screenshots + text-metric audit)

Existing screenshot evidence inspected: `tests/out/01_title.png` (1280×720 title, rendered title/HowTo selected), `/tmp/ironwave_play_title.png` (not re-inspected beyond title), and `tests/out/03_howto.png` (still title, see P2 test bug). No gameplay/upgrade/pause/game-over screenshots exist from a passing run; those states were audited from the drawing code and the font metrics below.

### Layout audit at 640×360 (exact `TextWidthPx` = `n*6−1`, scale multiplies)

- **All single-line strings fit** with these margins:
  - Title footer line 1: `"WASD MOVE // MOUSE AIM + FIRE // …"` width 449 inside 592-px panel (71 px total margins) — OK.
  - Title footer line 2: left string ends x=345, build tag starts x=352 → **7 px gap, reads as one phrase** (see P2 bug). Recommend reflow.
  - First-run hint strip (`:4138-4142`): text width **305** inside 320-px panel (`x 224..544`) → 7.5 px margins each side; tight but no clipping. The panel touches the weapons HUD at x=224 and leaves 4 px before minimap at 548 — fine.
  - How-To left column: widest row `MUTE / FULLSCREEN` ends x=157, right-aligned key `M / F11 / SHIFT+ENTER` starts x=173 → **16 px gap**, tightest pair; OK. All 6 enemy descriptions wrap to ≤2 lines within 214 px (boss line wraps to 209 px, right edge 577 inside panel inner edge 604 — OK, but zero headroom: do not lengthen that string).
  - Upgrade cards (176×208 at x=46/232/418, y=86): names at scale 2 max 154 px (`OILED TRIGGER`, `VAMPIRIC GEAR`, `VOLATILE CORE`, `NANITE REPAIR`, `TUNGSTEN TIPS`) inside 160 px available; descriptions wrap to 1–2 lines, max 143 px inside 148 px available; 3-line maximum never reached. No truncation.
  - Pause build list: 2 columns × 7 rows fits panel (rows y 218..291 vs panel bottom 316); footer hint at y=328 sits below the panel on the dim overlay (fine, but visually detached from panel).
  - Game-over panel: all text fits (stats labels at x=148, values right-aligned x=492, inner edges 142..498); Retry/Main Menu buttons fine.
  - HUD: health `225/225` fits; score `%07d` overflows visually only past 9,999,999 points (rare); `HOSTILES %02d` up to 99 fine, 3 digits at the 256-queue cap would still fit (width 89 < 116 panel).
  - Wave banner `"WARNING"` scale 4 (width 7*6−1=41×4=164) and boss names at scale 2 fit; `"BOSS WAVE 20"` fine.
- **Screenshot 01_title.png:** clean composition; logo crisp, subtitle/buttons/records/audio status all centered and readable. Issues seen: footer strings merged (above); `AUDIO: OFF [M]` shown in red because the run used `IRONWAVE_MUTE=1` (test-only; fine, but ensure test screenshots for marketing are unmuted or note it).

### Readability / contrast / onboarding

- **`C_DIM` RGB(105,100,128) on `C_PANEL`/dark background** (`:78`) has a contrast ratio ≈ **3.3:1** (computed relative luminance), used at 5×7 px for title footer build tag, pause footer hint, upgrade "PRESS [1]" unhovered hint, menu secondary hints, and empty weapon row. Below WCAG AA 4.5:1 for tiny pixel text. Suggest lightening `C_DIM` to ~RGB(132,126,158) (≈4.7:1) or raising hint strings to `C_MUTED` (≈6.7:1, currently used for card descriptions — good).
- **Touch players see desktop-only instructions:** title footer, how-to overlay controls list (`:4757-4758`), first-run hint strip (`:4141` "WASD MOVE LMB FIRE SPACE DASH E TAKE GUN Q SWAP"), and crate prompt (`:3828` "[E] TAKE …") never adapt for touch mode, even though `WebTouchMode()` exists. On a phone the How-To manual is essentially wrong. Add `if (touchMode)` strings: "LEFT STICK MOVE / AUTO-AIM FIRE / DASH / GUN / SWAP", "TAP A CARD TO TAKE", "TAP GUN NEAR CRATE". (Also the upgrade overlay hint `PRESS [1]` → `TAP TO TAKE`.)
- **Upgrade screen readability:** number badges, level pips, icons, name, divider, desc, level line, big pips, and hint are well structured; the tutorial line "UPGRADES STACK FOR THE REST OF THE RUN // CHOOSE WISELY" plus "HP IS RESTORED BY FIELD REPAIR AND NANITE REPAIR" is good onboarding. One confusion: "FIELD REPAIR" and "NANITE REPAIR" both exist — the footer line could read "HP IS RESTORED BY FIELD REPAIR (CARD) AND NANITE REPAIR (UPGRADE)".
- **No damage-source feedback clarity:** screen edge flash + hit flash on player is good; low-HP vignette below 30% pulses; health bar changes color; good.
- **Off-screen threat readability:** boss arrow good; spitter orbs and brute charge lines have distinct colors and outlines; elite enemies have yellow ring + larger size + brighter tint (not color-only, good for colorblind players). However all elite auras/tints are yellow and all "danger" telegraphs are red/orange/pink; recommend adding shape cues if colorblind options are added (already in AGENTS backlog).
- **Screen shake:** `cameraShake` up to 16–18 with camera offset up to ~1.25× shake (~20 px virtual) on boss death/explosions; no option to reduce. Accessibility backlog item; low-effort env flag or pause toggle.
- **Upgrade selection via mouse:** `upgradeHover` uses `PointInRect` with unshifted `uiCardRect` while the hovered card is drawn 4 px higher (`DrawUpgradeCard` `:4367`) — clicking the top 4 px of the visual card when hovered misses; negligible.
- **No localized text / all uppercase 5×7 font** — fine for the aesthetic; note `FONT5X7` supports ASCII 32–95 only (non-ASCII renders as space; all current strings are ASCII in code — only comments contain em-dashes; verified).

---

## Web / mobile risks (from code review of `src/main.c` + current `web/shell.html`)

> Shell snapshot reviewed is the 24,538-byte touch version (mtime 23:18:41). The lead was actively editing `web/shell.html`; re-check against final.

1. **[P0] Missing `WebLoadSave`/`WebStoreSave`** — see P0 bug above. Also: web save is only persisted on death / (not on page unload), which is acceptable for high-score-only data, but `SaveRunBest` on quit/abandon (see Q bug) should also persist.
2. **[P1] Touch overlay hit-testing vs UI** — see P1 bug (stick-zone covers 79% of card 1 and centre of Retry; touch buttons cover minimap). Shell should hide `#touch` outside `ST_PLAYING`; C should expose game state (e.g. `window.__iwTouch.state` or a CSS class toggled via `EM_ASM` in `GameFrame`).
3. **[P1] Stale touch pulses** — see P1 bug (pause/dash/pickup/swap set on overlays survive into play; immediate auto-pause on retry).
4. **[P1] Upgrade cards rely on synthetic DOM `mousemove`/`mousedown`; no direct touch tap path in C** — see P1 bug. Add `tapX/tapY/tap` to `__iwTouch` and hit-test cards in C; keep synth clicks for menus.
5. **[P2] Hybrid touchscreen laptops get forced into touch mode permanently.** Shell sets `touchCapable = ('ontouchstart' in window) || navigator.maxTouchPoints > 0 || matchMedia('(pointer: coarse)')` and adds `touch-mode` at load unless `?touch=1` is needed; there is no `?touch=0` opt-out. A Windows touchscreen laptop has `maxTouchPoints > 0` → header/footer hidden, stick overlay shown, and once the joystick is touched `webTouchActive` is sticky in C (`:526-531`), so auto-aim/fire at the nearest enemy overrides mouse aiming forever (`:2507-2523`) even when the user goes back to mouse. Fix: only enter touch-mode after first real touch (or `?touch=1`), support `?touch=0`, and let C leave touch mode when a genuine mouse move/click occurs (e.g., if `GetMouseDelta()` magnitude > threshold and no touch for 2 s, clear `webTouchActive` — careful not to trigger on synthetic moves from taps).
6. **[P2] Tap on canvas during play fires a shot toward the tap point for ~90 ms.** `synthClick` holds `mousedown` for 90 ms (`shell:477`); in `UpdatePlayer`, `firing = IsMouseButtonDown(MOUSE_BUTTON_LEFT)` (`main.c:2492`) and when no enemy is in auto-aim range the aim falls through to `aimTarget = cameraTopLeft + virtualMouse` (`:2525`), so a tap in the arena (e.g., trying to focus the canvas) shoots at the tap location. Gate `firing` from mouse when `touchMode && !autoAim`, or ignore LMB during touch mode unless it came from a real mouse.
7. **[P2] Mouse/tap coordinate mapping under CSS scaling is unverified.** Canvas attributes stay 1280×720 while CSS forces `width:100%!important; height:100%!important` (`shell:77-78` currently) and fullscreen size changes; raylib/emscripten GLFW generally rescales cursor coordinates to framebuffer size, and `synthClick` uses viewport `clientX/clientY`, so if GLFW's scaling differs from `main.c`'s `virtualMouse = (windowMouseRaw − gameViewport)/gameViewScale`, aiming/tapping will be offset on non-1280×720 CSS sizes. Needs a desktop browser test at several viewport sizes and a real phone.
8. **Audio unlock (Chrome/Safari/iOS).** Shell wraps `AudioContext`/`webkitAudioContext` in a Proxy to track miniaudio contexts, resumes all suspended contexts on `pointerdown`/`keydown`/`touchstart` and on the header `RESUME AUDIO` button; load overlay says "CLICK / TAP THE GAME ONCE TO ENABLE SOUND". Risks:
   - In `body.touch-mode` the `header` is `display:none`, so the `RESUME AUDIO` button (and status label) is **unreachable on phones/tablets**; if `resumeAudio` didn't fire or the context is suspended again after backgrounding, the user has no UI hint/button. Add a tap-to-resume overlay/toast in touch mode, and a `visibilitychange` → `resumeAudio()` handler.
   - iOS Safari requires `resume()` inside a user gesture and historically had issues creating multiple AudioContexts; test on real iOS. `new target(...args)` inside the Proxy construct trap is fine in modern browsers but test older Safari; also `window.webkitAudioContext` wrapping with a Proxy may trip older WebKit. Fallback: call `Module.resumeAudio`-style hook or resume via `emscripten`/direct context list.
   - The header audio button and load-hint are the only place showing audio state; title screen's in-game `AUDIO:` line is accurate on desktop (`:4701-4717`).
9. **iOS/Safari layout/fullscreen:**
   - `body.touch-mode #app { height: 100vh }` and `overflow: hidden`: with Safari's dynamic URL bar, `100vh` can exceed the visible area and clip touch buttons/stage; use `100dvh`/`100svh` with `100vh` fallback.
   - iPhone Safari does not support Fullscreen API for arbitrary elements; `#stage.requestFullscreen` won't exist, and the header fullscreen button is hidden in touch mode anyway. In-game `F11`/Shift+Enter calls `ToggleAppFullscreen` → `ToggleFullscreen()` (raylib web) and may fight the browser's own F11 handling or the shell's `#stage` fullscreen path. Pick one fullscreen mechanism on web and guard the manual `SetWindowSize`/`SetWindowPosition`/`GetMonitorWidth` fallback (`main.c:2667-2705`) out of `PLATFORM_WEB`.
   - Fullscreen CSS uses `100vw/100vh` and computes 16:9 letterbox (`shell:81-88`), consistent with C letterboxing — but if browser fullscreen exits, `focusGame()` runs `resumeAudio`; fine.
10. **Portrait / small screens:** shell shows a "ROTATE YOUR PHONE SIDEWAYS" hint and centers a 16:9 stage; at 390×844 portrait the stage is ~374×210 CSS px (0.58× of 640×360), so 7-px font glyphs are ~4 CSS px tall and touch targets (cards 176×208 virtual → 103×122 CSS px) shrink; the rotate hint is the right call. Consider blocking start until landscape on phones or scaling the stage larger (crop/zoom) rather than letterboxing tiny.
11. **Web build environment flags / F12 / quit:** `IRONWAVE_*` env vars are inert unless set; `F12` screenshot (`TakeScreenshot` to MEMFS) doesn't offer a browser download; `RequestQuit()` reloads the page via `EM_ASM` (`:2753`) — fine; the title's QUIT button is reachable via canvas tap (unless blocked by stick-zone in the bottom-left, which it isn't: Quit button at x 270..370, y 218..237 → virtual y 218 is below stick-zone top y=130, x 270 is just outside stick-zone right edge 269 — lucky by 1 px! Verify after any layout change).
12. **Two-state canvas tap synth:** `synthClick` only fires `mousemove`, `mousedown`, `mouseup`; if raylib relies on `pointerdown` or `touchstart` listeners directly for mouse state, these synthetic mouse events might not be picked up. Needs a quick browser test by tapping "HOW TO PLAY" and an upgrade card with `?touch=1`.

---

## Low-risk polish ideas (separate from must-fixes)

| Idea | Effort | Notes |
|---|---|---|
| Fix title footer spacing / shorten first line | 5 min | P2 bug; no gameplay impact |
| Fix `UpdateUpgrade` bot-hold fallthrough + `qa_bot.sh`/`qa_ui.sh` save-path backup + `xdotool key` without `--window` | 20 min | Unblocks QA screenshots and protects player save |
| Clear touch pulses on state transitions (`StartRun`, `EnterUpgradeState`, `GoToMenu`, `Die`) | 15 min | Fixes auto-pause-on-retry; also consume in non-playing states defensively |
| Hide `#touch`/`#rotate-hint` when not `ST_PLAYING` (write state to JS from `GameFrame`) | 30 min | Fixes card 1/Retry blocking, cleans up menus |
| Add `tapX/tapY/tap` to `__iwTouch` and hit-test `uiCardRect` in `UpdateUpgrade` | 45 min | Removes mobile softlock risk; keep synth clicks as fallback |
| Touch-aware text: hint strip, crate prompt, upgrade card hint, How-To controls | 30 min | `WebTouchMode()` already exists; branch strings |
| Lighten `C_DIM` (or use `C_MUTED` for 5×7 hints) | 5 min | Contrast 3.3:1 → ~4.7:1 |
| Remove/guard `PROJECT_FALLBACK_DIR`, guard Ctrl+Shift+G god toggle, atomic save (tmp+rename) | 15 min | Release hygiene |
| Fix Quick Dash wording (or linear formula), Nanite Repair wording, fallback duplicate card | 15 min | Text/math consistency |
| Fix spitter `bossTier` leak; fix wave-clear log fields + add wave elapsed time to logs | 10 min | Makes future balance tests meaningful |
| Crate prompt y-clamp + off-screen boss arrow bounds vs HUD | 15 min | Prevent prompt hidden under HUD |
| Add "reduced screen shake" toggle (pause option or env) and larger crosshair option | 30–45 min | Accessibility; AGENTS backlog |
| Show auto-aim target ring in touch mode; hide desktop crosshair | 20 min | Mobile clarity |
| Buff weak weapons/upgrades per balance section (SMG, Scatter, Tungsten, Lucky Lens, AP Core, Magnet Coil) | 30 min + bot soak | Tune then re-run bot soak; must retune README tables |
| Health drop chance 5.5% → 7% (or heal 20 → 25) | 5 min + test | Early sustain feels stingy analytically |
| Add wave timer / enemies-remaining in F3 debug overlay | 10 min | Helps future balance measurements |
| Add second onboarding line about crates & scrap ("CRATES REFILL EACH WAVE // HEALTH = GREEN CANISTER") | 5 min | Reduces confusion that scrap is currency |
| Update README save location (XDG path vs project dir) and README bot flags (`IRONWAVE_BOT_PICK=0`, `IRONWAVE_DEBUG=1`) | 10 min | Docs currently omit `BOT_PICK`/`DEBUG` and misstate save path |

---

## New tests added

**None added in this session.** Because the lead prohibited launching any visible game window (no Xvfb available), any new `tests/qa_*.sh` that launches the game would either be unrunnable here or would violate that directive; adding untested driver scripts would risk leaving broken tooling.

Instead, recommended updates to existing tests (not edited, owned by others):
1. **Save path in `tests/qa_bot.sh` and `tests/qa_ui.sh`:** resolve the real save via `${XDG_DATA_HOME:-$HOME/.local/share}/ironwave/ironwave.sav` (plus fallback `$ROOT/ironwave.sav` only if present), back it up before launching and restore in the EXIT trap. Currently both scripts only handle `$ROOT/ironwave.sav`, which the game does not use when `HOME` is set.
2. **`tests/qa_ui.sh` key delivery / assertions:** send keys with `xdotool key "$1"` after `xdotool windowfocus --sync "$WID"` (avoid `--window`, which the existing artifacts suggest may be the reason `Return` did nothing), and compare screenshot MD5s so a no-op state change fails loudly (the current script silently captured three identical title screens before aborting on Quit).
3. **New regression scripts worth adding once windows are allowed** (I could not run them):
   - `tests/qa_bot_pick.sh`: start `IRONWAVE_BOT=1 IRONWAVE_GOD=1 IRONWAVE_BOT_PICK=0`, wait for upgrade log, send key `1`, assert a new wave-start log line appears (covers P1 #2).
   - `tests/qa_boss_wave.sh <N>`: `IRONWAVE_WAVE=N IRONWAVE_BOT=1 IRONWAVE_GOD=1 IRONWAVE_MUTE=1 timeout 90s`, parse wave start/clear timestamps from logs to capture actual TTK per boss wave (needs log timestamp improvement above).
   - `tests/qa_save_location.sh`: verify a death writes `~/.local/share/ironwave/ironwave.sav` and not repo root, and that restoring the backup works.
   - Browser/touch test (Playwright + local HTTP server): `?touch=1` deterministic touch simulation — tap Start, tap upgrade card 1, tap pause/resume, tap Retry; assert state changes and save bytes. This is the only way to verify the synthetic-click path, CSS coordinate scaling, and overlay interception.

---

## Quick reference: exact source anchors for the lead

| Issue | `src/main.c` |
|---|---|
| Missing `WebLoadSave`/`WebStoreSave` | 786-793, 807-817 |
| `BOT_PICK=0` early return | 2824-2837 |
| Stale touch pulses | 2842, 2966, 2495-2498, 2538 |
| No native touch upgrade path / hint text | 2817-2837, 4441 |
| Pause `Q` quits / no save on abandon | 2858-2863, 2628-2637 |
| Title footer merge | 4723-4724 |
| Crate prompt / boss arrow HUD overlap | 3821-3840, 4828-4867, 4889-4891 |
| Log mislabel | 2250 |
| Spitter `bossTier` leak | 1826 |
| Tier-1 boss enrage adds vs docs | 1902-1917, README:102, 4790 |
| Summon telegraph mismatch | 3507-3516 vs 1393-1409 |
| Quick Dash compounding | 829, 359 |
| Fallback duplicate card | 2241-2245 |
| Hidden god toggle / dev path / non-atomic save | 2972, 547/597, 807-817 |
| Scrap score-only | 1115-1120, 2214-2225 |
| Health drop chance/heal | 1472-1478, 1140 |
| Weapons/upgrades tables | 342-365 |

| Web/touch issue | `web/shell.html` (24,538-byte snapshot) |
|---|---|
| `#touch` always shown in touch-mode / stick-zone hit area | CSS ~137-166, 223-233 |
| Stick/button handlers stopPropagation & set pulses | JS ~402-461 |
| Synthetic canvas click | JS ~463-500 |
| touchCapable / no `?touch=0` | JS ~376-378 |
| Audio unlock / hidden header in touch mode | CSS ~131, JS ~250-300 (audio block shifted by touch additions) |
