# Cardputer Zero Launcher

A lightweight framebuffer launcher replacement for M5Stack Cardputer Zero.

- C11, direct `/dev/fb0` rendering (320x170 RGB565) and evdev keyboard input
- rg34xxsp-inspired UI adapted for Cardputer Zero
- Official Cardputer Zero icons, fonts and UI sound effects
- Simplified Chinese / English UI
- 13 settings categories: Screen, Sound, Wi-Fi, Ethernet, Bluetooth, Keyboard,
  ExtPort, Battery, Developer (ADB), User, Date & Time, System and Launcher
- Built-in CLI (bash) and Python apps backed by a real PTY terminal page
- Elastic home carousel with a user-curated app list; the drawer always lists
  every installed app (including apps installed from the official Store)
- Top-bar quick settings (brightness, volume, Bluetooth, Wi-Fi, battery,
  power, clock/calendar) with configurable icon order and visibility
- Multiple font profiles, dark/light themes, icon styles and 100–300% UI scale
- Host simulator for screenshots and UI testing

## Layout

- `launcher/src/` — launcher source (`gfx`, `system`, `app`, `main`, `lunar`, `audio`, `term`)
- `launcher/third_party/` — `stb_image.h`, `stb_truetype.h`, `miniaudio.h`
- `launcher/test-assets/` — assets used by the host simulator
- `launcher/device/` — `zero-priv` privileged helper and desktop file
- `launcher/deploy/` — autostart/deploy helpers
- `launcher/Makefile` — host, device and screenshot targets
- `docs/USAGE-CN.md` — detailed controls, configuration and deployment notes (Chinese)

The upstream official launcher source used as a reference is not included;
it is available at https://github.com/CardputerZero/launcher.

## Build

```sh
cd launcher
make host       # build/launcher-host (host simulator)
make device     # build/zero-launcher (aarch64 static binary)
make shots      # render simulator screenshots to build/shots
```

Host simulator usage:

```sh
ZERO_LAUNCHER_CFG=/tmp/zero-launcher-sim.conf \
  ./build/launcher-host --sim out.ppm home zh
```

The device build uses `aarch64-linux-gnu-gcc -static` and requires the
`audio`/`lunar` sources plus `-lm -ldl -lpthread`.

## Controls (summary)

- Home: Left/Right browse carousel; `OK` (Enter) opens; `Space` opens app edit
  menu (Open / Add or Remove from Carousel / Move Left / Move Right); Down
  opens the full drawer; Tab (or Up when the Tab toggle is off) focuses the
  top bar; `SYM` opens the top-bar icon editor.
- Drawer: arrows select; `Space` app management; `OK` opens; Up at the top row
  closes the drawer; Esc/Back closes.
- Settings: arrow keys navigate (lists wrap around); Left/Right adjusts
  sliders/choices; `OK` confirms; Esc/Back returns.
- Top bar: Left/Right cycles visible quick icons; `OK` opens the quick panel;
  Esc closes. Quick panels: brightness/volume sliders, Wi-Fi power/networks,
  Bluetooth power/paired/scan, battery info, power actions, clock/calendar.
- Top-bar editor: Up/Down selects; `Space` toggles visibility; Left/Right
  moves movable icons; Esc closes. Settings and Clock are fixed/protected.
- CLI / Python: type on the Cardputer keyboard; arrows/Home/End/Tab/Backspace
  and Ctrl+letter are forwarded to the PTY; PageUp/PageDown scroll back;
  hold Esc for 5 seconds to close the terminal. After the shell/Python exits,
  press any key to return to the launcher.

## Device deployment

On Cardputer Zero, `/usr/local/bin/zero-launcher` is started from the tty1
autologin shell guard in `/home/hzy/.bash_profile`. The privileged helper
`/usr/local/bin/zero-priv` is allowed through `/etc/sudoers.d/zero-launcher`.

Typical deployment from the build host:

```sh
scp launcher/build/zero-launcher user@device:/tmp/zero-launcher.new
scp launcher/device/zero-priv user@device:/tmp/zero-priv.new
ssh user@device 'sudo install -m755 /tmp/zero-launcher.new /usr/local/bin/zero-launcher'
ssh user@device 'sudo install -m755 /tmp/zero-priv.new /usr/local/bin/zero-priv'
ssh user@device 'sudo systemctl restart getty@tty1'
```

Device logs are written to `/tmp/zero-launcher.log`. The official `fb_load`
service must not be running (`sudo systemctl stop fb_load.service`), otherwise
it holds the display while waiting for the official APPLaunch binary.

## Settings / config

Persisted at `~/.config/zero-launcher/conf`:

```
lang=0            # 0 Chinese, 1 English
font=6            # 0..7 font profile (6 = Pixel Mono default)
theme=0           # 0 dark, 1 light
icon_style=0      # 0 color, 1 mono, 2 accent
scale=150         # UI scale 100-300, step 5
dark_time=0       # 0 never, otherwise index in DarkTime options
external_kb=0
eth=0
sound=1           # official key sound effects
bt_named_only=1   # hide unnamed/MAC-like Bluetooth devices
tab_bar=0         # 1 = Tab focuses top bar, 0 = Up focuses top bar
bar_order=1,2,3,4,5,6,7,8        # top-bar icon IDs in order
bar_on=1,1,1,1,1,1,1,1           # top-bar icon visibility
```

Top-bar IDs: 1 Settings, 2 Brightness, 3 Volume, 4 Bluetooth, 5 Wi-Fi,
6 Battery, 7 Power, 8 Clock/Calendar. IDs 1 and 8 are fixed-position and
cannot be hidden.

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

See `docs/USAGE-CN.md` for detailed Chinese usage notes.
