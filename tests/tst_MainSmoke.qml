import QtQuick
import QtQuick.Layouts
import QtTest
import WifiCracker

Item {
    id: root
    width: 1024
    height: 700

    function findByName(obj, name) {
        if (!obj) return null
        if (obj.objectName === name) return obj
        let kids = obj.data !== undefined ? obj.data : obj.children
        if (kids) {
            for (let i = 0; i < kids.length; i++) {
                let found = findByName(kids[i], name)
                if (found) return found
            }
        }
        return null
    }

    // 在标题栏菜单（titleBar → titleMenuBar）里找 objectName 为 name 的菜单动作。
    // 无边框后原生 win.menuBar 已移除，菜单整体搬入自绘标题栏（ui/TitleBar.qml）。
    // 两个 Qt 侧的事实决定了只能这么找（都实测踩过）：
    //   1. MenuBar.data 里**没有**那些 Menu 子项 —— 只有 menuBar.menus 才列得全；
    //      通用 findByName 的 data 递归到菜单栏就断了。
    //   2. Menu 的默认属性是 contentData（不是 data，也不是 children），
    //      而 QObject.actions() 在 QML 里不可见（写了会 Type error）。
    // 另外 Menu 也可能把声明的 Action 包成 MenuItem，只经 .action 暴露，两种都认。
    function findAction(obj, name) {
        if (!obj) return null
        if (obj.objectName === name) return obj
        if (obj.action && obj.action.objectName === name) return obj.action
        const kids = obj.contentData !== undefined ? obj.contentData
                    : (obj.data !== undefined ? obj.data : obj.children)
        if (kids) {
            for (let i = 0; i < kids.length; i++) {
                const found = findAction(kids[i], name)
                if (found) return found
            }
        }
        return null
    }

    function findTitleMenuBar(win) {
        return findByName(win, "titleMenuBar")
    }

    // ApplicationWindow 的 contentItem 子项不在 win.data 里：通用 findByName(win)
    // 对 declarative parent 是 window 的顶层项（如 EdgeZone 缩放热区）会漏检，
    // 统一加一层 contentItem 兜底（旧用例找 sideRail 时手工遍历 contentItem.data 同理）。
    function findInWindow(win, name) {
        return findByName(win, name) || findByName(win.contentItem, name)
    }

    function findChangelogAction(win) {
        const menuBar = findTitleMenuBar(win)
        if (!menuBar) return null
        for (let i = 0; i < menuBar.menus.length; i++) {
            const found = findAction(menuBar.menus[i], "changelogMenuAction")
            if (found) return found
        }
        return null
    }

    TestCase {
        name: "MainSmokeTests"
        when: windowShown

        function init() {
            AppConfig.uiScale = 1.0
            AppConfig.fontSizeDelta = 0
            AppConfig.themeColor = 0
            AppConfig.useAccentBorder = true
        }

        function cleanup() {
            AppConfig.uiScale = 1.0
            AppConfig.fontSizeDelta = 0
            AppConfig.themeColor = 0
            AppConfig.useAccentBorder = true
        }

        function test_mainWindowLoadsWithTabBar() {
            let comp = Qt.createComponent("qrc:/qt/qml/WifiCracker/Main.qml")
            verify(comp.status === Component.Ready, "Main.qml compiles: " + comp.errorString())
            let win = comp.createObject()
            verify(!!win, "Main window instantiates")

            // 左右版块结构：左侧 SideRail（跑包/猜密码/握手包工具/字典工具）+ 右侧 workspaceStack
            let rail = null
            let stack = null
            for (let i = 0; i < win.contentItem.data.length; i++) {
                if (!rail) rail = findByName(win.contentItem.data[i], "sideRail")
                if (!stack) stack = findByName(win.contentItem.data[i], "workspaceStack")
                if (rail && stack) break
            }
            verify(!!rail, "SideRail exists")
            verify(!!stack, "workspaceStack exists")
            verify(stack.count === 4, "workspaceStack has 4 workspaces (crack/guess/packet/dict)")

            // 跑包工作区内的顶部 TabBar（5 页）原样保留
            let bar = findByName(win, "leftTabBar")
            verify(!!bar, "TabBar exists inside CrackWorkspace")
            verify(bar.count === 5, "TabBar has 5 tabs")
            verify(bar.implicitHeight <= 34, "TabBar low height (implicitHeight=" + bar.implicitHeight + ")")
            verify(bar.topPadding === 1 && bar.bottomPadding === 1,
                   "Tab buttons have 1px gap top/bottom (topPadding=" + bar.topPadding + ", bottomPadding=" + bar.bottomPadding + ")")
            verify(bar.contentData.length >= 5, "Tab buttons created")
            let btn = bar.contentData[0]
            verify(!!btn, "First tab exists")
            verify(btn.checked, "First tab selected initially")
            verify(!!btn.contentItem, "Tab has custom contentItem (modern style)")

            // 工具版块已提为一级导航：握手包工具（真实页：转换/过滤两 Tab）+ 字典工具（真实页）
            let packetPage = findByName(win, "packetToolPage")
            verify(!!packetPage, "packet tool page exists")
            let packetBar = findInWindow(win, "packetToolTabBar")
            verify(!!packetBar, "packet tool TabBar exists")
            verify(packetBar.count === 2, "packet tool has 2 tabs (convert/filter)")
            verify(!!findByName(packetPage, "packetConvertPanel"), "packet convert panel exists")
            verify(!!findByName(packetPage, "packetFilterPanel"), "packet filter panel exists")
            let dictPage = findByName(win, "dictToolPage")
            verify(!!dictPage, "dict tool page exists")
            verify(!!findByName(dictPage, "dedupPanel"), "dict placeholder replaced by real dedup page")

            // 侧栏：主版块（跑包/猜密码）与工具版块（握手包工具/字典工具）被分隔线断开
            verify(!!findByName(win, "railPacketButton"), "rail packet tool button exists")
            verify(!!findByName(win, "railDictButton"), "rail dict tool button exists")
            verify(!findByName(win, "railToolButton"), "old rail tool button removed")
            verify(!!findByName(win, "railSectionSeparator"), "rail section separator exists")

            // 猜密码版块：侧栏第二位 + 占位页存在，且与跑包/工具版块联动
            verify(!!findByName(win, "railGuessButton"), "rail guess button exists")
            verify(!!findByName(win, "guessPasswordPage"), "guess password placeholder exists")

            // 侧边栏可折叠：切换按钮存在，展开后 Layout 协商宽度变宽、再折叠恢复。
            // 注意断 Layout.preferredWidth 而非 width：offscreen 测试窗不走布局，
            // width 恒为 implicitWidth，只有 preferredWidth 反映 collapsed 切换。
            // 默认是**折叠**（AppConfig::m_sideRailCollapsed 初值 true）。
            let collapseBtn = findByName(win, "railCollapseButton")
            verify(!!collapseBtn, "rail collapse button exists")
            verify(rail.collapsed, "SideRail starts collapsed by default")
            verify(rail.Layout.preferredWidth <= 60,
                   "collapsed rail is narrow (preferredWidth=" + rail.Layout.preferredWidth + ")")
            collapseBtn.clicked()
            tryVerify(function() { return !rail.collapsed }, 1000, "rail expands on toggle")
            verify(rail.Layout.preferredWidth > 60,
                   "expanded rail is wide (preferredWidth=" + rail.Layout.preferredWidth + ")")
            collapseBtn.clicked()
            tryVerify(function() { return rail.collapsed }, 1000, "rail collapses on second toggle")
            win.destroy()
        }

        function test_ranApCardButtonsNarrow() {
            let comp = Qt.createComponent("qrc:/qt/qml/WifiCracker/Main.qml")
            verify(comp.status === Component.Ready, "Main.qml compiles: " + comp.errorString())
            let win = comp.createObject()
            verify(!!win, "Main window instantiates")
            const names = [
                "ranListCardRefresh", "ranListCardClear",
                "crackedListCardRefresh", "crackedListCardClear"
            ]
            for (const n of names) {
                let b = null
                for (let i = 0; i < win.contentItem.data.length; i++) {
                    b = findByName(win.contentItem.data[i], n)
                    if (b) break
                }
                verify(!!b, "Button " + n + " exists")
                verify(b.implicitWidth <= 52, "Button " + n + " is narrow (implicitWidth=" + b.implicitWidth + ")")
            }
            win.destroy()
        }

        function test_windowTitleEndsWithVersion() {
            let comp = Qt.createComponent("qrc:/qt/qml/WifiCracker/Main.qml")
            verify(comp.status === Component.Ready, "Main.qml compiles: " + comp.errorString())
            let win = comp.createObject()
            verify(!!win, "Main window instantiates")
            // 版本号来自 CMake 的 project(VERSION)（tests/main.cpp 同样注入），
            // 正则只校验"以 vX.Y[.Z] 结尾"，不写死完整标题文案
            verify(/\sv\d+\.\d+(?:\.\d+)?$/.test(win.title),
                   "窗口标题以版本号结尾（title=" + win.title + "）")
            verify(win.title.indexOf(Qt.application.version) >= 0,
                   "窗口标题包含 Qt.application.version（" + Qt.application.version + "）")
            win.destroy()
        }

        function test_helpMenuOpensChangelogDialog() {
            let comp = Qt.createComponent("qrc:/qt/qml/WifiCracker/Main.qml")
            verify(comp.status === Component.Ready, "Main.qml compiles: " + comp.errorString())
            let win = comp.createObject()
            verify(!!win, "Main window instantiates")

            const dlg = findByName(win, "changelogDialog")
            verify(!!dlg, "更新日志对话框存在")
            // 对话框标题不与版本号绑定（发版节奏由维护者决定），只校验菜单项可打开

            const action = findChangelogAction(win)
            verify(!!action, "帮助菜单含「更新日志」菜单项")
            action.trigger()
            tryVerify(function() { return dlg.opened }, 3000, "点击「更新日志」后对话框打开")
            dlg.close()
            win.destroy()
        }

        function test_framelessTitleBarLayout() {
            let comp = Qt.createComponent("qrc:/qt/qml/WifiCracker/Main.qml")
            verify(comp.status === Component.Ready, "Main.qml compiles: " + comp.errorString())
            let win = comp.createObject()
            verify(!!win, "Main window instantiates")
            // 无边框：系统边框与原生菜单栏都不能再有
            verify(win.flags & Qt.FramelessWindowHint, "主窗口是无边框（FramelessWindowHint）")
            verify(!win.menuBar, "原生 menuBar 已移除（菜单并入标题栏）")

            // 圆角窗口：窗口底色透明 + 一张圆角卡片容器（不透明底色会把系统圆角盖成方角）
            const surface = findInWindow(win, "windowSurface")
            verify(!!surface, "圆角卡片容器存在")
            verify(surface.radius > 0, "容器有圆角（radius=" + surface.radius + "）")
            verify(surface.clip, "容器裁剪（限制子项不越出窗口边界）")
            verify(win.color.a === 0, "窗口底色透明（圆角外透出桌面，alpha=" + win.color.a + "）")
            compare(surface.border.width, 1.5, "容器本体描边宽 1.5px")
            // 窗口轮廓线顶层覆盖：透明填充 + 1px 描边，与容器同圆角。
            // 不画在容器本体上——父级 border 会被贴边子项（标题栏/侧栏）盖住顶边与侧边。
            const frame = findInWindow(win, "windowFrame")
            verify(!!frame, "窗口轮廓线覆盖层存在")
            compare(frame.border.width, 1.5, "轮廓线宽 1.5px")
            verify(frame.radius === surface.radius,
                   "轮廓线与容器同圆角（frame=" + frame.radius + " surface=" + surface.radius + "）")

            // 标题栏三段式：最左图标 + 菜单 / 中间标题 + 右侧窗口按钮
            const bar = findInWindow(win, "titleBar")
            verify(!!bar, "自绘标题栏存在")
            compare(bar.y, 0, "标题栏贴在窗口顶部")
            verify(bar.width >= win.width - 2, "标题栏通栏铺满宽度")
            verify(bar.height <= 34, "标题栏不过高（h=" + bar.height + "，应 ≤34）")
            // 顶部圆角必须由标题栏自己画：Item.clip 只按矩形边界裁剪、不按父级 radius 裁，
            // 少了下面这两个属性，窗口顶部两角就是方的（clip 为真也救不了）。
            verify(bar.topLeftRadius > 0 && bar.topRightRadius > 0,
                   "标题栏顶部两角为圆角（左" + bar.topLeftRadius + " 右" + bar.topRightRadius + "）")
            compare(bar.bottomLeftRadius, 0, "标题栏底部两角为直角（与下方卡片相接）")
            // 标题栏与内容之间要留间隙，贴着排会糊成一块。
            // ⚠️ 不能拿 sideRail.y 去减：它是相对内容区自身的坐标（恒为 0），
            // 必须与同样位于 ColumnLayout 里的内容区比。
            const contentArea = findInWindow(win, "contentArea")
            verify(!!contentArea, "主内容区存在")
            const gap = contentArea.y - (bar.y + bar.height)
            compare(gap, 4, "标题栏与内容之间留 4px 间隙")
            verify(surface.height - (contentArea.y + contentArea.height) <= 2,
                   "内容区占满窗口下沿")
            const startBtn = findInWindow(win, "startStopButton")
            verify(!!startBtn, "开始跑包按钮在右下角卡片中存在")
            const actionsCard = findInWindow(win, "crackActionsCard")
            verify(!!actionsCard, "右下角快捷操作卡片存在")
            const progressPanel = findInWindow(win, "crackProgress")
            verify(!!progressPanel, "跑包进度面板存在")
            const icon = findInWindow(win, "appIcon")
            verify(!!icon, "程序图标在标题栏最左侧")
            verify(icon.x >= 0 && icon.x < 16, "图标靠左（x=" + icon.x + "）")
            compare(icon.status, Image.Ready, "图标资源 :/app.ico 真的加载成功")
            const menuBar = findTitleMenuBar(win)
            verify(!!menuBar, "菜单在标题栏上")
            verify(menuBar.menus.length === 4, "菜单四项：文件/编辑/视图/帮助（count=" + (menuBar ? menuBar.menus.length : -1) + ")")
            const label = findInWindow(win, "titleLabel")
            verify(!!label, "居中标题存在")
            compare(label.text, win.title, "标题栏显示窗口标题")
            verify(Math.abs(Math.round(label.x + label.width / 2) - Math.round(win.width / 2)) <= 1,
                   "标题相对窗口水平居中")
            const minBtn = findInWindow(win, "minimizeButton")
            const maxBtn = findInWindow(win, "maximizeButton")
            const closeBtn = findInWindow(win, "closeButton")
            verify(!!minBtn && !!maxBtn && !!closeBtn, "最小化/最大化/关闭按钮存在")
            verify(minBtn.x < maxBtn.x && maxBtn.x < closeBtn.x, "窗口按钮自左向右排列")
            // 按钮的 x 是相对按钮行 RowLayout 的坐标，不能直接与窗口宽度比：
            // 逐级验证「关闭按钮在行尾」+「按钮行右对齐标题栏右缘」
            const btnRow = findInWindow(win, "windowButtonRow")
            verify(!!btnRow, "窗口按钮行存在")
            compare(closeBtn.x + closeBtn.width, btnRow.width, "关闭按钮在按钮行最右端")
            compare(btnRow.x + btnRow.width, bar.width, "按钮行右对齐标题栏右缘")
            // 八向缩放热区都在（四边 + 四角；挂在 contentItem 下，需走 findInWindow）
            for (const n of ["edgeLeft", "edgeRight", "edgeTop", "edgeBottom",
                             "cornerLT", "cornerRT", "cornerLB", "cornerRB"]) {
                verify(!!findInWindow(win, n), "缩放热区存在：" + n)
            }
            win.destroy()
        }

        function test_maximizedHidesResizeZones() {
            let comp = Qt.createComponent("qrc:/qt/qml/WifiCracker/Main.qml")
            verify(comp.status === Component.Ready, "Main.qml compiles: " + comp.errorString())
            let win = comp.createObject()
            verify(!!win, "Main window instantiates")

            const edgeLeft = findInWindow(win, "edgeLeft")
            const maxBtn = findInWindow(win, "maximizeButton")
            const surface = findInWindow(win, "windowSurface")
            const frame = findInWindow(win, "windowFrame")
            verify(edgeLeft.visible, "非最大化时缩放热区可用")
            compare(maxBtn.contentItem.text, "□", "非最大化时按钮字形为「□」")

            // ⚠️ 必须用 Window.Maximized（=4）比对：QML 的 Qt.WindowMaximized 是别的枚举
            // （实测值 2），用它判断会让最大化后热区仍可拖拽、按钮也不变「还原」。
            win.showMaximized()
            tryVerify(function() { return win.visibility === Window.Maximized },
                      3000, "窗口已最大化（visibility=" + win.visibility + "）")
            verify(!edgeLeft.visible, "最大化后缩放热区隐藏（边缘行为交回系统）")
            compare(surface.radius, 0, "最大化后圆角归零（屏幕四角不露透明缺口）")
            compare(frame.border.width, 0, "最大化后轮廓线隐藏")
            compare(surface.border.width, 0, "最大化后容器描边隐藏")
            compare(maxBtn.contentItem.text, "❐", "最大化后按钮字形变「❐」")

            maxBtn.clicked()
            tryVerify(function() { return win.visibility === Window.Windowed },
                      3000, "再点一次还原（visibility=" + win.visibility + "）")
            verify(edgeLeft.visible, "还原后缩放热区恢复")
            win.destroy()
        }

        function test_themeToggleButtonLeftOfWindowButtons() {
            let comp = Qt.createComponent("qrc:/qt/qml/WifiCracker/Main.qml")
            verify(comp.status === Component.Ready, "Main.qml compiles: " + comp.errorString())
            let win = comp.createObject()
            verify(!!win, "Main window instantiates")
            const bar = findInWindow(win, "titleBar")
            verify(!!bar, "自绘标题栏存在")
            const themeSettingsBtn = findInWindow(win, "themeSettingsButton")
            const toggle = findInWindow(win, "themeToggleButton")
            const minBtn = findInWindow(win, "minimizeButton")
            const maxBtn = findInWindow(win, "maximizeButton")
            const closeBtn = findInWindow(win, "closeButton")
            verify(!!themeSettingsBtn, "主题设置按钮存在")
            verify(!!toggle, "主题切换按钮存在")
            verify(themeSettingsBtn.x < toggle.x && toggle.x < minBtn.x && minBtn.x < maxBtn.x && maxBtn.x < closeBtn.x,
                   "主题与设置按钮在三个窗口按钮左侧")
            const edgeTop = findInWindow(win, "edgeTop")
            compare(edgeTop.anchors.rightMargin, 200, "顶边缩放热区避开 5 个按钮（200px）")
            win.destroy()

            // 隔离信号测试：亮色下点击请求暗色（2），暗色下点击请求亮色（1）
            const stubWindow = Qt.createQmlObject("import QtQuick; QtObject { property int visibility: 2 }", root)
            const barComp = Qt.createComponent("qrc:/qt/qml/WifiCracker/ui/TitleBar.qml")
            verify(barComp.status === Component.Ready, "TitleBar compiles: " + barComp.errorString())
            function makeTheme(mode) {
                return Qt.createQmlObject("import WifiCracker; ThemeManager { themeMode: " + mode + " }", root)
            }
            let theme = makeTheme(1)
            let bar2 = barComp.createObject(root, { "themeManager": theme, "window": stubWindow, "themeMode": 1 })
            verify(!!bar2, "TitleBar instantiates standalone")
            let requested = -1
            bar2.themeModeRequested.connect((mode) => { requested = mode })
            const toggle2 = findByName(bar2, "themeToggleButton")
            verify(!!toggle2, "隔离标题栏含主题切换按钮")
            compare(toggle2.contentItem.text, "☀", "亮色主题下显示太阳")
            toggle2.clicked()
            const followAction = findAction(bar2, "themeFollowMenuAction")
            const lightAction = findAction(bar2, "themeLightMenuAction")
            const darkAction = findAction(bar2, "themeDarkMenuAction")
            verify(!!followAction && !!lightAction && !!darkAction, "下拉菜单三项均存在")
            darkAction.trigger()
            compare(requested, 2, "点击暗色菜单项请求暗色（2）")
            theme.themeMode = 2
            bar2.themeMode = 2
            tryVerify(function() { return toggle2.contentItem.text === "☾" }, 1000, "暗色主题下显示月亮")
            requested = -1
            lightAction.trigger()
            compare(requested, 1, "点击亮色菜单项请求亮色（1）")
            followAction.trigger()
            compare(requested, 0, "点击跟随系统菜单项请求跟随系统（0）")
            bar2.destroy()
            theme.destroy()
            stubWindow.destroy()
        }

        function test_changelogRendersBundledMarkdown() {            let comp = Qt.createComponent("qrc:/qt/qml/WifiCracker/Main.qml")
            verify(comp.status === Component.Ready, "Main.qml compiles: " + comp.errorString())
            let win = comp.createObject()
            verify(!!win, "Main window instantiates")
            // Dialog 的 contentItem 是**懒创建**的：未打开时根本不存在，
            // 必须先 open() 再去找正文
            const dlg = findByName(win, "changelogDialog")
            dlg.open()
            let txt = null
            tryVerify(function() {
                return (txt = findByName(win, "changelogText")) != null
            }, 3000, "更新日志正文 Text 存在")
            compare(txt.textFormat, Text.MarkdownText, "按 Markdown 渲染")
            // 资源没打进包时 AppInfo 会给出"无法读取更新日志"提示，必须区分开
            verify(txt.text.indexOf("无法读取更新日志") < 0,
                   "更新日志资源读取成功（:/CHANGELOG.md 已在包内）")
            verify(txt.text.length > 0, "更新日志正文非空")
            // 正文不与版本号绑定（发版时 CHANGELOG 未必同步），只校验资源可读、格式正确
            // 文档自身的一级标题由对话框头部承担，正文里不该再重复一遍
            verify(!/^# /.test(txt.text.trim()),
                   "正文已裁掉文档的一级标题（开头=" + txt.text.substring(0, 24) + "…）")
            // 校验更新日志窗口宽高为主窗口的 80%
            compare(dlg.width, Math.round(win.width * 0.8), "更新日志宽度为主窗口的 80%")
            compare(dlg.height, Math.round(win.height * 0.8), "更新日志高度为主窗口的 80%")

            // 联动测试：字号增量修改
            const bar = findInWindow(win, "titleBar")
            const tm = bar.themeManager
            tm.fontSizeDelta = 0
            compare(txt.font.pixelSize, 12, "默认字号为 12px")
            tm.fontSizeDelta = 2
            compare(txt.font.pixelSize, 14, "字号增量 +2px 生效为 14px")

            // 联动测试：整体界面缩放修改（窗口尺寸与字号复合缩放）
            tm.uiScale = 1.25
            compare(win.width, 1500, "缩放 125% 时主窗口宽度为 1500")
            compare(dlg.width, Math.round(win.width * 0.8), "缩放 125% 下宽度依然为主窗口的 80%")
            compare(dlg.height, Math.round(win.height * 0.8), "缩放 125% 下高度依然为主窗口的 80%")
            compare(txt.font.pixelSize, Math.round(14 * 1.25), "缩放 125% 下字体为 Math.round(14 * 1.25)")

            // 恢复配置
            tm.fontSizeDelta = 0
            tm.uiScale = 1.0
            AppConfig.fontSizeDelta = 0
            AppConfig.uiScale = 1.0
            dlg.close()
            win.destroy()
        }

        // ── 测试：主题颜色切换、字体大小微调、整体缩放比例及设置弹窗 ──
        function test_themeColorsAndFontScale() {
            let comp = Qt.createComponent("qrc:/qt/qml/WifiCracker/Main.qml")
            verify(comp.status === Component.Ready, "Main.qml compiles: " + comp.errorString())
            let win = comp.createObject()
            verify(!!win, "Main window instantiates")

            const bar = findInWindow(win, "titleBar")
            verify(!!bar, "自绘标题栏存在")
            const tm = bar.themeManager
            verify(!!tm, "ThemeManager 实例存在")

            // 1. 验证主题色预设与切换（极光蓝为默认）
            verify(tm.colorPresets.length >= 7, "至少支持 7 种主题颜色方案")
            compare(tm.colorPresets[0].name, qsTr("极光蓝"), "默认首位主题色为极光蓝")
            const initialAccent = String(tm.accent)
            compare(initialAccent, "#00639b", "默认首位主题色为极光蓝 (#00639B)")
            AppConfig.themeColor = 1
            tm.themeColor = 1
            compare(String(tm.accent), "#6750a4", "切换主题色后变为经典紫 (#6750A4)")
            AppConfig.themeColor = 0
            tm.themeColor = 0 // 切回极光蓝
            compare(String(tm.accent), "#00639b", "切回后恢复极光蓝")

            // 2. 验证字体调整
            compare(tm.fontSize(12), 12, "默认字号增量为 0 时返回基础字号")
            tm.fontSizeDelta = 1
            compare(tm.fontSize(12), 13, "字号增量 +1 时返回 13")
            tm.fontSizeDelta = -1
            compare(tm.fontSize(12), 11, "字号增量 -1 时返回 11")
            tm.fontSizeDelta = 0

            // 3. 验证整体界面缩放及窗口尺寸联动同步
            compare(tm.uiScale, 1.0, "默认界面缩放比例为 1.0 (100%)")
            compare(win.width, 1200, "100% 缩放下基准宽度为 1200")
            compare(win.height, 790, "100% 缩放下基准高度为 790")
            tm.zoomIn()
            verify(Math.abs(tm.uiScale - 1.05) < 0.01, "放大一级至 105%")
            compare(win.width, 1260, "放大至 105% 时窗口宽度同步缩放至 1260")
            compare(win.height, 830, "放大至 105% 时窗口高度同步缩放至 830")
            tm.zoomOut()
            verify(Math.abs(tm.uiScale - 1.0) < 0.01, "缩小一级至 100%")
            compare(win.width, 1200, "缩小至 100% 时窗口宽度同步恢复 1200")
            compare(win.height, 790, "缩小至 100% 时窗口高度同步恢复 790")
            tm.zoomOut()
            verify(Math.abs(tm.uiScale - 0.95) < 0.01, "缩小一级至 95%")
            compare(win.width, 1140, "缩小至 95% 时窗口宽度同步缩放至 1140")
            compare(win.height, 751, "缩小至 95% 时窗口高度同步缩放至 751")
            tm.resetZoom()
            compare(tm.uiScale, 1.0, "重置缩放至 100%")
            compare(win.width, 1200, "重置后窗口宽度恢复 1200")
            compare(win.height, 790, "重置后窗口高度恢复 790")

            // 验证 200% 缩放上限
            tm.uiScale = 2.0
            compare(win.width, 2400, "200% 缩放下主窗口宽度为 2400")
            compare(win.height, 1580, "200% 缩放下主窗口高度为 1580")
            tm.zoomIn()
            verify(Math.abs(tm.uiScale - 2.0) < 0.01, "已达 200% 上限，继续放大不应超出 2.0")
            tm.resetZoom()

            // 4. 验证独立可移动非模态主题设置窗口（支持 toggleFloating 切换开闭）
            const themeWin = findByName(win, "themeWindow")
            verify(!!themeWin, "themeWindow 存在")
            themeWin.showFloating(win)
            verify(themeWin.visible, "主题调整窗口可正常弹出显示")

            // 验证字体大小与缩放调节滑块及下方刻度显示容器
            const fontSlider = findByName(themeWin, "fontSlider")
            verify(!!fontSlider, "字体大小调节滑块存在")
            const fontLabels = findByName(themeWin, "fontScaleLabels")
            verify(!!fontLabels, "字体大小刻度数值标签容器存在")
            compare(fontSlider.to - fontSlider.from + 1, 10, "字体滑块共 10 档")

            const scaleSlider = findByName(themeWin, "scaleSlider")
            verify(!!scaleSlider, "界面缩放调节滑块存在")
            const scaleLabels = findByName(themeWin, "uiScaleLabels")
            verify(!!scaleLabels, "界面缩放刻度数值标签容器存在")
            const borderSwitch = findByName(themeWin, "accentBorderSwitch")
            verify(!!borderSwitch, "窗口边框使用主题色开关存在")
            compare(borderSwitch.checked, true, "窗口边框使用主题色开关默认开启")

            themeWin.hide()
            verify(!themeWin.visible, "hide 后窗口隐藏")
            themeWin.toggleFloating(win)
            verify(themeWin.visible, "toggleFloating 首次点击正常弹出")
            themeWin.toggleFloating(win)
            verify(!themeWin.visible, "toggleFloating 再次点击正常隐藏")

            // 5. 验证系统显示属性与匹配系统功能
            verify(AppConfig.systemUiScale >= 0.75 && AppConfig.systemUiScale <= 2.0, "系统缩放合法")
            verify(AppConfig.systemFontSizeDelta >= -3 && AppConfig.systemFontSizeDelta <= 6, "系统文本大小增量合法")
            AppConfig.applySystemUiScale()
            if (AppConfig.hasSystemUiScale)
                compare(AppConfig.uiScale, AppConfig.systemUiScale, "应用系统缩放")
            AppConfig.applySystemFontSizeDelta()
            if (AppConfig.hasSystemFontSizeDelta)
                compare(AppConfig.fontSizeDelta, AppConfig.systemFontSizeDelta, "应用系统字体大小增量")

            // 恢复默认，避免污染后续测试
            AppConfig.uiScale = 1.0
            AppConfig.fontSizeDelta = 0

            win.destroy()
        }
    }
}