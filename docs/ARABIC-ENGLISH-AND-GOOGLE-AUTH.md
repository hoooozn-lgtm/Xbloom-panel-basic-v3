# Arabic/English UI and xBloom social sign-in

Development branch: `feature/arabic-english-social-login`

## Implemented foundation

- Added a small persistent language-preference service in `panel_language.h/.cpp`.
- English is the safe first-boot default.
- The selected language is stored in a dedicated Preferences namespace (`panel_ui`), separate from the xBloom account credentials and network settings.
- The service does not alter display, BLE, Wi-Fi, recipe, or cloud-login code.

## Arabic UI work still required

The current UI in `src/ui.cpp` uses many literal English strings. Existing bundled Inter font assets are not an Arabic font, and `include/lv_conf.h` does not enable an Arabic shaping/bidi layer.

Before exposing an Arabic switch in the UI, the implementation must:
1. Select and bundle a compact Arabic-capable font covering the required glyphs.
2. Add Arabic shaping and bidirectional text handling compatible with LVGL 9.1 (including mixed Arabic/Latin labels and numbers).
3. Introduce translation keys rather than translating isolated labels ad hoc.
4. Apply RTL-aware alignment/navigation where appropriate.
5. Verify firmware size, internal RAM/PSRAM use, and visual output on the actual CrowPanel V3.0.

The preference service is only the persistence foundation; it does not claim that Arabic rendering or full translation is complete.

## Google sign-in investigation

The current `src/cloud.cpp` implements the unofficial xBloom email/password endpoint `tMemberLogin.thtml` and stores the resulting xBloom `memberId` and `token`. There is no Google OAuth, authorization-code exchange, device authorization, or social-token-to-xBloom-session exchange in the current firmware.

A Google ID token alone is not an xBloom session. Do not send Google credentials to the panel or invent an exchange endpoint. Implementation is gated on identifying the mobile app's actual social-login flow and the server-side exchange that returns the xBloom session. Until then, retain the existing email/password path unchanged.

## Safety constraints

- Work only on this development branch.
- Do not change the stable branch or display timing/touch/BLE/Wi-Fi behavior.
- Do not add nonfunctional social-login buttons.
- Do not store Google passwords or log access/session tokens.
