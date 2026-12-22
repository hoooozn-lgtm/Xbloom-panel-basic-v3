# Third-party notices

## xbloom-py — https://github.com/Alshekhi/xbloom-py
The xBloom BLE protocol implementation in src/xbloom_protocol.cpp is ported from xbloom-py.

```
MIT License

Copyright (c) 2026 Mansour Alshekhi

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## Elecrow CrowPanel examples
Display/touch bring-up (src/main.cpp, include/LovyanGFX_Driver.h) is adapted to Elecrow CrowPanel Basic 5.0 V3.0 (DIS07050H), using the manufacturer reference: https://github.com/Elecrow-RD/CrowPanel-5.0-HMI-ESP32-Display-800x480

## Fonts
- Noto Sans Arabic: SIL Open Font License 1.1; original notice and license are retained in `src/fonts/NOTO-SANS-ARABIC-OFL.txt`. The build pins the Google Fonts source revision and generates size-specific LVGL C fonts.
- Cairo: the old license file is retained for historical attribution only; Cairo is no longer used by the active build.
- Inter: SIL Open Font License 1.1; original notice and license are retained in `src/fonts/`.
- The Noto Sans Arabic license file is retained for attribution/history; the active font-generation script currently uses Cairo.

## Libraries
LVGL (MIT), LovyanGFX (FreeBSD), NimBLE-Arduino (Apache-2.0), Arduino-ESP32 (LGPL-2.1), ArduinoJson (MIT).
