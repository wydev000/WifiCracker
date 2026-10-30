pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import WifiTools

/**
 * ThemeWindow — 独立、非模态、可拖拽移动的显示与主题调整窗口
 *
 * 特性：
 * 1. 窗口居中弹出于主窗口正中央，完全非模态，不阻塞主窗口操作，边调边看即时反馈
 * 2. 现代无边框圆角设计，鼠标按住窗口任意空白区域均可平滑拖动到桌面任意位置
 * 3. 适度加宽至 620px，所有设置一屏完整展开，无任何滚动条偏移或内容裁切
 * 4. 显式工程标尺刻度：字体大小（-3px ~ +6px 共 10 档）、缩放（75% ~ 200%，5% 细粒度）
 */
Window {
    id: winRoot
    objectName: "themeWindow"
    title: qsTr("显示与主题设置")
    width: 620
    height: 570
    minimumWidth: 560
    minimumHeight: 520
    transientParent: winRoot.mainWindow
    flags: Qt.Tool | Qt.FramelessWindowHint
    color: "transparent"

    required property var themeManager
    property var mainWindow: null

    // ── 独立窗口调色板：与主窗口保持一致，确保未显式自绘的通用控件也能自适应暗色 ──
    palette.window: winRoot.themeManager.surface
    palette.windowText: winRoot.themeManager.textPrimary
    palette.base: winRoot.themeManager.surfaceAlt
    palette.alternateBase: winRoot.themeManager.rowEven
    palette.text: winRoot.themeManager.textPrimary
    palette.button: winRoot.themeManager.surfaceAlt
    palette.buttonText: winRoot.themeManager.textPrimary
    palette.highlight: winRoot.themeManager.accent
    palette.highlightedText: "#FFFFFF"
    palette.placeholderText: winRoot.themeManager.textSecondary
    palette.mid: winRoot.themeManager.border

    function showFloating(targetWindow) {
        if (targetWindow) {
            winRoot.mainWindow = targetWindow;
            winRoot.transientParent = targetWindow;
            // 精确居中于父窗口正中央
            var targetX = targetWindow.x + Math.max(0, Math.round((targetWindow.width - winRoot.width) / 2));
            var targetY = targetWindow.y + Math.max(0, Math.round((targetWindow.height - winRoot.height) / 2));
            winRoot.x = targetX;
            winRoot.y = targetY;
        }
        winRoot.show();
        winRoot.raise();
        winRoot.requestActivate();
    }

    function toggleFloating(targetWindow) {
        if (winRoot.visible) {
            winRoot.hide();
        } else {
            showFloating(targetWindow);
        }
    }

    // ── 外壳：圆角卡片 + 描边 ──
    Rectangle {
        id: surface
        anchors.fill: parent
        radius: winRoot.themeManager.radiusLarge
        color: winRoot.themeManager.surfaceAlt
        border.color: winRoot.themeManager.border
        border.width: 1

        // ── 现代次级操作按钮：半透明圆角底色 + 极细边框，hover 悬停高亮强调色，自适应亮暗主题 ──
        component ThemeActionButton: Button {
            id: btnRoot
            hoverEnabled: true
            font.pixelSize: winRoot.themeManager.fontSize(11)
            implicitHeight: 24
            leftPadding: 10
            rightPadding: 10
            topPadding: 0
            bottomPadding: 0

            background: Rectangle {
                radius: winRoot.themeManager.radiusSmall
                color: {
                    if (btnRoot.down)
                        return winRoot.themeManager.surfaceHover;
                    if (btnRoot.hovered)
                        return winRoot.themeManager.fieldHover;
                    return winRoot.themeManager.fieldFill;
                }
                border.color: btnRoot.hovered ? winRoot.themeManager.accent : winRoot.themeManager.border
                border.width: 1
            }
            contentItem: Text {
                text: btnRoot.text
                font: btnRoot.font
                color: btnRoot.hovered ? winRoot.themeManager.textPrimary : winRoot.themeManager.textSecondary
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
        }

        // ── 全局空白拖拽层：按住任何无控件空白处均可自由拖拽窗口 ──
        MouseArea {
            id: backgroundDragArea
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
            onPressed: mouse => {
                if (mouse.button === Qt.LeftButton)
                    winRoot.startSystemMove();
            }
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // ════════════════════════════════════════════════
            // 1. 顶部自绘微标题栏（高 40px）
            // ════════════════════════════════════════════════
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 40
                radius: winRoot.themeManager.radiusLarge
                color: winRoot.themeManager.surface

                topLeftRadius: winRoot.themeManager.radiusLarge
                topRightRadius: winRoot.themeManager.radiusLarge
                bottomLeftRadius: 0
                bottomRightRadius: 0

                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.LeftButton
                    onPressed: mouse => {
                        if (mouse.button === Qt.LeftButton)
                            winRoot.startSystemMove();
                    }
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 10
                    spacing: 8

                    Text {
                        text: "🎨"
                        font.pixelSize: winRoot.themeManager.fontSize(15)
                    }
                    Text {
                        text: qsTr("显示与主题设置")
                        font.pixelSize: winRoot.themeManager.fontSize(13)
                        font.bold: true
                        color: winRoot.themeManager.textPrimary
                    }
                    Text {
                        text: qsTr("（拖拽窗口任何地方可移动）")
                        font.pixelSize: winRoot.themeManager.fontSize(11)
                        color: winRoot.themeManager.textSecondary
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                    }

                    Button {
                        implicitWidth: 32
                        implicitHeight: 28
                        hoverEnabled: true
                        background: Rectangle {
                            radius: winRoot.themeManager.radiusSmall
                            color: parent.hovered ? "#E81123" : "transparent"
                        }
                        contentItem: Text {
                            text: "✕"
                            font.pixelSize: winRoot.themeManager.fontSize(12)
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            color: parent.hovered ? "#FFFFFF" : winRoot.themeManager.textSecondary
                        }
                        onClicked: winRoot.hide()
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 1
                color: winRoot.themeManager.border
                opacity: 0.6
            }

            // ════════════════════════════════════════════════
            // 2. 主设置内容区（直接平铺，留白对称，无需滚动条）
            // ════════════════════════════════════════════════
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                ColumnLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 20
                    anchors.rightMargin: 20
                    anchors.topMargin: 14
                    anchors.bottomMargin: 14
                    spacing: 16

                    // ────────────────────────────────────────────
                    // 板块 1: 外观主题模式
                    // ────────────────────────────────────────────
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Text {
                            text: qsTr("外观主题模式")
                            font.pixelSize: winRoot.themeManager.fontSize(13)
                            font.bold: true
                            color: winRoot.themeManager.textPrimary
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            Repeater {
                                model: [
                                    { mode: 0, glyph: "🖥", label: qsTr("跟随系统") },
                                    { mode: 1, glyph: "☀", label: qsTr("亮色模式") },
                                    { mode: 2, glyph: "☾", label: qsTr("暗色模式") }
                                ]
                                Rectangle {
                                    id: modeItem
                                    required property var modelData
                                    Layout.fillWidth: true
                                    implicitHeight: 38
                                    radius: winRoot.themeManager.radiusMedium
                                    color: AppConfig.themeMode === modelData.mode
                                           ? winRoot.themeManager.surfaceHover
                                           : (modeArea.containsMouse ? winRoot.themeManager.fieldHover : winRoot.themeManager.fieldFill)
                                    border.color: AppConfig.themeMode === modelData.mode
                                                  ? winRoot.themeManager.accent
                                                  : winRoot.themeManager.border
                                    border.width: AppConfig.themeMode === modelData.mode ? 1.5 : 1

                                    MouseArea {
                                        id: modeArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            AppConfig.themeMode = modeItem.modelData.mode;
                                            AppConfig.saveDefault();
                                        }
                                    }

                                    RowLayout {
                                        anchors.centerIn: parent
                                        spacing: 8
                                        Text {
                                            text: modeItem.modelData.glyph
                                            font.pixelSize: winRoot.themeManager.fontSize(14)
                                            color: AppConfig.themeMode === modeItem.modelData.mode
                                                   ? winRoot.themeManager.accent
                                                   : winRoot.themeManager.textSecondary
                                        }
                                        Text {
                                            text: modeItem.modelData.label
                                            font.pixelSize: winRoot.themeManager.fontSize(12)
                                            font.bold: AppConfig.themeMode === modeItem.modelData.mode
                                            color: AppConfig.themeMode === modeItem.modelData.mode
                                                   ? winRoot.themeManager.accent
                                                   : winRoot.themeManager.textPrimary
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // ────────────────────────────────────────────
                    // 板块 2: 主题强调色（7 种颜色一览平铺）
                    // ────────────────────────────────────────────
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Text {
                                text: qsTr("主题强调色")
                                font.pixelSize: winRoot.themeManager.fontSize(13)
                                font.bold: true
                                color: winRoot.themeManager.textPrimary
                            }
                            Text {
                                text: "— " + winRoot.themeManager.currentColorPreset.name + (AppConfig.themeColor === 0 ? qsTr(" (默认)") : "")
                                font.pixelSize: winRoot.themeManager.fontSize(12)
                                font.bold: true
                                color: winRoot.themeManager.accent
                            }
                            Item { Layout.fillWidth: true }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            Repeater {
                                model: winRoot.themeManager.colorPresets
                                Rectangle {
                                    id: colorItem
                                    required property var modelData
                                    required property int index
                                    Layout.fillWidth: true
                                    implicitHeight: 60
                                    radius: winRoot.themeManager.radiusMedium
                                    color: AppConfig.themeColor === index
                                           ? winRoot.themeManager.surfaceHover
                                           : (colorArea.containsMouse ? winRoot.themeManager.fieldHover : winRoot.themeManager.fieldFill)
                                    border.color: AppConfig.themeColor === index
                                                  ? winRoot.themeManager.accent
                                                  : winRoot.themeManager.border
                                    border.width: AppConfig.themeColor === index ? 2 : 1

                                    MouseArea {
                                        id: colorArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            AppConfig.themeColor = colorItem.index;
                                            AppConfig.saveDefault();
                                        }
                                    }

                                    ColumnLayout {
                                        anchors.centerIn: parent
                                        spacing: 4

                                        Rectangle {
                                            Layout.alignment: Qt.AlignHCenter
                                            width: 26
                                            height: 26
                                            radius: 13
                                            color: colorItem.modelData.preview

                                            Text {
                                                anchors.centerIn: parent
                                                text: "✓"
                                                font.pixelSize: winRoot.themeManager.fontSize(12)
                                                font.bold: true
                                                color: "#FFFFFF"
                                                visible: AppConfig.themeColor === colorItem.index
                                            }
                                        }

                                        Text {
                                            Layout.alignment: Qt.AlignHCenter
                                            text: colorItem.modelData.name
                                            font.pixelSize: winRoot.themeManager.fontSize(11)
                                            font.bold: AppConfig.themeColor === colorItem.index
                                            color: AppConfig.themeColor === colorItem.index
                                                   ? winRoot.themeManager.accent
                                                   : winRoot.themeManager.textPrimary
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // ────────────────────────────────────────────
                    // 板块 3: 字体大小（范围扩大为 -3px ~ +6px，标尺刻度显式标绘）
                    // ────────────────────────────────────────────
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Text {
                                text: qsTr("字体大小微调")
                                font.pixelSize: winRoot.themeManager.fontSize(13)
                                font.bold: true
                                color: winRoot.themeManager.textPrimary
                            }
                            Rectangle {
                                radius: winRoot.themeManager.radiusSmall
                                color: winRoot.themeManager.surfaceHover
                                implicitHeight: 22
                                implicitWidth: fontBadge.implicitWidth + 14

                                Text {
                                    id: fontBadge
                                    anchors.centerIn: parent
                                    text: {
                                        for (var i = 0; i < winRoot.themeManager.fontSizeOptions.length; ++i) {
                                            if (winRoot.themeManager.fontSizeOptions[i].delta === AppConfig.fontSizeDelta)
                                                return winRoot.themeManager.fontSizeOptions[i].name;
                                        }
                                        return "0px";
                                    }
                                    font.pixelSize: winRoot.themeManager.fontSize(11)
                                    font.bold: true
                                    color: winRoot.themeManager.accent
                                }
                            }
                            Item { Layout.fillWidth: true }
                            ThemeActionButton {
                                text: qsTr("重置标准 (0px)")
                                onClicked: {
                                    AppConfig.fontSizeDelta = 0;
                                    AppConfig.saveDefault();
                                }
                            }
                        }

                        // 标尺与滑块组合卡片
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 70
                            radius: winRoot.themeManager.radiusMedium
                            color: winRoot.themeManager.fieldFill
                            border.color: winRoot.themeManager.border
                            border.width: 1

                            Item {
                                anchors.fill: parent
                                anchors.leftMargin: 20
                                anchors.rightMargin: 20
                                anchors.topMargin: 8
                                anchors.bottomMargin: 8

                                // 刻度竖线标尺（位于滑块上方，显式标尺画线）
                                Item {
                                    id: fontRulerBar
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    height: 14

                                    Repeater {
                                        model: winRoot.themeManager.fontSizeOptions.length
                                        Item {
                                            required property int index
                                            property real tickRatio: index / (winRoot.themeManager.fontSizeOptions.length - 1)
                                            property real tickX: tickRatio * fontRulerBar.width
                                            property bool isStandard: (index === 3) // 0px 是标准主刻度
                                            property bool isMajor: (index === 0 || index === 3 || index === 6 || index === 9)
                                            x: tickX - (isStandard ? 1.5 : (isMajor ? 1.0 : 0.5))
                                            y: isStandard ? 0 : (isMajor ? 2 : 4)
                                            width: isStandard ? 3 : (isMajor ? 2 : 1)
                                            height: isStandard ? 14 : (isMajor ? 11 : 8)

                                            Rectangle {
                                                anchors.fill: parent
                                                radius: 0.5
                                                color: isStandard ? winRoot.themeManager.accent
                                                                  : (index <= fontSlider.value ? winRoot.themeManager.accent : winRoot.themeManager.border)
                                            }
                                        }
                                    }
                                }

                                // 滑块
                                Slider {
                                    id: fontSlider
                                    objectName: "fontSlider"
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: fontRulerBar.bottom
                                    anchors.topMargin: 2
                                    height: 20
                                    from: 0
                                    to: winRoot.themeManager.fontSizeOptions.length - 1
                                    stepSize: 1
                                    snapMode: Slider.SnapAlways
                                    value: {
                                        for (var i = 0; i < winRoot.themeManager.fontSizeOptions.length; ++i) {
                                            if (winRoot.themeManager.fontSizeOptions[i].delta === AppConfig.fontSizeDelta)
                                                return i;
                                        }
                                        return 3;
                                    }
                                    onMoved: {
                                        var idx = Math.max(0, Math.min(Math.round(value), winRoot.themeManager.fontSizeOptions.length - 1));
                                        AppConfig.fontSizeDelta = winRoot.themeManager.fontSizeOptions[idx].delta;
                                        AppConfig.saveDefault();
                                    }

                                    background: Rectangle {
                                        x: fontSlider.leftPadding
                                        y: fontSlider.topPadding + (fontSlider.availableHeight - height) / 2
                                        width: fontSlider.availableWidth
                                        height: 4
                                        radius: 2
                                        color: winRoot.themeManager.border

                                        Rectangle {
                                            width: fontSlider.visualPosition * parent.width
                                            height: parent.height
                                            radius: 2
                                            color: winRoot.themeManager.accent
                                        }
                                    }

                                    handle: Rectangle {
                                        x: fontSlider.leftPadding + fontSlider.visualPosition * (fontSlider.availableWidth - width)
                                        y: fontSlider.topPadding + (fontSlider.availableHeight - height) / 2
                                        implicitWidth: 18
                                        implicitHeight: 18
                                        radius: 9
                                        color: fontSlider.pressed ? Qt.lighter(winRoot.themeManager.accent, 1.25) : winRoot.themeManager.surface
                                        border.color: winRoot.themeManager.accent
                                        border.width: 3

                                        Rectangle {
                                            anchors.centerIn: parent
                                            width: 6
                                            height: 6
                                            radius: 3
                                            color: winRoot.themeManager.accent
                                        }
                                    }
                                }

                                // 主刻度数值文字标签
                                Item {
                                    id: fontScaleLabels
                                    objectName: "fontScaleLabels"
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: 16

                                    Repeater {
                                        model: [
                                            { index: 0, text: "-3px" },
                                            { index: 1, text: "-2px" },
                                            { index: 2, text: "-1px" },
                                            { index: 3, text: "0px (默认)" },
                                            { index: 4, text: "+1px" },
                                            { index: 5, text: "+2px" },
                                            { index: 6, text: "+3px" },
                                            { index: 7, text: "+4px" },
                                            { index: 8, text: "+5px" },
                                            { index: 9, text: "+6px" }
                                        ]
                                        Item {
                                            required property var modelData
                                            property real tickRatio: modelData.index / (winRoot.themeManager.fontSizeOptions.length - 1)
                                            property real tickX: tickRatio * parent.width
                                            x: tickX - width / 2
                                            width: modelData.index === 3 ? 64 : 36
                                            height: parent.height

                                            Text {
                                                anchors.centerIn: parent
                                                text: modelData.text
                                                font.pixelSize: winRoot.themeManager.fontSize(10)
                                                font.bold: fontSlider.value === modelData.index || modelData.index === 3
                                                color: fontSlider.value === modelData.index ? winRoot.themeManager.accent
                                                                                            : (modelData.index === 3 ? winRoot.themeManager.textPrimary : winRoot.themeManager.textSecondary)
                                                horizontalAlignment: Text.AlignHCenter
                                            }

                                            MouseArea {
                                                anchors.fill: parent
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: {
                                                    fontSlider.value = modelData.index;
                                                    AppConfig.fontSizeDelta = winRoot.themeManager.fontSizeOptions[modelData.index].delta;
                                                    AppConfig.saveDefault();
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // ────────────────────────────────────────────
                    // 板块 4: 界面整体缩放（75% ~ 150%，步长 5% 精细刻度标尺）
                    // ────────────────────────────────────────────
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Text {
                                text: qsTr("界面整体缩放")
                                font.pixelSize: winRoot.themeManager.fontSize(13)
                                font.bold: true
                                color: winRoot.themeManager.textPrimary
                            }
                            Rectangle {
                                radius: winRoot.themeManager.radiusSmall
                                color: winRoot.themeManager.surfaceHover
                                implicitHeight: 22
                                implicitWidth: scaleBadge.implicitWidth + 14

                                Text {
                                    id: scaleBadge
                                    anchors.centerIn: parent
                                    text: Math.round(winRoot.themeManager.uiScale * 100) + "%"
                                    font.pixelSize: winRoot.themeManager.fontSize(11)
                                    font.bold: true
                                    color: winRoot.themeManager.accent
                                }
                            }
                            Item { Layout.fillWidth: true }
                            ThemeActionButton {
                                text: qsTr("缩小 5% (-)")
                                onClicked: {
                                    winRoot.themeManager.zoomOut();
                                    AppConfig.uiScale = winRoot.themeManager.uiScale;
                                    AppConfig.saveDefault();
                                }
                            }
                            ThemeActionButton {
                                text: qsTr("重置 100%")
                                onClicked: {
                                    winRoot.themeManager.resetZoom();
                                    AppConfig.uiScale = winRoot.themeManager.uiScale;
                                    AppConfig.saveDefault();
                                }
                            }
                            ThemeActionButton {
                                text: qsTr("放大 5% (+)")
                                onClicked: {
                                    winRoot.themeManager.zoomIn();
                                    AppConfig.uiScale = winRoot.themeManager.uiScale;
                                    AppConfig.saveDefault();
                                }
                            }
                        }

                        // 细粒度标尺与滑块组合卡片
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 70
                            radius: winRoot.themeManager.radiusMedium
                            color: winRoot.themeManager.fieldFill
                            border.color: winRoot.themeManager.border
                            border.width: 1

                            Item {
                                anchors.fill: parent
                                anchors.leftMargin: 20
                                anchors.rightMargin: 20
                                anchors.topMargin: 8
                                anchors.bottomMargin: 8

                                // 细粒度刻度竖线标尺（16 根刻度线清晰呈现）
                                Item {
                                    id: scaleRulerBar
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    height: 14

                                    Repeater {
                                        model: winRoot.themeManager.uiScaleOptions.length
                                        Item {
                                            required property int index
                                            property real tickRatio: index / (winRoot.themeManager.uiScaleOptions.length - 1)
                                            property real tickX: tickRatio * scaleRulerBar.width
                                            // 主刻度：75%(0), 100%(5), 125%(10), 150%(15), 175%(20), 200%(25)
                                            property bool isMajor: (index % 5 === 0)
                                            // 十刻度
                                            property bool isMedium: (!isMajor && index % 2 === 1)
                                            x: tickX - (isMajor ? 1.5 : 0.5)
                                            y: isMajor ? 0 : (isMedium ? 3 : 6)
                                            width: isMajor ? 3 : 1
                                            height: isMajor ? 14 : (isMedium ? 10 : 7)

                                            Rectangle {
                                                anchors.fill: parent
                                                radius: 0.5
                                                color: isMajor ? winRoot.themeManager.accent
                                                               : (index <= scaleSlider.value ? winRoot.themeManager.accent : winRoot.themeManager.border)
                                            }
                                        }
                                    }
                                }

                                // 滑块
                                Slider {
                                    id: scaleSlider
                                    objectName: "scaleSlider"
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: scaleRulerBar.bottom
                                    anchors.topMargin: 2
                                    height: 20
                                    from: 0
                                    to: winRoot.themeManager.uiScaleOptions.length - 1
                                    stepSize: 1
                                    snapMode: Slider.SnapAlways
                                    value: {
                                        var bestIdx = 5;
                                        var minDiff = 999;
                                        for (var i = 0; i < winRoot.themeManager.uiScaleOptions.length; ++i) {
                                            var diff = Math.abs(winRoot.themeManager.uiScaleOptions[i].scale - AppConfig.uiScale);
                                            if (diff < minDiff) {
                                                minDiff = diff;
                                                bestIdx = i;
                                            }
                                        }
                                        return bestIdx;
                                    }
                                    onMoved: {
                                        var idx = Math.max(0, Math.min(Math.round(value), winRoot.themeManager.uiScaleOptions.length - 1));
                                        AppConfig.uiScale = winRoot.themeManager.uiScaleOptions[idx].scale;
                                        AppConfig.saveDefault();
                                    }

                                    background: Rectangle {
                                        x: scaleSlider.leftPadding
                                        y: scaleSlider.topPadding + (scaleSlider.availableHeight - height) / 2
                                        width: scaleSlider.availableWidth
                                        height: 4
                                        radius: 2
                                        color: winRoot.themeManager.border

                                        Rectangle {
                                            width: scaleSlider.visualPosition * parent.width
                                            height: parent.height
                                            radius: 2
                                            color: winRoot.themeManager.accent
                                        }
                                    }

                                    handle: Rectangle {
                                        x: scaleSlider.leftPadding + scaleSlider.visualPosition * (scaleSlider.availableWidth - width)
                                        y: scaleSlider.topPadding + (scaleSlider.availableHeight - height) / 2
                                        implicitWidth: 18
                                        implicitHeight: 18
                                        radius: 9
                                        color: scaleSlider.pressed ? Qt.lighter(winRoot.themeManager.accent, 1.25) : winRoot.themeManager.surface
                                        border.color: winRoot.themeManager.accent
                                        border.width: 3

                                        Rectangle {
                                            anchors.centerIn: parent
                                            width: 6
                                            height: 6
                                            radius: 3
                                            color: winRoot.themeManager.accent
                                        }
                                    }
                                }

                                // 主刻度数值文字标签
                                Item {
                                    id: uiScaleLabels
                                    objectName: "uiScaleLabels"
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: 16

                                    Repeater {
                                        model: [
                                            { index: 0, text: "75%" },
                                            { index: 5, text: "100% (默认)" },
                                            { index: 10, text: "125%" },
                                            { index: 15, text: "150%" },
                                            { index: 20, text: "175%" },
                                            { index: 25, text: "200%" }
                                        ]
                                        Item {
                                            required property var modelData
                                            property real tickRatio: modelData.index / (winRoot.themeManager.uiScaleOptions.length - 1)
                                            property real tickX: tickRatio * parent.width
                                            x: tickX - width / 2
                                            width: modelData.index === 5 ? 80 : 44
                                            height: parent.height

                                            Text {
                                                anchors.centerIn: parent
                                                text: modelData.text
                                                font.pixelSize: winRoot.themeManager.fontSize(10)
                                                font.bold: scaleSlider.value === modelData.index || modelData.index === 5
                                                color: scaleSlider.value === modelData.index ? winRoot.themeManager.accent
                                                                                             : (modelData.index === 5 ? winRoot.themeManager.textPrimary : winRoot.themeManager.textSecondary)
                                                horizontalAlignment: Text.AlignHCenter
                                            }

                                            MouseArea {
                                                anchors.fill: parent
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: {
                                                    scaleSlider.value = modelData.index;
                                                    AppConfig.uiScale = winRoot.themeManager.uiScaleOptions[modelData.index].scale;
                                                    AppConfig.saveDefault();
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 1
                color: winRoot.themeManager.border
                opacity: 0.6
            }

            // ════════════════════════════════════════════════
            // 3. 底部操作栏（高 44px）
            // ════════════════════════════════════════════════
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 44
                color: winRoot.themeManager.surface

                bottomLeftRadius: winRoot.themeManager.radiusLarge
                bottomRightRadius: winRoot.themeManager.radiusLarge

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16

                    ThemeActionButton {
                        text: qsTr("恢复全部默认")
                        implicitHeight: 28
                        onClicked: {
                            AppConfig.themeMode = 0;
                            AppConfig.themeColor = 0;
                            AppConfig.fontSizeDelta = 0;
                            AppConfig.uiScale = 1.0;
                            AppConfig.saveDefault();
                        }
                    }

                    Item { Layout.fillWidth: true }

                    Button {
                        text: qsTr("完成")
                        font.pixelSize: winRoot.themeManager.fontSize(11)
                        font.bold: true
                        implicitHeight: 28
                        implicitWidth: 80
                        background: Rectangle {
                            radius: winRoot.themeManager.radiusMedium
                            color: winRoot.themeManager.accent
                        }
                        contentItem: Text {
                            text: parent.text
                            font: parent.font
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            color: "#FFFFFF"
                        }
                        onClicked: winRoot.hide()
                    }
                }
            }
        }
    }
}
