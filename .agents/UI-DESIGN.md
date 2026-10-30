# WifiTools — UI 设计文档

> 基于 Qt Quick (QML) + Qt 6.11 的桌面应用界面设计。
> 目标：将 hashcat 跑包工作流可视化、可交互化，替代原始 PowerShell 脚本链。

---

## 1. 设计目标

| 目标 | 说明 |
|------|------|
| **可视化** | 握手包、字典、参数、进度、结果全部可视化呈现 |
| **可交互** | 拖拽添加、勾选启停、实时日志、一键跑包 |
| **可配置** | hashcat 参数面板，无需手写命令行 |
| **可追溯** | 已跑 AP 自动排除、破解结果持久化 |

---

## 2. 主界面布局

```
┌────────────────────────────────────────────────────────────────────┐
│  WifiTools — WiFi 握手包破解工具                        [设置] [关于] │
├──────────────┬─────────────────────────────────────────────────────┤
│              │                                                     │
│  📁 握手包    │   📊 运行日志                                       │
│  ┌────────┐  │  ┌─────────────────────────────────────────────┐   │
│  │ + 添加  │  │  │ [12:00:01] 开始转换握手包...                │   │
│  │ 拖拽区  │  │  │ [12:00:02] 转换完成: 3 个文件               │   │
│  └────────┘  │  │  [12:00:03] 合并去重: 5 个 AP                 │   │
│  ☑ 包1.pcapng│  │  [12:00:04] 排除已跑: 2 个                  │   │
│  ☑ 包2.cap   │  │  [12:00:05] 开始跑包 (字典1/3)...            │   │
│  ☐ 包3.pcap  │  │  [12:00:06] 已破解: 2 个                    │   │
│              │  │  └─────────────────────────────────────────────┘   │
│  ┌─ WIFI 列表 ─┐ │                                                     │
│  │ 🟢 AA:..:FF │ │                                                     │
│  │ ⚪ 11:..:66 │ │                                                     │
│  │ 进度: 45%   │ │                                                     │
│  │ 速度: 12MH/s│ │                                                     │
│  │ 已破解: 2/5 │ │                                                     │
│  └────────────┘ │                                                     │
│              │  │                                                     │
│  📚 字典      │  │                                                     │
│  ┌────────┐  │  │                                                     │
│  │ + 添加  │  │  │                                                     │
│  └────────┘  │  │                                                     │
│  ☑ 字典A.txt │  │                                                     │
│  ☑ 字典B.txt │  │                                                     │
│  ☐ 字典C.txt │  │                                                     │
│              │  │                                                     │
│  ⚙ 参数面板  │  │                                                     │
│  ┌────────┐  │  │                                                     │
│  │ 模式    │  │  │                                                     │
│  │ 设备    │  │  │                                                     │
│  │ 工作负载│  │  │                                                     │
│  └────────┘  │  │                                                     │
│              │  │                                                     │
│  [▶ 开始跑包] │  │                                                     │
│  [⏹ 停止]    │  │                                                     │
│  [📂 打开输出]│  │                                                     │
├──────────────┴─────────────────────────────────────────────────────┤
│  状态栏: 已破解 2 / 待破解 5 | 当前字典: 字典A.txt | 用时 00:03:45  │
└────────────────────────────────────────────────────────────────────┘
```

> **布局要点**：
> - 右侧面板只有**运行日志**（原始日志，无进度条）
> - **进度条 + hashcat 有用信息**（进度/速度/已破解/剩余时间）显示在
>   左侧 WIFI 列表下方（§3.1）
> - 破解结果不单独显示列表，**已破解的 WIFI 直接变绿**（§3.1）

---

## 3. 功能模块详细设计

### 3.0 工作目录设置（全局）

**功能需求：**

| 功能 | 说明 |
|------|------|
| **工作目录选择** | 用户可指定工作目录（默认 `握手包/`），包含输入包、`跑过的/`、`HB.hc22000`、`password.txt` |
| **转换输出目录** | 指定转换合并后的 hc22000 输出位置（默认工作目录下 `HB.hc22000`） |
| **工具路径配置** | 自定义 `hashcat.exe` 和 `hcxpcapngtool.exe` 路径，自动检测默认路径 |
| **字典列表文件** | 指定 `字典列表.txt` 路径（默认工作目录下） |
| **配置持久化** | 工作目录、工具路径、握手包列表保存到 `config/app_config.json` |

**布局：**

```
┌─ 设置 ─────────────────────────────┐
│ 工作目录: [握手包/        ] [浏览...] │
│ 转换输出: [握手包/HB.hc22000] [浏览...] │
│ hashcat:  [tools/hashcat/ ] [浏览...] │
│ hcxpcapngtool: [tools/MSYS2/] [浏览...] │
│ 字典列表: [字典列表.txt    ] [浏览...] │
│ [保存] [恢复默认]                    │
└─────────────────────────────────────┘
```

**持久化内容（`config/app_config.json`）：**

| 字段 | 说明 |
|------|------|
| `workDir` | 工作目录 |
| `convertOutput` | 转换合并输出（HB.hc22000） |
| `hashcatTool` / `hcxTool` | 工具路径 |
| `dictListFile` | 字典列表文件 |
| `potfilePath` | hashcat.potfile 路径 |
| `historyDir` | 跑过的/ 目录 |
| `outFile` | 破解结果输出 |
| `filterSkipped` | WIFI 列表「过滤跑过的」开关（持久化，启动恢复） |
| `autoAppendRan` / `autoExportCracked` | 跑包结束后自动记录到 跑过文件 / 已破解文件 |
| `themeMode` | 主题模式（0=跟随系统, 1=亮色, 2=暗色） |
| `dictionaryEntries` | 字典列表（路径 + 勾选） |
| `hashcatParams` | 参数面板 hashcat 参数（启动恢复 + 运行注入） |
| `restTimerEnabled` | 定时休息启用状态（默认 false） |
| `restWorkMinutes` / `restRestMinutes` | 定时休息工作时长 / 降温时长（默认 30分钟 / 5分钟） |
| `postCrackAction` | 跑包完成后电源操作（0=无操作, 1=睡眠, 2=休眠, 3=关机） |

> 由 `AppConfig` 模块（`src/config/`）读写，QML 通过 `AppConfig` 单例访问。
> 跑包页「握手包」页签采用 `SplitView` 左右并排：左侧为多列表格目标清单与底部进度面板，右侧为按功能划分的「定时休息」与「完成后操作」卡片。


---

### 3.1 握手包管理面板（左侧）

**功能需求：**

| 功能 | 说明 |
|------|------|
| **添加握手包** | 点击"添加"按钮打开文件对话框，支持多选 `*.pcap / *.pcapng / *.cap` |
| **拖拽添加** | 支持从资源管理器拖拽文件到列表区域（`DropArea`） |
| **勾选启停** | 每个握手包前有 CheckBox，**未勾选的包不参与转换和跑包** |
| **删除** | 右键菜单或删除按钮移除列表项 |
| **清空** | 一键清空列表 |
| **显示信息** | 每项显示：文件名、大小、修改时间 |
| **双视图** | 上方显示**抓包文件列表**（拖拽进来的包），下方显示**解析出的 WIFI 列表** |
| **自动转换合并** | 拖拽/添加后**自动**执行转换+合并（无需手动按钮），合并为一个 `HB.hc22000` 供 hashcat 使用 |
| **转换结果直接进模型** | 转换出的握手记录**直接添加到 WIFI 列表模型**显示，不写中间文件 |
| **破解状态显示** | 跑包过程中，**已破解的 WIFI 直接变绿**并显示密码，未破解保持原色 |
| **进度显示** | WIFI 列表下方显示进度条 + hashcat 有用信息（进度/速度/已破解/剩余时间） |
| **持久化** | 列表保存到 `config/app_config.json`，下次启动自动恢复 |
| **批量操作** | 全选 / 全不选 / 反选 |

**布局：**

```
┌─ 握手包管理 ─────────────────────────┐
│ [添加] [删除] [清空]                  │
│ ┌─ 抓包文件列表 ──────────────────┐  │
│ │ ☑ 包1.pcapng   12.3MB  已转换  │  │
│ │ ☑ 包2.pcap     5.2MB   已转换  │  │
│ │ ☑ 包1.pcapng   12.3MB  已转换  │  │  ← 绿色 = 已转换
│ │ ☑ 包2.pcap     5.2MB   无握手包│  │  ← 橙黄色 = 无握手包
│ │ ☑ 包3.cap      8.1MB   失败    │  │  ← 红色 = 底层执行失败
│ └────────────────────────────────┘  │
│ ┌─ WIFI 列表 (共 20 项，正在跑 2 项，已排除 18 项) ─┐
│ │ 🟢 AA:BB:CC:DD:EE:01  CrackedWiFi   已破解 │  ← 绿色 = 已破解
│ │ 🔵 11:22:33:44:55:02  CurrentWiFi   正在跑 │  ← 蓝色 = 正在跑的目标
│ │ ⚪ 66:77:88:99:AA:03  RanWiFi       已跑过 │  ← 置灰弱化 = 过滤排除
│ └────────────────────────────────────────────┘
│ ┌─ 进度区（跑包时显示）───────────┐  │
│ │ 进度: ████████████░░░░░░ 45%   │  │
│ │ 速度: 12.3 MH/s  已破解: 2/5   │  │
│ │ 剩余时间: 00:12:34             │  │
│ └────────────────────────────────┘  │
└─────────────────────────────────────┘
```

**数据模型：**

```qml
// 抓包文件列表项
{
    filePath: "D:/captures/包1.pcapng",
    fileName: "包1.pcapng",
    fileSize: 1234567,
    modifiedTime: "2025-01-01 12:00",  // 修改时间
    enabled: true,        // 勾选状态
    status: "待转换"      // 待转换 / 已转换(绿) / 无握手包(橙黄) / 失败(红) / 去重「x/y」(蓝)
}

// WIFI 列表项（转换结果直接进模型）
{
    mac: "AA:BB:CC:DD:EE:FF",
    essid: "MyWiFi",
    sourceFile: "包1.pcapng",   // 来源抓包文件
    cracked: false,             // 是否已破解（跑包中实时更新，整行绿标）
    password: "",               // 破解密码（已破解时显示）
    skipped: false,             // 是否已在「已跑过」历史中（过滤开启时置灰弱化）
    enabled: true               // 是否勾选启用（对应来源抓包文件勾选状态）
}
```

**交互细节：**
- 拖拽时高亮拖拽区域（虚线边框 + 背景色变化）
- 拖入后自动追加到列表末尾，默认勾选
- **拖入文件夹**：递归扫描文件夹内所有 `*.pcap / *.pcapng / *.cap` 文件并添加
- **文件对话框过滤器**：`抓包文件 (*.pcap *.pcapng *.cap);;所有文件 (*.*)`
- 勾选状态变更时，若正在跑包则提示"修改将在下次运行时生效"
- **抓包状态细分（无握手包 / 失败）**：
  - 工具正常退出但未提取到有效握手记录（`pairsWritten == 0`）时，标为橙黄色的 **「无握手包」**（`themeManager.warning`），提示包内缺少握手或校验不完整，避免用户误认为软件出错；
  - 工具崩溃、进程超时、异常退出码非 0 时，标为红色的 **「失败」**（`themeManager.error`）。
- **转换成功**的包显示绿色 **「已转换」** 标记，并在合并去重后显示蓝色的 `去重「已去重/总数」`。
- **拖拽/添加后自动执行**：转换 → 合并 → 排除已跑 → 刷新 WIFI 列表
  （调用 `PipelineRunner::startConvertMerge()`，无需手动按钮）
- **WIFI 列表**在转换完成后自动刷新（转换结果直接进模型，不写中间文件）
- **跑包过程中**：hashcat 输出解析后实时更新 WIFI 列表项的 `cracked` / `password`
  角色，已破解项显示绿色 + 密码
- **进度区**：跑包时显示进度条 + 速度 + 已破解数 + 剩余时间（解析 hashcat 输出，
  见 §3.4 进度解析），空闲时隐藏
- WIFI 列表项支持点击复制 MAC 或 ESSID

---

### 3.1.1 跑包目标直观呈现设计（正在跑哪些包）

在勾选「过滤跑过的」（默认勾选）时，已跑过和已破解的项在列表中**不隐藏**，而是置灰弱化显示（保持列表全貌），并在开始跑包时从实际发送给 hashcat 的目标哈希行中排除。为解决跑包启动后“无法一眼识别当前实际在跑哪些包”的问题，采用以下四层直观呈现体系：

#### 1. 列表行内动态状态识别（最直观）
跑包进行中（`running` 时），列表通过颜色与标签清晰呈现三态关系：
- 🟢 **已破解项**：绿色状态圆点 + 绿色 MAC + 绿色 ESSID + `已破解` 绿色标签（`themeManager.success`）。
- 🔵 **正在跑项（当前破解目标）**：满足 `running && model.enabled && !dimmed` 的项，左侧圆点显示为**蓝色高亮**（`themeManager.info`，可带呼吸微动效），文字保持亮白主色，右侧亮起蓝色的 **「正在跑」**（或 **「破解中」**）标签。
- ⚪ **已排除项（已跑过/未勾选）**：置灰弱化（`textDisabled`，0.6 不透明度），显示灰色 `已跑过` 标签，表明本轮已被跳过。

#### 2. 顶部标题统计联动
WIFI 列表顶部标题栏实时显示本轮任务概览：
- **空闲时**：`WIFI 列表 (共 20 项，已排除 18 项)`
- **跑包中**：`WIFI 列表 (共 20 项，正在跑 2 项，已排除 18 项)`
一眼看清过滤后实际进入破解环节的目标数量。

#### 3. 跑包启动日志清单汇总
在点击「开始跑包」触发 `startCrack()` 时，主线程在日志面板第一行打印明确的目标清单：
```text
[信息] 开始跑包，当前目标共 2 个 AP (已自动排除 18 项已跑过/已破解)：
       • CMCC-Y8F3 (AA:BB:CC:DD:EE:01)
       • ChinaNet-6B2A (11:22:33:44:55:02)
```
用户无需翻找长列表即可掌握本次运行全景。

#### 4. 视图快速筛选切换（可选辅助）
当导入的握手包较多（如上百个 AP）时，可在列表工具栏提供 **「仅看正在跑」** 切换开关：
- 开启后列表只显示本轮正在跑的目标项，过滤掉置灰项，最大化空间利用；
- 跑包结束或取消切换后，立即恢复显示完整列表。

---

### 3.2 字典管理面板（左侧）

**功能需求：**

| 功能 | 说明 |
|------|------|
| **添加字典** | 点击"添加"打开文件对话框，支持多选字典文件 |
| **拖拽添加** | 支持拖拽字典文件到列表 |
| **勾选启停** | 每个字典前有 CheckBox，**未勾选的字典不参与跑包** |
| **排序** | 支持上移/下移调整字典执行顺序 |
| **删除** | 移除字典项 |
| **持久化** | 字典列表保存到 `字典列表.txt`，下次启动自动加载 |

**数据模型：**

```qml
// 字典列表项
{
    filePath: "J:/跑包/字典/精装新华字典",
    fileName: "精装新华字典",
    enabled: true,        // 勾选状态
    exists: true,         // 文件是否存在（不存在标红）
    size: 123456789       // 字典大小
}
```

**交互细节：**
- 不存在的字典路径标红显示，并提示"文件不存在"
- 勾选状态和顺序变更自动保存到 `字典列表.txt`
- 支持从 `字典列表.txt` 导入已有配置
- 支持导出当前列表到 `字典列表.txt`（覆盖）
- 支持从剪贴板粘贴字典路径（多行）
- **文件对话框过滤器**：`字典文件 (*.txt *.dic *.lst);;所有文件 (*.*)`
- **拖入文件夹**：递归扫描文件夹内所有文件并添加（字典无扩展名限制）
- **相对路径处理**：保存时相对工作目录的路径写相对形式，`\` 开头路径补盘符（与源脚本一致）

---

### 3.3 参数面板（左侧）

**功能需求：**

| 参数 | 控件 | 默认值 | 说明 |
|------|------|--------|------|
| 哈希模式 `-m` | ComboBox | 自动 | 自动识别（默认）/ 22000 (WPA-PBKDF2-PMKID+EAPOL) / 2500 (WPA-EAPOL-PBKDF2) |
| 攻击模式 `-a` | ComboBox | 0 | 0=字典 / 3=掩码 / 6=混合字典+掩码 / 7=混合掩码+字典 |
| 工作负载 `-w` | ComboBox | 4 | 1=低 / 2=默认 / 3=高 / 4=疯狂 |
| 设备类型 `-D` | ComboBox | 1,2,3 | 1=CPU / 2=GPU / 3=FPGA/DSP/协处理器 |
| 设备编号 `-d` | TextField | (空) | 指定具体设备，如 `1,2` |
| 块大小 `-c` | SpinBox | 1024 | 每设备工作项数 |
| 强制运行 `--force` | CheckBox | 开 | 忽略警告强制运行 |
| 显示状态 `--status` | CheckBox | 开 | 显示实时状态 |
| 状态定时 `--status-timer` | SpinBox | 10 | 状态刷新间隔（秒） |
| 规则文件 `-r` | FilePicker | (空) | 可添加多个规则文件 |
| 掩码 `-a 3` 时 | TextField | (空) | 掩码字符串，如 `?d?d?d?d?d?d?d?d` |
| 会话名 `--session` | TextField | (空) | 断点续跑会话名 |
| 恢复 `--restore` | CheckBox | 关 | 从上次会话恢复 |
| 输出文件 `-o` | FilePicker | 自动 | 破解结果输出路径 |
| 附加参数 | TextField | (空) | 透传其他 hashcat 参数 |
| 排除已跑 AP | CheckBox | 开 | 是否自动排除 `跑过的/` 目录中的历史 AP |
| 工作目录 | FilePicker | 握手包/ | hashcat 的工作目录（对应脚本 Push-Location） |

**参数面板布局：**

```
┌─ 参数面板 ─────────────────────────────┐
│ 哈希模式:  [自动识别 ▾]                │
│ 攻击模式:  [字典攻击 (0) ▾]             │
│ 工作负载:  [疯狂 (4) ▾]                 │
│ 设备类型:  [CPU+GPU+FPGA (1,2,3) ▾]     │
│ 设备编号:  [____________] (可选)         │
│ 块大小:    [1024]                       │
│ ☑ 强制运行 (--force)                    │
│ ☑ 显示状态 (--status)                   │
│ 状态定时:  [10] 秒                      │
│ 规则文件:  [添加...] [best64.rule] [×]  │
│ 掩码:      [____________] (攻击模式=3)  │
│ 会话名:    [____________]               │
│ ☐ 断点续跑 (--restore)                  │
│ 输出文件:  [自动 ▾] [浏览...]            │
│ 附加参数:  [____________________]        │
│ [恢复默认] [保存配置]                    │
└─────────────────────────────────────────┘
```

**参数持久化：**
- 参数保存到 `config/hashcat_config.json`
- 提供"恢复默认"和"保存配置"按钮
- 参数变更实时反映到命令行预览（只读 TextField 显示最终 hashcat 命令）

**自动模式说明：**
- 哈希模式选"自动识别"时，`-m` 参数**不传给 hashcat**，由 `HashcatRunner::detectMode`
  根据哈希文件扩展名决定（`.hc22000` → 22000，`.hccapx` → 2500）
- 命令行预览中自动模式显示为 `-m <自动:22000>`（根据当前哈希文件实时计算）

**编码处理：**
- 不再依赖终端控制台，**统一使用 UTF-8**
- hashcat 子进程输出通过 `QProcess` 读取，统一按 UTF-8 解码后直接显示在日志面板
- 所有文件读写（hc22000 / potfile / 字典列表 / app_config.json）统一 **UTF-8（无 BOM）**，详见 `DESIGN.md §7.1 编码约定`

---

### 3.4 运行日志面板（右侧）

**功能需求：**

| 功能 | 说明 |
|------|------|
| **实时日志** | 显示管线各阶段输出（转换、合并、排除、跑包） |
| **分级着色** | 信息=白色、成功=绿色、警告=黄色、错误=红色 |
| **hashcat 输出** | 实时捕获 hashcat 的 stdout/stderr 并显示（统一 UTF-8） |
| **原始日志** | **直接打印原始日志**，不做进度条/进度解析（进度显示在 WIFI 列表下方，见 §3.1） |
| **清空日志** | 按钮清空日志内容 |
| **自动滚动** | 新日志自动滚动到底部 |

**日志格式：**

```
[12:00:01] [信息] 开始转换握手包...
[12:00:02] [成功] 转换完成: 3 个文件
[12:00:03] [信息] 合并去重: 5 个 AP
[12:00:04] [信息] 排除已跑: 2 个
[12:00:05] [信息] 开始跑包 (字典 1/3: 精装新华字典)
[12:00:06] [信息] Progress.....: 45.00% (1234/2742)
[12:00:07] [信息] Speed.......: 1234.5 kH/s
[12:00:08] [成功] 字典完成: 精装新华字典
[12:00:09] [错误] 字典不存在: D:/dict/missing.txt
```

> **hashcat 原始输出**：hashcat 的 stdout/stderr 行原样追加到日志（统一 UTF-8 解码），
> 不做解析、不隐藏。**进度条和 hashcat 有用信息**（进度/速度/已破解/剩余时间）
> 由 `HashcatRunner` 解析后通过 `progressChanged` 信号更新到 **WIFI 列表下方的进度区**（§3.1）。

---

### 3.5 打开输出位置

**功能需求：**

| 功能 | 说明 |
|------|------|
| **打开输出位置** | 点击按钮打开输出目录（`password.txt` 所在目录），方便查看破解结果 |
| **打开合并文件位置** | 同时提供打开 `HB.hc22000` 所在目录的入口 |

**实现：**

```qml
// 打开 password.txt 所在目录（文件管理器）
Qt.openUrlExternally(Qt.resolvedUrl("file:///" + appConfig.outFile))
```

> **破解结果不单独显示列表**：已破解的 WIFI 直接在 WIFI 列表中变绿并显示密码（§3.1），
> 无需单独的结果面板。查看完整结果直接打开输出位置。

---

### 3.6 主操作按钮

| 按钮 | 行为 |
|------|------|
| **▶ 开始跑包** | 校验配置 → 异步执行完整管线（转换→合并→排除→跑包），UI 不阻塞 |
| **⏹ 停止** | 取消当前管线（终止 hashcat 进程），已写入 `password.txt` 的结果保留 |
| **📂 打开输出位置** | 打开输出目录（`password.txt` 所在目录），查看破解结果 |

> **异步执行**：所有按钮触发 `PipelineRunner::start*()` 后立即返回，
> 进度/日志/破解状态通过信号（`progressChanged` / `logMessage` / `finished`）回传，
> 详见 `DESIGN.md §6.1 异步执行模型`。

**按钮 → PipelineRunner 方法映射：**

| 按钮 | 方法 |
|------|------|
| ▶ 开始跑包 | `runner.start()` |
| ⏹ 停止 | `runner.cancel()` |
| 📂 打开输出位置 | QML `Qt.openUrlExternally`（无需 C++ 方法） |

> **已移除的按钮**：~~仅转换合并~~ / ~~提取 ESSID~~ / ~~导出已破解~~
> 这些步骤在拖拽/添加握手包后**自动执行**（转换→合并→排除→刷新 WIFI 列表），
> 无需手动触发（见 §3.1）。

### 3.7 开始跑包前的校验

点击"开始跑包"时，按顺序校验，失败则弹窗提示并中止：

| 顺序 | 校验项 | 失败提示 |
|------|--------|---------|
| 1 | hashcat.exe 存在 | "未找到 hashcat.exe，请在设置中配置路径" |
| 2 | hcxpcapngtool.exe 存在 | "未找到 hcxpcapngtool.exe，请在设置中配置路径" |
| 3 | 至少勾选 1 个握手包 | "请至少勾选一个握手包" |
| 4 | 至少勾选 1 个字典（攻击模式=0/6/7 时） | "请至少勾选一个字典" |
| 5 | 掩码非空（攻击模式=3 时） | "请输入掩码，如 ?d?d?d?d?d?d?d?d" |
| 6 | 工作目录存在 | "工作目录不存在，请检查设置" |

> 校验通过后置状态为 `Converting`，按钮变为"停止"。
> 拖拽/添加握手包后自动执行转换+合并（无需校验，直接后台执行）。

### 3.8 状态栏（底部）

| 元素 | 内容 |
|------|------|
| 破解统计 | `已破解 2 / 待破解 5`（来自 `WifiListModel` 的破解状态统计） |
| 当前字典 | `当前字典: 字典A.txt`（跑包阶段显示） |
| 用时 | `用时 00:03:45`（从开始跑包计时） |
| 工具状态 | hashcat/hcxpcapngtool 缺失时显示红色警告图标 |
| 当前阶段 | 转换中/合并中/排除中/跑包中（与状态机同步） |

### 3.9 对话框与提示

| 场景 | 方式 |
|------|------|
| 危险操作（清空列表/删除项/清空已跑历史） | 确认对话框（`MessageDialog`） |
| 校验失败 | 错误对话框（`MessageDialog`） |
| 转换失败 | 列表内红色标记 + 日志错误行（不弹窗，不中断） |
| 工具缺失 | 启动时状态栏警告 + 日志警告行 |
| 跑包完成 | 日志成功行 + 状态栏统计更新（不弹窗） |
| 停止确认 | 直接停止（hashcat 已破解结果保留），日志提示"已停止" |

### 3.10 启动检查

应用启动时自动执行：

1. 加载 `config/app_config.json`（不存在则用默认值）
2. 检测 hashcat.exe / hcxpcapngtool.exe 是否存在，缺失则状态栏警告
3. 恢复参数面板参数（`hashcatParams`）与「过滤跑过的」开关（`filterSkipped`）
4. 恢复字典列表（`dictionaryEntries`）
5. 检测未完成的 hashcat 会话（`*.restore`），提示是否继续（对应 §8.2）

### 3.11 空状态与引导

| 场景 | 显示 |
|------|------|
| 握手包列表为空 | 虚线框提示"拖拽抓包文件到此处，或点击添加" |
| 字典列表为空 | 提示"点击添加或拖拽字典文件" |
| WIFI 列表为空 | 提示"拖入抓包文件后自动解析显示" |
| 首次启动（无配置文件） | 弹窗引导设置工作目录（默认 `握手包/`） |

### 3.12 右键菜单

| 列表 | 菜单项 |
|------|--------|
| 握手包列表 | 添加文件 / 移除选中 / 清空 / 全选 / 全不选 / 反选 / 重试转换（失败项） |
| WIFI 列表 | 复制 MAC / 复制 ESSID / 复制密码（已破解项） |
| 字典列表 | 添加 / 移除选中 / 上移 / 下移 / 全选 / 全不选 / 反选 |
| 日志面板 | 复制选中 / 复制全部 / 清空 |

### 3.13 快捷键

| 快捷键 | 功能 |
|--------|------|
| `Ctrl+O` | 添加握手包 |
| `Ctrl+D` | 添加字典 |
| `Ctrl+Enter` | 开始跑包 |
| `Ctrl+Shift+Enter` | 停止 |
| `Ctrl+L` | 清空日志 |
| `F5` | 刷新 WIFI 列表 |

### 3.14 关于对话框

- 菜单栏"帮助 → 关于"打开
- 内容：应用名称、版本、Qt 版本、hashcat 版本、项目链接
- 版权与免责声明（仅限合法授权的 WiFi 测试）

### 3.15 窗口布局与响应式

| 项 | 说明 |
|----|------|
| 左右分栏 | 使用 `SplitView`，左右面板宽度可拖拽调整（默认 40% / 60%） |
| 最小窗口 | 1280×720，低于时显示滚动条 |
| 面板折叠 | 左侧面板支持折叠（点击标题栏），给日志更多空间 |
| 日志导出 | 日志面板提供"导出日志"按钮，保存为 UTF-8 文本文件 |
| 窗口状态 | 窗口大小/位置保存到 `app_config.json`，下次启动恢复 |
| 整体缩放与窗口大小联动 | 窗口尺寸与最小尺寸直接绑定至缩放比例（width: Math.round(1200 * themeManager.uiScale)、height: Math.round(780 * themeManager.uiScale)），优先使用 QML 原生声明式属性绑定自动联动，严禁编写冗余过程式 resize 逻辑 |

### 3.16 左侧「字典工具」版块（2026-10-03 去重，2026-10-05 补过滤 / 合并 / 拆分）

> 与跑包页零耦合：`DictionaryToolPage` 自建 6×`DictionaryListModel`（去重 3 + 过滤/合并/拆分各 1）
> + `DictToolRunner` + 去重独立 `LogListModel` + 过滤/合并/拆分共用 `LogListModel`，
> 不使用 Main.qml 的 `dictionaryModel`（勾选互不干扰、不被配置回写）。

```
DictionaryToolPage（objectName: "dictToolPage"）
├── 顶部 TabBar（objectName: "dictToolTabBar"）：字典去重 / 字典过滤 / 字典合并 / 字典拆分
├── StackLayout（objectName: "dictToolStack"，页序与页签一一对应）
│   ├── DedupPanel（objectName: "dedupPanel"，表单本体）
│   │   ├── 首行：标题「字典去重工具」（左）+ 模式切换（多文件去重/参考去重）+ 处理策略（右）
│   │   ├── 第二行：功能说明块（整功能特色说明，WordWrap，字号 12 略突出）
│   │   ├── 中部左列：模式A「字典列表」/ 模式B「参考来源（只读比对，不输出）」+「目标字典（去重输出）」
│   │   │   └── DictFileList（可复用列表卡：[+ 文件] [+ 目录] [清空] + 表头 + ListView 行 inline ✕）
│   │   ├── 中部右列「选项」：优先保留（大文件/小文件）+ 去首尾空白/忽略大小写/跳过空行/
│   │   │   目录递归/扩展名过滤 + 结果摘要表 + 日志
│   │   ├── 进度区：进度条 + 状态 + 估算行（输出设置上方）
│   │   └── 底栏：输出目录（写入位置=覆盖原文件时置灰）+ 打开输出目录 + 开始/停止
│   ├── FilterPanel（objectName: "filterPanel"，字典过滤）
│   │   ├── 左列「字典列表」+ 右列 DictResultPane（namePrefix: "filter"，选项 / 结果预览 / 合并日志三页）
│   │   ├── 选项：长度开关 + 最小/最大长度 + 汉字策略（不限/只保留/排除）+
│   │   │   包含文本/排除文本 + 写入位置（输出目录默认 / 覆盖原文件）+ 目录递归/扩展名过滤
│   │   └── 覆盖原文件时输出目录输入框置灰并禁用（validate 拦 min > max 与空输出目录）
│   ├── MergePanel（objectName: "mergePanel"，字典合并）
│   │   ├── 左列「字典列表（勾选顺序即拼接顺序）」+ 右列 DictResultPane（namePrefix: "merge"）
│   │   ├── 选项：输出文件名（默认「合并字典.txt」，只允许纯文件名）+ 目录递归/扩展名过滤
│   │   └── 结果摘要顶部显示「合并输出 → 路径」；只写输出目录，无覆盖选项
│   └── SplitPanel（objectName: "splitPanel"，字典拆分）
│       ├── 左列「字典列表」+ 右列 DictResultPane（namePrefix: "split"，拆分结果按分片逐行）
│       ├── 选项区最上方：拆分方式（按份数 / 按每份大小两个 Radio）+ 其下份数（1–10000）/ 每份大小（MB，默认 200）+ 目录递归/扩展名过滤
│       └── 份数 Tooltip 写明实际片数可能少于填写份数（保每片等长）；只写输出目录，无覆盖选项
└── 右列复用组件 ui/DictResultPane.qml（TabBar 选项/结果预览/日志 + StackLayout + 各页独立滚动；
    选项页内容由调用方注入，结果与日志由属性驱动）
```

- **每个选项都有悬停说明**（`OptionRow.help` 非空，测试遍历兜底）；每个面板标题下方第二行有整功能特色说明块。
- 无输入点「开始」→ 弹错误框且不触发 runner；`running=true` 时四个面板的全部输入控件禁用（共用同一个 `DictToolRunner`，一次只跑一个任务）。
- 组件：`ui/OptionRow.qml`（选项行壳）→ `ui/DictFileList.qml`（列表卡）→
  `ui/DictResultPane.qml`（右列复用）→ `ui/DedupPanel.qml` / `ui/FilterPanel.qml` /
  `ui/MergePanel.qml` / `ui/SplitPanel.qml`（四个表单）→ `ui/DictionaryToolPage.qml`（页面壳，
  直挂左侧导航「字典工具」）。

---

## 4. 状态机

```
┌─────────┐   拖拽/添加后自动   ┌──────────┐
│  Idle   │ ─────────────────▶ │ Converting│
└─────────┘                    └────┬─────┘
     ▲                              │ 完成
     │                              ▼
     │                         ┌──────────┐
     │                         │ Merging  │
     │                         └────┬─────┘
     │                              │ 完成
     │                              ▼
     │                         ┌──────────┐
     │                         │Excluding │
     │                         └────┬─────┘
     │                              │ 完成
     │                              ▼
     │                         ┌──────────┐
     │                         │ Cracking │ ◀── 可取消
     │                         └────┬─────┘
     │                              │ 完成
     │                              ▼
     └─────────────────────────┌──────────┐
                              │   Done   │
                              └──────────┘
```

| 状态 | 说明 | 可执行操作 |
|------|------|-----------|
| `Idle` | 空闲 | 开始跑包、打开输出位置 |
| `Converting` | 转换中（拖拽后自动） | 停止 |
| `Merging` | 合并中（拖拽后自动） | 停止 |
| `Excluding` | 排除中（拖拽后自动） | 停止 |
| `Cracking` | 跑包中 | 停止 |
| `Done` | 完成 | 开始跑包、打开输出位置 |

> **自动转换合并**：拖拽/添加握手包后自动进入 `Converting → Merging → Excluding`，
> 完成后刷新 WIFI 列表并回到 `Idle`（无需手动按钮）。
> **跑包**：点击"开始跑包"后进入 `Cracking`，完成后回到 `Idle`。

---

## 5. QML 组件结构

```
Main.qml
├── ApplicationWindow
│   ├── MenuBar (文件/编辑/帮助)
│   │   ├── 文件: 添加握手包(Ctrl+O) / 添加字典(Ctrl+D) / 退出
│   │   ├── 编辑: 全选 / 清空日志(Ctrl+L)
│   │   └── 帮助: 关于
│   ├── RowLayout (主布局)
│   │   ├── LeftPanel (左侧面板)
│   │   │   ├── HandshakePanel      # 握手包管理
│   │   │   │   ├── AddButton / RemoveButton / ClearButton
│   │   │   │   ├── DropArea
│   │   │   │   ├── ListView (HandshakeModel)   # 抓包文件列表
│   │   │   │   ├── ListView (WifiListModel)    # WIFI 列表（绿色=已破解）
│   │   │   │   └── ProgressArea                # 进度区（跑包时显示）
│   │   │   │       ├── ProgressBar             # 进度条
│   │   │   │       ├── SpeedLabel              # 速度
│   │   │   │       ├── RecoveredLabel          # 已破解数
│   │   │   │       └── TimeLabel               # 剩余时间
│   │   │   ├── DictionaryPanel     # 字典管理
│   │   │   │   ├── AddButton / RemoveButton / ClearButton
│   │   │   │   ├── DropArea
│   │   │   │   └── ListView (DictionaryModel)
│   │   │   └── ParameterPanel      # 参数面板
│   │   │       ├── ComboBoxes
│   │   │       ├── SpinBoxes
│   │   │       ├── CheckBoxes
│   │   │       └── CommandPreview
│   │   └── RightPanel (右侧面板)
│   │       └── LogPanel            # 运行日志（原始日志，无进度条）
│   │           ├── ListView (LogModel)
│   │           └── ClearButton
│   └── BottomBar (底部状态栏)
│       ├── StatusLabel (破解统计/当前字典/用时/工具状态)
│       └── ActionButtons (开始/停止/打开输出位置)
└── SettingsDialog (设置: 工作目录/工具路径/字典列表)
```

**QML 单例（注册到 QML 引擎）：**

| 单例 | 类型 | 用途 |
|------|------|------|
| `AppConfig` | `QObject` | 全局配置读写（工作目录/工具路径） |
| `PipelineRunner` | `QObject` | 管线控制（全局唯一实例） |
| `HashcatConfig` | `QObject` | 参数面板绑定（全局唯一实例） |
```

---

## 6. QML ↔ C++ 数据模型

| QML 组件 | C++ 模型 | 类型 | 职责 |
|----------|----------|------|------|
| 握手包列表 | `HandshakeListModel` | `QAbstractListModel` | 添加/拖拽/勾选/状态（待转换/转换中/已转换/失败） |
| WIFI 列表 | `WifiListModel` | `QAbstractListModel` | 转换结果直接进模型，显示 MAC + ESSID + 破解状态（绿色=已破解） |
| 字典列表 | `DictionaryListModel` | `QAbstractListModel` | 添加/勾选/排序/持久化到 `字典列表.txt` |
| 日志列表 | `LogListModel` | `QAbstractListModel` | 分级日志（信息/成功/警告/错误） |
| 参数面板 | `HashcatConfigModel` | `QObject` (属性绑定) | 全部 hashcat 参数，实时生成命令行预览 |
| 管线控制 | `PipelineRunner` | `QObject` (信号/槽) | 异步执行、进度/日志/破解状态信号 |
| 全局配置 | `AppConfig` | `QObject` (属性绑定) | 工作目录/工具路径/握手包列表持久化 |

> **模型职责边界**：`src/ui/` 各模型只做 QML 适配（`QAbstractListModel` 接口），
> 业务逻辑全部委托给底层模块（`PcapConverter`、`Hc22000Parser`、`EssidDecoder`、
> `DictionaryLoader`、`PipelineRunner` 等），保持高内聚低耦合。

### 6.1 模型角色定义

```cpp
// HandshakeListModel 角色
enum HandshakeRoles {
    FilePathRole,       // 完整路径
    FileNameRole,       // 文件名
    FileSizeRole,       // 大小（字节）
    ModifiedTimeRole,   // 修改时间
    EnabledRole,        // 勾选状态
    StatusRole,         // 待转换/转换中/已转换/失败
    ApCountRole,        // 转换后提取的 AP 数量
    QualityRole         // 质量评分（优/良/差/无效）
};

// WifiListModel 角色
enum WifiRoles {
    MacRole,        // AP MAC
    EssidRole,      // ESSID 文本（UTF-8）
    SourceFileRole, // 来源抓包文件
    CrackedRole,    // 是否已破解（跑包中实时更新，绿色显示）
    PasswordRole    // 破解密码（已破解时显示）
};

// DictionaryListModel 角色
enum DictionaryRoles {
    FilePathRole,   // 完整路径
    FileNameRole,   // 文件名
    EnabledRole,    // 勾选状态
    ExistsRole,     // 文件是否存在
    SizeRole        // 字典大小
};
```

### 6.2 模型方法（Q_INVOKABLE）

| 模型 | 方法 |
|------|------|
| `HandshakeListModel` | `addFiles(paths)` / `removeAt(i)` / `clear()` / `setEnabled(i, bool)` / `setAllEnabled(bool)` / `invertEnabled()` / `retryConvert(i)` / `loadFromConfig()` / `saveToConfig()` |
| `WifiListModel` | `refresh(records)` / `clear()` / `updateCracked(mac, password)` / `setCracked(results)` |
| `DictionaryListModel` | `addPaths(paths)` / `removeAt(i)` / `moveUp(i)` / `moveDown(i)` / `setEnabled(i, bool)` / `setAllEnabled(bool)` / `invertEnabled()` / `loadFromFile()` / `saveToFile()` / `importFromClipboard(text)` |
| `LogListModel` | `append(text, level)` / `clear()` / `maxRows`（默认 5000，含 64 行迟滞窗口，超出批量截断最旧） / `allText()` / `copyAll()` |

---

## 7. 交互细节补充

### 7.1 拖拽支持

```qml
DropArea {
    id: handshakeDropArea
    anchors.fill: parent

    onEntered: (drag) => {
        if (drag.hasUrls) {
            drag.accept(Qt.CopyAction)
            dropHighlight.visible = true
        }
    }

    onDropped: (drop) => {
        dropHighlight.visible = false
        for (const url of drop.urls) {
            const path = url.toString().replace("file:///", "")
            if (path.endsWith(".pcap") || path.endsWith(".pcapng") || path.endsWith(".cap")) {
                handshakeModel.addFile(path)
            }
        }
    }
}
```

### 7.2 勾选启停逻辑

```qml
// 握手包勾选
CheckBox {
    checked: model.enabled
    onCheckedChanged: handshakeModel.setEnabled(index, checked)
}

// 字典勾选
CheckBox {
    checked: model.enabled
    onCheckedChanged: dictionaryModel.setEnabled(index, checked)
}
```

### 7.3 参数面板 → 命令行预览

```qml
// 实时生成 hashcat 命令行
function buildCommand() {
    // 自动模式：-m 不传，由 detectMode 按扩展名识别
    let modeArg = modeCombo.currentValue === "auto"
        ? "" : ` -m ${modeCombo.currentValue}`
    let cmd = `hashcat${modeArg} -a ${attackCombo.currentValue}`
    cmd += ` -w ${workloadCombo.currentValue}`
    cmd += ` -D ${deviceTypeCombo.currentValue}`
    if (deviceIdField.text) cmd += ` -d ${deviceIdField.text}`
    cmd += ` -c ${blockSizeSpin.value}`
    if (forceCheck.checked) cmd += ` --force`
    if (statusCheck.checked) cmd += ` --status`
    cmd += ` --status-timer ${statusTimerSpin.value}`
    for (const rule of ruleModel) cmd += ` -r ${rule}`
    if (attackCombo.currentValue === 3 && maskField.text) cmd += ` ${maskField.text}`
    if (sessionField.text) cmd += ` --session ${sessionField.text}`
    if (restoreCheck.checked) cmd += ` --restore`
    if (extraArgsField.text) cmd += ` ${extraArgsField.text}`
    return cmd
}
```

---

## 8. 其他建议功能（补充）

### 8.1 已跑 AP 管理

- 在设置对话框或独立管理窗口显示 `跑过的/` 目录中的历史 AP
- 支持手动删除某个已跑 AP（重新跑该 AP）
- 支持一键清空已跑历史
- 已跑 AP 在跑包时自动排除（`RanApExcluder`）

### 8.2 断点续跑

- 参数面板的会话名 + 恢复选项，配合 hashcat `--session` / `--restore`
- 应用重启后自动检测未完成的会话（hashcat 会话文件位于 hashcat 工作目录），提示是否继续
- 会话文件位置：hashcat 工作目录下的 `*.restore` 文件

### 8.3 结果持久化

- 破解结果自动保存到 `password.txt`（与脚本一致）
- 应用启动时自动加载历史结果，WIFI 列表中已破解的 AP 显示绿色 + 密码

### 8.4 批量操作

- 握手包列表支持"全选/全不选/反选"
- 字典列表支持"全选/全不选/反选"

### 8.5 工具路径配置

- 设置页允许自定义 `hashcat.exe` 和 `hcxpcapngtool.exe` 路径
- 自动检测默认路径（`tools/hashcat/`、`tools/MSYS2/hcxtools/`）
- 工具缺失时在状态栏警告
- 工具路径保存到 `config/app_config.json`

### 8.6 深色/浅色主题

- 跟随系统主题（`Qt.styleHints.colorScheme`）
- 提供手动切换

### 8.7 多语言

- 中文为主，预留英文翻译（`qsTr` + `.ts` 文件）

### 8.8 握手包质量显示

- 握手包列表项显示转换后的质量评分（对应 `HandshakeQuality`）
- 质量等级：优（PMKID）/ 良（authorized EAPOL）/ 差（challenge EAPOL）/ 无效（跳过）
- 鼠标悬停显示详细评分原因（LE/BE/replaycount 扣分）

### 8.9 转换失败处理

- 转换失败的包在列表中标记红色，提示"抓包质量不足或无有效握手"
- 提供"重试转换"按钮
- 转换失败不影响其他包的继续处理

---

## 9. 与后端模块的对应关系

| UI 功能 | 后端模块 |
|---------|----------|
| 握手包添加/拖拽/勾选 | `HandshakeListModel` + `PcapConverter` (转换) |
| 拖拽后自动转换合并 | `PcapConverter` + `HashMerger` + `RanApExcluder`（自动执行） |
| WIFI 列表（转换结果直接进模型） | `WifiListModel` + `EssidDecoder` + `Hc22000Parser` |
| WIFI 列表破解状态（绿色） | `WifiListModel` + `PipelineRunner::crackedResults` |
| 字典添加/勾选/排序 | `DictionaryListModel` + `DictionaryLoader` (加载/保存) |
| 参数面板 | `HashcatConfigModel` + `HashcatRunner` (执行) |
| 开始跑包 | `PipelineRunner` (异步编排) |
| 日志面板 | `LogListModel` + `PipelineRunner` 信号 |
| 进度区（WIFI 列表下方） | `PipelineRunner::progressChanged` + hashcat 输出解析 |
| 打开输出位置 | QML `Qt.openUrlExternally` |
| 已跑 AP 排除 | `RanApExcluder` |
| 工作目录/工具路径设置 | `AppConfig` (config/app_config.json) |
| 握手包列表持久化 | `HandshakeListModel` + `AppConfig` |

---

## 10. 在线猜密码页（OnlineGuessPage.qml）

> 侧栏「猜密码」入口。三栏布局：左网卡 / 中 WiFi（过滤 + 扫描）/ 右字典 / 下日志，
> 进度区与跑包页同风格（状态 / 进度 / 速度 / 已破解 / 剩余 / 字典 + 百分比条）。

### 10.1 列表

- WiFi 行：勾选框 · SSID（猜中变绿）· 第二行 `BSSID · 已试 n/m · 密码`（密码默认 `••••••`，
  由工具栏「显示密码」按钮切换）· 信号强度 · 右侧每行状态。
- 每行状态：`等待 / 尝试中 / 已猜中 / 没试出来 / 不可猜 / 待重试 / 已取消`；
  「待重试」用警告色，其余用次要文字色。
- 认证类型不在白名单（企业级/OWE/未知）的行标「不可猜」并置灰，勾选也不会消耗时间。

### 10.2 参数与操作

| 控件 | 默认 | 说明 |
|------|------|------|
| 循环方式 | 一个密码扫完所有 WiFi | 可切「一个 WiFi 跑完所有密码」；**勾选多张网卡时两种方式都会并行**：一码扫全网 = 同一密码分给多张卡同时试不同 WiFi（轮次顺序不变），一网跑全码 = 每张卡各跑一个 WiFi，日志会说明 |
| 首个成功即停 | 关 | 继续扫其余 WiFi |
| 尝试间隔 | 3 s（0–60） | 每条密码之间歇几秒，降低触发 AP 防护的概率 |
| 重试次数 | 3（0–10） | 读不到结果时同一密码再试几次 |
| 连接超时 / 断开超时 | 12 s / 5 s | 单次判定的等待上限 |

- 工具栏右侧：`进度 x/y · 已猜中 n 个`（objectName `onlineAttemptedLabel`）、
  「清空进度」（`onlineClearAttemptedButton`）、「显示密码」、「打开结果目录」。
- 三空启动（没勾网卡/WiFi/字典）只做行内提示 + 警告日志，不弹模态。

### 10.3 续跑对话框（三态）

有可续跑进度时点「开始」弹 `onlineResumeDialog`，正文写明上次进度，底部三个按钮：

| 按钮 | 行为 |
|------|------|
| 继续上次 | `setResumeEnabled(true)` 后开跑，从每 WiFi 的游标处继续 |
| 从头开始 | `discardProgress()` 后开跑，进度清零 |
| 取消 | 只关窗，不动进度、不开跑（**按 Esc 等价于取消**） |

> 旧版只有「是/否」：按 Esc 会被当成「否」→ 删断点并立刻开跑，用户本意是取消却丢了进度。

### 10.4 隐私与日志

- 已猜中密码默认打码，点「显示密码」才显示明文（截图/录屏不泄露）。
- 日志统一 `[信息] / [警告] / [错误]` 前缀，`Main.qml` 按前缀着色（失败行不会被染绿）。
- 程序关闭时置取消位，正在进行的扫描/连接在 200ms 切片内退出。

---

## 11. 跑包工作区分栏布局与卡片设计（CrackWorkspace.qml）

> 跑包页采用水平左右分栏排布，左侧为工作区与进度控制，右侧为功能卡片与快捷操作。
> 支持中间手柄拖拽动态调节左右宽度（默认 260px，限制在 220~380px）。

### 11.1 左侧工作区（向左收窄）

- **顶部 TabBar**：握手包、已跑过、字典、参数、日志五个子页标签。
- **中间内容区**：多列表格 `CrackTargetTable` 及各子页面板，自适应填充上下空间。
- **底部收窄卡片**：
  1. `CrackProgressPanel`：进度、速度、已破解数、剩余时间动态胶囊面板。
  2. `StatusBar`：开始/停止/暂停/恢复等运行控制，以及状态提示与总计统计标签；收窄后隐藏「打开工作目录」按钮，保持横向视觉平衡与紧凑。

### 11.2 右侧选项卡片（顶部紧凑指标 + 底部对齐充满）

右侧栏整体纵向充满窗口，下部选项卡片统一对齐到底部，上部卡片紧凑展示关键指标：

- **卡片 0：目标统计（CrackStatsCard，顶部紧凑展示）**
  - 去除繁复文字说明，将握手包、WIFI 目标、已破解、待破解 4 个核心数字指标横向排在同一行，卡片高度紧凑自适应（约 75px），不占用多余垂直空间。
  - 下方设有弹性空白占位（Spacer），将下方选项卡片组自然推至右栏底端。
- **卡片 1：显示与过滤（CrackTargetOptionsCard）**
  - 4 个过滤复选框：平铺显示（展开每个握手包）、隐藏空包、隐藏重复项、过滤跑过的。
- **卡片 2：定时休息（CrackRestCard）**
  - 控制参数：持续工作时长（默认 30 分钟）与休息时长（默认 5 分钟）SpinBox。
  - 动态状态：启用复选框，运行中显示工作/休息状态胶囊与倒计时。
- **卡片 3：完成后操作（CrackPostActionCard）**
  - 电源动作：无操作 / 睡眠 / 休眠 / 关机 下拉选择。
  - 防误触机制：任务全部完成时弹出 30 秒倒计时防误触对话框（`PostActionCountdownDialog`），可手动确认或取消。
- **卡片 4：快捷操作（CrackActionsCard，固定在右下角）**
  - 集中放置「📤 导出已破解」（集成已破解数量绿色数字角标）与「📂 打开工作目录」按钮。
  - 紧密贴合右栏底部，使右侧面板自顶到底垂直完全充满，布局紧凑协调。