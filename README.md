# Cardputer Zero Launcher

A lightweight framebuffer launcher replacement for M5Stack Cardputer Zero.

- C11, direct `/dev/fb0` rendering (320x170 RGB565) and evdev keyboard input
- rg34xxsp-inspired UI adapted for Cardputer Zero
- Official Cardputer Zero icons, fonts and UI sound effects
- Simplified Chinese / English UI
- Settings covering Screen, Sound, Wi-Fi, Ethernet, Bluetooth, Keyboard,
  ExtPort, Battery, Developer (ADB), User, Date & Time and System
- 5-item elastic home carousel, all-app drawer, app editing/favorites,
  top-bar quick settings (brightness, volume, Bluetooth, Wi-Fi, battery,
  power, clock/calendar), lockscreen
- Multiple font profiles, dark/light themes, icon styles and 100-300% UI scale
- Host simulator for screenshots and UI testing

## Layout

- `launcher/src/` — launcher source (`gfx`, `system`, `app`, `main`, `lunar`, `audio`)
- `launcher/third_party/` — `stb_image.h`, `stb_truetype.h`, `miniaudio.h`
- `launcher/test-assets/` — assets used by the host simulator
- `launcher/device/` — `zero-priv` privileged helper and desktop file
- `launcher/deploy/` — autostart/deploy helpers
- `launcher/Makefile` — host, device and screenshot targets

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

## Device deployment

On Cardputer Zero, `/usr/local/bin/zero-launcher` is started from the tty1
autologin shell guard in `/home/hzy/.bash_profile`. The privileged helper
`/usr/local/bin/zero-priv` is allowed through `/etc/sudoers.d/zero-launcher`.

Typical deployment from the build host:

```sh
scp launcher/build/zero-launcher user@device:/tmp/zero-launcher.new
ssh user@device 'sudo install -m755 /tmp/zero-launcher.new /usr/local/bin/zero-launcher'
ssh user@device 'sudo systemctl restart getty@tty1'
```

Device logs are written to `/tmp/zero-launcher.log`.

## Settings / config

Persisted at `~/.config/zero-launcher/conf`:

```
lang=0            # 0 Chinese, 1 English
font=6            # font profile
theme=0           # 0 dark, 1 light
icon_style=0      # 0 color, 1 mono, 2 accent
scale=150         # UI scale 100-300, step 5
dark_time=0       # 0 never, otherwise index in DarkTime options
external_kb=0
eth=0
sound=1
bt_named_only=1
```
