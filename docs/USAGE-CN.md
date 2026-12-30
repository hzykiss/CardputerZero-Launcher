# Cardputer Zero Launcher 使用与开发说明

本文档对应 `/home/hzy/CardputerZero-Launcher/launcher` 当前实现，覆盖界面操作、配置持久化、部署和调试方法。

## 功能概览

- 直接渲染 `/dev/fb0`（320×170，RGB565）并读取 evdev 键盘，不依赖 Wayland/X11 或 SDL。
- rg34xxsp 风格界面：顶栏、底部按键提示、弹性滑动应用栏、全量应用抽屉、应用管理菜单、设置分类与条目页面。
- 图标、字体与音效使用 Cardputer Zero 官方 APPLaunch 资源；界面支持简体中文/英文。
- 内置官方内嵌应用：设置、应用商店、CLI（优先 zsh，否则 bash）、Python、SSH 客户端、IP 面板、计算器、贪吃蛇、坦克大战。CLI/Python/SSH 使用真实 PTY 的嵌入式终端页面，支持交互输入与回滚滚动。
- 启动器设置支持“左上角名称”（自定义顶栏/锁屏的 ZERO 名称，最多 12 字节）和“切换到官方桌面”；官方桌面只保留商店应用 **零启动器切换（Zero Launcher Switcher）** 一个图标，旧的第二个 `Zero Launcher` 桌面入口和图标会在部署时清理。完整的部署/切换入口不是启动器设置项，而是单独发布到商店的 **零启动器切换（Zero Launcher Switcher）** 应用。
- 抽屉里只有当前高亮选中的应用在按当前字体/界面缩放测得的宽度确实超过格子可显示宽度时才会滚动，其它过长名称显示省略号；切换回官方桌面时先停止官方 APPLaunch 进程，长按 Esc 不会退出本启动器。长按 Esc 退出其它程序的能力保持不变：内置终端里按住 Esc 3 秒仍退出 CLI/Python/SSH，Snake/Tank/IP/SSH 表单仍响应 Esc，外部应用运行时本启动器阻塞等待、不拦截其按键。
- 设备信息与设置预览内存按“已用/总量 MB”显示（例如 `186/353 MB`）。
- 轻量运行内存：字体文件按需 mmap（中文回退体不再整份读入），Nerd/终端字体与列表大图标按需加载，字形位图按需栅格化并只保留 1024 条缓存；9 个官方音效共用解码结果、启动只解码启动音与按键音，其余首次播放时再解码（设备上启动器总 RSS 约 8.9 MB，其中 launcher 自身匿名内存约 2.4 MB）。
- 13 个设置分类：屏幕、声音、Wi-Fi、以太网、蓝牙、键盘、扩展口、电池、开发者（ADB）、用户、日期与时间、系统、启动器设置。
- 系统/网络/存储增强：时区选择、存储与 USB 管理页（容量列表、日志/缓存清理、U 盘安全卸载）、诊断信息导出、应用详情与外部应用卸载、电池健康/设计容量/实时功率、SSH 多配置与密钥字段。
- 顶栏快捷设置：亮度、音量、蓝牙、Wi-Fi、电池、电源、时钟/日历；支持 SYM 打开的图标显示与顺序编辑。
- 启动器首页滑动栏为可自定义列表；抽屉始终显示全部已安装应用（含官方商店新装应用自动发现）。
- 首页空格长按为 1 秒、终端 Esc 长按为 3 秒；右上角显示对应的圆形倒计时（100 ms 刷新，位于顶栏状态图标下方，完成后消失）。
- 顶栏左右导航与显示顺序一致（从左到右）；旧配置按图标 ID 迁移显示状态和顺序。
- 顶栏 Wi-Fi 图标实时反映链路状态（每秒从 sysfs carrier/operstate 刷新）：已连接为白色图标加绿色圆点；已开启但未连接为橙色图标加斜杠；Wi-Fi 关闭为灰色图标加斜杠。
- 全局音量/亮度/静音按键会显示屏幕中下方的 OSD 卡片（图标、名称、百分比和进度条）；启动器启动时排队播放官方启动音效 `Ding2.wav`。
- 任意启动器页面按 `F1` 打开“快捷键与帮助”浮层，显示按键总览以及实时内存（已用/总量 MB）和 IP；再按 `F1` 或 Esc 关闭。首页的 `SYM` 仍用于顶栏图标编辑。
- 外部命令调用（nmcli/wpctl/bluetoothctl/timedatectl 等）带墙钟超时，避免后端服务卡死时冻结界面：默认 4 秒、蓝牙扫描 9 秒、Wi-Fi 连接 26 秒。

## 按键操作

### 首页（滑动应用栏）

| 按键 | 功能 |
| --- | --- |
| 左 / 右 | 切换轮播应用（弹性滑动）；长按约每 0.5 秒连续移动一格 |
| OK（Enter） | 打开当前选中的应用 |
| 空格（Space）轻按 | 松手后打开 3 项应用管理菜单：打开 / 加入或移出滑动窗口 / 移动位置 |
| 空格（Space）按住 ≥1 秒 | 直接进入“移动位置”模式（应用需在滑动窗口内；不在时提示先加入） |
| 下 | 打开全量应用抽屉（从第 1 页第 1 个应用开始） |
| Tab | `tab_bar=1` 时聚焦顶栏 |
| 上 | `tab_bar=0` 时聚焦顶栏 |
| SYM | 打开顶栏图标编辑菜单 |
| 音量键 / 亮度键 | 全局音量（±5%）、静音、亮度（±10%） |

### 应用抽屉

抽屉始终包含全部已安装应用，最近启动过的应用会排在最前面，其余保持固定顺序；不在滑动窗口中的应用也会保留。抽屉内方向键（含 F/X/Z/C 别名）只用于移动应用选择，不提供搜索。

| 按键 | 功能 |
| --- | --- |
| 左右 | 在当前页 5×2 网格内按项左右移动（到行首尾不换行） |
| 上下 | 同列跨页移动（每页 10 个）；目标页不足一列时落到该页最后一项；最上面一行按上关闭抽屉 |
| 空格（Space）轻按 | 松手后管理当前应用（打开 / 加入或移出滑动窗口 / 移动位置） |
| 空格（Space）按住 ≥1 秒 | 当前应用在滑动窗口内则进入“移动位置”模式；否则提示先加入 |
| OK（Enter） | 立即打开应用并关闭抽屉（不需松手） |
| 退格 / Esc / 返回 | 关闭抽屉 |

应用管理菜单与移动位置说明：

- 菜单固定 3 项：打开、移出/加入滑动窗口、移动位置。
- 不在滑动窗口中的应用，“移动位置”禁用；在抽屉按住空格也不会进入移动模式，会提示先加入。
- 选择“移动位置”或长按空格进入后：当前应用保持在轮播光标下，左右键与相邻应用交换位置（图标抖动）；左右循环，第一个按左移到最后一个、最后一个按右移到第一个；按 Del/退格删除当前快捷方式（仅移出滑动窗口，抽屉里仍保留），OK 放下并保存顺序，Esc/返回取消并恢复进入前的完整顺序。
- 移除仅影响首页滑动窗口，不影响抽屉全量列表。
- 新安装应用自动加入抽屉，并在首次发现时追加到滑动窗口末尾。

### 长按倒计时

- 首页空格按住达到 1 秒时触发移动位置模式（短按松手则打开管理菜单）。
- 终端 Esc 按住达到 3 秒退出终端（短按发送 ESC）。
- 按住期间从 100 ms 起在右上角（电池/电源状态图标下方）显示圆环进度与剩余秒数（约 3、2、1），每 100 ms 刷新；松手、触发、取消或离开页面立即消失。
- 倒计时与弹窗/菜单互斥，不会覆盖遥控或文本输入状态。

### CLI / Python / SSH 终端

- 首页或抽屉中的 **CLI** / **Python** / **SSH** 应用会打开内置终端页（不是外部桌面程序）。SSH 连接前先填写主机/端口/用户，连接成功后复用同一个 PTY 终端页，退出 SSH 后返回表单页。
- 可直接使用键盘输入命令；方向键、Home/End、Tab、退格、回车、Ctrl+字母会转义后送入 PTY。
- `Ctrl+F` 打开终端输出查找框：输入关键字后回车向下查找、Shift+回车向上查找，Esc 关闭；PageUp/PageDown 仍可滚动历史。
- PageUp / PageDown 浏览 64 行历史输出；屏幕右下显示滚动条。
- 短按 Esc 会向终端发送 ESC；**按住 Esc 3 秒**强制退出并返回首页（右上角显示圆环倒计时）。
- 子进程（bash / python3 / ssh）退出后显示 `-- Press any key to exit --`，按任意键返回首页。

### SSH 客户端

- 表单位置：主机、端口、用户、密钥文件四行，默认 `192.168.1.1` / `22` / `pi` / 空，保存在配置 `ssh_host`、`ssh_port`、`ssh_user`、`ssh_key`。
- 多配置：内置 4 个配置槽（`~/.config/cardputer-zero/ssh_profiles.conf`）；`F2` 上一配置、`F3` 下一配置、`F4` 新建并保存当前表单，Tab 保存当前槽。密钥字段非空时连接自动加 `-i <密钥>`。
- 上/下切换字段（主机/端口/用户/密钥四个字段都可用），左右只移动文本光标；**四个字段中 F/X/Z/C 都作为普通字母输入，只有真正的方向键才导航/移动光标**。退格删除光标前字符，Delete 删除光标处字符；Tab 校验并保存配置；OK 校验、保存并连接；Esc 退出（按 Esc 键，不再与退格冲突）；F1 切换帮助。
- 校验规则与官方一致：主机必填、主机/用户不得以 `-` 开头或含空白、端口允许为空否则必须为 1..65535、密钥路径不得含空白/控制字符；连接参数为 `ssh -o StrictHostKeyChecking=no -o ConnectTimeout=20 [-i 密钥] [-p 端口] [用户@]主机`。

### IP 面板

- 列出全部 IPv4 接口（按名称排序），显示地址/前缀长度与 UP/DOWN，1 秒自动刷新；上/下循环选择，F1 帮助，Esc 返回。

### 贪吃蛇

- 40×18 网格；OK 开始/重开，方向键（非文本页下 F/X/Z/C 也可）控制方向，Esc 暂停回 READY 或退出；吃食物 +10 分，撞墙或自身结束。
- 最高分保存在配置 `snake_hi`，在 READY / GAME OVER 提示中显示。

### 坦克大战

- 18×8 网格；方向键移动，空格开火，OK/空格在结束后重开，F1 帮助，Esc 返回；击败全部 5 个敌人获胜，被敌方炮弹击中失败。
- 最高分保存在配置 `tank_hi`，结束面板会显示历史最佳。

### 文本输入增强

- 任意文本输入页（蓝牙别名、Wi-Fi 密码、隐藏网络、SSH、品牌名称）以及终端查找框中：**F/X/Z/C 均按普通字母输入**（只有真正的方向键才移动选择/光标）；左右/Home/End 移动光标，字符可插入到光标中间，Backspace/Delete 按光标删除；`Ctrl+U` 清空整行，`Ctrl+W` 删除前一个词，`Ctrl+C` 复制全部、`Ctrl+V` 粘贴，`Ctrl+R` 或 `Tab` 显示/隐藏密码，`Ctrl+A`/`Ctrl+E` 跳到行首/行尾；退格长按可连续删除字符。

### 网络管理

- Wi-Fi 列表页按左/右在“扫描网络”和“已保存网络”两个标签间切换（标题显示当前标签，底部提示也会更新）。
- 在“扫描网络”列表按**空格**可手动重新扫描 Wi-Fi（显示“正在扫描 Wi-Fi…”提示，约 1.4 秒后刷新列表）；“已保存网络”页的空格仍是忘记网络。
- 已保存网络：OK 直接激活已保存配置（`nmcli connection up`），空格弹出确认后忘记（删除该 Wi-Fi 配置），当前连接被忘记后状态同步刷新。
- 蓝牙已配对列表：OK 在连接/断开之间切换（已连接设备会显示勾选，再按 OK 为断开）；空格弹出确认后取消配对并移除设备（`bluetoothctl remove`）；Esc 返回；扫描页的 OK 仍为连接。
- 蓝牙“仅显示有名称设备”之前会误隐藏普通名称（非十六进制名称被归一化后为空）；现在只有空名、名称本身是 MAC、或名称是 12 位十六进制 MAC 形式时才隐藏。

### 存储与 USB 管理

- 设置 → 系统 → **存储与 USB 管理**：列出各挂载点容量/类型/余量及 USB 存储设备与挂载点。
- 上/下选择条目，`R` 刷新，`L` 清理日志（确认后），`C` 清理缩略图/启动器缓存（确认后），`U` 安全卸载全部 USB 存储（确认后），Esc 返回。

### 诊断导出

- 设置 → 系统 → **导出诊断信息**：生成 `~/zero-diag-<时间戳>.txt`，包含启动耗时、时区/NTP、电池电压/电流/温度/健康度、主机名/IP/内核版本、当前缩放/字体/主题及最近启动器日志；导出后在信息页显示路径。

### 用户与密码

- 设置 → 用户 → **账号信息**：显示当前用户名/主机名/UID 等信息。
- **修改用户名**：输入新用户名（小写字母开头，仅 `a-z 0-9 _ -`，最长 32 位），确认后进入二次确认并提示设备将重启。后台 worker 会先停止该用户的全部进程，执行 `usermod -l`、必要时 `groupmod -n`、`usermod -d <新home> -m` 迁移主目录，迁移 LightDM/AccountsService/mail/systemd linger 等状态文件，重写 sudoers、getty/lightdm 自动登录、NetworkManager 连接与用户配置中的 `/home/旧名` 路径，校验通过后自动重启；任一步失败会回滚并恢复 getty 登录。数字 UID/GID 不变，文件属主保留。
- **修改密码**：连续输入两次新密码，一致后通过 `zero-priv user-passwd` 调用 `/usr/sbin/chpasswd` 更新 `/etc/shadow`；密码不会出现在命令行或日志中。

### 版本号

- 版本号采用语义版本格式（例如 `0.1.0`），保存在仓库根目录的 `VERSION`。每次打包构建会自动把修订号加一（`0.1.0` → `0.1.1` → `0.1.2`…），并同步写入 `VERSION` 与 `app-builder.json`，所以每次发布的显示名称都是「名称 + 版本号」（如 `Zero Launcher Switcher 0.1.0`）。
- `make version`、关于页、诊断导出与 `--version` 显示同一版本。需要固定或重打当前版本时可用 `./packaging/build-deb.sh --no-bump`，或 `--version X.Y.Z` 指定版本。

### 启动优化与日志

- 启动阶段不再同步调用 `bluetoothctl show`，首帧渲染先完成，蓝牙状态在启动约 250 ms 后的延迟重刷新中填入。
- 设备模式会在 stderr / `/tmp/zero-launcher.log` 打印 `[boot] display+input ready after N ms`、`[boot] app_init done after N ms`、`[boot] first frame after N ms`，方便定位启动耗时。

### 设置页

- 上下（或 Fn 映射的 X/F 等）切换条目，列表到达首尾时循环回绕；`Tab` 切到下一个条目/选项，`Shift+Tab` 切到上一个。
- 在设置菜单及各级子菜单中：滑块、开关和具体选项（如自动熄屏、自动锁屏、语言/主题/菜单等）继续用左/右调整或切换，选项值以 `< 值 >` 夹在左右箭头之间；只有分类、文本编辑、信息/管理页面、动作等会打开页面的“目录式”条目才支持按右直接进入（效果等同 OK）。底部不再显示“右键进入”提示；选择列表仍用 OK 确认。**屏幕缩放**单击左/右为 1% 步进（100%–300% 任意整数），按住自动重复时为 5% 步进，屏幕下方显示百分比 OSD。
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
- 上下循环选择 8 行，显示与左右循环顺序均为视觉从左到右：设置（1）、时钟（8）、然后是可移动图标。
- 空格切换显示/隐藏。
- 左右调整可移动图标顺序。
- 设置（1，最左）与时钟（8，居中）为固定项：位置不可移动，且不可隐藏；尝试操作时播放 blocked 音效。
- Esc / Tab / SYM 关闭编辑并立即保存配置；配置按视觉顺序保存规范序列，旧配置按 ID 迁移顺序和显示状态，避免焦点/显示错位。
- 右侧状态区（亮度/音量/蓝牙/Wi-Fi/电池/电源）按实际图标边界计算间距与高亮区域，在各缩放档位都随可见项动态排布；暂停/禁用项统一用暗色，活动项用正常文字色。

### 自动锁屏 / 自动熄屏

- 屏幕设置包含“自动锁屏”（`lock_time`，无操作多久后锁定：从不、10/30/60/120/180/300 秒）和“自动熄屏”（`screen_off_delay`，锁定后多久熄屏：立即、10/30/60/120/180/300 秒、从不）。真正熄屏时会先把 framebuffer 刷成纯黑、关闭背光，并通过 `FBIOBLANK` 关闭面板输出（与官方启动器一致）；唤醒时先恢复面板输出再重绘锁屏。CardputerZero 的 `pwm_bl_m5stack` 在 brightness=0 时会禁用 M5IOE1 PWM 输出，但该芯片禁用时反而输出满亮度，因此熄屏改为保持 PWM 开启（20 kHz）并通过 M5IOE1 I2C 寄存器把占空比设为 0，唤醒/解除 blank 时恢复原亮度。
- 空闲达到自动锁屏时间后先进入锁屏（锁屏画面点亮显示）；再经过自动熄屏延时才关闭背光。自动熄屏倒计时从锁屏画面出现（或从熄屏后按键唤醒）那一刻开始计算，在锁屏界面按键尝试解锁不会把熄屏时间向后推迟。旧配置中的 `dark_time` / `lock_delay` 会自动迁移到新的 `lock_time` / `screen_off_delay` 语义。
- 锁屏但尚未熄屏时，未设置锁屏密码的情况下连续按 3 次 OK（Enter）解锁，界面用 3 个圆点显示进度（按下一次一个空心圆变实心）；按其它按键会重置进度、播放 blocked 音效并让三个空心圆短暂左右振动。设置锁屏密码后改为输入密码再按 OK 解锁。
- 已熄屏时第一次按下任意键（包括 OK）都只点亮锁屏并恢复亮度，不会直接解锁；点亮后再按默认连续三次 OK 或输入密码解锁。

- 低功耗：进入锁屏后所有 CPU 调频策略切换到 `powersave`（最低频档）；熄屏后额外挂起音频引擎并停止 5 秒/1 秒周期重绘与状态刷新，锁屏期间只剩按键事件（亮屏锁屏时每分钟更新一次时钟）。按键点亮屏幕时恢复亮度/音频，解锁后恢复进入低功耗前的调频策略与音频引擎。
### 锁屏密码

- 设置 → 屏幕 → “锁屏密码”：输入新密码并再次确认后开启；开启状态下再次进入设置，第一栏留空并按 OK 可关闭密码。两次输入不一致会提示并清空重输。
- 开启后锁屏界面同样用圆点显示输入进度：按已配置密码长度显示一排空心圆，每输入一个字符就有一个圆变成实心；Backspace 删除，Ctrl+U 清空，按 OK（Enter）提交。密码正确解锁；错误时提示“密码错误，请重试”、清空输入并让空心圆圈短暂左右振动。熄屏时按任意键先点亮锁屏，再输入密码解锁。
- `~/.config/zero-launcher/conf` 只保存 `lock_pass_hash`（前缀 + 密码的 SHA-256 十六进制摘要）和 `lock_pass_len`（密码长度，用于锁屏进度圆点），不保存明文密码；留空或删除 `lock_pass_hash` 即关闭锁屏密码。

### 首页长按锁屏键

- 在干净未锁屏的首页（没有抽屉/快捷面板/菜单/帮助等浮层），长按指定的“锁屏键”约 0.8 秒立即锁屏；长按时屏幕显示倒计时圆环。短按仍执行该键原本的功能。
- 默认锁屏键为 `Esc`（evdev code `1`）。可在 设置 → 启动器设置 → “长按锁屏键” 中修改：按任意键立即绑定（Esc 也可，功能键/Shift/Ctrl/Alt 等修饰键不绑定），提示后保存到 `lock_key`。绑定页 Esc 会直接绑定 Esc，不再用于返回。

### 切换回官方桌面 / 官方桌面切回本启动器

- 本启动器：设置 → 启动器设置 → “切换到官方桌面”，执行 `/usr/local/bin/zero-launcher-switch`。该脚本先结束所有官方 `/usr/share/APPLaunch/bin/M5CardputerZero-APPLaunch` 进程；若本启动器正在阻塞等待它返回，则自动恢复并重绘；否则由脚本新启动本启动器。长按 Esc 不会退出本启动器，只有该设置项能切回官方桌面。
- 官方桌面：只显示商店应用 `Zero Launcher Switcher` 一个图标（`zero-launcher-switcher.desktop`）；旧的第二个 `zero-launcher.desktop` 和 `zero-launcher.png` 已废弃，部署/切换时会自动删除。
- 切换前本启动器会通过 `/usr/local/bin/zero-priv display-prepare` 停止 `fb_load.service` 并解除 fb0 blank，避免官方启动器被 M5Stack 启动画面/DRM master 遮挡。

## 配置文件

### `~/.config/zero-launcher/conf`

逐行 `key=value`：

```ini
lang=0
font=6
theme=0
icon_style=0
scale=120
lock_time=0
screen_off_delay=0
lock_key=1
lock_pass_hash=
lock_pass_len=0
external_kb=0
eth=0
sound=1
bt_named_only=1
brand=ZERO
tab_bar=0
bar_order=1,8,2,3,4,5,6,7
bar_on=1,1,1,1,1,1,1,1
ssh_host=192.168.1.1
ssh_port=22
ssh_user=pi
```

| 键 | 取值 | 含义 |
| --- | --- | --- |
| `lang` | 0/1 | 0 中文，1 English |
| `font` | 5/6/7 | 三款可选字体：`5` 像素字体 Pixel UI（160%）、`6` 像素等宽 Pixel Mono（120%，默认）、`7` Nerd 图标（`MesloLGS NF Regular.ttf`，130%，用于 zsh/Powerlevel10k 图标）；中文均由内置阿里巴巴普惠体回退，Nerd 行额外挂载 Meslo 作为图标回退 |
| `theme` | 0/1 | 0 深色，1 浅色 |
| `icon_style` | 0/1/2 | 原版彩色 / 单色线稿 / 主题强调色 |
| `scale` | 100..300 | UI 缩放（默认 120，与 Pixel Mono 默认搭配）；单击左右 ±1%，按住自动重复时 ±5% |
| `lock_time` | 0..6 | 自动锁屏空闲超时索引：0 从不，1..6 为 10 秒/30 秒/1/2/3/5 分钟 |
| `screen_off_delay` | 0..7 | 锁定后自动熄屏延时：0 立即，1..6 为 10 秒/30 秒/1/2/3/5 分钟，7 从不熄屏 |
| `lock_key` | evdev code | 首页长按 0.8 秒触发锁屏的按键，默认 `1`（Esc） |
| `lock_pass_hash` | 64 位十六进制 SHA-256 | 锁屏密码的摘要；为空表示未设置（锁屏连续按 3 次 OK 解锁，3 个圆点显示进度），设置后必须输入正确密码再按 OK |
| `lock_pass_len` | 0..63 | 已配置锁屏密码的长度，用于锁屏界面显示对应数量的进度圆点（空/未配置时忽略） |
| `external_kb` | 0/1 | 外接键盘开关 |
| `eth` | 0/1 | 以太网开关 |
| `sound` | 0/1 | 官方按键音效开关 |
| `bt_named_only` | 0/1 | 蓝牙仅显示有名称设备（过滤空名/MAC 型名称） |
| `brand` | 字符串 | 顶栏左上角及锁屏底部名称，默认 `ZERO`，最长 12 字节 |
| `tab_bar` | 0/1 | 1：首页 Tab 聚焦顶栏；0：首页 Up 聚焦顶栏，Tab 不再进入顶栏 |
| `bar_order` | 1..8 唯一序列 | 顶栏图标视觉顺序（默认 1,8,2,3,4,5,6,7）；缺失项自动补全，保存时规范化为 1,8 在前、其余保留相对顺序 |
| `bar_on` | 8 个 0/1 | 与 `bar_order` 对应位置各图标显示/隐藏；读取旧配置时按图标 ID 迁移；固定项 1/8 自动恢复显示 |
| `ssh_host` | 字符串 | SSH 表单保存的主机，默认 `192.168.1.1` |
| `ssh_port` | 字符串 | SSH 端口，默认 `22`（可留空） |
| `ssh_user` | 字符串 | SSH 用户名，默认 `pi`（可留空） |

顶栏图标 ID：`1` 设置、`2` 亮度、`3` 音量、`4` 蓝牙、`5` Wi-Fi、`6` 电池、`7` 电源、`8` 时钟。

### 字体与默认缩放规则

- 可选字体三款：`font=5` 像素字体 Pixel UI（`RGLauncherUI-Pixel.ttf`，160%）、`font=6` 像素等宽 Pixel Mono（`RGLauncherUI-PixelMono.ttf`，120%，默认）、`font=7` Nerd 图标（`MesloLGS NF Regular.ttf`，130%，适合 zsh/Powerlevel10k 的 Nerd 图标与终端）。
- 三款字体的中文都由内置 `AlibabaPuHuiTi-3-55-Regular.ttf` 回退渲染；英文、数字和符号由各自字体渲染，Nerd 行再挂载 Meslo 二次回退（支持 Nerd 图标）。因此设置项里的字体变成同一套时，数值和标题的字号、颜色必须一致，否则看起来会一边清晰一边发虚。
- 在设置里**切换到不同字体**时，会自动把 UI 缩放改为该字体的推荐值（Pixel UI 160%，Pixel Mono 120%，Nerd 图标 130%）；**调整界面缩放不会切换字体**；重新选择当前字体不会覆盖用户已经调好的缩放。
- 后续新增字体必须在 `g_font_profiles[]` 中使用 `FONT_PROFILE(文件名, 中文名, 英文名, 默认推荐缩放, 配置ID)` 登记；宏强制要求给出推荐缩放（百分比、5 的倍数）和唯一持久化 ID，并在本表补充实测依据。只加入字体文件而不登记推荐缩放的构建会失败。`make font-check` 检查配置表、默认缩放一致性及 Nerd 图标码位覆盖，`make host`/`make device` 都会先执行它。
- `tools/font_scale_scan.py --verify src/system.c test-assets/share/font` 读取 TTF 的 `glyf` 轮廓网格与 `cmap`：像素网格字体的推荐缩放必须是其整数网格倍（Pixel UI 160%=1×、Pixel Mono 120%=1×）；矢量化字体推荐缩放取 10 的倍数（有效字号整数像素）；Nerd 字体检查 E0A0/E0B0/F00C/F07B/F017 等 Powerlevel10k 图标。

### 界面字号统一

- 所有页面正文（首页、设置分类/条目、列表、选项、信息页、抽屉、快捷面板、文本输入、终端与设备信息）统一使用同一个 `UI_FS=13` 逻辑字号，并按当前 `scale` 全局缩放；时钟大数字、快捷面板大时钟等展示型大号文字属于明显的视觉层级，不是正文。
- 终端不再固定为更小字号：它跟随同一 UI 字号渲染，网格为 38×7 列；在终端里所有字体都挂 Nerd 二次回退（`MesloLGS NF Regular.ttf`），zsh/Powerlevel10k 图标不会显示成方块；当 UI 缩放高于 160% 时终端字号封顶在 160% 等效大小，避免超出屏幕。
- 放大后容易顶到边界的文字统一做紧凑处理：顶栏使用紧凑的 `ZERO/标题` 与短标题，设备信息/预览卡使用 `Cardputer Zero`、`353/167 MB`、`2.1GB/5.8GB`、`Debian 13` 等紧凑值，时间设置页在较小屏幕时支持上下滚动（“分”仍可访问）。
- 修改后的字号需要在默认 120%、160% 与当前用户缩放（如 150%）下分别检查中英文页面，尤其查看顶栏标题与右侧状态图标、设备信息页和终端宽度。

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

## CLI 终端、zsh 与 Powerlevel10k

内置 **CLI** 应用使用真实 PTY：系统安装 `/usr/bin/zsh` 时优先启动 `zsh`，否则退回 `/bin/bash`；**Python** 应用运行 `python3 -u -i`。终端对缺失字形统一挂了第二层 `MesloLGS NF Regular.ttf` 回退（与当前 UI 字体无关），因此 Powerlevel10k/Nerd 图标（分支、文件夹、时钟、勾选等）不会显示成方块。

设备（Debian 13，用户 `hzy`）上实际安装配置：

```bash
sudo apt-get update
sudo apt-get install -y zsh zsh-autosuggestions zsh-syntax-highlighting
mkdir -p ~/.local/share/fonts/meslo-nerd
git clone --depth=1 https://github.com/romkatv/powerlevel10k.git ~/.local/share/powerlevel10k
git clone --depth=1 https://github.com/zsh-users/zsh-completions.git ~/.local/share/zsh-completions
git clone --depth=1 https://github.com/zsh-users/zsh-history-substring-search.git ~/.local/share/zsh-history-substring-search
# 将 4 个 MesloLGS NF 字体面放进 ~/.local/share/fonts/meslo-nerd/ 后（仓库
# launcher/test-assets/share/font/ 含 Regular.ttf）执行：
fc-cache -f
sudo install -Dm644 "MesloLGS NF Regular.ttf" /usr/share/APPLaunch/share/font/"MesloLGS NF Regular.ttf"
sudo usermod -s /usr/bin/zsh hzy
```

- `~/.zshrc`：加载 `zsh-completions` + `compinit`、`zsh-history-substring-search`、`zsh-autosuggestions`、Powerlevel10k，随后加载 `~/.p10k.zsh`，最后加载 `zsh-syntax-highlighting`；开启共享历史、自动建议与补全高亮。
- `~/.zshrc` / `.p10k.zsh` 中设置 `POWERLEVEL9K_DISABLE_GITSTATUS=true`，避免设备离线开机时启动 `gitstatusd` 下载而卡住终端。
- `~/.zprofile` 保留 tty1 自启守卫（`tty == /dev/tty1` 时 `exec /usr/local/bin/zero-launcher-run`），登录 shell 改成 zsh 后开机桌面仍由 launcher 接管；supervisor 负责异常自动重启与日志轮转。
- 设置 → 屏幕 → 字体可选 `Nerd 图标`（`font=7`，130%）作为主界面字体；即使选其它字体，终端内仍会用 Meslo 二次回退显示 p10k 图标。

## 常见坑与注意事项

- OSD/提示卡片必须用不透明背景：半透明卡片覆盖在页面文字上时底层文字会透出，影响可读性；OSD 使用 C_CARD 全不透明再加黑色阴影，底层文字不可见。
- 后台命令必须有超时：`nmcli`/`bluetoothctl`/`wpctl`/`timedatectl` 在服务未就绪时可能长期阻塞；`run_cmd_timeout` 用非阻塞管道 + `waitpid(WNOHANG)` 轮询，超时后杀整个子进程组并返回退出码 124。Wi-Fi 连接需要 `--wait 20`，不能套用默认 4 秒超时，单独放宽到 26 秒；蓝牙扫描（`--timeout 6`）单独放宽到 9 秒。
- 启动器的 tty1 自启入口应指向 `/usr/local/bin/zero-launcher-run`（带自动重启与 256 KiB 日志轮转），不要直接 exec 二进制，否则进程异常退出会触发 getty 重启次数上限。
- 升级/替换二进制后用 `systemctl restart getty@tty1` 重启会话；如 `fs::permissions`/log 中显示启动失败先看 `/tmp/zero-launcher.log` 与 `/tmp/zero-launcher.log.1`。
- Wi-Fi 图标状态来自 sysfs（`/sys/class/net/wlan0/operstate`、`carrier`），不依赖 `nmcli`；SSID 与详细文案由周期重型状态刷新（约 8 秒）或打开快捷面板时更新，避免高频 fork 命令。
- 启动音效只在设备模式启用，模拟器不初始化音频；音频线程需等 PipeWire/PulseAudio 就绪，未就绪期间只允许启动音效入队。
- `F1` 帮助浮层是全局拦截的，打开后除关闭键外所有按键只关闭/消费，不传给下层页面；终端/文本输入时同样生效，避免误输入。

## 构建与验证

```bash
cd /home/hzy/CardputerZero-Launcher/launcher
make host      # build/launcher-host 和 zero-launcher-switcher-host
make device    # build/zero-launcher 和 zero-launcher-switcher（aarch64 static）
make shots     # 生成启动器模拟器截图
make switch-shots  # 生成切换应用模拟器截图（build/switch-shots）
```

### 构建 CardputerZero AppStore 安装包

在仓库根目录运行：

```bash
make package   # 等价于 ./packaging/build-deb.sh
make check     # 构建并自检元数据、图标、截图与 .deb
```

商店发布的是独立应用 **零启动器切换 / Zero Launcher Switcher**（`package_name=zero-launcher-switcher`），不是完整版启动器本身。产物在 `dist/zero-launcher-switcher_<版本>_arm64.deb`，版本与二进制内嵌的语义版本一致（每次打包自动递增修订号）。包内容遵循官方开发规范：

- `/usr/share/APPLaunch/bin/zero-launcher-switcher`（0755，静态 aarch64 ELF，切换/部署工具本体）
- `/usr/share/APPLaunch/applications/zero-launcher-switcher.desktop`（商店应用入口，`Exec=/usr/share/APPLaunch/bin/zero-launcher-switcher`，`Icon=share/images/zero-launcher-switcher.png`）
- `/usr/share/APPLaunch/share/images/zero-launcher-switcher.png`（256×256）
- `/usr/share/APPLaunch/share/zero-launcher-switcher/`（运行时部署负载：完整版 `zero-launcher` 二进制、`zero-deploy.py`、`zero-priv`、`zero-launcher-switch`、`zero-launcher-run` 和 tty1 自启守卫片段 `bash_profile.snippet`）
- `/usr/share/doc/zero-launcher-switcher/{README.md,LICENSE,copyright}`

`.deb` 本身不安装 `/usr/local` 文件、不安装 root 权限的 systemd 系统服务；部署由用户在应用内完成认证后才把负载安装到系统目录。字体、音效和内置应用图片沿用 CardputerZero APPLaunch 自带的运行时资源。应用商店上架信息在根目录 `app-builder.json`（显示名、简介、分类、权限声明、作者、许可证、仓库、share_code），商店图标为 `packaging/icon.png`（256×256 PNG），6 张 320×170 截图位于 `screenshots/`。`packaging/check-package.py` 会按商店规范校验元数据并检查 `.deb`（安装路径、属主/权限、setuid、ELF 架构、desktop 入口、全部部署负载和文件清单）。`dist/` 已在 `.gitignore` 中忽略，发布时用 `czdev publish` 上传 `.deb`。

### 启动器切换商店应用（Zero Launcher Switcher）

从 AppStore 安装 `.deb` 后，在官方 APPLaunch 桌面点击 **Zero Launcher Switcher / 零启动器切换**。界面顶部是“管理员”和“密码”两个输入框，底部是 **部署 / Deploy** 与 **切换到启动器 / Switch Launcher** 两个按钮：

1. **填写管理员与密码**：管理员字段默认 `root`，也可以填当前登录用户名；密码输入框默认隐藏，按 `Ctrl+R` 显示/隐藏，`Ctrl+U` 清空，方向键/Home/End/退格/Delete 编辑。`Tab` / `Shift+Tab` 依次切到下一个/上一个控件（管理员、密码、部署按钮、切换按钮，循环）；`Up/Down` 也可上下移动焦点。
2. **部署（Deploy）**：按 Enter 或 Space 打开确认框，确认后以当前输入认证（`root` 走 `su` 的 PTY 密码提示，当前登录用户走 `sudo -S -p "" -u root`），执行包内 `/usr/share/APPLaunch/share/zero-launcher-switcher/zero-deploy.py --user <管理员> --action deploy`。用户名只允许 `root` 或当前用户，格式/空密码会在界面提示；认证失败、超时或部署错误会显示原因。
3. **部署内容**：安装 `/usr/local/bin/zero-launcher`（完整版启动器）、`zero-priv`、`zero-launcher-switch`、`zero-launcher-run`（0755）；写入 `/etc/sudoers.d/zero-launcher`（0440，先经 `visudo -cf` 校验）；向当前用户的 `~/.zprofile` 与 `~/.bash_profile` 追加 tty1 自启守卫；写入 `getty@tty1` 自动登录 drop-in；删除旧的 `/usr/share/APPLaunch/applications/zero-launcher.desktop` 和 `/usr/share/APPLaunch/share/images/zero-launcher.png`，保证官方桌面只保留 `Zero Launcher Switcher` 一个图标；屏蔽 `fb_load.service` 与官方用户的 `APPLaunch.service` 自启、必要时禁用 lightdm。过程中任一步骤失败会恢复备份并重新启用相关服务。密码只经 stdin 交给提权进程，不保存、不写入日志；成功提示“部署完成，可以切换到启动器”。
4. **切换到启动器（Switch Launcher）**：已部署（四个 `/usr/local/bin` 文件均存在且可执行）后按钮可用。点击打开“切换到启动器？”确认框；确认后调用 `zero-deploy.py --user <管理员> --action switch`，它会安排一个独立的 root 临时 worker（`systemd-run`，失败时直接后台拉起 worker）。worker 重新写入自启规则/屏蔽项、清理旧图标、停止官方 `APPLaunch` 与切换应用、停止 `getty@tty1` 并重新启动它；tty1 自动登录的 shell 通过 `~/.zprofile`/`~/.bash_profile` 执行 `zero-launcher-run`，随后出现完整版 Zero 启动器。若等待 `zero-launcher` 进程超时，worker 还会以当前用户身份兜底拉起 `zero-launcher-run`。切换日志在 `/var/log/zero-launcher-switch.log`，部署日志在 `/var/log/zero-launcher-deploy.log`。

该流程效果与下文“设备部署”的手工步骤一致，完整启动器保留全部设置、用户改名/改密、SSH、终端、存储/诊断等功能（`zero-priv` 与 sudoers 规则已安装）。先部署再切换是正常顺序；如果系统已经具备手工部署的文件，切换按钮也可以直接使用。

模拟器与截图：

```bash
cd /home/hzy/CardputerZero-Launcher/launcher
ZERO_LAUNCHER_CFG=/tmp/conf ./build/launcher-host --screen home /tmp/home.ppm zh
ZERO_LAUNCHER_CFG=/tmp/conf ./build/zero-launcher-switcher-host --screen main /tmp/switcher.ppm zh
ZERO_LAUNCHER_CFG=/tmp/conf ./build/zero-launcher-switcher-host --screen edit /tmp/edit.ppm zh
ZERO_LAUNCHER_CFG=/tmp/conf ./build/zero-launcher-switcher-host --screen deploy /tmp/deploy.ppm zh
ZERO_LAUNCHER_CFG=/tmp/conf ./build/zero-launcher-switcher-host --screen switch-confirm /tmp/switch.ppm zh
```

切换应用可用场景：`main`、`edit`、`reveal`、`deploy`、`confirm`、`deployed`、`switch-confirm`、`switching`、`error`；完整启动器常用场景：`home`、`drawer`、`menu`、`screen`、`wifi`、`wifilist`、`bt`、`lock`、`confirm`、`bar_edit`、`bar_custom`、`bar_nozero`、`help`、`osd`、`wifi_off`。

模拟器：

```bash
ZERO_LAUNCHER_CFG=/tmp/conf ./build/launcher-host --screen home /tmp/home.ppm zh
ZERO_LAUNCHER_CFG=/tmp/conf ./build/launcher-host --screen bar_edit /tmp/bar_edit.ppm zh
```

常用场景：`home`、`drawer`、`menu`、`screen`、`wifi`、`wifilist`、`bt`、`lock`、`confirm`、`bar_edit`、`bar_custom`、`bar_nozero`、`help`、`osd`、`wifi_off`。

## 设备部署

设备：`192.168.88.180`（`hzy`，自动登录 `getty@tty1`）。LightDM 与官方 APPLaunch 用户服务已停用/移除。

商店版用户在官方 APPLaunch 里打开 **Zero Launcher Switcher** 应用，填写管理员与密码，先点“部署”再点“切换到启动器”即可（见上文“启动器切换商店应用”），无需手工执行以下命令；下面是开发机/构建机的等价手工流程。

1. 构建：`make host && make device`。
2. 上传并安装到 root 所属路径：
   ```bash
   scp build/zero-launcher hzy@192.168.88.180:/tmp/zero-launcher.new
   scp device/zero-priv hzy@192.168.88.180:/tmp/zero-priv.new
   ssh hzy@192.168.88.180 'echo stack | sudo -S -p "" install -m755 /tmp/zero-launcher.new /usr/local/bin/zero-launcher'
   ssh hzy@192.168.88.180 'echo stack | sudo -S -p "" install -m755 /tmp/zero-priv.new /usr/local/bin/zero-priv'
   scp deploy/zero-launcher-run hzy@192.168.88.180:/tmp/zero-launcher-run.new
   ssh hzy@192.168.88.180 'echo stack | sudo -S -p "" install -m755 /tmp/zero-launcher-run.new /usr/local/bin/zero-launcher-run'
   ```
3. 重启登录会话：`echo stack | sudo -S -p "" systemctl restart getty@tty1`。
4. 校验：
   - `/tmp/zero-launcher.log` 应包含 `fb: 320x170 bpp=16 stride=640`、`input: /dev/input/event3 (tca8418c)`、`audio] eager decoded 2/9 ... (lazy rest)`、`pulse output ready`。
   - `systemctl is-active fb_load.service` 应为 `inactive`，`cat /sys/class/graphics/fb0/blank` 应为 `0`。
   - 可通过 `/tmp/devshot.sh` 抓取 `/dev/fb0` 并转换 PNG 验证界面。

`/usr/local/bin/zero-priv` 支持：Wi-Fi 射频开关、蓝牙电源开关、NTP/手动时间设置与时区、日志清理（clean-logs）、锁屏/熄屏低功耗调频切换（power-save on/off）、应用卸载（app-remove）、USB 安全卸载（umount-usb）、display-prepare（停止 fb_load、恢复 fb0 显示）、用户改名（user-rename / __user-rename-worker，由 systemd-run 后台执行并支持回滚）、修改密码（user-passwd，密码经 stdin 交给 chpasswd）、reboot/poweroff、ADB 状态与开关。设备上通过 `/etc/sudoers.d/zero-launcher` 允许 `hzy` 免密调用该 helper。

注意：不要在测试时用 `pkill -f` 匹配包含当前 SSH 命令行的模式，以免误杀远程会话；优先按精确 PID 终止。
