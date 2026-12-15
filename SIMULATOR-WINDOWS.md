# تشغيل محاكي واجهة xBloom على Windows بدون الشاشة

هذا المحاكي يعرض واجهة البرنامج على الكمبيوتر بدقة 800x480 باستخدام LVGL 9.1.0. وهو يحاكي أحداث BLE تجريبيًا؛ لا يتصل فعليًا بماكينة xBloom ولا يختبر اللمس أو تعريف الشاشة.

## المتطلبات
- Windows 10/11 64-bit
- Git for Windows
- CMake 3.16 أو أحدث
- مترجم C/C++ يدعمه CMake: Visual Studio 2022 مع Desktop development with C++، أو MinGW-w64 مضبوط في PATH
- اتصال إنترنت أول مرة لتنزيل LVGL وArduinoJson

## التشغيل
1. فك ضغط المشروع كاملًا في مجلد عادي.
2. افتح PowerShell داخل المجلد الرئيسي الذي يحتوي `platformio.ini`.
3. نفّذ:

```powershell
Set-ExecutionPolicy -Scope Process Bypass
.\tools\prepare-and-run-simulator.ps1
```

4. عند النجاح ستجد الصور الناتجة داخل `sim-output`، ومنها `1_home.ppm` و`2_recipes.ppm` و`9_settings.ppm`.

## محاكاة شاشات إضافية
بعد نجاح البناء، من PowerShell داخل مجلد `sim-output` شغّل الملف التنفيذي مع وسيط:

```powershell
..\sim-build\sim.exe detail
..\sim-build\sim.exe settings
..\sim-build\sim.exe anim
```

قد يكون الملف التنفيذي داخل `sim-build\Release\sim.exe` حسب نوع المترجم.

## حدود الاختبار
- نجاح المحاكي يعني أن كود الواجهة أمكن بناؤه وتشغيله على الكمبيوتر فقط.
- أحداث BLE وWi-Fi في المحاكي بدائل اختبارية، وليست اتصالًا حقيقيًا.
- هذا لا يثبت أن Firmware مناسب لفلاش 4MB، ولا يختبر RGB أو اللمس أو PCA9557 أو الإضاءة الخلفية على CrowPanel Basic V3.0.
