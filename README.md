# PaneFerry

PaneFerry 是一款 Windows 原生窗口切换器，支持同应用窗口分组、窗口别名和[单双屏布局](#window-layout)。

| 浅色模式示意 | 深色模式示意 |
| :---: | :---: |
| ![浅色窗口网格，选中照片窗口](resources/previews/light.png) | ![深色窗口网格，选中照片窗口](resources/previews/dark.png) |

## 安装

已测试系统：Windows 10 22H2（内部版本 19045）和 Windows 11 的 x64 系统

- **安装版** 运行 `PaneFerry-x.x.x-win-x64-Setup.exe`，安装后从开始菜单打开。无需管理员权限。
- **便携版** 解压 ZIP 文件，双击 `PaneFerry.exe`。

## 使用

点击系统托盘中的 PaneFerry 图标即可打开设置。同一桌面上只启用一个 `Alt + Tab` 切换器。

### 切换窗口

| 快捷键 | 操作 |
| --- | --- |
| `Alt + Tab` | 按住 `Alt`，连按 `Tab` 选择窗口，松开 `Alt` 切换 |
| `Alt + Shift + Tab` | 反向选择窗口 |
| `` Alt + ` `` | 只切换当前应用的窗口（反引号键在 Tab 上方） |
| `Esc` | 取消切换 |
| `Win + Tab` | 打开固定面板，需先在托盘菜单中启用 |
| 方向键 / `Enter` | 在固定面板中用方向键选择窗口，按 `Enter` 确认 |
| 空格 / `Backspace` | 开启分组后，按空格进入分组，按 `Backspace` 返回总览 |
| `Shift + F10` | 打开窗口菜单，可为组内窗口设置别名 |

<a name="window-layout"></a>

### 窗口布局

按 `Alt + Z` 打开布局面板。如果正在用 `Alt + Tab` 选窗口，直接按 `Z` 即可。双屏时按 `Tab` 切换目标屏幕。

从左侧的 8 种模板中选一种，把右侧的窗口拖进中间的分区，桌面会实时显示布局效果。拖动分隔线调整比例，拖动分区交换窗口。

| 方格视图 · 填入空位 | 列表视图 · 交换位置 |
| :---: | :---: |
| ![「主一辅二」布局中，选中的「交互设计笔记」可以放进右下角的空位](resources/previews/layout-grid.png) | ![把右侧的「照片」拖到左侧的「视觉规范」上，目标分区提示「松开交换」](resources/previews/layout-swap.png) |

按 `Esc` 或点击「关闭」，当前虚拟桌面上的布局窗口会一起显示在其他普通窗口前面。

| 默认操作 | 效果 |
| --- | --- |
| `Alt + ← / →` | 单屏时占左半屏或右半屏，双屏时移到上一屏或下一屏 |
| `Alt + Shift + ← / →` | 在当前屏幕左右分屏 |
| `Alt + Shift + ↑ / ↓` | 在当前屏幕上下分屏 |
| `Alt + ↑ / ↓` | 最大化或还原 |
| 按住 `Shift` 拖动标题栏 | 分区高亮后先松开鼠标，让窗口吸附到该分区 |

默认情况下，`Alt + ← / →` 会占用浏览器和文件资源管理器的后退、前进快捷键。

[查看完整使用说明](resources/使用说明.txt)

## 从源码构建

<details>
<summary>查看构建环境、命令和项目目录</summary>

安装 Visual Studio Build Tools 2026 的 C++ 桌面工作负载、Windows 11 SDK 和 CMake 4.2 或更高版本。在仓库根目录打开 PowerShell，运行以下命令。

```powershell
cmake --preset x64
cmake --build --preset release
ctest --preset release
./tools/package.ps1
```

使用 VS 2022 时，改用 `cmake -S . -B out/x64 -G "Visual Studio 17 2022" -A x64` 配置，再用 `cmake --build out/x64 --config Release` 构建。

`session_rules`、`keyboard_recovery` 和 `layout_geometry` 可无人值守运行。`native_checks`、`layout_native`、`layout_external` 和 `layout_workflow` 需要已解锁的 Windows 交互式桌面。双屏用例需要两块扩展屏幕。测试会短暂打开窗口，原生悬停检查会移动指针并采样测试图案，请避免操作鼠标。

构建使用静态 MSVC 运行库。程序位于 `out/x64/Release/PaneFerry.exe`，便携包位于 `dist/`。制作安装版需要 NSIS 3.13 或更高版本。将 `makensis.exe` 加入 PATH 后运行 `./tools/package.ps1 -Installer`。

### 项目目录

`src/` 存放源码，`resources/` 存放图标、清单和使用说明，`tests/` 和 `tools/` 分别存放测试和打包脚本。`out/` 和 `dist/` 是本地构建和打包目录，不纳入版本控制。

</details>

## 许可

项目采用 [GNU GPL-3.0-only](LICENSE) 许可。发布二进制版本时，请同时提供对应版本的完整源码和许可声明，并注明源码的获取位置。

## 支持项目

<table>
  <tr>
    <td align="center"><img src="resources/donate-alipay-qr.png" width="220" alt="支付宝捐赠二维码"><br><strong>支付宝</strong><br>打开支付宝扫一扫</td>
    <td align="center"><img src="resources/donate-wechat-qr.png" width="220" alt="微信捐赠二维码"><br><strong>微信</strong><br>打开微信扫一扫</td>
  </tr>
</table>
