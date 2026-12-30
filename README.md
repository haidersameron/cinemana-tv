# Cinemana C (LG webOS 5.6 Native App)

تطبيق **سينمانا الأصلي (Native)** مكتوب بلغة **C + SDL2** لأجهزة تلفزيون **LG webOS 5.6** (ARMv7)، مع تشغيل فيديو عتادي مباشر عبر `uMediaClient`، وترجمة عربية مضبوطة بالتشكيل والاتجاه (RTL)، وواجهة سريعة وخفيفة للريموت والماجك بوينتر.

## التثبيت عبر Homebrew Channel

أضف رابط المستودع التالي داخل **Homebrew Channel ← Settings ← Add repository** على تلفزيون LG:

```
https://haidersameron.github.io/cinemana-tv/apps.json
```

- **معرّف التطبيق (App ID):** `com.cinemana.c`
- **الاسم على التلفزيون:** `Cinemana C`
- **التحميل المباشر (GitHub Pages):** https://haidersameron.github.io/cinemana-tv/Cinemana-C-1.1.1_arm.ipk
- **التحميل المباشر (GitHub Raw):** https://github.com/haidersameron/cinemana-tv/raw/main/releases/Cinemana-C-1.1.1_arm.ipk

## الإصدارات (Releases)

| الإصدار | الملف | أبرز المميزات |
| :--- | :--- | :--- |
| **Cinemana C 1.1.1** (الأحدث) | [`Cinemana-C-1.1.1_arm.ipk`](releases/Cinemana-C-1.1.1_arm.ipk) | واجهة **Origin Liquid Glass** الكاملة بجميع الشاشات (الشريط الزجاجي بدون بروز مستطيل وظلال ناعمة من 4 طبقات، صفحة التفاصيل، البحث، الإعدادات، المشغّل الزجاجي، وبطاقات Unfold بملخص 24px)، خط بوسترات فائق السرعة بدون وميض (`libturbojpeg` NEON + كاش قرصي + 6 خيوط + إعادة محاولة تلقائية مع حذف الملفات التالفة وتنظيف غير متزامن عند الإقلاع)، إغلاق فوري آمن (<50ms) عبر إلغاء طلبات `libcurl` وإبطال عدادات التسلسل، فصل تسلسل إعادة محاولة البث عن تسلسل الترجمة، تقليص استهلاك الـ Stack بمقدار ~250KB، وتخميد تمرير مستقل عن معدل الإطارات. |
| **Cinemana C 1.1.0** | [`Cinemana-C-1.1.0_arm.ipk`](releases/Cinemana-C-1.1.0_arm.ipk) | واجهة **Origin Glass & Unfold UI** الجديدة: شريط علوي زجاجي عائم من 3 كبسولات (`الرئيسية`، `البحث`، `الإعدادات`) مع مؤشر منزلق، بطاقات Unfold سينمائية قابلة للتمدد بزوايا مقصوصة بدقة وخلفية ضبابية (`96x54` Frosted Blur) وإضاءة محيطية ديناميكية (`HSL`) وملخص فوري للقصة مع منع سباق البيانات وتسريب الذاكرة، فلتر اهتزاز الماجك ريموت ومنع تكرار ضغطات `Click/OK`، وسحب سلس لشريط التقدم بسرعة 60 FPS مع تثبيت التقديم مرة واحدة عند الإفلات. |
| **Cinemana C 1.0.1** | [`Cinemana-C-1.0.1_arm.ipk`](releases/Cinemana-C-1.0.1_arm.ipk) | إصلاح النقر على شريط التقدم + إضافة السحب السلس (`Drag Scrubbing`) بالماجك ريموت: إصلاح قراءة مدة الفيديو المتداخلة في webOS Luna (`sourceInfo.programInfo[0].duration`) وفحص وجود مفاتيح الأحداث (`{"seekDone":{}}`/`{"playing":{}}`) مع منع تجمّد `VIDEO_STATE_SEEKING` وسجل تشخيصي للتقديم، وحساب نسبة التقديم من `pui_timeline_hit_rect()` مع معاينة فورية للوقت أثناء السحب وتثبيته عند الإفلات. |
| **Cinemana C 1.0.0** | [`Cinemana-C-1.0.0_arm.ipk`](releases/Cinemana-C-1.0.0_arm.ipk) | الإصدار النهائي المستقر (`com.cinemana.c`): إصلاح تقييم الدقات غير القياسية (`360p`/`540p`/`1440p`) وفحص حدود فهرس المواسم، حماية `uMediaServer` من تجمّد التقديم المتسارع وتمرير تحديث نافذة الفيديو للخيط الرئيسي مع قفل `g_bus_lock`، حماية `http.c` من سباق الإغلاق وتقييد بروتوكولات إعادة التوجيه بـ HTTP/HTTPS، منع قنابل فك ضغط البوسترات وإلغاء polling عبر `pthread_cond_t`، دعم الإيموجي رباعي البايت في البحث والاقتطاع الآمن لـ UTF-8، فحص أوسع لوسوم الترجمة ودعم التوقيت بدون ميلي ثانية، تسريع رسم النصوص العربية بالكاش قبل التشبيك وظل قابل للفصل (2-pass)، وطرد LRU لكاش الأشكال الدائرية. |

## هيكل المشروع

- `src/` — الكود المصدري الكامل بلغة C (`-std=gnu11`):
  - `main.c` — حلقة الأحداث، خيوط الشبكة، التمرير اللانهائي، وكاش البوسترات (`pthread_cond_t`).
  - `catalog.h` / `catalog.c` — القوائم القابلة للنمو (`CatalogList`) وتجميع المواسم والحلقات ومحللات بيانات API.
  - `settings.h` / `settings.c` — حفظ واسترجاع إعدادات التطبيق محلياً بشكل ذري.
  - `home_ui.h` / `home_ui.c` — القائمة الجانبية (الرئيسية، البحث، الإعدادات)، الرئيسية، الشبكات، والتفاصيل.
  - `player_ui.h` / `player_ui.c` — واجهة المشغّل (1080p بتقنية SDF، كاش دوائر LRU، درج الحلقات والجودة والترجمة).
  - `video_webos.h` / `video_webos.c` — تشغيل الفيديو العتادي عبر webOS `uMediaServer` وقفل Luna الآمن للخيوط.
  - `subtitles.h` / `subtitles.c` — تحميل وتحليل ورسم الترجمة (SRT / VTT / ASS / CP1256).
  - `arabic.h` / `arabic.c` و `text.h` / `text.c` — تشبيك الحروف العربية، BiDi، واقتطاع UTF-8 الآمن، ورسم الخطوط بـ `stb_truetype`.
  - `search_fuzzy.h` / `search_fuzzy.c` — تطبيع النصوص العربية والإنجليزية والبحث المتسامح مع الأخطاء.
  - `progress.h` / `progress.c` — حفظ تقدم المشاهدة وسجل متابعة المشاهدة.
  - `http.h` / `http.c` — عميل HTTP/TLS مقيد بـ HTTP/HTTPS مع إعادة استخدام الاتصالات وشهادات CA المدمجة.
- `assets/` — خطوط Noto Sans Arabic، أيقونات التطبيق، وشهادات `cacert.pem`.
- `scripts/` — سكربت البناء المتقاطع (`build-arm.sh`)، مولد مستودع Homebrew (`build-hbchannel-repo.py`)، واختبارات المضيف (`test-native.c`).
- `releases/` — حزم الـ IPK الجاهزة للتثبيت على تلفزيون LG webOS.
- `docs/` — مستودع Homebrew Channel المنشور عبر GitHub Pages.

## البناء والاختبار

```bash
# بناء حزمة ARMv7 IPK لتلفزيون LG webOS 5.6
bash scripts/build-arm.sh
```
