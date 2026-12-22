# xBloom Panel — CrowPanel Basic 5.0 V3.0

مشروع مجتمعي غير رسمي لتشغيل واجهة والتحكم بماكينة **xBloom Studio** عبر شاشة **Elecrow CrowPanel Basic 5.0 V3.0 (DIS07050H)**.

## العتاد المستهدف

- MCU: ESP32-S3-WROOM-1-N4R8.
- Flash: 4 MB.
- PSRAM: 8 MB OPI.
- LCD: RGB 800×480، متحكّما ILI6122/ILI5960.
- Touch: GT911 عبر I²C على GPIO19/20، مع PCA9557 على العنوان 0x18 لإدارة Reset/INT في V3.0.
- Backlight: GPIO2 إلى مدخل EN في مشغل LED MT9201، فعّال بالمستوى العالي.
- مصدر الطاقة الموصى به من Elecrow: 5V/2A.

> هذا المستودع يستهدف Basic V3.0 فقط. لا تستخدم Firmware أو إعدادات Advance أو الإصدارات V1/V2 على هذه اللوحة.

## حالة التطوير

المشروع في مرحلة تثبيت العتاد والواجهة. نجاح GitHub Actions يثبت قابلية البناء والاختبارات البرمجية المحددة فقط؛ لا يثبت وحده خلو الشاشة الفعلية من الوميض أو التمزق أو عيوب اللمس. لا تُعلن نسخة Release مستقرة قبل اجتياز اختبارات العتاد الموضحة أدناه.

## تهيئة الشاشة واللمس والإضاءة

التوصيلات والتسلسل مستندان إلى مثال Elecrow الرسمي ومرجع V3.0:

1. تهيئة I²C على GPIO19/20.
2. تنفيذ تسلسل PCA9557 الخاص بـ V3.0 لخفض TP_RESET ثم تحريره وتحويل TP_INT إلى دخل.
3. إبقاء الإضاءة الخلفية مطفأة أثناء تشغيل RGB LCD وتهيئة LVGL.
4. تهيئة GT911 بعد تهيئة LCD وLVGL.
5. إنشاء إطاري RGB565 في PSRAM، ثم إظهار الإضاءة بعد تجهيز أول إطار واجهة.

إعدادات RGB الحالية: 800×480، RGB565، توقيت H=8/4/43 وV=8/4/12، وPCLK مطابق للمرجع الرسمي 15 MHz. يفعّل البناء أيضاً PSRAM XIP حتى يبقى كاش الذاكرة الخارجية متاحاً أثناء عمليات الكتابة إلى Flash/NVS، ويثبت حجم خط D-Cache عند 64 بايت المطلوب لوضع Bounce Buffer. يوجد فحص ترجمة يمنع بناء Firmware إذا غاب أي من هذين الإعدادين. يستخدم مسار RGB إطارين كاملين في PSRAM ومحاذاة نقل 64 بايت، مع مخزني DMA مؤقتين يغطيان 10 سطور لكل منهما (32 KB إجمالاً في الذاكرة الداخلية)، وهو خط الأساس الذي توصي به Espressif. يعمل ISR داخل IRAM، مع إبقاء Wi-Fi/lwIP خارج PSRAM لتقليل تنافس عرض النطاق مع DMA. لا نفرض إعادة تشغيل GDMA عند كل VSYNC؛ نفعّلها فقط إذا أثبتت قياسات العتاد الحاجة إليها. يظل اختبار الضغط على نفس اللوحة مطلوباً للتحقق من ثبات DMA وPSRAM مع Wi-Fi وBLE وعمليات الذاكرة.

يستخدم GPIO2 إشارة PWM بتردد 25 kHz، مع تحكم محفوظ في السطوع من إعدادات الشاشة (25/50/75/100%، الافتراضي 75%). مستوى الخمول يخفض السطوع إلى 50% من اختيار المستخدم، ووضع الساعة إلى 28% منه. مشغل MT9201 يدعم PWM غير المرشح ضمن 20 kHz–1 MHz وفق ورقة بياناته. إذا لم تتوفر LEDC، يرجع البرنامج إلى تشغيل/إطفاء رقمي؛ في هذه الحالة لن تعمل درجات التعتيم اليدوية ويظهر تحذير في السجل.

تظهر سجلات التشخيص الدورية عدد VSYNC خلال خمس ثوانٍ، ومهل انتظار VSYNC، وأخطاء تبديل الإطار، واستهلاك الذاكرة. عند انخفاض معدل VSYNC أو ظهور أخطاء جديدة يطلب البرنامج إعادة مزامنة GDMA عند VSYNC، مع حد زمني لمنع تكرار إعادة التشغيل. يجب مراقبة هذه العدادات خلال اختبار الضغط، خصوصاً أثناء حفظ إعدادات Wi-Fi والحساب والوصفات. استخدمها عند التحقيق في التمزق أو الخطوط المتقطعة.

## العربية والإنجليزية

- اللغتان المدعومتان في الواجهة ولوحة المفاتيح: العربية والإنجليزية فقط.
- لوحة المفاتيح العربية لها تخطيط مخصص بلا مفاتيح مكررة، ويشمل الهمزات الشائعة (أ، إ، ئ، ؤ، ء). يختبر CI وجود جميع المفاتيح وعدم تكرارها.
- العربية تستخدم اتجاه RTL، والإنجليزية LTR.
- LVGL 9.1 يقوم بتشكيل الحروف العربية إلى Presentation Forms.
- مولّد الخطوط يتحقق من المحارف الأساسية والتشكيل وعلامات التشكيل العربية وأشكال العرض التي ينتجها جدول LVGL 9.1 قبل السماح بإنشاء الخطوط.
- يوجد فحص وقت التشغيل يعرض تغطية Noto Sans Arabic الفعلية ويختبر عينات عربية بعد تشكيل LVGL. راجع سجل Serial الذي يبدأ بـ `[arabic-test]`.

## البناء

المتطلبات: Git، Python 3.11 أو أحدث، Node.js، وPlatformIO Core.

```sh
python -m pip install platformio==6.2.0 fonttools==4.69.1
npm install --global lv_font_conv@1.5.3
python scripts/generate_arabic_fonts.py
python scripts/check_arabic_keyboard.py
pio run -e crowpanel-basic-50-v3
```

ينفّذ GitHub Actions توليد الخطوط، وتجميع Firmware، واختبارات بروتوكول xBloom، والتحقق من حجم التطبيق مقابل قسم Flash، ثم يرفع artifact عند نجاح جميع الخطوات.

## الذاكرة والتحديث

Flash المتاحة 4 MB. يستخدم جدول التقسيم الحالي تطبيق factory واحداً وقسماً للملفات؛ لذلك OTA مع rollback غير مفعّل. التحديث الحالي يتم عبر USB باستخدام ملف Firmware المطابق للوحة Basic V3.0 فقط.

لا تستخدم ملف تحديث قديم أو Firmware مبنياً للوحة Advance.

## Security and privacy

Wi-Fi credentials and xBloom account credentials/session data are currently stored in ESP32 NVS so the panel can reconnect and synchronize automatically. This build does not enable ESP32 Secure Boot or Flash Encryption; physical access to the device/flash may therefore expose stored data. Treat the panel as a trusted personal device, do not expose it to untrusted networks, and do not publish serial logs containing account or network details. Production-grade credential protection requires a per-device provisioning process with Secure Boot and Flash Encryption enabled and tested.

The local HTTP firmware updater has been removed from this 4 MB single-slot build. No unauthenticated firmware-upload endpoint is started. Any future network updater must include image signature verification, authenticated access, and a partition/rollback design before it is enabled.

## اختبارات ما قبل Release

- [ ] تشغيل مستمر لمدة 24 ساعة مع Wi-Fi وBLE واتصال xBloom.
- [ ] فحص ثبات VSYNC وعدم ازدياد flush timeouts أو switch errors.
- [ ] اختبار خطوط الشاشة/التمزق أثناء التنقل والرسوم المتحركة وتحديث البيانات.
- [ ] اختبار PWM من 20% إلى 100% والتأكد من عدم وجود وميض مرئي أو صوتي.
- [ ] اختبار اللمس في الزوايا والحواف وبعد إعادة التشغيل.
- [ ] اختبار العربية: الأحرف المنفصلة والمتصلة، الهمزات، التشكيل، الأرقام، النص المختلط عربي/إنجليزي.
- [ ] اختبار حفظ اللغة وإعدادات الشاشة وإعادة تشغيل الطاقة.
- [ ] اختبار BLE وWi-Fi وتسجيل الدخول ومزامنة الوصفات مع عمليات كتابة الذاكرة.
- [ ] تسجيل إصدار اللوحة، مصدر الطاقة، إصدار Firmware، ونتيجة الاختبار الفعلي قبل نشر Release.

## المراجع الأساسية

- [Elecrow CrowPanel 5.0 Wiki](https://www.elecrow.com/wiki/esp32-display-502727-intelligent-touch-screen-wi-fi26ble-800480-hmi-display.html)
- [Elecrow official hardware examples and V3.0 schematic](https://github.com/Elecrow-RD/CrowPanel-5.0-HMI-ESP32-Display-800x480)
- [Espressif RGB LCD driver notes](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/peripherals/lcd/rgb_lcd.html)
- [LVGL 9.1 Arabic/Persian shaping source](https://github.com/lvgl/lvgl/blob/v9.1.0/src/misc/lv_text_ap.c)

