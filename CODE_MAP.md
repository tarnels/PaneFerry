# PaneFerry 代码地图

更新于 2026-12-14。依据源码、CMake 配置和 codebase 代码索引整理；结构调整时应同步更新。

PaneFerry 是 Windows x64 原生窗口切换器，使用 C++20、Win32 和 CMake。程序由 `app` 协调输入、窗口目录、切换状态与图形面板；`session` 单独构建为静态库。

## 目录与入口

| 路径 | 职责 |
| --- | --- |
| [src/app/main.cpp](src/app/main.cpp) | `wWinMain` 和 `App`：初始化、消息循环、托盘、窗口事件、计时器、切换和窗口操作的协调。 |
| [src/app/preferences.cpp](src/app/preferences.cpp) | 读取和保存快捷键、主题、分组、显示器及开机启动设置。 |
| [src/app/about.cpp](src/app/about.cpp)、[version.h](src/app/version.h) | 关于对话框、更新检查和版本解析。 |
| [src/input/keyboard.cpp](src/input/keyboard.cpp) | 独立线程上的低级键盘钩子，识别快捷键并向主窗口发送输入消息。 |
| [src/windows/catalog.cpp](src/windows/catalog.cpp) | 枚举和筛选当前桌面窗口，维护前台历史、应用身份和当前窗口的别名，并负责激活窗口。 |
| [src/switcher/session.cpp](src/switcher/session.cpp) | 切换会话的选择、导航、分组、关闭处理及卡片行布局规则。 |
| [src/ui/panel.cpp](src/ui/panel.cpp) | 面板窗口、布局、绘制、缩略图、动画和鼠标交互。 |
| [src/ui/accessibility.cpp](src/ui/accessibility.cpp) | 面板的 `IAccessible` 无障碍接口。 |
| [resources/](resources/) | 应用图标、清单、资源脚本、字标、关于页素材和使用说明。 |
| [tests/](tests/) | 键盘钩子恢复、会话规则、偏好设置、版本比较和原生界面检查。 |
| [tools/](tools/) | 品牌检查、便携包与 NSIS 安装包脚本。 |
| [CMakeLists.txt](CMakeLists.txt)、[CMakePresets.json](CMakePresets.json) | 构建目标、链接库、测试及 Windows x64 构建预设。 |

## 主要运行路径

1. `wWinMain` 创建单实例锁并初始化 COM。`App::start` 加载设置，调用 `App::resume` 初始化窗口目录、面板和键盘钩子，并注册托盘及窗口事件。系统唤醒或解锁时，主窗口通过 `RecoveryTimer` 重新启用接管。手动暂停后，恢复计时器停止。
2. `Keyboard::callback` 在钩子线程识别按键，通过 `InputMessage` 发给主窗口；`App::proc` 转交 `App::key`。
3. `App::key` 从 `Catalog` 取得窗口快照，调用 `Session::begin`、导航与分组；需要展示时由 `App::show` 打开 `Panel`。面板根据会话和快照布局、绘制并管理 DWM 缩略图。
4. 松键、确认或点击后，`Session` 产生目标，`App::finish` 交给 `Catalog::activate`。窗口事件触发目录刷新和会话协调；托盘菜单则保存偏好并更新运行状态。

## 常见修改位置

| 任务 | 先看这里 | 相关检查 |
| --- | --- | --- |
| 新增或调整快捷键 | `input/keyboard.*`、`app/main.cpp`、`app/preferences.*` | `keyboard_recovery`、`preferences` 和实际键盘行为 |
| 调整选择、分组、排列规则 | `switcher/session.*`，涉及面板时再看 `ui/panel.cpp` 和 `app/main.cpp` | `session_rules`、必要时 `native_checks` |
| 修改窗口筛选或激活 | `windows/catalog.*`、`app/main.cpp` | `native_checks` 和实际桌面行为 |
| 修改面板外观或交互 | `ui/panel.*`、`ui/accessibility.cpp`、`app/main.cpp` | `native_checks`，检查无障碍与显示效果 |
| 修改设置或开机启动 | `app/preferences.*`、`app/main.cpp` | `preferences` |
| 修改版本或打包 | `CMakeLists.txt`、`resources/app.rc`、`app/version.h`、`tools/` | `version_comparison`、`product_name` 和打包检查 |

## 构建与验证

在 Windows 上按 [README](README.md) 安装构建工具后，依次运行 `cmake --preset x64`、`cmake --build --preset release`、`ctest --preset release`。`session_rules` 可无人值守运行；`native_checks` 需要已解锁的 Windows 10 22H2 或 Windows 11 交互桌面。`tools/package.ps1` 生成便携包，添加 `-Installer` 还需要 NSIS。`out/` 和 `dist/` 是本地产物。

## 索引范围

codebase 项目标识为 `D-Github-PaneFerry`。索引排除了 Git 忽略的目录和二进制素材；部分 C++ 文件存在解析缺口，且一些调用未解析。查询调用关系时应结合源码核对，尤其是 `keyboard.h`、`session.h`、`panel.h` 和 `accessibility.cpp`。
