# PaneFerry

PaneFerry 是一款原生窗口切换器，适用于 Windows 10 22H2（内部版本 19045）和 Windows 11 的 x64 系统。Windows 10 使用纯色面板背景。启动后，可以通过通知区域的「PaneFerry」图标打开设置。如果同时使用其他 Alt+Tab 切换器，请在同一桌面只启用其中一个。

| 浅色模式示意 | 深色模式示意 |
| :---: | :---: |
| ![浅色窗口网格，选中照片窗口](resources/previews/light.png) | ![深色窗口网格，选中照片窗口](resources/previews/dark.png) |

项目源码采用 [GNU GPL-3.0-only](LICENSE) 许可。你可以获取、修改源码，并按许可条款重新分发。发行二进制版本时，请提供与该版本对应的完整源码和许可声明。

- **安装版**：双击 `PaneFerry-0.1.5-win-x64-Setup.exe`，按向导完成安装，再从开始菜单打开 PaneFerry。程序安装在当前用户的 `%LOCALAPPDATA%\Programs\PaneFerry`，不需要管理员权限。升级时，安装器会请求正在运行的已安装版本退出；如果提示程序仍在运行，请从托盘退出后点击「重试」。要卸载，可以打开 Windows「设置 → 应用」。
- **便携版**：解压 ZIP 后双击 `PaneFerry.exe` 即可运行。如果要从便携版换成安装版，并且已经开启开机启动，请先在便携版中取消勾选并退出，再到安装版中重新勾选。两个版本共用当前用户的偏好设置。

## 使用

按住 `Alt`，连续按 `Tab` 选择窗口，松开 `Alt` 即可切换。按 `Esc` 取消。

| 快捷键 | 操作 |
| --- | --- |
| `Alt + Shift + Tab` | 反向切换窗口 |
| Alt + 反引号（Tab 上方的键） | 只切换当前应用的窗口 |
| `Win + Tab` | 打开固定面板，需先在托盘菜单中启用 |
| 方向键 / `Enter` | 在固定面板中选择 / 确认 |
| 空格 / `Backspace` | 进入分组 / 返回总览 |
| `Shift + F10` 或右键 | 打开窗口菜单，可为组内窗口设置别名 |
| `Del` | 关闭选中的窗口，选中组封面时关闭整组 |

[查看完整使用说明](resources/使用说明.txt)

## 从源码构建

先安装 Visual Studio Build Tools 2026 的 C++ 桌面工作负载、Windows 11 SDK，以及 CMake 4.2 或更新版，然后在仓库根目录运行以下 PowerShell 命令。如果使用 VS 2022，可以改用 `cmake -S . -B out/x64 -G "Visual Studio 17 2022" -A x64` 配置，再用 `cmake --build out/x64 --config Release` 构建。

```powershell
cmake --preset x64
cmake --build --preset release
ctest --preset release
./tools/package.ps1
```

`session_rules` 和 `keyboard_recovery` 都可以无人值守运行。后者模拟键盘钩子失效和重新注册。`native_checks` 需要已解锁的 Windows 10 22H2 或 Windows 11 交互桌面；测试时会短暂显示窗口，并采样测试图案的实际屏幕像素。

构建完成后，程序位于 `out/x64/Release/PaneFerry.exe`，便携包位于 `dist/`。如果还需要安装版，请安装 NSIS 3.13 或更高版本，将 `makensis.exe` 加入 PATH，再运行 `./tools/package.ps1 -Installer`。构建使用静态 MSVC 运行库。

## 项目目录

- `src/`：输入处理、窗口跟踪、切换会话与界面。
- `resources/`：应用图标、字标、清单及使用说明。
- `tests/`：会话、偏好设置和原生界面检查。
- `tools/`：打包和安装器脚本。

`out/` 和 `dist/` 分别用于存放本地构建和打包产物，不纳入版本控制。发布二进制版本时，应同时提供对应版本源码的获取位置。

## 支持项目

感谢对 PaneFerry 的支持。可自愿使用支付宝或微信扫码捐赠。

<table>
  <tr>
    <td align="center"><img src="resources/donate-alipay-qr.png" width="220" alt="支付宝捐赠二维码"><br><strong>支付宝</strong><br>打开支付宝扫一扫</td>
    <td align="center"><img src="resources/donate-wechat-qr.png" width="220" alt="微信捐赠二维码"><br><strong>微信</strong><br>打开微信扫一扫</td>
  </tr>
</table>
