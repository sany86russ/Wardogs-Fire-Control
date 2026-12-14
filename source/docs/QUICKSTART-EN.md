# WARDOGS Fire Control — quick start

The calculator reads your gun and target coordinates, then displays aiming values for **L81** or **SPH-2**. The next target takes one middle-click on the map. OCR and calculations run on your PC.

## First solution

Extract the **complete** portable package and open **Start.cmd**. Administrator privileges are not needed. Choose **RU / EN** in the header.

**Start.cmd** automatically restores a missing OCR model and supported libraries from the verified archive of the installed version. Four maps download automatically on first use (about 6.4 MB). Subsequent starts download only missing, damaged or updated grids.

| Step | Action | Result |
| --- | --- | --- |
| **1. Map** | Wait for map data and confirm the current map. Use **Retry** if needed. | Coordinate capture becomes available. |
| **2. Gun** | In game: **M → right-click the gun → Mark Coordinates**. Once X/Y appear in the chat input, press **Alt+X**. You do not need to send a message. | Gun position and mini card. |
| **3. Target** | Point at the target on the map and press the **middle mouse button**. Keep the cursor near the label while reading is in progress. | A solution for that point. |
| **4. Aim** | For SPH-2, set the **bearing and MIL** of the selected row. **F4** changes the arc; a check mark identifies the selected one. For L81, use the displayed range, bearing and MIL. | Values to set on the game sight. |
| **5. Next target** | **Middle-click** the next point. | New aiming values without entering the gun again. |

**Alt+C** returns to the calculator and keeps middle-click capture ready. If you move the gun, capture its coordinates again. Changing the map clears previous coordinates and corrections; after restarting, confirm the map again.

**Ctrl+Alt+P** pauses or resumes capture. The main window has **Pause / Resume**; the mini-card header has a **Ⅱ / ▶** button. While paused, capture shortcuts and middle-click remain available to the game, OCR does not start and the reticle is hidden. Gun, target, corrections and history are retained; an incomplete reading is cancelled. Resuming never captures the screen automatically. Manual input remains available. Use the shortcut to resume a locked card, or unlock it first to use its buttons. If a shortcut is occupied, the button tooltip shows the actual available combination. Capture is active again after a new application start.

## Reading the result

- **To target** is the horizontal map distance.
- **Bearing** is the aiming direction.
- **Set / MIL** is the command on the game's sight scale.
- **Table ≈** is a secondary range estimate, which can differ from the in-game RNG. For SPH-2, set the selected arc's MIL.

Since 2.17.0, initial SPH-2 low-trajectory aiming uses the table without a height correction. Enable the previous approximation under **Settings → General → SPH-2 first shot**; changing this mode resets ranging. Heights are retained, and high trajectory and Alt+I work as before. The table cannot guarantee a first hit on every terrain.

If aim is unavailable or coordinates need review, previous values are hidden. Do not use an old command for a new point.

## If coordinates are not read

| Situation | Action |
| --- | --- |
| Gun reading failed | Repeat **Mark Coordinates**, make sure a complete X/Y pair is visible in the active chat input, then press **Alt+X**. |
| Target reading failed | Return to the chosen point's label and middle-click again. Keep the cursor and game window unchanged during reading. |
| Review requested | Repeat capture with the same shortcut to replace an uncertain reading. To confirm it: **Alt+C** → choose or correct the pair → apply reviewed coordinates. **Reject** restores the previous solution. |
| Manual input needed | Expand **Manual input** in the main window and enter the gun and target. Example: `x98.48, y110.35`. **Paste** reads the clipboard only when you click it. |
| Backup target from chat needed | **M → right-click the target → Mark Coordinates → Alt+T**. In **Settings → Recognition**, enable automatic search for additional captures. |

Normal play does not require selecting a custom OCR region. **Alt+R** and Windows OCR apply to additional custom-region reading. The quick workflow uses the bundled RapidOCR. [Coordinate workflow details](COORDINATE-WORKFLOW-RESEARCH-RU.md).

## SPH-2: optional refinement

If a normal shot misses, point at the **actual impact** on the map and press **Alt+I**, before changing the target or arc. Do not middle-click the impact: that would replace the target.

Ranging displays the miss and the already applied bearing/MIL change. **Do not add the correction again.** One accepted observation immediately refines the current target; more observations help assess consistency. MIL and individual corrections remain local to the target and arc. After impacts on three different targets from a stationary gun, the application also validates a common bearing: a consistent prediction can be included before the first shot at another target within the observed envelope. The card shows **bearing prediction · provisional**; the correction is already included in the numbers. This is not a hit guarantee. Pause, weapon or arc changes withdraw the prediction transfer while retaining local history. Reset returns to the direct solution; ranging shots are optional.

The application does not observe firing, actual sight settings or the vehicle's attitude. If the chassis changes attitude without moving to new coordinates, reset corrections manually. [Full workflow and ranging limits](USAGE-EN.md).

## Settings and additional tools

| Section | Purpose |
| --- | --- |
| **General** | Operating mode, middle-click and update checks. Manual input only disables game capture and its shortcuts; the pause shortcut remains available. |
| **Shortcuts** | Your key combinations. Conflicts are resolved with an available combination; the interface displays the current shortcuts. |
| **Sight** | Size and alignment of the transparent reticle. |
| **Recognition** | Marker-reading delay, custom-region OCR and additional captures. The custom coordinate pattern expands separately. |

The **Positions and flight** button opens **target shifts**, **recent and named points**, **terrain** and **your own flight-time observations**. Normal firing does not require these tools. Calculation details and assumed-model settings expand separately. **History and direction** expands current-session targets beside the main solution. **Alt+I does not measure flight time**; the model is disabled by default and always labelled as an assumption.

Drag the card to another monitor or drag its edges to resize it. It remembers its position and size for each mode. **Right-click** to adjust card opacity, locking and **Always on top**. When both SPH-2 rows are available, use **Trajectory** or **F4** to switch rows. Toggle the reticle in the main window and set its opacity in **Settings → Reticle**.

A locked card passes clicks to the game. The default unlock shortcut is **Ctrl+Alt+Q**; the card's header shows the current shortcut. Map, height status and target remain below the values. Hover over a caption for model details; capture warnings remain visible.

## Helpers — separate from calculations

1. Open **Helpers** in the main window or tray, select a tab and enable its shortcut.
2. Check the settings: **Build helper — 514 ms LMB hold / 33 ms pause**, randomization off; **Team Piker — 800 + 100–200 ms**, giving 900–1000 ms between click starts.
3. Assign a shortcut or retain **F6/F7/F8**, then click **Save**. All helpers are disabled in a fresh profile. Mouse4/Mouse5 and Ctrl/Alt/Shift combinations can also be assigned.
4. With WARDOGS active, press and release the shortcut to start; press it again to stop. Only one helper runs at a time. Switching windows and closing stop the loop; returning to the game does not resume it. **Ctrl+Alt+P / the pause button disables game captures and the reticle while keeping Build helper / Team Piker and their shortcuts active.**

For SPH-2, arm F8 once, then press R after each shot: the helper reads four rows using one frame per row and sends 16 keys. Default hold / key gap / sequence gap are **50 / 90 / 750 ms**. Key and sequence Humanizer can be enabled independently. Switching windows interrupts current input while preserving waiting for a new R; capture pause interrupts the SPH-2 cycle. Press F8 again to disarm.

All preferences persist, but all helpers remain stopped after restart. The **L81/SPH-2** mini-card strip shows **Off / Ready / Running / Waiting for R** and actual shortcuts. It is read-only and highlights the active helper.

Input automation may lead to an account ban under WARDOGS rules; publisher approval is unconfirmed, and randomization does not provide anti-cheat protection. [Detailed instructions](GAME-HELPERS-EN.md).

## Updates and saved data

An update replaces the complete application package. Settings, imported maps, history and your measurements stay separately in `%LOCALAPPDATA%\WardogsFireControl` and are preserved.

To transfer to another PC, copy the profile while the application is closed. Main files: `settings.ini`, `planning.ini`, `recent-fire-missions.json`, `fire-missions.json`, `flight-profiles.json` and the `terrain-packs` folder. Logs are in `logs`; review their contents before posting them publicly. Corrupt JSON stores display an error and are not automatically replaced with empty data.

## Limits to keep in mind

The app checks Bakurani, Ozeti, Zestafona and Sabatulo at startup. Required maps download automatically with a progress indicator. Choose **Retry** after a connection problem. Saved maps work offline. [Sources and limitations](../TERRAIN_DATA_NOTICE.md).

Community tables and the geometric model may differ from the current game physics. L81 retains the **132–684 m** supported range; SPH-2 has two arcs whose availability depends on range and elevations. OCR speed, software tests and consistent observations alone do not establish a 99% hit rate in matches. Use borderless mode for overlays; exclusive fullscreen needs separate validation.

[Detailed calculations](CALCULATIONS-EN.md) · [Coordinate sources](COORDINATE-SOURCES-INVESTIGATION-RU.md) · [Interaction rules and limits](ANTICHEAT-EN.md)
