#pragma once

namespace wifitools {

struct SystemDisplayInfo {
    bool hasUiScale = false;
    double uiScale = 1.0;            // 0.75 ~ 2.0，0.05 步长
    int dpi = 96;

    bool hasTextScale = false;
    int textScalePercent = 100;       // 原始百分比，如 140 代表 140%
    int fontSizeDelta = 0;            // -3 ~ +6
};

class SystemDisplayUtils {
public:
    /// 检测当前系统的显示缩放和文本大小
    static SystemDisplayInfo detectSystemDisplay();

    /// DPI 转 UI 缩放比例（以 96 为 1.0，0.05 步长对齐，clamp 到 [0.75, 2.00]）
    static double dpiToUiScale(int dpi);

    /// 系统文本缩放百分比转字号增量（基准 12px，超出 100% 的部分折算为增量，clamp 到 [-3, 6]）
    static int textScalePercentToFontDelta(int percent);
};

} // namespace wifitools

