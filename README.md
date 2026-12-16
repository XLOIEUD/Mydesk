<div align="center">
  <img src="assets/mydesk_icon.svg" width="112" height="112" alt="Mydesk Logo" />
  <h1>Mydesk</h1>
  <p><b>极致轻量的 Windows 11 原生透明悬浮 Dock 启动器</b></p>
  <p>纯 C++20 + Win32 + Direct2D 手写 · 1.45 MB 单文件 · 0.27 MB 待机工作集 · 0.00% 待机 CPU</p>

  <p>
    <img src="https://img.shields.io/badge/Platform-Windows%2010%20%2F%2011-0078D4?style=flat-square&logo=windows" alt="Windows" />
    <img src="https://img.shields.io/badge/Language-C%2B%2B20-00599C?style=flat-square&logo=cplusplus" alt="C++20" />
    <img src="https://img.shields.io/badge/Renderer-Direct2D%20%2B%20WIC-60A5FA?style=flat-square" alt="Direct2D" />
    <img src="https://img.shields.io/badge/Binary-~1.45%20MB-22C55E?style=flat-square" alt="Size" />
    <img src="https://img.shields.io/badge/License-MIT-black?style=flat-square" alt="MIT License" />
  </p>
</div>

---

## 📸 实景预览

### 120Hz 弹簧鱼眼动效 · 贴边自动隐藏实录
<p align="center">
  <img src="assets/showcase_motion.gif" alt="Mydesk 120Hz Spring Fisheye & Auto-Hide Demo" width="100%" />
</p>

### 完整桌面实景 · 二次元主题 & 原版主题一键切换
<p align="center">
  <img src="assets/showcase_desktop.png" alt="Mydesk Full Desktop & Dual Theme Showcase" width="100%" />
</p>

### 原生 Direct2D 控制面板 · 全功能 Bento 一览
<p align="center">
  <img src="assets/showcase_panel.png" alt="Mydesk Control Panel Bento Showcase" width="100%" />
</p>

---

## ✨ 为什么做 Mydesk？

厌倦了 Electron / WebView 桌面工具动辄 150~300 MB 的内存开销？

**Mydesk** 不依赖任何第三方框架（无 Electron、无 .NET 运行时、无 WebView2），完全使用 **纯原生 C++20 + Win32 Layered Window + Direct2D / DirectWrite / WIC** 从零构建，将 macOS 风格的丝滑鱼眼 Dock 与 Windows 11 Fluent 美学合二为一。

### 🏆 实测性能对比

| 指标 | Mydesk (原生 C++20) | 常见 Electron / WebView2 启动器 |
| :--- | :--- | :--- |
| **单文件体积** | **~1.45 MB**（零外部 DLL 依赖） | 80 ~ 180 MB |
| **待机工作集内存** | **~0.27 MB**（收起自动回收工作集） | 120 ~ 300 MB+ |
| **待机 CPU 占用** | **0.00%**（静止时完全关闭渲染定时器） | 0.5% ~ 3% |
| **启动速度** | **< 0.25 秒** | 2 ~ 5 秒 |
| **进程树归属** | **Explorer COM 委托启动**（子进程独立归类） | 子进程常归入启动器名下 |

---

## 🚀 核心特性

- **100% 真·透明悬浮 & 跨进程点击穿透**
  - 基于 `WS_EX_LAYERED` + Direct2D 逐像素 Alpha 合成，无边框、无阴影框、无底板；
  - 图标外空白区 100% 穿透点击；图标内部加装肉眼不可见的 `1/255` 命中护盾，彻底杜绝中空图标（如 Edge）悬停抖动。
- **120Hz 二阶阻尼弹簧物理动效**
  - 悬停采用近临界阻尼弹簧方程与余弦鱼眼波浪放大算法，支持启动微弹跳反馈；
  - 支持 **贴边自动隐藏**（彻底隐形无条纹，鼠标划至屏幕边缘瞬间滑出）与 `Alt + Space` 全局呼出。
- **拖拽排序 & 自由分组**
  - 支持直接从桌面/资源管理器拖入 `.exe` / `.lnk` / `.url` / 文件夹；
  - 按住图标左右拖动即可实时重排，拖出最左/最右端自动独立成组，右键亦可随时开关分组竖线 `|`；
  - 支持回收站右键 **「清空回收站 / 静默快速清空」**、**智能连击防抖启动**（无论单击、双击还是三击，短时间连击只启动一次，间隔后再点可多开）。
- **一键主题切换 + 智能大图处理算法**
  - 内置原生 Direct2D **Mydesk 控制面板**（按需创建，关闭即 100% 释放内存）；
  - 一键在 **原版系统图标** 与 **自定义主题（如二次元图标包）** 间毫秒级切换；
  - 选图或**直接把 2K/4K 大图拖到控制面板软件行上**，内置算法自动完成：**内容感知居中裁方 → Fant 面积积分 256×256 超采样 → 细节微锐化 → 自动为直角方图套上抗锯齿圆角蒙版**。
- **零门槛文件夹 + 中文 YAML 预设系统**
  - 所有配置和图片都保存在程序同级的 `MydeskData/` 目录下，支持一键 **导出预设包 / 导入外部预设包**，备份分享只需复制一个文件夹。
- **深浅色自适应矢量托盘图标**
  - 运行时按屏幕 DPI 矢量直绘托盘图标，并自动跟随 Windows 任务栏深色/浅色模式切换配色。

---

## 📁 直观的数据目录结构

首次运行 `Mydesk.exe` 后会在同级自动生成 `MydeskData/`：

```text
Mydesk.exe
MydeskData/
├── config.yaml                  # 全局设置与软件排布（全中文注释，记事本直接可读）
├── themes/                      # 主题库（一个文件夹 = 一个主题）
│   ├── default/                 # 原版系统原生图标主题
│   │   └── theme.yaml
│   └── my_theme/                # 自定义主题（将同名 PNG 放进 icons/ 即自动匹配）
│       ├── theme.yaml
│       └── icons/
│           ├── edge.png
│           ├── qq.png
│           └── ...
└── presets/                     # 导出的预设包存放目录
```

---

## ⌨️ 快捷操作指南

| 操作 | 效果 |
| :--- | :--- |
| 鼠标移至屏幕顶部/底部边缘 | 瞬间滑出 Dock（贴边隐藏模式下） |
| `Alt + Space` | 全局显示 / 隐藏 Dock |
| 左键点击图标 | 立即启动软件（内置智能连击防抖：短时间连击只开一次，间隔后再点可多开） |
| 按住左键横向拖动图标 | 自由调整顺序 / 拖至两端外侧独立成组 |
| 拖入 `.exe` / `.lnk` / 文件夹到 Dock | 直接添加到 Dock 栏 |
| 右键图标 / 托盘 | 打开 **Mydesk 控制面板**、一键切换主题、换图标、清空回收站、开机自启等 |

---

## 📥 下载使用（推荐）

直接前往 [GitHub Releases](https://github.com/XLOIEUD/Mydesk/releases/latest) 下载 **`Mydesk-v2.0.0-win64-portable.zip`**（仅 ~0.57 MB，解压后双击 `Mydesk.exe` 即可运行，无需安装任何运行库）。

---

## 🛠️ 从源码编译

需要任意支持 C++20 的 **MinGW-w64 UCRT (GCC 13+)**（例如通过 `winget install BrechtSanders.WinLibs.POSIX.UCRT` 安装）：

```bat
git clone https://github.com/XLOIEUD/Mydesk.git
cd Mydesk
build.bat
```

编译产物会直接输出至 `build\Mydesk.exe`（静态链接单文件，直接双击运行即可）。

---

## 📄 开源协议

本项目基于 [MIT License](LICENSE) 开源，欢迎 Star、Fork 与 PR！
