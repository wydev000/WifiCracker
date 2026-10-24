# 跑包界面整合与层级多列表格实施计划

> 日期：2026-10-24  
> 状态：方案定稿（克制精炼，重点落实重复项质量优选、多列表格与跑包目标直观呈现）  
> 关联文档：[doc/UI-DESIGN.md](file:///x:/Code/WifiTools/doc/UI-DESIGN.md) (§3.1.1, §3.1.2) · [doc/DESIGN.md](file:///x:/Code/WifiTools/doc/DESIGN.md)

---

## 一、背景与设计目标

### 1.1 现状痛点
1. **左右分栏割裂与水平空间局促**：
   - 当前跑包工作区（页签 0）采用左右并排：左侧「握手包管理」（[HandshakePanel.qml](file:///x:/Code/WifiTools/ui/HandshakePanel.qml)），右侧「WIFI 列表」（[WifiPanel.qml](file:///x:/Code/WifiTools/ui/WifiPanel.qml)）。
   - 抓包文件与提取出的 WiFi 存在天然的包含归属关系，左右分割导致视野割裂；各自占 50% 宽度导致右侧 WiFi 列表中 MAC 和 ESSID 拥挤在单行，无法展现多列结构化信息。
2. **跨文件同 AP 的去重与归属缺陷**：
   - 原 [WifiListModel.cpp](file:///x:/Code/WifiTools/src/ui/WifiListModel.cpp) 遇到同 AP 记录直接跳过，只记录首个文件路径；若用户取消勾选或删除首个文件，后续文件中包含的同名 AP 会被误判未勾选或被误删；且用户无法看出同名 AP 在不同包里的握手质量好坏。
3. **跑包运行态缺乏直观反馈**：
   - 点击开始跑包后，列表中哪些项正在跑、哪些被跳过没有明确高亮标识，缺乏行内状态与总体清单。

### 1.2 预期重构效果
合并为全宽**层级多列表格（Tree-Table）**，兼具强大功能与清爽直观的交互体验：
1. **层级结构（抓包文件 $\rightarrow$ WiFi 目标）**：
   - **父节点（一级）**：抓包文件（`.pcap` / `.cap` / `.pcapng`），显示展开箭头、文件名、转换状态、AP 统计、单文件删除 `✕`；
   - **子节点（二级）**：该文件解析出的具体 WiFi，多列排布展现。
2. **多列信息展示**：
   - **WIFI 名称 / 来源文件**（父行显示文件名；子行缩进显示 ESSID 与握手类型 `PMKID`/`EAPOL`）；
   - **路由器 MAC**（等宽规范格式）；
   - **密码**（未破解显示 `-`；已破解绿色显示明文，点击一键复制）；
   - **状态**（父行显示转换状态；子行显示多态：🔵`正在跑`、🟢`已破解`、⚪`已跑过`、⚪`重复`、⚪`待跑`）；
   - **操作**（父行单文件删除 `✕`；子行手动记录/移出已跑过 `＋`/`－`）。
3. **精准重复项处理机制（核心演进）**：
   - **质量优选**：不同抓包包含相同 AP `(MAC, ESSID)` 时，按握手质量分（PMKID 50分，优质 EAPOL 30分）评估，**最优质的一条作为主项正常显示，其余次优项标记为 `duplicate`**；
   - **视觉变色**：重复项在界面上换颜色弱化显示（置灰或淡色），状态明确显示 `重复`；
   - **跑包自动忽略**：开始跑包提取待跑记录（`enabledLines`）时，**直接自动忽略全部 duplicate 重复项**，只向 Hashcat 提交最优质的主项；
   - **隐藏重复项开关**：工具栏提供「☑ 隐藏重复项」开关，**默认勾选（默认隐藏）**，列表极致清爽；取消勾选时展开显示重复项及其归属；
   - **状态全局联动**：主项破解时，所有关联重复项同步填入密码并变绿。
4. **跑包运行态直观呈现**：
   - 正在跑的目标行亮起蓝色圆点 + `正在跑` 标签；
   - 顶部动态汇总 `正在跑 X 项 · 已排除 Y 项 · 已破解 Z 项`；
   - 启动时日志首行打印本轮待跑的 WiFi 清单（名称 + MAC）。

---

## 二、界面原型与多列表格规格

### 2.1 整体布局设计

```text
┌───────────────────────────────────────────────────────────────────┐
│ [+ 添加握手包] [清空] [全部折叠] │ [全部 12] [🔵正在跑 4] [🟢已破解 2] [⚪已排除 6] │ [🔍 搜索…] │
│ 统计：3 个握手包 · 共 12 个 WIFI    │ [☑ 隐藏重复项] [☑ 过滤跑过的] [导出已破解]        │
├───────────────────────────────────────────────────────────────────┤
│ [ ] 文件 / WIFI名  │ 路由器 MAC         │ 密码 👁   │ 状态    │ 操作 │
├───────────────────────────────────────────────────────────────────┤
│ ▼ ☑ 📁 home.cap    │ 2 个 WIFI (已转换) │           │ 已转换  │  ✕   │
│   ├── ☑ 🟢 CMCC-1234 [PMKID] │ AA:BB:CC:DD:EE:01 │ 12345678  │ 已破解  │  －  │
│   └── ☑ 🔵 CMCC-5678 [EAPOL] │ AA:BB:CC:DD:EE:02 │           │ 正在跑  │  ＋  │
│ ▼ ☑ 📁 office.pcap │ 3 个 WIFI (去重1/3)│           │ 去重1/3 │  ✕   │
│   ├── ☑ 🔵 Office-5G [EAPOL] │ 22:33:44:55:66:01 │           │ 正在跑  │  ＋  │
│   ├── ☐ ⚪ Guest-Net [PMKID] │ 22:33:44:55:66:02 │           │ 未勾选  │  ＋  │
│   └── ☑ ⚪ Meeting  [EAPOL] │ 22:33:44:55:66:03 │           │ 已跑过  │  －  │
│ （若取消勾选「隐藏重复项」，次优重复项以暗淡颜色显示，状态显示「重复」）    │
│   └── ☐ ⚪ CMCC-1234 [EAPOL] │ AA:BB:CC:DD:EE:01 │           │ 重复    │  ＋  │
└───────────────────────────────────────────────────────────────────┘
```

### 2.2 表头与多列细节规格

| 列序号 | 列名 | 默认宽度 / 规则 | 对齐 | 父节点（握手包文件）显示内容 | 子节点（WIFI 目标）显示内容 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Col 1** | **WIFI名称 / 文件** | `280px`（拖拽调节，弹性吃剩余宽度） | 左对齐 | 折叠箭头 + 文件图标 + 文件名（悬停提示路径） | 缩进 20px + 状态点 + ESSID + 握手类型（`PMKID`/`EAPOL`） |
| **Col 2** | **路由器 MAC** | `150px`（可拖拽调节） | 左对齐 | 包含 AP 数量、去重统计汇总（等宽小字） | 规范格式 MAC（`AA:BB:CC:DD:EE:FF`，等宽字体） |
| **Col 3** | **密码** | `160px`（可拖拽调节） | 左对齐 | 留空（不适用） | 绿色明文密码（支持表头小眼睛 👁 切换掩码 `••••••`）；未破解显示 `-`；悬停点击复制 |
| **Col 4** | **状态** | `110px`（固定宽度） | 居中 | 转换状态（`已转换` / `去重「x/y」` / `无握手` / `失败`） | 标签：🟢`已破解`、🔵`正在跑`、⚪`已跑过`、⚪`重复`、⚪`待跑` |
| **Col 5** | **操作** | `80px`（固定宽度） | 居中 | 删除文件按钮 `✕`（清空该文件及子项） | 手动记录/移除跑过按钮（`＋` / `－`） |

> 💡 **状态色彩与显示规则**：
> - 🟢 **已破解**：绿色圆点 + 绿色明文密码 + `themeManager.success` 文字；
> - 🔵 **正在跑**：蓝色高亮圆点 + 亮白 ESSID + 蓝色「正在跑」标签（仅在 `running && enabled && !skipped && !duplicate` 时触发）；
> - ⚪ **已排除**：勾选「过滤跑过的」时，已跑过项透明度降为 `0.6`，灰色文字 + 「已跑过」标签；
> - ⚪ **重复项**：标记 `duplicate` 的项以淡色/灰字呈现，状态显示「重复」；
> - **隐藏重复项**：当开启「隐藏重复项」时，`duplicate` 项 `visible: false, height: 0`，不占任何行高。

---

## 三、核心技术与数据模型设计

### 3.1 树形数据结构与重复项质量评定

```cpp
namespace wifitools {

enum class NodeType { File = 0, Wifi = 1 };

struct WifiNode {
    QString mac;               // 路由器 MAC
    QString essid;             // WIFI 名称
    QString sourceFile;        // 所属抓包文件绝对路径
    QString line;              // hc22000 原始行
    QString password;          // 破解密码
    QString handshakeType;     // "PMKID" 或 "EAPOL"
    int     qualityScore = 0;  // 握手质量评分 (0~50)
    bool    enabled = true;    // 是否勾选
    bool    cracked = false;   // 是否已破解
    bool    skipped = false;   // 是否历史已跑过
    bool    duplicate = false; // 是否为次优重复项（同 MAC+ESSID）
};

struct FileNode {
    QString filePath;          // 抓包文件绝对路径
    QString fileName;          // 文件名
    QString status;            // 转换状态（"已转换", "无握手包", "去重「2/5」", "失败"）
    bool    enabled = true;    // 父级是否勾选（三态计算）
    bool    partiallyChecked = false;
    bool    expanded = true;   // 是否展开
    QVector<WifiNode> wifis;   // 该文件解析出的子 WiFi 列表
};

struct VisibleRow {
    NodeType type;
    int fileIndex;
    int wifiIndex; // type == File 时为 -1
};

} // namespace wifitools
```

### 3.2 重复项评估与跑包忽略算法（极度严密）
1. **优选判定（`recalculateDuplicates`）**：
   - 每次有新文件转换完成插入记录时，按复合键 `(MAC, ESSID)` 汇总所有同名项；
   - 比较各记录的 `qualityScore`（PMKID: 50分；EAPOL 根据 MessagePair: 30分/0分）；
   - **最高分者判定为主项（`duplicate = false`）**；若分数相同，保留首个文件中的项为主项；
   - 其余同名记录统一置 `duplicate = true`；
2. **跑包输出（`enabledLines()`）**：
   - 遍历有效行时，严格执行过滤条件：
     ```cpp
     if (!wifi.enabled || wifi.duplicate) continue;
     if (m_filterSkipped && (wifi.skipped || wifi.cracked)) continue;
     lines.push_back(wifi.line);
     ```
   - 确保 **Hashcat 输入绝对不含重复项**，且提交的是质量最高的一条握手；
3. **单文件删除解耦**：
   - 用户删除包含主项的文件 A 后，自动触发 `recalculateDuplicates()`，文件 B 中的同名次优项自动转正为主项（`duplicate = false`），绝不丢目标；
4. **密码与状态同步**：
   - 无论是跑包跑出密码，还是从历史加载，按 `(MAC, ESSID)` 同步所有主项和重复项。

### 3.3 隐藏重复项的平滑视图切换
- 模型提供属性：`Q_PROPERTY(bool hideDuplicates READ hideDuplicates WRITE setHideDuplicates NOTIFY hideDuplicatesChanged)`，默认值 `true`；
- 当 `hideDuplicates == true` 时，扁平映射表 `m_visibleRows` 在投影子项时跳过 `duplicate == true` 的节点；
- 切换开关触发标准的局部 `beginInsertRows` / `beginRemoveRows` 或 `beginResetModel`，视图瞬间无缝折叠/展开，零性能负担。

---

## 四、详细改动清单与精炼原则

### 4.1 C++ 模型层
- **新建** `src/ui/CrackTargetTreeModel.h / .cpp`：
  - 继承 `QAbstractListModel`，实现树形结构与扁平投影；
  - 维护父子勾选级联（全选/全不选/半选）；
  - 实现重复项打标 `recalculateDuplicates()`；
  - 对外暴露完整跑包接口：`enabledFiles()`, `enabledLines()`, `setCracked()`, `setSkipped()`, `exportCracked()`, `runningTargetCount()`, `activeTargetSummaries()`；
- **保留现有** [HandshakeListModel.h](file:///x:/Code/WifiTools/src/ui/HandshakeListModel.h) 和 [WifiListModel.h](file:///x:/Code/WifiTools/src/ui/WifiListModel.h) 作为备用，不删除现有代码，确保旧测试 100% 通过。

### 4.2 QML 视图层
- **新建** `ui/CrackTargetTable.qml`：
  - 取代原双面板，独占 100% 全宽；
  - 顶部栏：`+ 添加握手包`、`清空`、`全部折叠`、`☑ 隐藏重复项`（默认勾选）、`☑ 过滤跑过的`、`导出已破解`；
  - 表头带可拖拽 Splitter；
  - 单 Delegate 处理父行（文件）与子行（WiFi）；
  - 全表铺满 `DropArea`，支持拖拽添加抓包文件。
- **更新** [ui/CrackWorkspace.qml](file:///x:/Code/WifiTools/ui/CrackWorkspace.qml)：
  - 将原页 0 的左右分栏替换为单一的 `CrackTargetTable`。
- **更新** [Main.qml](file:///x:/Code/WifiTools/Main.qml)：
  - 信号对接与跑包启动日志清单打印。

### 4.3 实用辅助功能正式落实
- ✅ **明密文切换小眼睛（👁）**：表头密码列提供小眼睛图标按钮，支持全局切换明文显示与掩码打码（`••••••••`），默认显示明文；点击即刻全局切换，录屏、演示或截图分享时一键防密码泄露；
- ✅ **视图筛选切片组（Filter Chips）**：
  - 工具栏提供紧凑的一排单选胶囊标签：`[全部 12]  [🔵正在跑 4]  [🟢已破解 2]  [⚪已排除 6]`；
  - 默认选中 `[全部]`；点击 `[🟢已破解]` 瞬间聚焦已破解项；点击 `[🔵正在跑]` 仅留本轮活跃目标；
- ✅ **快速搜索框（Search Filter）**：
  - 工具栏右上角嵌入微型搜索框：`[🔍 搜索… (宽130px)]`；
  - 输入字符实时匹配 WIFI 名称或 MAC，包含匹配子项的文件保持展开高亮，非匹配项平滑隐藏；
- 配合**层级树状合并**、**多列规范对齐**、**重复项质量优选打标（duplicate变色/跑包忽略/默认隐藏）**与**三态运行目标直观呈现**，打造极致完备、交互顺畅的跑包主界面！

---

## 五、实施与验收步骤

1. **Step 1（模型编写）**：实现 `CrackTargetTreeModel`，包含树形扁平映射、重复项质量评估、跑包忽略和 `hideDuplicates` 开关；
2. **Step 2（单测覆盖）**：编写 `tests/test_crack_target_tree_model.cpp`，覆盖添加文件、折叠展开、重复项质量优选判定与跑包输出去重；
3. **Step 3（UI 实现）**：构建 `CrackTargetTable.qml`，落实多列展示、重复项置灰变色与隐藏开关；
4. **Step 4（工作区整合）**：在 `CrackWorkspace.qml` 与 `Main.qml` 中完成替换与数据打通；
5. **Step 5（自动化测试与全绿验收）**：在 `tst_QmlComponents.qml` 补充 QML 界面断言，运行 CMake + Ninja 构建与 19/19 CTest 验收。
