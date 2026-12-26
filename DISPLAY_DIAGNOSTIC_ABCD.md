# Display pipeline diagnostic — phases A/B/C/D

## Purpose

This branch is a diagnostic-only harness for the Elecrow CrowPanel Basic 5.0 V3.0 (DIS07050H), ESP32-S3-WROOM-1-N4R8. It isolates the display pipeline from Wi-Fi, BLE, and Cloud without changing the production UI source.

## Frozen starting point

- Base branch: `build/rgb-vsync-on-332`
- Base commit: `8e3b9a7e9529c01d95837aa1ca03fee155b813db`
- `src/ui.cpp` is intentionally unchanged from the base branch (Git blob SHA: `07d90a6ee0126ed553ae79361b04d7a9be29a231`).
- `include/lv_conf.h` and `sdkconfig.defaults` are intentionally unchanged.
- The UI blob above is the exact file preserved from #332; it is not asserted to be byte-identical to an independently verified Build #330 artifact because no Build #330 file hash was available during preparation.

## Controlled display settings

The display setup is retained from #332:
- PCLK: 15 MHz
- Clock source: PLL160M
- 800×480 RGB565
- Two full-screen framebuffers in PSRAM
- Bounce buffer: 10 lines
- DMA burst size: 64
- Existing HSYNC/VSYNC porch and polarity values are unchanged
- `bb_invalidate_cache` remains disabled (not set)
- GPIO2 backlight is forced HIGH; PWM is not used in this diagnostic branch

No touch pins/calibration, screen timings, RTL/LTR, fonts, translations, keyboard, or UI layout were changed.

## Selecting the four phases

Build and flash this diagnostic firmware once. Open Serial Monitor at 115200 baud. After reset, send one letter:

- `A`: Wi-Fi OFF, BLE OFF, Cloud OFF
- `B`: Wi-Fi ON, BLE OFF, Cloud OFF
- `C`: Wi-Fi OFF, BLE ON, Cloud OFF
- `D`: Wi-Fi ON, BLE ON, Cloud OFF

The same firmware selects the phase at boot. Reboot between phases and send the next letter. Do not move to the next phase until the current Serial log has been saved.

For B and D, Wi-Fi follows the saved network configuration. If no SSID is saved, Wi-Fi will remain disconnected; the Serial service-state line makes that explicit. BLE scans/reconnects automatically in C and D. Cloud is intentionally not started in any phase.

The Wi-Fi initialization change loads saved preferences in A/C but does not create the Wi-Fi task or turn on the radio. This preserves UI preference reads while keeping the radio isolated.

## Framebuffer ownership and wait behavior

- VSYNC and framebuffer-reuse completion are counted independently.
- For the final DIRECT-mode frame, the custom LVGL 9.1 flush-wait callback returns only after the driver's framebuffer-reuse callback confirms completion. LVGL 9.1 clears its pending-flush state when the custom wait callback returns; the wait callback therefore does not call `lv_display_flush_ready()` itself.
- If `esp_lcd_panel_draw_bitmap()` fails, the diagnostic latches a fault and keeps the custom wait callback held. It does not return to LVGL.
- If completion takes longer than 100 ms, the wait-overrun counter increments and the source framebuffer remains held. The code continues waiting; it does not return from the wait callback at the 100 ms threshold. If the completion callback eventually arrives, the wait callback returns and LVGL can then release the pending flush.
- A permanently missing callback or failed submission therefore stalls the LVGL loop while emitting wait diagnostics rather than allowing unsafe framebuffer reuse.

## Important measurement limitation

The registered public callback `on_frame_buf_complete` reports that the full framebuffer can be safely reused. It is not a per-DMA-EOF counter. The ESP-IDF RGB driver's internal `bb_eof_count` / `expect_eof_count` are not exposed through this application callback. This branch therefore logs the observable framebuffer-reuse event and VSYNC separately and does not mislabel either as a direct DMA-EOF count. Direct per-EOF instrumentation would require instrumenting the exact pinned ESP-IDF driver source, which is deliberately outside this branch's initial scope.

## Serial fields

Each 5-second interval logs:
- Phase and enabled/runtime states for Wi-Fi and BLE; Cloud is explicitly OFF
- VSYNC count, maximum VSYNC gap, late VSYNC count
- Framebuffer-reuse callback count, maximum gap, late gaps
- Frame submissions, submission errors, maximum submit time
- Flush waits, maximum wait, waits exceeding 100 ms, maximum overrun
- Maximum LVGL handler time
- Internal free heap, largest internal block, PSRAM free heap
- Latched flush fault state

`submit_errors=0` is not proof of DMA health. Compare the framebuffer-reuse callback and VSYNC measurements as separate signals.


## SHA-256 audit (base #332 → prepared branch)

Hashes below are calculated from the exact UTF-8 file contents. The UI and LVGL configuration hashes are identical before and after preparation.

| File | Base #332 SHA-256 | Prepared SHA-256 | Status |
|---|---|---|---|
| `src/main.cpp` | `adbdb448234785cd72873d9a8f307bf65a7be11ed25aea41335e259333ae5b88` | `46f70ca2f8c0fe69ad4178158e8842f175a5a4aa7e213a7d3b6dc2f50d2f2efa` | Modified: display diagnostics and phase selection |
| `src/net.cpp` | `87719270a9bb600b95d92dd999ef1c6f975380d6411b2127848f235e52fefa27` | `4a50f804f357d8a27f6813a4fa53db886cf6ebe69ec2ea7c2ea2be040bd07e22` | Modified: load preferences without starting Wi-Fi |
| `include/panel_net.h` | `5c5581d47f99e5729f733fd8168d318624653d33ee740ce7d89e2701243e33c0` | `41adc3997466ba6517d6789c0a769639654a012cf587835180659b4c5dbea69a` | Modified: optional Wi-Fi startup argument |
| `platformio.ini` | `ceb677e1d3899d5b78e749ee0b3cbab2641d35420db23139dd94375fd743bb3c` | `5cd4b872cfcd66a63ae7c274e154762b60c87153593e63a301c3ba819aba537f` | Modified: diagnostic firmware version label only |
| `src/ui.cpp` | `483856d677f5db0fe8232b8920f11b14a0f9f2a081a33c6e837342c4cae216bd` | `483856d677f5db0fe8232b8920f11b14a0f9f2a081a33c6e837342c4cae216bd` | Unchanged |
| `include/lv_conf.h` | `6ed039ffdecc36afddf66dbb44a44553db4bdd31dbababb0e2c1fee8743549f7` | `6ed039ffdecc36afddf66dbb44a44553db4bdd31dbababb0e2c1fee8743549f7` | Unchanged |
| `sdkconfig.defaults` | `9bdb7043170357d22f37a5f47ae0ca8523d5b1b5a52b6d3fb58dd175529c2328` | `9bdb7043170357d22f37a5f47ae0ca8523d5b1b5a52b6d3fb58dd175529c2328` | Unchanged |

## Build and test status

This branch was prepared but has not been built, flashed, or tested on hardware. Do not treat source preparation as a successful firmware build or a screen fix.
