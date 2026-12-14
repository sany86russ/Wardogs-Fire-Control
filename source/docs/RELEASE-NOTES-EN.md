# WARDOGS Fire Control — release notes

## 3.0.0 — Automatic map downloads, OCR and the mini card · December 14, 2026

**All four maps now download automatically. The main window, mini card and clipboard stay in sync.** Version 3.0.0 also changes how OCR processes two frames and restores missing runtime components through the Windows launcher.

### 🗺️ Automatic elevation maps

The app checks **Bakurani, Ozeti, Zestafona and Sabatulo** at startup. When data is needed, a progress window shows the map name, download size and overall progress. The initial set of compact grids is about **6.4 MB**. Later launches fetch only missing, damaged or updated files.

| Map | What changed |
|---|---|
| **Sabatulo** | Added its own elevation grid, main window selection and planning support. |
| **Bakurani** | Replaced the outdated dataset. Across 87,616 sample points the old grid differed from the reference by a median of 9.58 m. |
| **Ozeti** | Fixed rounding at the right and bottom edges, restoring 3,231 valid elevation samples. |
| **Zestafona** | Verified grid alignment and retained support for the previously installed pack. |

- The project maintains a catalog of verified versions on GitHub. Compact grids come from Wardogs Zone. The app checks file size, SHA-256, dimensions and samples before replacing a file.
- An interrupted download leaves the working copy intact. Choose **Retry** or resume on the next launch. Installed maps work offline.
- You still confirm the current match map. You can also import compatible WDT files, including one map at a time.

### 📐 Calculations and table lookups

- Preserved fractional distances until the final rounding step. Fixed cases where moving both map points by the same amount could change the last displayed digit.
- Checked all 210 active game table rows against the source data. The lookup and rounding logic changed. The table entries are unchanged.
- The main window, mini card and clipboard now use the same selected row. Switching rows keeps any pending coordinate review open.
- Confirming a map immediately shows the next step. The app reports missing elevation coverage when a verified sample is unavailable.

### 🔎 OCR and coordinate input

- Both map label frames are captured before recognition starts. Systems with four or more logical processors process the two crops in parallel.
- Coordinates must agree across both frames. Clipped labels, conflicting readings or multiple possible pairs open a review and hide the previous result.
- Manual input accepts Cyrillic axis labels and decimal commas. The bundled PP-OCRv6 Small model runs locally on the CPU.
- The reload helper adds a check for a single tinted arrow on a busy background. It still requires a recognizable outline before accepting a direction.

### 🪟 A more compact mini card

- Sight controls have moved off the mini card. Open **Settings → Sight** to adjust the separate overlay. The card has its own opacity setting.
- A check mark and color highlight the selected row. The switch displays the assigned shortcut. The footer adapts to the available width.
- The compact layout keeps the main values and helper states visible.

### 📦 Installation and recovery

Extract the entire Windows x64 archive into a writable folder and use **Start.cmd**. The OCR model and runtime libraries are included. If a supported library or the model is missing, the launcher downloads the official ZIP for the **installed version**, verifies the archive and restores only missing files.

Recovery requires the original EXE, launch scripts, `Update.ps1` and `package-manifest.json`. If these are missing or damaged, extract the full archive again. Opening the EXE directly skips component recovery. Application upgrades still require selecting **Update**.

> **Accuracy limits.** Compact grids sample the ground at roughly 8 m intervals. Roofs, bridges and small elevation changes can differ from the model. The table and terrain checks cannot guarantee results in every match.

[Release with screenshots · RU / EN](../../docs/releases/v3.0.0.md)

## 2.17.0 — reload contours and initial low-trajectory baseline · November 9, 2026

[Полный релиз RU/EN / Full release EN/RU](../../docs/releases/v2.17.0.md).

**2.17.0 updates SPH-2 active-reload recognition and initial low-trajectory aiming.** Arrow fills and recovered contours supply directions, while the detected region is reused between reloads. Initial low-trajectory commands now use the retained table without the approximate height correction. The previous model remains separately selectable.

### Initial SPH-2 low-trajectory aiming

- **Table baseline by default:** horizontal range maps to the existing low-trajectory table. No replacement table, fixed 50 MIL addition or unverified game coefficients are introduced.
- **Settings → General → SPH-2 first shot:** the initially unchecked “Approximate height correction for SPH-2 low trajectory” restores the previous model. Its full explanation is available in a tooltip. Saving another mode resets current ranging corrections.
- **Actual heights are retained:** target and impact heights remain in calculation context, history and correction-transfer limits. Disabling the low-command height term does not replace terrain observations with zero.
- **One baseline for aiming and impacts:** the initial command, displayed-command snapshot and Alt+I use the same selected policy. Repeated impact recording does not add an already included correction twice. A mode change clears incompatible corrections and cached analysis.
- **High trajectory and L81 are preserved.** The approximate terrain arc still uses actual heights and is explicitly separate from the table-based low-trajectory command. It does not reconstruct a projectile's actual flight or certify a hit.
- Logs and offline impact analysis distinguish `sph2_empirical_low_v1` from the previous `sph2_retained_v1`. Older records without the field retain their legacy interpretation; unlike baselines are not pooled into one analysis group.

The owner reported a successful check of the preceding preview. This is not an independent series across all maps, height differences and gun orientations. Both the approximate height model and the table baseline can be wrong; guaranteed first-shot accuracy and a hit percentage are not claimed.

### Reload recognition and processing

- **Contour and joined-shape recovery** complements arrow-fill reading. It handles dim grey fills, small HUD variants and fragments touching surrounding pixels. Detection does not require a black shell circle, upper ring or rectangular outline.
- **The detected region is retained between R presses:** after the first successful detection, following snapshots and reloads use a small region. A changed window, geometry or region setting requires another search; a recognition error clears the retained position.
- Color-mask construction and component extraction are accelerated. This reduces per-frame work without replacing recognition with fixed coordinates or weakening shape checks.
- The simple **four snapshots → four batches of four keys** cycle is retained. Waiting for R and sending individual keys take no snapshots; animation tracking and waits for green acknowledgements are not added.
- **F8 → Waiting for R**, the 500 ms delay after R release, **50 / 90 / 750 ms** timing, Humanizer, manual regions and custom shortcuts behave as before. Saved intervals are not overwritten.
- An unreadable row ends the current cycle instead of guessing a direction. Lost game focus or changed geometry interrupts input and releases the owned key.

### Interface and documentation

- Main and mini-card captions identify the selected low-trajectory baseline; tooltips retain model details.
- First-shot settings and help switch between RU/EN without restarting. Compact captions do not displace terrain assistance; detailed explanations remain available in tooltips.
- Updated README, quick start, calculations, ranging and impact analysis, architecture, helpers and language guidance. New native screenshots cover the changed main window and settings; unchanged views retain their explicitly labelled earlier version.

### Update downloads and diagnostics

- Transient DNS, connection, proxy and timeout errors, plus HTTP **408 / 429 / 500 / 502 / 503 / 504**, get up to **three attempts**, separated by 500 and 1000 ms. A numeric `Retry-After` up to 30 seconds is respected; a longer value produces an error without an early retry.
- HTTP 403 from an expired signed CDN link restarts from the original GitHub URL to obtain a fresh redirect. Every attempt resets the partial file and SHA-256 state; fragments from different downloads are not combined.
- Metadata allows up to 30 seconds without incoming data and two minutes overall; ZIP downloads allow 90 seconds without data and one hour overall. Slow connections are no longer cut off by the previous short limits, while operations remain bounded.
- Errors show the **specific stage**, with **Retry** and **Open release** actions. Technical details include HTTP/network code, server host and attempt, without the secret query of a signed URL; session diagnostics are flushed before task cleanup.
- TLS, authorization, incorrect SHA-256, oversized responses and redirects to foreign hosts are not bypassed by retrying. Requests use the network rather than a cached response.
- Before preparation and installation, the installed `Update.ps1` is checked for size and SHA-256 against its own manifest. A downloaded script does not replace the trusted installed helper. Preparation is bounded to ten minutes and readiness to three; an early helper exit immediately reports its exit code.

### Installation: fewer rewrites and durable receipts

- Transient file sharing/lock errors get a bounded retry: up to **12 attempts, 250 ms apart**. Access-denied errors, mismatched hashes and invalid data are not hidden by retrying.
- Preparation, readiness, transaction journal and installation-result receipts are written atomically through a temporary file and replacement. An unfinished write is not exposed as a completed JSON receipt.
- A file that already matches the candidate manifest's size and SHA-256 is not rewritten or redundantly backed up. Final verification of the entire installed payload remains in place.
- Strict version, SHA-256, path, personal-settings and `.wdt` guards remain in force, as does rollback of changed and removed files after transaction failure.
- After successful installation, verification and launch, only the current update's prepared `staged/` and `download.zip` are removed. Changed-file backups, the trusted helper and receipts remain for recovery; preparation data is retained if the external installer fails or is cancelled. Cancelled downloads are removed. An auxiliary cleanup failure records a warning without rolling back an already running new version.
- **An already installed 2.16.0 uses its old download and installation code to reach 2.17.0.** These improvements apply to subsequent updates from 2.17.0 and cannot retroactively change the old application. If the old Update action fails, download the complete 2.17.0 Windows ZIP to a writable folder and follow the manual-update instructions while preserving personal data.

### Updating and data

From a supported installed version, use **Check for updates → Update**. The updater downloads the full ZIP, verifies SHA-256 and the manifest, and preserves the Windows profile and personal maps. If automatic preparation does not complete, do not replace only the EXE: download this release's full Windows ZIP and follow the [update instructions](https://github.com/sany86russ/Wardogs-Fire-Control/blob/v2.17.0/docs/UPDATES-EN.md).

Settings, saved points, the impact archive and personal terrain packs are outside the replaced payload. The updater's rollback backup is not a cleanup of personal maps or logs. Free space, write access and the ability to finish the old process remain necessary.

### Validation and limitations

At the owner's request, the local suite was not repeated before release. The GitHub Windows workflow builds the application, runs all CTest suites, checks RU/EN at native display scales, packages the application and tests updating with an actual restart. The specific run's result is available under **Actions**.

Arrows must remain visible and distinguishable; an occluded or ambiguous frame may be rejected. Ordinary `SendInput` does not bypass Windows restrictions, game rules or anti-cheat. Publisher approval is absent; Humanizer does not establish permission to automate. [Rules and limitations](https://github.com/sany86russ/Wardogs-Fire-Control/blob/v2.17.0/source/docs/ANTICHEAT-EN.md).

### Changed views

![Main window 2.17.0](https://github.com/sany86russ/Wardogs-Fire-Control/raw/v2.17.0/docs/screenshots/en-main-2.17.0.png)
![SPH-2 first-shot settings 2.17.0](https://github.com/sany86russ/Wardogs-Fire-Control/raw/v2.17.0/docs/screenshots/en-settings-2.17.0.png)
![SPH-2 mini card 2.17.0](https://github.com/sany86russ/Wardogs-Fire-Control/raw/v2.17.0/docs/screenshots/en-vehicle-pinned-helpers-2.17.0.png)
![Update failure and recovery in 2.17.0](https://github.com/sany86russ/Wardogs-Fire-Control/raw/v2.17.0/docs/screenshots/en-update-error-2.17.0.png)

---

## 2.16.0 — SPH-2 active reload, Humanizer and new shortcuts · November 9, 2026

[Full release EN/RU and files](../../docs/releases/v2.16.0.md).

**2.16.0 adds an SPH-2 active-reload assistant to Helpers.** Arm it once with the assigned shortcut: each R starts recognition and input for four sequences, then the assistant waits for the next reload. Timing, random delays and the START / STOP shortcut are configurable.

### Main changes

- **Three helpers in one window:** Build helper, Team Piker and **SPH-2 · reload**. The new helper defaults to **F8**; its hotkey is disabled in a fresh profile until explicitly enabled.
- **Persistent Waiting for R:** F8 arms the mode; pressing F8 again stops it. After firing, press and release plain **R** in the game. The cycle starts **500 ms** later and returns to waiting after four sequences. F8 no longer needs enabling before every reload.
- **Arrow-shape detection:** directions are recognized from four arrow shapes in a row. A black background, shell circle, upper ring or rectangular outline is not required. Automatic search needs no predefined HUD coordinates or display resolution; the next three snapshots use a small region around the initial detection.
- **A simple 4 × 4 cycle:** one fresh snapshot → four recognized arrows → four key presses. This repeats for **four sequences and 16 DOWN/UP pairs**. There are no captures between individual keys, animation tracking or waits for green acknowledgements.
- **Manual region selection remains available:** select all four arrows with a small margin. The region is stored relative to the game client and scales on a later cycle at another resolution. Window geometry must remain unchanged during the current input cycle.
- Mini cards show the third helper, its actual shortcut and a separate **Waiting for R** state. Progress counts sent inputs; it does not claim that the game accepted each key.

### Reload timing and Humanizer

| Setting | Default in 2.16.0 |
|---|---|
| Key hold | **50 ms** |
| Gap between keys in a sequence | **90 ms** |
| Gap between sequences | **750 ms** |
| Humanizer for holds and key gaps | **Off**, random addition **0–30 ms** |
| Humanizer for sequence transitions | **Off**, random addition **0–200 ms** |

All three base intervals are separately editable. Humanizer switches are independent, with an editable minimum and maximum addition for each. A new delay is sampled for every hold, key gap or transition; additions are nonnegative. With both initial ranges enabled, holds are **50–80 ms**, key gaps **90–120 ms** and sequence gaps **750–950 ms**. The overall cycle budget accounts for the chosen maximum delays plus a margin.

**50 / 90 / 750 ms is the new 2.16.0 preset selected by the project owner.** The preceding local candidate used 50 / 100 / 1200 ms. Valid saved user timings are retained; the new preset applies to missing settings and new profiles. The helper's armed/running state is never automatically restored after restarting the application.

### Observation archive and provisional MIL refinement

This release also includes changes prepared under **2.15.0**, which was not published as a separate stable release after 2.14.0:

- Each normal accepted **Alt+I** or manual impact automatically saves gun/target/impact coordinates, arc, heights and the displayed command. No new shortcut, separate measurement mode or mandatory test shot is required.
- The local `accuracy-observations.json` archive is bounded to **4096 observations and 8 MiB**. Duplicate identities cannot add another impact; recording errors appear in status and logs. Corrupt history is never replaced with an empty file. The archive contains no screenshots, chat or account data and is not uploaded.
- Observations from at least three independent targets at the same emplacement and arc allow a provisional shared MIL correction for a new target to be evaluated. Each entire target is excluded from training in turn; validation scores the integer commands shown to the player. Transfer requires improved held-out errors and stays within jointly supported range, bearing and height.
- The current target's own ranging takes priority; provisional refinement is already included in final MIL and labelled in the main window and mini card. It is never automatically restored from an archived session and does not modify global tables.
- Pause, weapon/arc changes and context resets withdraw or clear active transfer. Capture pause keeps Build helper and Team Piker running while suspending game capture, OCR and the reticle.

This checks consistency between marked landings and displayed commands, not actual sight settings, physical shots or a hit percentage. [Automatic collection and refinement](AUTOMATIC-LEARNING-EN.md).

### Keyboard and side mouse buttons for every helper

- START / STOP fields accept **Mouse4 / Mouse5**, ordinary keys, numpad keys, punctuation, Esc, Tab, F12 and media keys exposed by Windows.
- **Ctrl / Alt / Shift** combinations are supported, including **Shift+Alt+F4**, **Ctrl+Mouse4** and multiple modifiers. The field displays the actual assignment and retains it after key release and focus changes.
- Win combinations, protected Windows commands, modifier-only bindings and duplicate enabled assignments are rejected. While reload is enabled, plain R and arrows are reserved for its input; add a modifier to assign those keys to another action.
- An occupied keyboard shortcut is never silently replaced for a helper. Mouse4/Mouse5 and F12 do not suppress their original action in the game or another application; account for that when choosing a binding.

### Operation, stopping and fixes

- Only one helper runs at a time. Switching to a different helper requires a valid foreground game window. Fixed SPH-2 being disarmed by another helper's shortcut outside the game, including a side-button click in a browser.
- Focus loss or changed window geometry interrupts current input and releases the owned key. Armed SPH-2 waits for a new R after returning to the game; R outside the game, with modifiers or during a busy cycle is not queued.
- An unreadable row ends only that cycle. The mode remains available for another reload; a direction is never guessed from neighboring arrows.
- Fixed persistent mode stopping during a normal owned-key hold. A failed mandatory release still blocks further input until the owed key is released.
- **Stop helpers**, opening settings and closing the application disarm the mode. Capture pause interrupts the current SPH-2 cycle; after resuming, the armed helper waits for a new R. Build helper and Team Piker include the capture-pause behavior prepared for 2.15.0.
- Timings, Humanizer, regions and shortcuts are saved in the Windows profile. Fixed side-button names being lost when recording finished and duplicate Shift during Backtab normalization.
- L81/SPH-2 calculations, both arcs and Alt+I ranging are retained. Periodic sight reading, left-button shot observation and the flashing alignment frame are not reintroduced.

### Getting started

1. Open **Helpers → SPH-2 · reload**, enable its shortcut and keep automatic arrow search selected.
2. Check **50 / 90 / 750 ms**, configure Humanizer if desired and save. The game's Active Reload actions must be bound to **↑ ↓ ← →**.
3. In the game, press **F8** or your assigned shortcut once. Look for **Waiting for R**.
4. After each shot, press **R** to reload. The helper sends four sequences and returns to waiting.
5. Press the same shortcut again or use **Stop helpers** to stop.

[Detailed instructions](GAME-HELPERS-EN.md) · [Quick start](QUICKSTART-EN.md) · [System interaction](ANTICHEAT-EN.md).

### Validation and limits

Before release preparation, the Release build, **45 CTest suites with no failures** and four repeat RU/EN application workflows passed. One planning test runs only on the GitHub Windows runner. Dedicated tests cover recognition, four snapshots/16 key pairs, cancellation, random ranges, persistence and shortcuts; Shift+Alt+F4 was checked in the actual application window. The owner confirmed repeated in-game reloads after one F8 with the preceding local timing preset. This does not separately qualify every custom timing, Humanizer, physical side-button hardware or HUD variant. The full suite was not repeated locally merely for the preset change; the final build and package are checked separately.

Images are processed locally. Very small, obscured or merged arrows may be rejected. Helpers use ordinary Windows `SendInput` without modifying game memory, injecting code, installing a driver or bypassing Windows input failures. Publisher approval is unconfirmed; Humanizer changes timing and does not establish permission for automation or protection from sanctions. [Rules and limitations](ANTICHEAT-EN.md).

### Updating and retaining data

From **2.8.0 or newer**: **Check for updates → What's new / Update**. The updater validates the complete ZIP, SHA-256 and manifest, replaces the package and restarts the application. Settings, saved points, imported elevations, the local observation archive, `planning.ini`, profiles and logs remain in `%LOCALAPPDATA%\WardogsFireControl`. After restarting, confirm the map and set the current calculation again; all helpers remain stopped.

For first installation, an older version or manual recovery, extract the **entire** `WardogsFireControl-v2.16.0-win-x64.zip` into a separate folder. One EXE cannot replace DLLs, models, TLS and the updater helper. For rollback, retain the preceding complete package and a profile backup made with the application closed; do not mix files from different versions. [Updating and rollback](../../docs/UPDATES-EN.md).

## 2.15.0 — automatic archive and provisional MIL refinement · preparation

Accepted Alt+I landings are saved locally without new mandatory actions. MIL transfer is validated on independent targets and integer commands, restricted to joint range/bearing/height support and never restored from archived sessions. Background HUD capture and flashing frames stay disabled. [Release preparation EN/RU](../../docs/releases/v2.15.0.md) · [Learning details](AUTOMATIC-LEARNING-EN.md).

[Русский](RELEASE-NOTES-RU.md) · [Project overview](../../README.en.md) · [Quick start](QUICKSTART-EN.md)

## 2.14.0 — left-button helpers and mini-card states · October 31, 2026

[Full release EN/RU and files](../../docs/releases/v2.14.0.md).

**2.14.0 adds Build helper and Team Piker in a separate window with their own shortcuts, timing and instructions.** L81 and SPH-2 mini cards display both helper states and actual key assignments. Loops remain stopped after application startup; users enable the new helpers separately.

### Main changes

- **Build helper:** hold LMB for **514 ms**, release for **33 ms**, repeat until stopped. The base cycle is **547 ms**. Hold and pause are configurable. An optional random **0–30 ms** addition affects only the released phase and is disabled by default; hold duration is not randomized.
- **Team Piker:** short **30 ms** left-button clicks at the current cursor position. The default start-to-start interval is **800 ms + a random 100–200 ms**, giving **900–1000 ms**. The press is already included in this interval; base timing and random addition can be changed, and randomness can be disabled.
- **Helpers** opens from a separate main-window button and the tray menu. Both tabs include descriptions, shortcut/timing fields, a current cycle summary and instructions. They are separate from calculation and coordinate-recognition settings.
- Initial assignments are **F6** for Build helper and **F7** for Team Piker. Both shortcuts are disabled in a fresh profile. Keys are configurable; F12, Win combinations and enabled-helper/artillery duplicates are rejected. Helper assignments are never automatically changed after a Windows conflict.
- The same assigned key starts and stops its loop. The first click waits for release of the shortcut, modifiers and LMB; holding activation for more than three seconds cancels startup. Only one helper runs at a time: switching stops and releases the previous mode first.
- Changing the active window, application pause, opening settings or closing stops the helper. Separate stop commands are available in the app and tray. Returning to the game or resuming the application does not restart clicks.
- Shortcuts, enable choices, hold, pause, interval and randomization are saved in the Windows-profile `settings.ini`. Running state is never restored; both loops are stopped after launch. Existing valid timing preferences are retained rather than overwritten by the new preset.
- Malformed settings use bounded defaults without rewriting the original profile. Validation or saving failures cannot partially replace prior settings; unknown keys and the original legacy profile are retained during migration.

### Mini-card states

- Both **L81 and SPH-2** gain a compact strip for both helpers and their actual shortcuts. **Off** means the shortcut is disabled, **Ready** means enabled but stopped, and **Running** identifies and highlights the active loop.
- The strip is read-only. Clicking it does not start, switch or stop a helper; use the assigned shortcut or application commands. Statuses do not replace bearing/MIL, affect corrections or confirm an in-game hammer hit.
- L81/SPH-2 calculations, both arcs, coordinate OCR, **Alt+I** ranging, history, local elevations and saved points are retained. Periodic sight reading removed in 2.13.2 does not return. These additions do not recalibrate ballistics or establish a hit percentage.

### Getting started

1. Open **Helpers**, select a tab and enable its shortcut.
2. Assign a combination, check timing and click **Save**.
3. Return to WARDOGS, equip the desired tool and aim at the object. Press and release the shortcut to start.
4. Press it again to stop. After switching away and returning to the game, start the loop explicitly again.

[Full instructions](https://github.com/sany86russ/Wardogs-Fire-Control/blob/v2.14.0/source/docs/GAME-HELPERS-EN.md) · [Quick start](https://github.com/sany86russ/Wardogs-Fire-Control/blob/v2.14.0/source/docs/QUICKSTART-EN.md) · [Settings and workflow](https://github.com/sany86russ/Wardogs-Fire-Control/blob/v2.14.0/source/docs/USAGE-EN.md).

### Standard Windows input and game rules

Helpers use documented **Windows `SendInput`** for ordinary left-button press/release events. They do not move the cursor, read game memory, inject code, install a driver, elevate privileges or conceal synthetic events. A Windows refusal stops the loop without trying a different input mechanism.

Every new press rechecks the original HWND, visibility, non-minimized state and current input-receiving desktop. The worker checks the window every **10 ms**; desktop switching/locking stops new presses. An accepted press is released even after focus loss; a known rejected press does not generate a spurious release. Window caption/class metadata do not authenticate the game process, and a short foreground-switch race cannot be eliminated completely.

**WARDOGS rules prohibit input-automation macros and exploiting bugs for advantage; account bans are possible. Publisher approval for these helpers is unconfirmed. Randomization does not provide anti-cheat protection.** [Official policy](https://www.wardogs.com/enforcement) · [System interaction and limits](https://github.com/sany86russ/Wardogs-Fire-Control/blob/v2.14.0/source/docs/ANTICHEAT-EN.md).

[Steam](https://steamcommunity.com/app/1867240/discussions/0/562541966849565845/) and [Reddit](https://www.reddit.com/r/WarDogs/comments/1wf8elq/is_hammer_animation_cancel_an_exploit/) discussions describe releasing LMB after hammer contact, but do not establish universal **514/33 ms** timing. The project owner selected this preset; our field testing has not established its effectiveness in the current game. This is a game utility, not a tool for real weapons.

### Validation and limits

The local Release build and 38 CTest suites passed; a separate planning check runs only on the isolated Windows runner. RU/EN catalogue validation covered 1219 application messages and 148 Qt messages with no defects. Before a tag is published, the workflow runs the full CTest suite, native snapshots at multiple scales, packaging and an update/restart check; results are available in [GitHub Actions](https://github.com/sany86russ/Wardogs-Fire-Control/actions). Screenshots show the actual native application with synthetic coordinates and helper states. Capture does not use the game or send real LMB input; images do not establish hit accuracy, faster construction or anti-cheat approval.

### Updating and retaining data

From **2.8.0 or newer**: **Check for updates → What's new / Update**. The updater validates the complete ZIP, SHA-256 and manifest, exits, replaces the package and restarts the app. Helper preferences, settings, imported elevations, saved points, `planning.ini`, profiles and logs remain in `%LOCALAPPDATA%\WardogsFireControl`. Unknown user files are preserved. After restart, confirm the map and set the current solution again; both helper loops remain stopped.

For first installation, **2.7.0 or earlier**, or manual recovery, extract the **entire** `WardogsFireControl-v2.14.0-win-x64.zip` into a separate folder. A single EXE cannot replace DLLs, models, TLS and the updater helper. For rollback, retain the previous complete package and a profile backup made with the app closed; do not mix DLL versions. [Updating and rollback](https://github.com/sany86russ/Wardogs-Fire-Control/blob/v2.14.0/docs/UPDATES-EN.md).

Previous release history remains in the [complete English changelog](https://github.com/sany86russ/Wardogs-Fire-Control/blob/v2.14.0/source/docs/RELEASE-NOTES-EN.md).


## 2.13.2 — calculation and ranging without background HUD reading · October 13, 2026

This stable release combines the final changes since the published 2.13.0. Changes were prepared on October 12; candidate 2.13.1 was not published as a separate stable release. [Complete 2.13.2 release EN/RU](../../docs/releases/v2.13.2.md).

- Removed automatic SPH-2 sight reading, periodic polling and the background HUD capture/OCR worker from the player application. The calculator no longer starts Windows Graphics Capture introduced during 2.13.1 preparation. The subsystem was removed following reports of the system capture border flashing during background capture.
- The mini card no longer displays sight-reading status or a colour border comparing the in-game sight with the command. Bearing, final MIL, both arcs, target range, approximate table range, map and terrain remain. The unlock hint retains header space.
- Removed the left-button subscription for sight/shot association. Middle-click still reads target coordinates when enabled; disabling it no longer leaves the mouse listener running for sight observation.
- Alt+I works without the HUD, shell counter or fire input: it retains the displayed selected command when reading begins and applies an accepted impact to the original target. The app does not authenticate a physical shot or actual in-game sight settings.
- Pause/resume preserve coordinates, history and card placement; required shortcuts and enabled middle-button reading recover without sight capture. Coordinate OCR through shortcuts, middle-click and additional captures remains available.
- L81/SPH-2, tables, the height model, ranges, correction rules and provisional bearing-offset transfer are retained. Ordinary coordinate OCR preserves its previous tensor preparation and visible samples.
- Standalone source and `sph_hud_probe` retain improvements to HUD geometry, complete digits, conflict refusals, bounded attempts and dedicated short-line OCR. Windows OCR supports explicit installed-language selection and exact Russian stabilization captions. These are separately invoked diagnostics for an archived experiment.
- Archived-observer tests check original Windows input timing, frame age and independence; a standalone replay contract pins model/image SHA-256 hashes and requires distinct positive cases with a negative context. Personal game frames are excluded from the public repository and ordinary CI.
- Concurrent saved-point writer tests report each writer's error, successful operations and actual record total. The user-data format is unchanged.
- Updating from a complete portable 2.8.0+ package preserves settings, imported heights, points, personal profiles and logs. Current coordinates and session ranging must be set again after restart; saved points are explicitly reapplied after confirming the map. First installation requires the entire ZIP, not a single EXE.

**Source validation before the documentation update:** [Windows CI](https://github.com/sany86russ/Wardogs-Fire-Control/actions/runs/38289514769), `5c36ee2781adb744af61f701afaa54844cb02f5d` — **37/37 CTest**, **104 RU/EN interface snapshots**, package-file verification against the manifest, a real isolated **2.13.0 → 2.13.2** update and restart. Final tag checks are available in GitHub Actions. Source and application checks establish capture removal; absence of all flashing in the current game has not been independently verified. **99% hits within 10 m have not been established.**

## 2.13.1 — historical candidate: sight-reader qualification · October 12, 2026

This intermediate version was prepared and installed locally but was not published as a separate stable release. Its automatic observer was removed in 2.13.2; this section preserves development history. [Candidate description EN/RU](../../docs/releases/v2.13.1.md).

- Developed fresh selected-window capture through Windows Graphics Capture, checking compositor time, window identity, geometry and bounded waits. A repeated stale client-DC image no longer counted as sight evidence. This background path is removed from final 2.13.2.
- Refined actual ticks, RNG/MIL ladders, the inner compass, complete digit isolation and refusal of clipped/conflicting labels. Pointer-adjacent rows were read first, supplemental attempts were bounded, and repeat polling retained the one-second reading-age limit.
- Added exact Russian stabilization captions with installed Windows OCR, processing-stage/refusal diagnostics and reduced unused padding for short OCR lines. Ordinary coordinate reading remained unchanged.
- Sight/press association used original Windows message time, conservative frame-acquisition bounds and two independent images. Unknown timing and equal frame/press millisecond timestamps could not establish a pre-press sight.
- The mini card explained unavailable HUD evidence while command calculation continued independently. Logs exposed named refusals, capture/recognition stages, processing time and outcome counters; ordinary operation saved neither game images nor raw OCR text.
- Added geometry, conflict, age and input-clock regression coverage, plus separate console-reader replay on private hash-pinned frames.

Retained-frame checks covered only observed poses and resolution. The complete mini-card → press → counter → Alt+I game path was not independently established. Historical candidate status labels and colour borders are absent from the 2.13.2 player application.

## 2.13.0 — clearer workflows, mini-card convenience and sight observation · October 12, 2026

This release combines the interface, responsiveness, mini-card, pause, SPH-2 prediction and experimental HUD work prepared since 2.12.0. [Detailed release EN/RU](../../docs/releases/v2.13.0.md).

- The main window follows **Map → Gun → Target** and presents one next action. Final guidance is larger; manual input, bearing history and the complete correction report expand on demand.
- Settings use **General / Shortcuts / Sight / Recognition** tabs. Help and instructions cover getting started, shortcuts and troubleshooting; tooltips explain advanced options. **Positions and flight** presents a concise result before expanded model detail.
- Terrain verification/import run in the background; unverified maps cannot be used. The OCR model initializes in the background and saving settings does not recreate its session.
- Paired local measurements improved OCR tensor preparation by about **69%** and green-mask preparation by **82%**, with byte-identical output. These individual stages do not promise the same end-to-end OCR speedup. Duplicate ordinary ground-profile work and unnecessary mini-card style updates are removed.
- The mini card remembers its monitor, position and separate L81/SPH-2 sizes. Returning, new captures and result updates no longer move it to the main monitor; unavailable displays recover onto a remaining screen.
- The card header exposes locking, controls and return; **Always on top** is optional. Field clipping and menu-row overlap are fixed at verified 100%, 150% and 200% scales. Both arcs, selected commands, target range and table range remain.
- Uncertain OCR review can be replaced with a new capture while retaining the original Alt+I firing command. Unconfirmed coordinates are not applied; old figures remain hidden until reading finishes.
- Cursor movement after two verified agreeing frames with unchanged labels no longer discards the result. New frames still require the original point; window/input changes cancel capture. A single frame requires review; cancellation reasons are logged separately.
- The old command is no longer briefly displayed before applying an impact. Out-of-bounds corrections report requested MIL and the supported interval while retaining previous valid guidance. Directory log analysis includes nested `latest.archive` automatically.
- Before the first Alt+I on a new SPH-2 target, a validated bearing offset from at least three different targets of the same position and arc can be used. Training uses only past data, validates held-out targets and coverage, and retains local MIL. Prediction is provisional; pause, weapon or manual arc changes disable transfer.
- **Ctrl+Alt+P**, the main-window button and mini-card icon pause capture. Capture shortcuts and the middle button are released to the game; unfinished OCR is cancelled while coordinates, history and placement remain. Resume does not capture automatically.
- Experimental recognition reads inner bearing, MIL, RNG, stabilization and the separate SPH-2 shell counter. Actual pixel ticks, word positions and two distinct agreeing frames are required; ambiguous labels are not replaced with calculator values.
- Pre-press actual aim is associated with a corroborated counter transition and an unambiguous Alt+I. Assumed commands and HUD readings use separate histories; input alone is not a physically verified discharge. Partial readings before the first complete sight preserve ordinary ranging.
- The mini-card border compares fresh sight evidence with the current command: green indicates agreement within measured uncertainty and rounding; amber a small difference/disabled stabilization; red a substantial difference; neutral unknown or stale evidence. A label and tooltip duplicate the colour; an independent timer clears stale indication. **Green does not establish a hit.**
- HUD scheduling accounts for capture age and processing time; slow or incomplete readings use less frequent retries. Four-model evaluation on 15 saved crops did not justify replacing **Paddle PP-OCRv6 Small through RapidOcr/ONNX Runtime**; no new mandatory dependencies are introduced.

**Evidence limit:** replaying 16 original frames, including three aimed-sight images, produced **0 complete verified AZ+MIL readings**. Colour examples are synthetic interface checks; the current-game path is not yet qualified. **99% hits within 10 m have not been established.** L81, SPH-2 tables and the height model are retained; profiles, maps, saved points and shortcuts remain compatible. [HUD observation](HUD-OBSERVATION-EN.md) · [OCR models](OCR-MODEL-EVALUATION-EN.md) · [Quick start](QUICKSTART-EN.md).

## 2.12.0 — consistent commands and robust ranging · October 10, 2026

- Cards, the ghost sight, clipboard, planning and impact capture share the same displayed command: integer MIL and azimuth rounded to 0.1°. Sight-table range follows that MIL. Feedback no longer learns from hidden fractional settings the player did not set.
- The first valid impact still applies the full local correction immediately. Three or more effective observations refine the centre and suppress isolated outliers without extra settings. Local evidence, provisional status and correction-estimate spread are visible.
- Logs link the displayed command and observation with stable identifiers, retain the full calculated values and the next displayed command, and distinguish these from an actual in-game shot or sight reading.
- An offline log analyser measures the **within 10 m** criterion: recorded impact rate, centre bias, scatter and an exact statistical bound. Diagnostic data and duplicates are excluded. This does not certify 99% of in-game shots without a complete independent field protocol.
- Logging improvements prepared in 2.11.1 are included: accepted coordinates, OCR confirmations/cancellations, weapon/arc changes, immediate recording of main actions and recording-failure notifications. The historical 2.11.1 entry remains below.

L81/SPH-2 tables and the height model are preserved. [Detailed 2.12.0 release EN/RU](../../docs/releases/v2.12.0.md) · [Calculations, sources and validation](SPH2-VALIDATION-EN.md). Download and installation through the updater require a user action.

## 2.11.1 — candidate: complete battle diagnostics · October 10, 2026

- Separate accepted gun/target events with exact coordinates, map, weapon and input source. OCR results are distinct from player acceptance; reviews, confirmations and cancellations are explicit.
- Weapon/arc changes and correction resets/rejections are recorded. SPH-2 calculation logs are no longer skipped when an arc is unavailable.
- Main actions flush immediately; other events flush once per second. A recording failure after startup displays a notification; a diagnostic run fails if its log is unavailable.
- Regression checks read events from an open log and verify closed sessions, failures and separation of user/test data. Tables and coordinate acceptance rules are preserved. This section describes the prepared fix; publication and installation are separate actions.

## 2.11.0 — unified fire-control workflow and ranging · October 10, 2026

Changelog date: **October 10, 2026, Moscow time**. Version 2.11 brings the initial calculation, selected aiming command, observed impact and command refinement into one workflow. It includes the additional tools developed in **2.9** and coordinate-reading/logging changes developed in **2.10**, after the published 2.8 release. Historical 2.9/2.10 entries are retained below; their “candidate” wording describes those development stages.

**The L81 and SPH-2 tables have not been recalibrated.** This update changes the workflow, interface, data persistence and input safeguards. It does not promise a first-shot hit, a hit percentage or agreement between calculated range and the current game's RNG. Check the [release page](https://github.com/sany86russ/Wardogs-Fire-Control/releases) for the published ZIP and the status of a particular build.

### What changes for players

| Task | In the published 2.8 release | In 2.11 |
|---|---|---|
| Refine SPH-2 guidance from an actual miss | Ranging was already available, with separate actions and status reading | The latest accepted miss, applied change and reset are beside the result |
| Read target coordinates | Reading relied on regions near the input event | Complete X/Y labels are searched in a bounded region; automatic acceptance needs agreement from two separate screenshots |
| Return to a useful position | Current-session history and manual entry | Separate automatic recent points and named gun positions/targets |
| Examine terrain and flight time | The primary calculation and local heights | Additional tools with sources, personal observations, estimates and explicit limits |
| Find earlier diagnostics | Current and previous logs | A bounded archive of earlier logs, preserving previous data before replacement |

### The quick SPH-2 routine

1. **Select and confirm the current map.** **Confirm map and enter game** explicitly confirms the selection and enters game mode; once confirmed, the button reads **To game**. If no map is selected, select one first. Missing required height data blocks entry. A saved map name must be confirmed in a new session.
2. **Set the gun:** open the game's map and use **M → right-click the gun → Mark Coordinates → Alt+X**. The active draft must contain a complete coordinate pair; the primary workflow does not require sending it to chat.
3. **Middle-click the target on the map.** Once coordinates are accepted, select the desired SPH-2 arc; **F4** switches the selection. The initial calculation is available without mandatory test shots.
4. **Aim using the final bearing and MIL**, then fire in the game. The app does not observe the shot or set game controls for you.
5. **For optional ranging, point at the actual impact on the map and press Alt+I.** An accepted observation refines the selected command for the original target. The target stays in place.
6. **Use the new final bearing and MIL.** You can add another observation after the next shot at the same target. Set the gun again after moving it; reset corrections manually if the hull orientation changes at the same position.

These are the usual default shortcuts. After changing settings or a Windows registration conflict, use the shortcuts shown by the app.

### Ranging beside the result

The compact **RANGING** block in the main window and mini card shows the latest accepted miss in metres, its lateral and longitudinal components, accepted observation count and reset action. **Applied change** shows changes in bearing, MIL and approximate table-equivalent range.

**The change is already included in the final command. Do not add it to the displayed bearing and MIL again.** Reset returns to the baseline calculation. If observations disagree, the app reports limited correction accuracy.

Left/right means a change in **bearing degrees**. Nearer/farther refers to **MIL**, with the direction depending on the arc:

| To change table range | SPH-2 low arc | SPH-2 high arc |
|---|---|---|
| Farther | Increase MIL | Decrease MIL |
| Nearer | Decrease MIL | Increase MIL |

These signs explain the hint; use the resulting final command to aim. They do not mean “change the bearing by the same number of metres” and do not determine vehicle tilt.

Corrections remain local and specific to an arc: observation influence fades to zero **50 m** from the recorded target. Existing geometry and command checks remain in force, including an impact limit of **both 20% of horizontal range and 400 m**. An incompatible impact does not replace the previous guidance. Repeated observations do not add the same correction indefinitely.

Manual impact entry is available in the main window under **Manual input and diagnostics → Impact corrections**. It records the same type of observation and also retains the original target.

### One command and complete cards

The main window, mini card, sight and Alt+I context use **one selected final command**. An impact observation refers to the target, arc and displayed settings captured when reading begins. Changing the map/target/arc or leaving coordinate review unresolved prevents a stale observation from being applied to a new task.

SPH-2 cards display the complete set of labeled values in RU and EN:

- **Target range:** horizontal metres between the gun and target coordinates.
- **Bearing:** final aiming direction in degrees.
- **Set:** final MIL for the selected arc, including the active local correction.
- **Table range ≈:** approximate range obtained by converting the final MIL back through the community table.

Labels and numeric values have separate readable elements in both the main window and mini card. Target metres and table-equivalent metres describe different quantities and may differ with a height or local correction. **Table range ≈ is not a verified RNG value from the game's sight.**

The alternative arc in additional-tools analysis is explicitly a **baseline calculation without local ranging corrections**. It does not replace the selected final command.

### Coordinate reading: labels, separate screenshots and uncertain input

The OCR changes developed in 2.10 are included. Complete labeled **X/Y** are searched in a bounded cursor neighborhood within the game client. Original rectangles serve as search hints. An unlabeled number is not accepted as X or Y solely because of its position.

After middle-click, the app waits for the marker to appear: **250 ms** by default. The first screenshot in this workflow has an **80 ms** minimum delay even when the setting is zero. This is a wait for the game's interface, not a promised total recognition time.

Automatic acceptance needs **two matching trustworthy pairs from separate screenshots**. A request is limited to **four frames**; reprocessing one frame does not count as another observation. Changes to the point, window, client geometry or context invalidate an old request. The screen is not scanned continuously.

Clipped digits, labels covered by the cursor/map elements or competing pairs may require review or result in rejection. Hidden or incomplete coordinates are not invented to produce a result. The selected OCR engine is not silently replaced by another.

If reading fails:

- For the gun, repeat **Mark Coordinates → Alt+X** with a complete pair in the active draft.
- For the target, repeat middle-click and leave the cursor near both visible labels. The fallback is **M → right-click the target → Mark Coordinates → Alt+T** with automatic detection for additional captures enabled.
- Correct and accept the values in coordinate review, or use explicit manual coordinate entry.
- For an impact, repeat Alt+I at the actual point before changing the target/arc, or enter the impact manually.

During new reading or unresolved review, old values are not presented as a new solution. A failed or cancelled Alt+I restores the unchanged previous SPH-2 target's calculation when no coordinate review is pending; cancelling creates neither an impact nor a correction.

### Additional tools and saved points

The features developed in 2.9 are included under **Additional tools**. Opening them is optional for the primary routine.

- **Manual target relocation:** left/right/nearer/farther by **10/25/50/100 m** in the gun → target frame. The buttons move the target itself, create a new task and recalculate guidance. This is a separate action from ranging against an actual miss at the original target. Outside the operating range, previous values do not remain an active command.
- **Automatic recent points:** up to **64** accepted gun positions and targets with exact coordinates, map, weapon and record type. Naming is optional; unaccepted OCR does not become a saved position.
- **Named collection:** up to **500** separately saved positions and targets. Automatic history does not evict its records.
- **Explicit restoration:** confirm the correct map, select the matching weapon and apply the chosen point. On startup, the saved map name needs confirmation, and the gun/target must be set explicitly; a saved record does not restore old ranging corrections. Set the target again after restoring a gun position.
- **Personal timing observations, ground profiles and sources:** detailed analysis, data provenance and uncertainty are available.

New local data uses four separate files in the Windows profile:

| File | Contents |
|---|---|
| <code>recent-fire-missions.json</code> | Up to 64 recently accepted points |
| <code>fire-missions.json</code> | Up to 500 named positions and targets |
| <code>flight-profiles.json</code> | Personal flight-time observations and their source information |
| <code>planning.ini</code> | Additional-tools settings and assumed-model parameters |

Stored coordinate precision is not limited to the rounded card label. A damaged or unsupported JSON store is reported as an error and is not automatically replaced with empty data.

### Ground and flight time: interpreting estimates

After an SPH-2 target is accepted, the app automatically assesses ground along the **selected arc's baseline model**. Results distinguish an estimated intersection, no intersections found at sampled points, unknown heights and incomplete coverage. Missing data is not treated as a clear path.

If another available arc looks preferable under this assessment, the app suggests checking it. **It does not switch arcs automatically.** The player makes the decision.

Assessment uses matching local height data; another map's data is not substituted. Training-ground/unknown-map use has an explicitly selected no-heights mode that assumes equal gun and target heights.

**Buildings, roofs, bridges, trees and actual muzzle height are not modeled.** Ranging changes the aiming command but does not measure the projectile's actual trajectory. The baseline-arc plot is not the post-Alt+I flight path, and finding no intersection does not guarantee a clear shot.

Personal timing observations record the game version/profile, source and uncertainty. Time is interpolated only within their range, without extrapolation. The separate model with assumed speed and gravity remains **disabled by default** and is labeled as an estimate.

Alt+I records the coordinates of an observed impact. The delay between a key press and reading **is not flight time**, and the app does not derive flight time from it. Measuring flight time also does not verify the shape of the arc.

### Diagnostics and log preservation

In addition to current <code>latest.log</code> and previous <code>latest.previous.log</code>, up to **32 managed archives** are retained in <code>latest.archive</code>. Each file is limited to **4 MiB**: up to **128 MiB** of archives plus up to **8 MiB** of current and previous logs.

Previous data is archived before replacement. Write/rotation errors are reported explicitly; a failure may retain an additional recovery file of up to 4 MiB. Unrelated files are outside the managed limit and are not deleted. This is a bounded archive rather than permanent history.

OCR and calculations remain local. Logs do not contain screenshots, but may contain game coordinates and local paths. Review an attachment before posting it publicly in Issues.

### Upgrading to 2.11

- **From the published 2.8.0 release:** once the stable 2.11 release is available, use **Check for updates → What's new / Update**. A background startup check can also run when enabled. Download and installation require a user action.
- **From 2.7.0 or earlier, for a first installation or a development build:** download the **complete <code>WardogsFireControl-v2.11.0-win-x64.zip</code>** from Assets and extract the whole package into a separate folder. A single EXE does not replace Qt, OCR models, TLS, resources, the manifest and updater helper.
- Finish the current calculation before updating and avoid running multiple copies from one folder. Current coordinates, session history and ranging corrections are cleared after restart.
- Settings, imported local heights, logs and the four additional-tools files listed above stay in the Windows profile. Saved points must be applied explicitly; they do not automatically restore a firing session.
- Built-in updating verifies the ZIP's size and mandatory SHA-256 from GitHub metadata, the manifest, file sizes/hashes and the Windows x64 EXE version. The helper updates the complete package after the app closes and provides rollback for replacement/start failures. This does not verify a game hit or separately validate a publisher signature.

For manual recovery, extract the appropriate complete ZIP into a new folder. Do not copy old DLLs over the new package. See the [update guide](../../docs/UPDATES-EN.md) and [quick start](QUICKSTART-EN.md).

### What stays unchanged

Operating tables, weapon ranges and mathematical boundaries are retained. Unverified data does not replace L81/SPH-2 tables, and source discrepancies are not hidden. The app does not observe hull tilt, the actual in-game sight setting or the shot itself.

Software regressions and interface screenshots exercise bounded scenarios; they do not establish recognition of every live HUD, firing quality in the current match or anti-cheat approval. Account for coordinate visibility, the map, vehicle position and observed impacts.

[Full workflow](USAGE-EN.md) · [Calculations and limitations](CALCULATIONS-EN.md) · [Game interaction](ANTICHEAT-EN.md) · [Terrain provenance](../TERRAIN_DATA_NOTICE.md)

## 2.10.0 — map reading and diagnostic history (candidate)

Changes in this historical section were introduced in the 2.10.0 candidate and retained in the current 2.11.0 candidate. This section does not claim a published stable 2.10.0 release.

- Complete labeled X/Y are searched in a bounded cursor neighborhood within the game client. Original rectangles remain hints; an unlabeled number is not accepted by position.
- The first middle-button screenshot waits for the marker to appear, 250 ms by default. Client geometry is pinned at the click; a geometry change during that delay cancels capture. Automatic acceptance needs two matching trustworthy pairs from separate screenshots, with at most four frames per request. Changes to point, window, geometry or epoch invalidate the old request.
- Incomplete and competing labels lead to review or rejection; there is no silent OCR-engine fallback. A target can be read through M → right-click → Mark Coordinates → Alt+T with automatic detection for additional captures enabled.
- Up to 32 managed archives in `latest.archive`, plus `latest.log` and `latest.previous.log`, each up to 4 MiB: up to 128 MiB of archives and 8 MiB for current and previous files. Prior bytes are archived before replacement; a failure may retain an additional recovery file of up to 4 MiB. Errors are reported explicitly; unknown files are outside the managed limit and are not deleted.
- The candidate includes planning prepared in 2.9. The portable package preserves the user profile; launching requires the whole set, including Qt, models, TLS and the updater helper.
- A failed or cancelled Alt+I restores the unchanged previous SPH-2 target's calculation when no coordinate review is pending; cancellation creates no impact or correction.
- Five real X/Y pairs and scale/position transformations are retained for regressions. New in-game firing trials have not been performed. Tables and the physical model are unchanged; first-shot accuracy and any hit percentage are not guaranteed.

## 2.9.0 — planning (included in the 2.10.0 candidate)

- A Planning window with RU/EN panels for profiles and sources, flight and terrain, named points and personal flight-time observations.
- Left/right/drop/add corrections by 10/25/50/100 m in the gun → target frame; full recalculation and removal of stale aiming values outside the range.
- Gun positions and targets saved by map and weapon with exact coordinates. Restoration requires a confirmed map; restoring the gun clears the target and calibration.
- Local timing observations with game/profile version, source and uncertainty, interpolated without extrapolation. A separate assumed gravity/speed model is clearly marked as an estimate.
- Ground and estimated-arc plots, ground-intersection warnings and incomplete-coverage states. Buildings, bridges, trees and actual muzzle height are not checked.
- Retained operating tables and limits. The L81 80/132 m and SPH-2/L52 discrepancies are documented; unverified data does not replace aiming commands.
- New local data survives application updates.

## 2.8.0 — GitHub release updates

- Background stable-release checks at startup, configurable in Settings. Manual checks are available in the header.
- A new-version banner offers Update, What's new and Later. Download and installation require the user's action.
- The complete ZIP is verified against its declared size and mandatory GitHub SHA-256 digest. The manifest, every file and the Windows x64 executable version are then checked.
- The complete portable package is updated, including Qt DLLs and resources. An external helper waits for the app to exit, retains backups and rolls back on replacement/start failure.
- Settings and imported terrain in the Windows profile are preserved. Current session data is cleared on restart.
- Diagnostic launches do not check the network. OCR and calculations stay local and work offline.
- The first upgrade from 2.7.0 is manual; see the [update guide](../../docs/UPDATES-EN.md).

## 2.7.0 — Russian and English interface

- Russian is the default for a new profile. The **RU / EN** selector beside the version changes the interface immediately and saves the preference for the next launch.
- Main controls, settings tabs, guides, tooltips, OCR review, result cards, the sight overlay, tray actions and user messages are available in both languages.
- Switching language preserves coordinates, map confirmation, the selected arc, calculation and pending OCR review.
- English quick-start, calculation, architecture and game-interaction guides accompany the Russian documentation. Translation catalogs are embedded in the EXE.
- Localization checks cover catalogs, placeholders, language changes and UI messages. Prepared screenshots show both interface languages.

Language selection does not change the game's language, shortcuts, recognized text, formulas, weapon ranges or terrain limits. **MIL** remains the game's aiming scale; coordinate input uses a decimal point.

## 2.6.0 — calculations, persistence and diagnostics

- L81 accepts exact 132/684 m boundaries with tolerance only for machine rounding. All 71 table rows and actual limits are preserved.
- North is normalized to 0° in calculations, the direction plot and copied output. The sight rejects NaN/Infinity and safely handles large numeric values.
- History restores original coordinate precision and retains its limit of 12 targets.
- Fixed edge-pixel mixing during OCR image enlargement. Diagnostics distinguish X/Y, recognition passes and rejection reasons without relaxing confidence thresholds.
- A new launch preserves the previous log in `latest.previous.log`. Completed calculations flush to disk; rotation failures preserve existing files.
- Copying checks the Windows clipboard write and reports failure. Multiline footer placement was corrected.
- Bearing and MIL use independent correction-consistency weights; spatial attenuation is applied separately.
- Map selection is required before calculation. The last selection is saved and needs confirmation in a new session. Changing the map clears the gun, target, history and corrections.
- Local height import checks SHA-256 and mapId, then installs atomically into the persistent user directory. Heights apply to both SPH-2 arcs and impacts; training-ground mode uses no heights.
- Build preparation uses Idle priority and one process. Root `Build.ps1` prevents replacing App with an untested `-SkipTests` build.

## 2.5.1 — geometric limits for local correction

- Independent ±3°/±50 MIL limits were replaced with checks of miss geometry, the commanded setting and the available aiming scale.
- An impact must be within both 20% of horizontal range and 400 m of the target. Command consistency is checked; the final command is bounded by twice the geometric allowance.
- The first valid impact fully refines the same target. Conflicting observations reduce consistency; influence smoothly reaches zero at 50 m and is not transferred between arcs.
- Status displays the miss in meters and applied correction. **Alt+I** retains the current target.

## 2.5.0 — direct SPH-2 calculation

- Both arcs are available after setting the gun and target without two mandatory test shots.
- Optional **Alt+I** records an actual miss for the current target. The local correction does not reconstruct global vehicle tilt or modify distant targets.
- Repeated observations measure deviation from the unchanged nominal calculation. An already applied correction is not added again.
- Reset restores the direct solution; moving the gun and changing the map clear dependent observations.
- SPH-2 cards display horizontal range in meters. Approximate table-equivalent range is separate from current in-game RNG.

## 2.4.x — shared trajectory context

- F4, the sight, cards and impact recording use the same effective arc.
- Impact context captures the target, arc and commanded bearing/MIL when reading begins. Changing the target or map, or an unresolved gun review, cancels stale context.
- Recording errors preserve previous observations and aiming. Both SPH-2 tables are retained.
- Fixed Alt+X row detection on bright game backgrounds; complete drafts and confidence thresholds remain required.

## 2.3.x — reliable coordinate reading

- Alt+X always detects the active gun draft automatically; a saved custom region does not replace the primary source.
- Middle-button readiness depends on enabled integration, the mouse setting and an accepted gun. Showing the main window, mini card or returning through Alt+C does not disable it.
- X/Y fields come from one bounded screenshot near the event point. Old chat is not used as the middle-button source.
- Detection accounts for different channel-label widths, small fonts, grid lines, cursor fragments, ping brackets and nearby elements. Clipped digits remain rejected.
- The game caption is normalized for whitespace. Old active aiming is hidden during new reading; ambiguous results require review.
- The queue retains only the latest pending target. Bounded retries require the same point and window context.
- Initial import of an older profile performs a one-time quick-workflow migration. Later explicit standalone-mode choices are retained.

## Checks and limits

Public source includes CTest checks for mathematics, parsers, OCR, state, localization, settings, hotkeys, mouse, capture and damaged packages. New build results are available in GitHub Actions. Private historical logs and original user screenshots are not published.

Test scenes and software regressions do not establish recognition of every live HUD, in-match hit accuracy or anti-cheat approval. The application does not observe the shot itself, actual sight settings or hull tilt. No validated training-ground height package is available; another map's data is not substituted.

Community `.wdt` data is excluded from the public source and portable ZIP. Original, library and model licenses are retained. See [calculations and mathematical limits](CALCULATIONS-EN.md), [game interaction](ANTICHEAT-EN.md) and [terrain provenance](../TERRAIN_DATA_NOTICE.md).
