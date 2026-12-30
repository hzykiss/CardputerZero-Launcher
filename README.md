# Cardputer Zero Launcher

A lightweight framebuffer launcher replacement for M5Stack Cardputer Zero.

- C11, direct `/dev/fb0` rendering (320x170 RGB565) and evdev keyboard input
- rg34xxsp-inspired UI adapted for Cardputer Zero
- Official Cardputer Zero icons, fonts and UI sound effects
- Simplified Chinese / English UI
- 13 settings categories: Screen, Sound, Wi-Fi, Ethernet, Bluetooth, Keyboard,
  ExtPort, Battery, Developer (ADB), User, Date & Time, System and Launcher
- Built-in official apps: Settings, Store, CLI (zsh when installed, otherwise bash),
  Python, SSH client, IP Panel, Calculator, Snake and Tank
- CLI, Python and SSH run inside a real PTY terminal page
- Elastic home carousel with a user-curated app list; the drawer always lists
  every installed app (including apps installed from the official Store)
- Top-bar quick settings (brightness, volume, Bluetooth, Wi-Fi, battery,
  power, clock/calendar) with configurable icon order and visibility
- Multiple font profiles, dark/light themes, icon styles and 100–300% UI scale
- Memory-lean runtime: fonts are mmap'd/lazily mapped, fallback fonts and large
  app icons load on demand, glyphs are lazily rasterized with a bounded cache,
  and audio decodes 9 bundled sounds deduplicated/on demand (about 2.3 MB of
  launcher RSS before libraries; ~8.9 MB total RSS on the Cardputer Zero)
- Host simulator for screenshots and UI testing

## Screenshots

Current UI (Simplified Chinese at the default 120% scale). The home image is
captured from the Cardputer Zero `/dev/fb0`; the others are rendered by the
host simulator from the same UI code:

| | |
| --- | --- |
| <img src="docs/screenshots/home.png" width="320" alt="Home carousel"><br>**Home carousel** | <img src="docs/screenshots/cats.png" width="320" alt="Settings categories"><br>**Settings** |
| <img src="docs/screenshots/screen.png" width="320" alt="Screen settings"><br>**Screen settings** | <img src="docs/screenshots/user.png" width="320" alt="User settings"><br>**User account** |
| <img src="docs/screenshots/wifi.png" width="320" alt="Wi-Fi settings"><br>**Wi-Fi** | <img src="docs/screenshots/ssh.png" width="320" alt="SSH client"><br>**SSH client** |
| <img src="docs/screenshots/cli.png" width="320" alt="CLI terminal"><br>**CLI terminal** | <img src="docs/screenshots/storage.png" width="320" alt="Storage info"><br>**Storage info** |
| <img src="docs/screenshots/battery.png" width="320" alt="Battery info"><br>**Battery info** | <img src="docs/screenshots/drawer.png" width="320" alt="All apps drawer"><br>**All apps drawer** |
| <img src="docs/screenshots/lock.png" width="320" alt="Lock screen"><br>**Lock screen** | <img src="docs/screenshots/snake.png" width="320" alt="Snake game"><br>**Snake game** |

## Layout

- `launcher/src/` — launcher source (`gfx`, `system`, `app`, `main`, `lunar`, `audio`, `term`) and the standalone `switcher.c` store app
- `launcher/third_party/` — `stb_image.h`, `stb_truetype.h`, `miniaudio.h`
- `launcher/test-assets/` — assets used by the host simulator
- `launcher/device/` — `zero-priv` privileged helper, `zero-deploy.py` deployment bootstrap and desktop files
- `launcher/deploy/` — autostart/deploy helpers
- `launcher/Makefile` — host, device and screenshot targets
- `app-builder.json` — CardputerZero AppStore metadata for the standalone **Zero Launcher Switcher** app
- `screenshots/` — 320×170 AppStore screenshots of the switcher generated from the host simulator
- `packaging/` — switcher store icon/desktop template, `.deb` builder and package self-check
- `Makefile` — top-level `package` / `check` / `host` / `device` / `shots` / `switch-shots` convenience targets
- `docs/screenshots/` — README screenshots (device framebuffer + host simulator)
- `docs/USAGE-CN.md` — detailed controls, configuration and deployment notes (Chinese)

The upstream official launcher source used as a reference is not included;
it is available at https://github.com/CardputerZero/launcher.

## Build

```sh
cd launcher
make version    # print the auto-generated build version
make host       # build/launcher-host and zero-launcher-switcher-host simulators
make device     # build/zero-launcher and zero-launcher-switcher (aarch64 static)
make shots      # render launcher simulator screenshots to build/shots
make switch-shots  # render switcher screenshots to build/switch-shots
```

The version is a semantic version stored in `VERSION` (for example
`0.1.0`). Every package build automatically increments the patch number
(`0.1.0` → `0.1.1` → `0.1.2` ...), writes it back to `VERSION` and
`app-builder.json`, and embeds it in the binaries, so each release is shown
as name + version (for example **Zero Launcher Switcher 0.1.0**). About,
diagnostics export and `./build/launcher-host --version` show the same
string. Use `--no-bump` to rebuild the current version or `--version X.Y.Z`
to set an explicit version.

Host simulator usage:

```sh
ZERO_LAUNCHER_CFG=/tmp/zero-launcher-sim.conf \
  ./build/launcher-host --sim out.ppm home zh
```

The device build uses `aarch64-linux-gnu-gcc -static` and requires the
`audio`/`lunar` sources plus `-lm -ldl -lpthread`.

### Build the CardputerZero AppStore package

From the repository root:

```sh
make package      # same as: ./packaging/build-deb.sh
make check        # build and validate metadata, icon, screenshots and .deb
```

CardputerZero AppStore publishes **Zero Launcher Switcher** (`package_name`
`zero-launcher-switcher`): the store app is a small framebuffer launcher
switching/deployment tool, separate from the full launcher. The package is
written to `dist/zero-launcher-switcher_<version>_arm64.deb`, using the same
semantic release version embedded in the binary, and follows the official
CardputerZero package layout:

- `/usr/share/APPLaunch/bin/zero-launcher-switcher` (0755, static arm64 ELF)
- `/usr/share/APPLaunch/applications/zero-launcher-switcher.desktop` (the
  store app entry, with the switcher icon)
- `/usr/share/APPLaunch/share/images/zero-launcher-switcher.png`
- `/usr/share/APPLaunch/share/zero-launcher-switcher/` — deployment payload:
  full `zero-launcher` binary, `zero-deploy.py`, `zero-priv`,
  `zero-launcher-switch`, `zero-launcher-run`, the launcher desktop entry,
  launcher icon and the tty1 profile-guard snippet
- `/usr/share/doc/zero-launcher-switcher/{README.md,LICENSE,copyright}`

No root systemd service or `/usr/local` files are installed by the `.deb`
itself; the helper copies and authenticates at runtime after the user enters
admin credentials. The switcher app runs with the normal user privileges and
uses the fonts supplied by CardputerZero APPLaunch. The store listing metadata
lives in `app-builder.json` (title, summary, categories, permissions, 256×256
icon, six 320×170 screenshots, MIT license, author and repository).
`packaging/check-package.py` checks the same metadata rules and inspects the
`.deb` archive (paths, owner/mode, setuid bits, ELF architecture, desktop
entry and every deployment payload file). `dist/` is git-ignored; upload the
`.deb` with `czdev publish` when publishing a release.

## Controls (summary)

- Home: Left/Right browse carousel (holding a direction advances about once every 0.5 s); `OK` (Enter) opens; tap `Space` to open
  the 5-item app menu (Open / Add or Remove from Carousel / Move Position / App
  Details / Uninstall App).
  Hold `Space` for 1 second to enter wiggle Move Position mode directly:
  Left/Right reorder around the centred app, `OK` drops and saves, Esc cancels
  and restores the previous order. Down opens the full drawer; Tab (or Up
  when the Tab toggle is off) focuses the top bar; `SYM` opens the top-bar
  icon editor. A circular countdown appears below the top-right status icons
  while a long press is armed (1 s for Space, 3 s for terminal Esc; updated
  every 100 ms).
- Drawer: Up/Down pages vertically within the same column across the 5×2 grid
  (a shorter target page lands on its last app); Up on the top row or Esc
  closes; Left/Right and `OK` operate as usual; tap `Space` opens the same
  edit menu; `OK` opens the app. Holding `Space` starts Move Position only if
  the app is in the carousel, otherwise a toast asks to add it first.
- Drawer labels: only the selected (highlighted) app scrolls when its name
  truly exceeds the drawer cell width at the current font and UI scale; names
  that fit (e.g. "LoRa 1262" at default 120%) stay static, and other long
  names are truncated with an ellipsis.
- Drawer & recents: recently launched apps are moved to the front of the full
  app drawer; arrow keys (including the F/X/Z/C aliases) move the selection,
  Space opens the app menu, and Esc/Backspace closes the drawer. The drawer
  has no search mode; the carousel remains independently curated.
- Move Position mode: the selected app stays centred while neighbours swap;
  Left/Right wrap across the ends; Del removes the current app from the
  carousel (the full drawer keeps it); icons wiggle; footer shows Move /
  Drop / Del / Cancel.
- Settings: arrow keys navigate (lists wrap around); `Tab` / `Shift+Tab`
  move to the next / previous setting, category or list option. Left/Right
  adjusts sliders, toggles and concrete value choices (Screen Off, Auto Lock,
  language, theme menus, etc.; choices show `< value >` to mark Left/Right
  cycling). Right only enters page-like entries such as
  categories, text editors, info/management pages and actions (same as `OK`);
  footer hints no longer advertise the Right-open shortcut. Esc/Back returns.
  UI scale moves 1% per tap (100–300%, any integer) and 5% per held-key
  repeat, with a percentage OSD.
- Auto Lock / Screen Off: Settings → Screen has Auto Lock (`lock_time`: the
  idle timeout before locking; never or 10/30/60/120/180/300 s) and Screen Off
  (`screen_off_delay`: delay AFTER locking before clearing the framebuffer to
  black, turning off the backlight, and blanking the panel via FBIOBLANK;
  immediate, 10/30/60/120/180/300 s, or never). On CardputerZero the
  `pwm_bl_m5stack` driver's brightness 0 disables the M5IOE1 PWM channel,
  which physically leaves the backlight at full brightness; screen-off
  therefore keeps PWM enabled at 20 kHz with duty 0 via the M5IOE1 I2C
  registers. Once locked, the lock screen is shown immediately; at the delay
  the backlight turns off. The first key
  pressed while the screen is off only wakes the display (even if it is `OK`).
  With no lock password set, press `OK` three times in a row to unlock; three
  dots show progress (hollow → filled). Any wrong key resets the count and
  makes the three hollow dots shake briefly. The screen-off delay is counted
  from locking (or from the last wake); unlock attempts and wrong keys do not
  postpone it. The lock screen also stays wakeable during the screen-off delay.
- Low power while locked/off: locking switches all CPU frequency policies
  to `powersave` (lowest OPP), stops the audio engine when the display turns
  off, suspends the 5 s idle redraw and status polling, and wakes only for
  key input or the minute clock update while the lock screen is lit. Any
  key that wakes the screen temporarily restores the display/audio, and
  unlocking restores the governors and audio engine that were active before.
- Lock password: Settings → Screen → Lock Password enables password unlock
  (`lock_pass_hash`). Enter a new password and confirm it; leave the first
  field empty and press OK to disable. While locked, the input state uses the
  same circle progress indicator: one circle per configured password
  character, filled as you type; only `OK` (Enter) submits it, Backspace
  edits and Ctrl+U clears it. A wrong password clears the input, shows a
  brief error and shakes the hollow circles. Only a salted-style SHA-256 hash
  (fixed prefix + password) plus the length (`lock_pass_len`) are stored in
  the config, never the plaintext password.
- Hold-to-lock key: on the clean unlocked home screen, hold the configured key
  for 0.8 s to lock immediately (default `Esc`). A short press still performs
  its normal action. Change it in Settings → Launcher → Hold-to-lock Key: press
  any key (including Esc; modifiers are ignored) to bind. Stored as
  `lock_key=<evdev code>`.
- Storage & USB, diagnostics, timezone: Settings → System has a Storage & USB
  page (df/USB list; `R` refresh, `L` clean logs, `C` clean cache, `U` safely
  unmount USB), an Export Diagnostics action (writes `~/zero-diag-*.txt` with
  boot time, battery health/power, network, timezone, config and recent log),
  and Date/Time → Time Zone. App menu (Space) now also has App Details and
  Uninstall for external apps.
- Framebuffer: the flush copies only changed scanline spans
  (`ZERO_FB_FULL=1` forces a full refresh).
- Top bar: Left/Right cycles visible quick icons; `OK` opens the quick panel;
  Esc closes. Quick panels: brightness/volume sliders, Wi-Fi power/networks,
  Bluetooth power/paired/scan, battery info, power actions, clock/calendar.
- Top-bar editor: Up/Down selects; `Space` toggles visibility; Left/Right
  moves movable icons; Esc closes. Settings and Clock are fixed/protected.
- Global keys and OSD: volume keys adjust ±5%, the mute key toggles mute and
  brightness keys step ±10%. A compact opaque OSD card (icon, label, percentage
  and bar) appears briefly in the lower middle of the screen. The startup
  sound (`Ding2.wav`) is queued as soon as the launcher starts.
- `F1` opens the shortcuts & diagnostics overlay from any launcher page; it
  shows the key map plus live used/total memory and IP address. `F1` or Esc
  closes it. (`SYM` remains the top-bar icon editor on Home.)
- Top-bar Wi-Fi icon reflects live link state, refreshed once per second from
  sysfs carrier/operstate: connected = white icon with a green dot; enabled
  but disconnected = orange icon with a slash; Wi-Fi off = grey icon with a
  slash.
- CLI / Python / SSH: type on the Cardputer keyboard; arrows/Home/End/Tab/
  Backspace and Ctrl+letter are forwarded to the PTY; PageUp/PageDown scroll
  back; hold Esc for 3 seconds to close the terminal. After the shell/Python
  exits, press any key to return to the launcher. In the SSH page Up/Down
  selects Host / Port / User / Key and Left/Right moves the text cursor;
  F/X/Z/C type literal letters in every SSH field (only real arrow keys
  navigate). Backspace deletes before the cursor and Delete deletes at the
  cursor; F2/F3 switch profiles, F4 saves a new profile, Tab saves, OK
  connects, Esc goes back, F1 toggles help.
- IP Panel: lists all IPv4 interfaces with address/prefix and UP/DOWN state,
  refreshing once per second; Up/Down selects, F1 toggles help, Esc returns.
- Snake: OK starts/restarts; arrows (or F/X/Z/C aliases outside text entry)
  steer; Esc pauses to READY or returns; score +10 per food. High score is
  persisted as `snake_hi` and shown on READY / GAME OVER overlays.
- Tank: arrows move, Space fires; OK/Space restarts after game over; F1
  toggles help; Esc returns. High score is persisted as `tank_hi` and shown
  on the game-over panel.
- Network management: in Wi-Fi list Left/Right switches between scanned and
  saved networks; Space in the scanned list triggers a manual rescan; saved networks accept OK to activate or Space (with
  confirmation) to forget. Bluetooth paired list uses OK to connect/disconnect
  and Space (with confirmation) to unpair/remove; scanning list OK connects.
- Text fields: F/X/Z/C always type literal letters in every text input page
  and terminal find box (only real arrow keys navigate/cursor);
  cursor editing with Left/Right/Home/End, insert/delete at the cursor; Ctrl+U clears the whole line, Ctrl+W deletes the previous word,
  Ctrl+C/V copies/pastes the whole buffer, Ctrl+R or Tab toggles password
  visibility; holding Backspace repeats deletion. Battery info includes design
  capacity, health % and real-time power. SSH form has a fourth Key field and
  4 profiles (F2 prev, F3 next, F4 save as new, Tab save). Terminal gains
  Ctrl+F output search (Enter next, Shift+Enter previous, Esc close).
- Startup: Bluetooth status query is deferred until ~250 ms after app_init so
  the first frame is not blocked; device logs `[boot] display+input ready`,
  `[boot] app_init done` and `[boot] first frame` timings to stderr /
  `/tmp/zero-launcher.log`.
- Settings → User: account info, Change Username and Change Password. Password
  change asks for the new password twice and updates it via the privileged
  helper (`chpasswd`). Username change validates the name, confirms with a
  reboot warning, then runs a transactional worker that stops the user's
  processes, runs `usermod`/`groupmod`, migrates the home directory and
  account state (LightDM, AccountsService, mail, systemd linger), rewrites
  sudoers, autologin, NetworkManager keyfiles and home paths, and rolls back
  on any failed step before rebooting. The account's numeric UID/GID and file
  ownership are preserved.
- Build version: `make version` prints the semantic version from `VERSION`
  (for example `0.1.0`); each package build automatically bumps the patch
  number and updates `VERSION` and `app-builder.json`. About, Diagnostics and
  `--version` show the same version.
- Store app **Zero Launcher Switcher**: installed separately from the
  CardputerZero AppStore (`zero-launcher-switcher`). It is a normal-user
  framebuffer app shown in official APPLaunch. Enter the administrator name
  (`root` by default, or the current login user) and password in its two masked
  fields; `Tab` / `Shift+Tab` move to the next / previous control (or press
  `Up`/`Down`), and `Ctrl+R` shows/hides the password. **Deploy** authenticates with `su`
  for `root` or `sudo -S` for the current user and runs the packaged
  `/usr/share/APPLaunch/share/zero-launcher-switcher/zero-deploy.py`, which
  performs the same full device deployment as the manual project flow:
  installs `/usr/local/bin/{zero-launcher,zero-priv,zero-launcher-switch,zero-launcher-run}`,
  `/etc/sudoers.d/zero-launcher` (validated with `visudo`), the tty1 guard in
  `~/.zprofile`/`~/.bash_profile`, the getty autologin drop-in, removes the
  legacy second `Zero Launcher` desktop entry/icon so only the switcher icon
  remains, masks `fb_load.service` and the official user `APPLaunch` service,
  and handles failures with rollback. After deployment succeeds the
  **Switch Launcher** button becomes available: confirms and schedules a root
  worker that stops the official APPLaunch and the switcher, restarts
  `getty@tty1`, and launches the full launcher. The password is only passed
  through stdin for that operation and is never saved or logged. The switcher is not inside the full launcher settings; the full
  launcher's own Launcher settings contain only its name/bar/switch actions.
- Settings → Launcher → Top-left Name: changes the ZERO label in the top bar
  and lock screen (up to 12 bytes, saved as `brand=`).
- Settings → Launcher → Official Desktop: switches back to the official
  APPLaunch desktop. It runs `/usr/local/bin/zero-launcher-switch`, which
  stops the official APPLaunch process first and then lets this launcher
  resume (or starts a new one if needed). Long-pressing Esc never exits the
  launcher itself; the only way back to the official desktop is this settings
  entry. Holding Esc inside the built-in terminal (3 s) and Esc handling in
  built-in apps or external programs are unchanged.
  The official desktop shows only the **Zero Launcher Switcher** app; the
  deployment removes any legacy `zero-launcher.desktop` entry and
  `zero-launcher.png` icon so no second `Zero Launcher` icon appears. Our own
  app scanner skips both desktop entries when present.

## Device deployment

On Cardputer Zero, `/usr/local/bin/zero-launcher-run` is started from the tty1
autologin shell guard in `/home/hzy/.zprofile` (or `.bash_profile` when the
login shell is bash). The supervisor restarts the launcher automatically if it
exits and rotates `/tmp/zero-launcher.log` when it exceeds 256 KiB. The
privileged helper `/usr/local/bin/zero-priv` is allowed through
`/etc/sudoers.d/zero-launcher`.

Typical deployment from the build host:

```sh
scp launcher/build/zero-launcher user@device:/tmp/zero-launcher.new
scp launcher/device/zero-priv user@device:/tmp/zero-priv.new
scp launcher/device/zero-launcher-switch user@device:/tmp/zero-launcher-switch.new
scp launcher/deploy/zero-launcher-run user@device:/tmp/zero-launcher-run.new
ssh user@device 'sudo install -m755 /tmp/zero-launcher.new /usr/local/bin/zero-launcher'
ssh user@device 'sudo install -m755 /tmp/zero-priv.new /usr/local/bin/zero-priv'
ssh user@device 'sudo install -m755 /tmp/zero-launcher-switch.new /usr/local/bin/zero-launcher-switch'
ssh user@device 'sudo install -m755 /tmp/zero-launcher-run.new /usr/local/bin/zero-launcher-run'
ssh user@device 'sudo systemctl restart getty@tty1'
```

Device logs are written to `/tmp/zero-launcher.log`. The official `fb_load`
service must not be running (`sudo systemctl stop fb_load.service`), otherwise
it holds the display while waiting for the official APPLaunch binary.

When installed from the CardputerZero AppStore, the standalone **Zero Launcher
Switcher** app performs the same full deployment on-device without SSH: open
it from official APPLaunch, enter the admin name (`root` or current login
user) and password, press **Deploy**, then after success press **Switch
Launcher**. The packaged helper
(`/usr/share/APPLaunch/share/zero-launcher-switcher/zero-deploy.py`) installs
exactly the files shown above, writes the sudoers rule and tty1 shell guards,
installs the desktop entries/icons, masks `fb_load`/official-user-APPLaunch
autostart, and the switch worker restarts `getty@tty1`. Password input is
passed only through stdin for `su`/`sudo` authentication and is never stored or
logged. See [docs/USAGE-CN.md](docs/USAGE-CN.md#启动器切换商店应用) for details.

## CLI terminal, zsh and Powerlevel10k

The built-in **CLI** app opens an interactive PTY and prefers `zsh` when it is
installed (`/usr/bin/zsh`), falling back to `/bin/bash`. The **Python** app
uses `python3 -u -i`. Every UI font has a secondary MesloLGS NF fallback just
for missing glyphs, so Powerlevel10k/Nerd icons (branch, folder, clock, check,
etc.) render inside the embedded terminal without changing regular text.

On the Cardputer Zero device (Debian 13, user `hzy`) the setup used is:

```bash
sudo apt-get update
sudo apt-get install -y zsh zsh-autosuggestions zsh-syntax-highlighting
mkdir -p ~/.local/share ~/.local/share/fonts/meslo-nerd
git clone --depth=1 https://github.com/romkatv/powerlevel10k.git ~/.local/share/powerlevel10k
git clone --depth=1 https://github.com/zsh-users/zsh-completions.git ~/.local/share/zsh-completions
git clone --depth=1 https://github.com/zsh-users/zsh-history-substring-search.git ~/.local/share/zsh-history-substring-search
# MesloLGS NF Regular.ttf is in launcher/test-assets/share/font/; install all
# four faces to ~/.local/share/fonts/meslo-nerd/ and run fc-cache -f.
sudo install -Dm644 "launcher/test-assets/share/font/MesloLGS NF Regular.ttf" \
  /usr/share/APPLaunch/share/font/"MesloLGS NF Regular.ttf"
sudo usermod -s /usr/bin/zsh hzy
```

`~/.zshrc` loads `zsh-completions` (with `compinit`), history-substring-search,
zsh-autosuggestions, Powerlevel10k (with
`POWERLEVEL9K_DISABLE_GITSTATUS=true` so boot does not wait on the network),
then `~/.p10k.zsh`, and finally `zsh-syntax-highlighting`; it is also
configured to work with the launcher's tty1 startup guard in `~/.zprofile`.
The launcher's terminal page has Nerd Font glyph fallback regardless of the
selected UI font, while `Nerd Icons` (`font=7` in Settings → Screen → Font)
can also be selected as the main UI font if desired.

## Settings / config

Persisted at `~/.config/zero-launcher/conf`:

```
lang=0            # 0 Chinese, 1 English
font=6            # 5 = Pixel UI (160%), 6 = Pixel Mono (120%, default), 7 = Nerd Icons (130%)
theme=0           # 0 dark, 1 light
icon_style=0      # 0 color, 1 mono, 2 accent
scale=120         # UI scale 100-300: 1% per tap, 5% while held (default 120%)
lock_time=0       # idle before locking: 0 never, 1..6 = 10/30/60/120/180/300s
screen_off_delay=0 # after lock: 0 immediate, 1..6 same delays, 7 = never
lock_key=1        # evdev key code for home long-press lock (default 1 = Esc)
lock_pass_hash=   # SHA-256 hash of lock password; empty = 3x OK unlock
lock_pass_len=0   # configured password length (progress circles)
external_kb=0
eth=0
sound=1           # official key sound effects
bt_named_only=1   # hide unnamed/MAC-like Bluetooth devices
brand=ZERO        # top-left name (max 12 bytes)
tab_bar=0         # 1 = Tab focuses top bar, 0 = Up focuses top bar
bar_order=1,8,2,3,4,5,6,7        # top-bar icon IDs in visual order
bar_on=1,1,1,1,1,1,1,1           # top-bar icon visibility
ssh_host=192.168.1.1             # saved SSH profile
ssh_port=22
ssh_user=pi
```

Three font profiles are selectable: `Pixel UI` (`font=5`,
`RGLauncherUI-Pixel.ttf`, 160%), `Pixel Mono` (`font=6`,
`RGLauncherUI-PixelMono.ttf`, 120%, default), and `Nerd Icons` (`font=7`,
`MesloLGS NF Regular.ttf`, 130%, for zsh/Powerlevel10k icon glyphs). Chinese
glyphs use the bundled Alibaba PuHuiTi-3-55-Regular fallback, and the Nerd
profile also loads MesloLGS NF as a secondary per-glyph fallback so branch,
folder, check and clock icons appear in both the UI and the CLI terminal.
Switching to another font automatically applies that font's recommended
scale; changing UI scale never changes the font. Re-selecting the already
active font keeps the current custom scale. New fonts must be registered with
`FONT_PROFILE(file, zh, en, default_scale, config_id)` in `g_font_profiles[]`
(`launcher/src/system.c`), including the measured, clearest default scale and
a unique persistent config id (5, 6 and 7 are the existing ids). `make font-check`
verifies the table, default scale and Nerd glyph coverage; all `make host` /
`make device` builds run it first.

All UI pages use one logical body font size (`UI_FS=13`) scaled by `scale`:
home, settings categories/items, lists, choices, info pages, drawer, quick
panels, text input, device info, and the embedded CLI/Python terminal. The
terminal shares that size (38×7 grid with Nerd/Powerlevel10k glyph fallback;
capped at the 160% equivalent so it still fits 320 px). Long values are compacted (for example
`Cardputer Zero`, `353/167 MB`, `Debian 13`) and top-bar titles use short
labels so nothing is ellipsized at the enlarged sizes.

Top-bar IDs: 1 Settings (far left), 2 Brightness, 3 Volume, 4 Bluetooth,
5 Wi-Fi, 6 Battery, 7 Power, 8 Clock/Calendar (centre). IDs 1 and 8 are
fixed-position and cannot be hidden. The array is stored in visual
left-to-right focus order; older configs are migrated by component ID so
focus order, displayed order and visibility stay consistent. The six movable
controls sit to the right of the clock; their spacing is computed from actual
icon bounds at every UI scale, with only a small gap and fallback shrink if a
scale leaves insufficient room. Disabled radios and muted audio use the same
dim colour as disabled Wi-Fi; active controls use normal text colour.


Carousel curation is persisted separately at
`~/.config/zero-launcher/apps.conf`:

```
car_ids=<desktop storage keys in carousel order>
known_ids=<all app keys known at last save>
```

The drawer is always built from all installed apps. Removing an app from the
carousel keeps it in the drawer and persists across restarts; newly installed
Store apps are detected automatically and added to the drawer and carousel.

Official sound assets are loaded from `<sys_root>/share/audio`; the launcher
uses the official APPLaunch mapping (`Ding2.wav`, `key_back.wav`, `lock.mp3`,
`unlock.mp3`, `blocked.mp3`, `select.mp3`).

Device Info shows memory as used/total MB (for example `186/353 MB`), not
available/total.

See `docs/USAGE-CN.md` for detailed Chinese usage notes.
