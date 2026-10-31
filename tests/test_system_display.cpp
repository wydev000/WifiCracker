#include <QtTest>
#include "../src/utils/SystemDisplayUtils.h"
#include "../src/config/AppConfig.h"

using namespace wifitools;

class TestSystemDisplay : public QObject {
    Q_OBJECT

private slots:
    void testDpiToUiScale() {
        // 标准 DPI
        QCOMPARE(SystemDisplayUtils::dpiToUiScale(96), 1.00);
        QCOMPARE(SystemDisplayUtils::dpiToUiScale(120), 1.25);
        QCOMPARE(SystemDisplayUtils::dpiToUiScale(144), 1.50);
        QCOMPARE(SystemDisplayUtils::dpiToUiScale(168), 1.75);
        QCOMPARE(SystemDisplayUtils::dpiToUiScale(192), 2.00);

        // 步长对齐与边界约束 (0.75 ~ 2.00)
        QCOMPARE(SystemDisplayUtils::dpiToUiScale(0), 1.00);
        QCOMPARE(SystemDisplayUtils::dpiToUiScale(-10), 1.00);
        QCOMPARE(SystemDisplayUtils::dpiToUiScale(50), 0.75);   // 低于 0.75 clamp 到 0.75
        QCOMPARE(SystemDisplayUtils::dpiToUiScale(300), 2.00);  // 高于 2.00 clamp 到 2.00
    }

    void testTextScalePercentToFontDelta() {
        // 100% -> 0px
        QCOMPARE(SystemDisplayUtils::textScalePercentToFontDelta(100), 0);
        // 120% -> 6 * 0.20 = 1.2 -> +1px
        QCOMPARE(SystemDisplayUtils::textScalePercentToFontDelta(120), 1);
        // 140% -> 6 * 0.40 = 2.4 -> +2px
        QCOMPARE(SystemDisplayUtils::textScalePercentToFontDelta(140), 2);
        // 150% -> 6 * 0.50 = 3.0 -> +3px
        QCOMPARE(SystemDisplayUtils::textScalePercentToFontDelta(150), 3);
        // 200% -> 6 * 1.00 = 6.0 -> +6px
        QCOMPARE(SystemDisplayUtils::textScalePercentToFontDelta(200), 6);
        // 50% -> clamp 到 -3px
        QCOMPARE(SystemDisplayUtils::textScalePercentToFontDelta(50), -3);
    }

    void testDetectSystemDisplay() {
        const auto info = SystemDisplayUtils::detectSystemDisplay();
        // 无论系统环境如何，uiScale 应该在合法范围内
        QVERIFY(info.uiScale >= 0.75 && info.uiScale <= 2.00);
        QVERIFY(info.fontSizeDelta >= -3 && info.fontSizeDelta <= 6);
    }

    void testAppConfigSystemDisplayProperties() {
        AppConfig config;
        // 属性可读
        QVERIFY(config.systemUiScale() >= 0.75 && config.systemUiScale() <= 2.00);
        QVERIFY(config.systemFontSizeDelta() >= -3 && config.systemFontSizeDelta() <= 6);

        // 手动改动
        config.setUiScale(0.85);
        config.setFontSizeDelta(-1);
        QCOMPARE(config.uiScale(), 0.85);
        QCOMPARE(config.fontSizeDelta(), -1);

        // 应用系统值
        config.applySystemDisplaySettings();
        if (config.hasSystemUiScale()) {
            QCOMPARE(config.uiScale(), config.systemUiScale());
        }
        if (config.hasSystemFontSizeDelta()) {
            QCOMPARE(config.fontSizeDelta(), config.systemFontSizeDelta());
        }
    }
};

QTEST_MAIN(TestSystemDisplay)
#include "test_system_display.moc"

