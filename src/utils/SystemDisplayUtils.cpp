#include "SystemDisplayUtils.h"

#include <algorithm>
#include <cmath>

#include <QGuiApplication>
#include <QScreen>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace wifitools {

double SystemDisplayUtils::dpiToUiScale(int dpi)
{
    if (dpi <= 0)
        return 1.0;
    const double raw = static_cast<double>(dpi) / 96.0;
    // 对齐到 0.05 步长
    const double rounded = std::round(raw * 20.0) / 20.0;
    return std::clamp(rounded, 0.75, 2.00);
}

int SystemDisplayUtils::textScalePercentToFontDelta(int percent)
{
    // 缓和换算比例：系统文本缩放（如 140%）映射为紧凑型 UI 适宜的字号增量（140% -> +2px，150% -> +3px）
    const double delta = 6.0 * (static_cast<double>(percent) - 100.0) / 100.0;
    const int rounded = static_cast<int>(std::round(delta));
    return std::clamp(rounded, -3, 6);
}

SystemDisplayInfo SystemDisplayUtils::detectSystemDisplay()
{
    SystemDisplayInfo info;

#ifdef Q_OS_WIN
    // 1. 读取系统 DPI
    int detectedDpi = 0;
    HMODULE user32 = ::GetModuleHandleW(L"user32.dll");
    if (user32) {
        using GetDpiForSystemFn = UINT(WINAPI*)();
        auto fn = reinterpret_cast<GetDpiForSystemFn>(::GetProcAddress(user32, "GetDpiForSystem"));
        if (fn) {
            UINT dpi = fn();
            if (dpi > 0)
                detectedDpi = static_cast<int>(dpi);
        }
    }

    if (detectedDpi <= 0) {
        // 尝试从注册表读取 AppliedDPI
        DWORD regDpi = 0;
        DWORD size = sizeof(regDpi);
        DWORD type = 0;
        LSTATUS status = ::RegGetValueW(
            HKEY_CURRENT_USER,
            L"Control Panel\\Desktop\\WindowMetrics",
            L"AppliedDPI",
            RRF_RT_REG_DWORD,
            &type,
            &regDpi,
            &size);
        if (status == ERROR_SUCCESS && regDpi > 0) {
            detectedDpi = static_cast<int>(regDpi);
        }
    }

    if (detectedDpi <= 0) {
        // 降级尝试 GetDeviceCaps
        HDC hdc = ::GetDC(nullptr);
        if (hdc) {
            int capsDpi = ::GetDeviceCaps(hdc, LOGPIXELSX);
            ::ReleaseDC(nullptr, hdc);
            if (capsDpi > 0)
                detectedDpi = capsDpi;
        }
    }

    if (detectedDpi > 0) {
        info.hasUiScale = true;
        info.dpi = detectedDpi;
        info.uiScale = dpiToUiScale(detectedDpi);
    }

    // 2. 读取系统文本大小 (TextScaleFactor: 100 ~ 225)
    DWORD textFactor = 100;
    DWORD textSize = sizeof(textFactor);
    DWORD textType = 0;
    LSTATUS textStatus = ::RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Accessibility",
        L"TextScaleFactor",
        RRF_RT_REG_DWORD,
        &textType,
        &textFactor,
        &textSize);
    if (textStatus == ERROR_SUCCESS && textFactor >= 100 && textFactor <= 300) {
        info.hasTextScale = true;
        info.textScalePercent = static_cast<int>(textFactor);
        info.fontSizeDelta = textScalePercentToFontDelta(static_cast<int>(textFactor));
    }
#endif

    // 若 Windows API 未能取得 DPI，从 Qt QScreen 兜底
    if (!info.hasUiScale) {
        if (const auto* screen = QGuiApplication::primaryScreen()) {
            const qreal dpi = screen->logicalDotsPerInch();
            if (dpi > 0.0) {
                info.hasUiScale = true;
                info.dpi = static_cast<int>(std::round(dpi));
                info.uiScale = dpiToUiScale(info.dpi);
            }
        }
    }

    return info;
}

} // namespace wifitools

