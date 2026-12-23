# Cardputer Zero Launcher 使用与开发说明

本文档对应 `/home/hzy/CardputerZero-Launcher/launcher` 当前实现，覆盖界面操作、配置持久化、部署和调试方法。

## 功能概览

- 直接渲染 `/dev/fb0`（320×170，RGB565）并读取 evdev 键盘，不依赖 Wayland/X11 或 SDL。
- rg34xxsp 风格界面：顶栏、底部按键提示、弹性滑动应用栏、全量应用抽屉、应用管理菜单、设置分类与条目页面。
- 图标、字体与音效使用 Cardputer Zero 官方 APPLaunch 资源；界面支持简体中文/英文。
- 内置 CLI（bash）与 Python（python3）应用：使用真实 PTY 的嵌入式终端页面，支持交互输入与回滚滚动。
- 13 个设置分类：屏幕、声音、Wi-Fi、以太网、蓝牙、键盘、扩展口、电池、开发者（ADB）、用户、日期与时间、系统、启动器设置。
- 顶栏快捷设置：亮度、音量、蓝牙、Wi-Fi、电池、电源、时钟/日历；支持 SYM 打开的图标显示与顺序编辑。
- 启动器首页滑动栏为可自定义列表；抽屉始终显示全部已安装应用（含官方商店新装应用自动发现）。

## 按键操作

### 首页（滑动应用栏）

| 按键 | 功能 |
| --- | --- |
| 左 / 右 | 切换轮播应用（弹性滑动，可在设置→启动器中调整行为） |
| OK（Enter） | 打开当前选中的应用 |
| 空格（Space） | 打开应用管理菜单：打开 / 加入或移出滑动窗口 / 左移排序 / 右移排序 |
| 下 | 打开全量应用抽屉（从第 1 页第 1 个应用开始） |
| Tab | `tab_bar=1` 时聚焦顶栏 |
| 上 | `tab_bar=0` 时聚焦顶栏 |
| SYM | 打开顶栏图标编辑菜单 |
| 音量键 / 亮度键 | 全局音量（±5%）、静音、亮度（±10%） |

### 应用抽屉

抽屉始终按固定顺序包含全部已安装应用，不在滑动窗口中的应用也会保留。

| 按键 | 功能 |
| --- | --- |
| 方向键 | 5×2 网格移动选择（每页 10 个，自动翻页） |
| 空格 | 管理当前应用（加入/移出滑动窗口、排序、打开） |
| OK（Enter） | 打开应用并关闭抽屉 |
| 上（第一行） | 关闭抽屉 |
| Esc / 返回 | 关闭抽屉 |

应用管理菜单说明：

- 菜单项固定为：打开、移出/加入滑动窗口、左移排序、右移排序。
- 不在滑动窗口中的应用，排序项禁用。
- 移除仅影响首页滑动窗口，不影响抽屉全量列表。
- 新安装应用自动加入抽屉，并在首次发现时追加到滑动窗口末尾。

### CLI / Python 终端

- 首页或抽屉中的 **CLI** / **Python** 应用会打开内置终端页（不是外部桌面程序）。
- 可直接使用键盘输入命令；方向键、Home/End、Tab、退格、回车、Ctrl+字母会转义后送入 PTY。
- PageUp / PageDown 浏览 64 行历史输出；屏幕右下显示滚动条。
- 短按 Esc 会向终端发送 ESC；**按住 Esc 约 5 秒**强制退出并返回首页。
- 子进程（bash / python3）退出后显示 `-- Press any key to exit --`，按任意键返回首页。

### 设置页

- 上下（或 Fn 映射的 X/F 等）切换条目，列表到达首尾时循环回绕。
- 左右调整滑块/选项。
- OK（Enter）确认/进入。
- Esc / 返回 返回上一页。
- 文本输入页拦截字符键、退格、OK 与 Esc，不触发 Fn 方向别名。

### 顶栏快捷设置

- 左右在可见快捷图标之间循环。
- OK 打开对应面板：
  - 亮度 / 音量：左右调整，OK/Esc 关闭。
  - Wi-Fi：开关 Wi-Fi，进入网络列表。
  - 蓝牙：开关蓝牙、已配对设备、扫描设备。
  - 电池：打开电池信息页。
  - 电源：锁屏、重启、关机。
  - 时钟/日历：打开日期时间页。
- Esc 关闭面板；Tab 关闭面板并回到首页。
- 聚焦顶栏时首页图标取消选中高亮/抬升，仅保留轮播浏览。

### 顶栏图标编辑（SYM）

- 进入条件：未锁屏首页，且没有打开抽屉/快捷面板/应用管理/动画时按 SYM（evdev code 127）。
- 上下循环选择 8 行（设置、亮度、音量、蓝牙、Wi-Fi、电池、电源、时钟与日历）。
- 空格切换显示/隐藏。
- 左右调整可移动图标顺序。
- 设置（1）与时钟（8）为固定项：位置不可移动，且不可隐藏；尝试操作时播放 blocked 音效。
- Esc / Tab / SYM 关闭编辑并立即保存配置。

### 锁定/熄屏

- 触发自动锁定/关机流程时保存亮度并关闭背光。
- 任意键唤醒并恢复亮度，OK（Enter）解锁；锁定时其他按键播放 blocked 音效。
- 锁屏文案统一使用 OK 作为确认键提示。

## 配置文件

### `~/.config/zero-launcher/conf`

逐行 `key=value`：

```ini
lang=0
font=6
theme=0
icon_style=0
scale=150
dark_time=0
external_kb=0
eth=0
sound=1
bt_named_only=1
tab_bar=0
bar_order=1,2,3,4,5,6,7,8
bar_on=1,1,1,1,1,1,1,1
```

| 键 | 取值 | 含义 |
| --- | --- | --- |
| `lang` | 0/1 | 0 中文，1 English |
| `font` | 0..7 | 字体档位；0 阿里巴巴普惠体、5 Pixel、6 Pixel Mono（默认）、7 楷体等 |
| `theme` | 0/1 | 0 深色，1 浅色 |
| `icon_style` | 0/1/2 | 原版彩色 / 单色线稿 / 主题强调色 |
| `scale` | 100..300 | UI 缩放，步进 5（默认配置为 150） |
| `dark_time` | 0..6 | 自动熄屏超时索引，0 = 从不 |
| `external_kb` | 0/1 | 外接键盘开关 |
| `eth` | 0/1 | 以太网开关 |
| `sound` | 0/1 | 官方按键音效开关 |
| `bt_named_only` | 0/1 | 蓝牙仅显示有名称设备（过滤空名/MAC 型名称） |
| `tab_bar` | 0/1 | 1：首页 Tab 聚焦顶栏；0：首页 Up 聚焦顶栏，Tab 不再进入顶栏 |
| `bar_order` | 1..8 唯一序列 | 顶栏图标顺序；缺失项自动补全 |
| `bar_on` | 8 个 0/1 | 各位置图标显示/隐藏；固定项 1/8 自动恢复显示 |

顶栏图标 ID：`1` 设置、`2` 亮度、`3` 音量、`4` 蓝牙、`5` Wi-Fi、`6` 电池、`7` 电源、`8` 时钟。

### `~/.config/zero-launcher/apps.conf`

保存用户对首页滑动窗口的定制；抽屉永远由全部应用构建，不受此文件删除影响。

```ini
car_ids=settings.desktop,store.desktop,calculator.desktop,...
known_ids=settings.desktop,store.desktop,calculator.desktop,...
```

- `car_ids` 保存滑动窗口的精确应用序列（按 `.desktop` 文件名/键；允许为空，保存后重启保持为空）。
- `known_ids` 保存上次保存时已知的全部应用。
- 重新加载时仅将不在 `known_ids` 中的新应用追加到滑动窗口，因此用户手动移除不会因重启/刷新被自动加回。
- 旧版 `car=` 数字索引可兼容迁移；`fav=`、`hide=` 已废弃并忽略。

## 音效

官方音频资源目录：`<sys_root>/share/audio`（设备为 `/usr/share/APPLaunch/share/audio`）。
映射与官方 APPLaunch 一致：

| 事件 | 资源 |
| --- | --- |
| 启动 | `Ding2.wav` |
| 切换/进入/返回/按键确认 | `key_back.wav` |
| 选择 | `select.mp3` |
| 锁定 / 解锁 | `lock.mp3` / `unlock.mp3` |
| 操作被阻止 | `blocked.mp3` |

## 构建与验证

```bash
cd /home/hzy/CardputerZero-Launcher/launcher
make host      # build/launcher-host
make device    # build/zero-launcher (aarch64 static)
make shots     # 生成模拟器截图
```

模拟器：

```bash
ZERO_LAUNCHER_CFG=/tmp/conf ./build/launcher-host --screen home /tmp/home.ppm zh
ZERO_LAUNCHER_CFG=/tmp/conf ./build/launcher-host --screen bar_edit /tmp/bar_edit.ppm zh
```

常用场景：`home`、`drawer`、`menu`、`screen`、`wifi`、`wifilist`、`bt`、`lock`、`confirm`、`bar_edit`、`bar_custom`、`bar_nozero`。

## 设备部署

设备：`192.168.88.180`（`hzy`，自动登录 `getty@tty1`）。LightDM 与官方 APPLaunch 用户服务已停用/移除。

1. 构建：`make host && make device`。
2. 上传并安装到 root 所属路径：
   ```bash
   scp build/zero-launcher hzy@192.168.88.180:/tmp/zero-launcher.new
   scp device/zero-priv hzy@192.168.88.180:/tmp/zero-priv.new
   ssh hzy@192.168.88.180 'echo stack | sudo -S -p "" install -m755 /tmp/zero-launcher.new /usr/local/bin/zero-launcher'
   ssh hzy@192.168.88.180 'echo stack | sudo -S -p "" install -m755 /tmp/zero-priv.new /usr/local/bin/zero-priv'
   ```
3. 重启登录会话：`echo stack | sudo -S -p "" systemctl restart getty@tty1`。
4. 校验：
   - `/tmp/zero-launcher.log` 应包含 `fb: 320x170 bpp=16 stride=640`、`input: /dev/input/event3 (tca8418c)`、`audio] decoded 9/9`、`pulse output ready`。
   - `systemctl is-active fb_load.service` 应为 `inactive`，`cat /sys/class/graphics/fb0/blank` 应为 `0`。
   - 可通过 `/tmp/devshot.sh` 抓取 `/dev/fb0` 并转换 PNG 验证界面。

`/usr/local/bin/zero-priv` 支持：Wi-Fi 射频开关、蓝牙电源开关、NTP/手动时间设置、display-prepare（停止 fb_load、恢复 fb0 显示）、reboot/poweroff、ADB 状态与开关。设备上通过 `/etc/sudoers.d/zero-launcher` 允许 `hzy` 免密调用该 helper。

注意：不要在测试时用 `pkill -f` 匹配包含当前 SSH 命令行的模式，以免误杀远程会话；优先按精确 PID 终止。
