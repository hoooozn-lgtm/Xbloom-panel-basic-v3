# Arabic / English localization audit

Branch: `feature/bilingual-ar-en`
Baseline: build 29, commit `0cb80fe9af0b9374088683a4d610ceb93dd8b1ab`
Audit commit: documentation only; no firmware source changed.

## Findings

- `src/ui.cpp` contains the main visible interface strings. It currently uses the Inter font family and the password/text-entry screen creates LVGL's built-in keyboard.
- `include/lv_conf.h` does not currently enable LVGL BiDi or Arabic/Persian character support.
- `src/main.cpp` contains diagnostic/log strings, not interface copy.
- `src/net.cpp` contains a separate browser-based firmware-update page. Its user-facing HTML copy also needs localization if the language requirement covers that page.
- `src/cloud.cpp` and `src/ble_link.cpp` contain a mixture of protocol/API fields, diagnostics, and a small number of user-visible error strings. Protocol keys and wire values must not be translated.

## UI strings found in src/ui.cpp

These are literal strings found in the current UI source. They are candidates for translation unless classified as protected terminology below. Format placeholders and embedded newlines must be preserved exactly.

### Navigation, settings, account, and Wi-Fi

- No favorites yet
- Connecting
- Grinder
- Brewer
- Scale
- Favorite Recipes
- Not saved to account
- Recipes saved from share links appear here.
- Sign in under Settings to bring in your recipes.
- My Recipes
- +  New
- Created
- Shared
- Starter
- Settings
- CONNECTION
- Software update
- xBloom account
- Recipes
- Sync now
- SCREEN
- Clock when idle
- Sleep after
- 1 min / 3 min / 5 min / 10 min / Never
- Clock colour
- White / Blue / Brown
- Off at night (11 PM-6 AM)
- ABOUT
- Machine
- Not connected
- Not signed in
- Syncing...
- Synced %s
- Looking for networks...
- No networks found
- Secured
- Open
- Choose your network from the list.
- Connected\n%s
- Connecting...
- Wrong password. Tap the network to try again.
- Network not found. Is it in range?
- Forget network
- Scan again
- Show
- Hide
- Join
- Join "%s"
- Password
- Wireless update is disabled on this 4MB Flash build.
- Install firmware over USB from a computer.
- OTA requires a second app slot, which does not fit this firmware.
- Installed version %s
- Wi-Fi settings
- Off
- Wrong Wi-Fi password
- Scanning...
- Home Wi-Fi

### Brewing, recipes, and recipe editor

- Place your cup
- The recipe is loaded on the machine.\nPut your cup on the scale, then start.
- Cancel
- Brew
- POURS
- %.0fml
- START
- Pours
- Bloom
- Dose
- Grind Size
- RPM
- Water
- Time
- LOADING
- READY
- STARTING
- PAUSE
- RESUME
- BUSY
- Not connected to the xBloom
- Bluetooth command queue is busy
- Another recipe is on the machine
- Espresso
- Moka Pot
- Pourover\nCoffee Maker
- French Press
- Cold Brew
- Grind size
- Level
- Grinder Speed
- Volume
- Temperature
- Flow rate
- Centered
- Circular
- Spiral
- Delete
- Untitled
- Saved on the panel. Sign in to save it to your account too.
- Edit recipe
- Save
- Delete recipe?
- It will also be deleted from your xBloom account.
- It will be removed from the panel.
- Recipe name
- Name
- Done
- Other
- Tea
- Wait after
- Agitate before
- Agitate after
- Remove this pour
- New recipe
- not yet
- %d created  |  %d shared\nLast synced %s%s
- (syncing...)
- %d pours  |  %.0f ml
- Your coffee
- Command failed

### Sign-in and account messaging

- Signing in...
- Sign in with your xBloom app email and password to bring your recipes to the panel.
- Edits sync both ways.
- Sign in
- Connect to Wi-Fi first (Settings > Wi-Fi)
- Email
- you@example.com
- Next
- xBloom password
- Sign out
- Sign out?
- Your account's recipes will be removed from the panel. Recipes made on the panel stay.
- The panel saves your password so it can sign in again by itself.
- Saved on the panel, but not to your account: %s
- Couldn't delete it from your account: %s
- Searching
- Starting

## Protected terminology and values

Do not translate, transliterate, or alter these product names, brands, protocol names, units, or identifiers:

- xBloom
- xPod
- Omni
- AeroPress
- Bluetooth
- Wi-Fi
- RPM
- OTA
- USB
- Flash
- Settings (when used as a literal menu name in a path, use the approved localized menu label consistently; do not alter the underlying setting key)
- `%s`, `%d`, `%.0f` and all other printf-style format placeholders
- Recipe/device names and user-created recipe text

Potentially localized measurement labels (e.g. Water, Time, Temperature, Volume, Flow rate) must retain their units and numeric formatting. Do not translate API keys, JSON fields, BLE UUIDs, enum values, or network protocol payloads.

## Non-UI strings and boundaries

- `src/main.cpp`: serial diagnostics and internal state labels; keep technical diagnostics stable unless a deliberate diagnostic-localization requirement is added.
- `src/cloud.cpp`: API request/response keys, endpoint names, protocol payloads, and diagnostics. Do not translate these. Review only explicitly surfaced user-facing errors before exposing them in UI.
- `src/ble_link.cpp`: Bluetooth transport diagnostics and machine protocol behavior. Keep transport strings and protocol identifiers stable; map only UI-facing error codes to localized UI messages.
- `src/net.cpp`: browser firmware-update HTML includes user-visible strings such as “Choose the update file”, “Install update”, “Uploading...”, and failure/success messages. This is a separate localization surface and should be addressed after the on-device UI framework is established.

## Implementation constraints

1. Do not translate by blind global string replacement. Introduce stable translation keys / IDs and an explicit English/Arabic catalog.
2. Preserve every printf placeholder, its type, and its count in both languages.
3. Keep product names and protocol terms protected.
4. Use UTF-8 source and verify Arabic glyph coverage in the selected embedded font.
5. Validate shaping and BiDi separately for labels, multi-line text, mixed Arabic/Latin strings, numbers, punctuation, and text areas.
6. LVGL's built-in keyboard must not be assumed to provide Arabic input merely because Arabic labels render. A dedicated bilingual keyboard/input path needs explicit implementation and tests.
7. Test all screen layouts in both directions; changing text direction alone is not sufficient.
8. Do not flash the device until the user explicitly approves after source review, host tests, firmware build, and artifact inspection.

## Next engineering steps

1. Verify the exact LVGL 9.1 configuration macros and shaping/BiDi implementation used by this pinned dependency.
2. Select a license-compatible Arabic font with measured flash/RAM impact and complete glyph coverage.
3. Add translation catalog and lookup API with compile-time or host-side placeholder validation.
4. Add language preference persistence and direction-aware layout helpers.
5. Replace UI literals incrementally by stable keys, then implement the bilingual keyboard.
6. Run host tests first, then one firmware CI build after the code batch is complete.
