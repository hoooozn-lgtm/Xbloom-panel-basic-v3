# xBloom Panel — CrowPanel Basic 5.0 V3.0

واجهة مستقلة للتحكم في ماكينة **xBloom Studio** باستخدام شاشة **Elecrow CrowPanel Basic 5.0 V3.0 (DIS07050H)**.

يعمل المشروع على متحكم ESP32-S3، ويوفر واجهة للتحكم بالماكينة وإدارة الوصفات والاتصال بالشبكة والمزامنة السحابية.

## حالة المشروع

**الإصدار المستقر الحالي: v3.3.1**

- Build #395: تم اختباره بنجاح على الجهاز الفعلي.
- Build #397: اكتمل بنجاح عبر GitHub Actions، ثم اختُبر على الجهاز الفعلي وتم التأكد من عمله.
- تم دمج تحديثات الفرع المستقر في الفرع الرئيسي `main`.
- تم نشر الإصدار الرسمي `v3.3.1` على GitHub.

## Hardware

- **Display:** Elecrow CrowPanel Basic 5.0 V3.0 (DIS07050H)
- **Resolution:** 800 × 480
- **MCU:** ESP32-S3-WROOM-1-N4R8
- **Flash:** 4MB
- **PSRAM:** 8MB OPI
- **Touch Controller:** GT911
- **Connectivity:** Wi-Fi and Bluetooth Low Energy (BLE)

## حالة نقل الشاشة

- تم ضبط تعريف RGB على أرجل وتوقيت شاشة Basic 5.0 V3.0 وفق مرجع Elecrow.
- تم نقل I2C إلى GPIO19/20 وإضافة تسلسل PCA9557 الخاص بإصدار V3.0.
- تم نقل الإضاءة الخلفية إلى PWM على GPIO2 (فعّال بالمستوى العالي).
- تم ضبط متحكم اللمس GT911 على I2C الجديد.
- تم الحفاظ على وظائف واجهة xBloom والاتصال BLE وWi-Fi والوصفات.

## Features

- التحكم والتفاعل مع ماكينة xBloom Studio.
- إدارة الوصفات ومزامنتها.
- الاتصال عبر Wi-Fi وBluetooth Low Energy (BLE).
- المزامنة السحابية.
- واجهة باللغتين العربية والإنجليزية.
- واجهة لمس مخصصة لشاشة CrowPanel Basic V3.0.

## الذاكرة والتحديثات

- ذاكرة Flash على اللوحة بسعة 4MB، وذاكرة PSRAM بسعة 8MB OPI.
- يستخدم جدول التقسيم الحالي قسم تطبيق واحد باسم `factory`؛ لذلك لا يتوفر تحديث OTA أو رجوع تلقائي بين نسختين وفق هذا التقسيم.
- التحديث الحالي يتم عبر USB باستخدام Firmware المطابق لشاشة CrowPanel Basic V3.0.
- ملف التحديث القديم `xbloom-panel-3.3.2.1-update.bin` الخاص ببنية سابقة وحجمه نحو 3.08MB هو مؤشر للمقارنة فقط، وليس دليلاً على توافقه مع هذه الشاشة أو مع البناء الحالي.
- لا تستخدم ملفات BIN القديمة الخاصة ببنية Advance على شاشة Basic V3.0.

## Firmware Download

الإصدار المستقر الحالي: **v3.3.1 — Build #397**

[صفحة الإصدار والتنزيل على GitHub](https://github.com/hoooozn-lgtm/Xbloom-panel-basic-v3/releases/tag/v3.3.1)

حمّل الملف `build-397-artifact.zip` من قسم Assets في صفحة الإصدار.

## البناء من المصدر

### المتطلبات

- Visual Studio Code
- PlatformIO
- بيئة pioarduino المحددة في `platformio.ini`

### أمر البناء

```sh
pio run -e crowpanel-basic-50-v3
```

إعدادات البناء الحالية تستخدم `esp32-s3-devkitc-1` كقاعدة PlatformIO، مع Flash بحجم 4MB ونمط ذاكرة `dio_opi` وجدول التقسيم `partitions-basic-v3.csv`.

## Repository

[GitHub — Xbloom-panel-basic-v3](https://github.com/hoooozn-lgtm/Xbloom-panel-basic-v3)

## License

MIT License.
