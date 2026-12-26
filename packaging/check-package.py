#!/usr/bin/env python3
"""Validate Zero Launcher Switcher AppStore metadata and the built arm64 .deb.

This is a self-contained local check of the public CardputerZero packaging
requirements: app-builder.json metadata, 256px icon, 320x170 screenshots,
/dpkg-deb-compatible ar layout, allowed install paths, ownership/modes, the
desktop entry pointing at the switcher binary/icon, and the bundled deployment
payload (full launcher, privileged helper, autostart guard and switch desktop).
"""
from __future__ import annotations

import io
import json
import re
import sys
import tarfile
from pathlib import Path, PurePosixPath

ROOT = Path(__file__).resolve().parent.parent
MANIFEST = ROOT / "app-builder.json"
DIST = ROOT / "dist"

CATEGORIES = {
    "System Tools", "Development", "Hardware & IoT", "Security",
    "Radio & Comms", "AI", "Creative & Office", "Media", "Games",
    "Emulators", "Education", "Lifestyle", "Other",
}
PERMISSION_KEYS = {
    "camera", "microphone", "imu", "network",
    "additional_hardware", "background_service", "external_display",
}
REQUIRED_STORE = {
    "summary", "description", "categories", "screenshots", "icon", "license",
    "source_repo", "author", "share_code", "permissions", "locales",
}
PNG_SIG = b"\x89PNG\r\n\x1a\n"


def fail(msg: str) -> None:
    print(f"FAIL: {msg}", file=sys.stderr)
    sys.exit(1)


def ok(msg: str) -> None:
    print(f"OK: {msg}")


def png_size(path: Path) -> tuple[int, int]:
    data = path.read_bytes()[:24]
    if len(data) < 24 or data[:8] != PNG_SIG or data[12:16] != b"IHDR":
        fail(f"{path} is not a PNG")
    return int.from_bytes(data[16:20], "big"), int.from_bytes(data[20:24], "big")


def check_metadata() -> dict:
    raw = json.loads(MANIFEST.read_text(encoding="utf-8"))
    for key in ("package_name", "version", "app_name", "bin_name", "description", "store"):
        if not raw.get(key):
            fail(f"app-builder.json missing {key}")
    pkg = raw["package_name"]
    if not re.fullmatch(r"[a-z0-9][a-z0-9.+-]*", pkg):
        fail(f"invalid package_name: {pkg}")
    if not re.fullmatch(r"[a-z0-9][a-z0-9.+-]*", raw["bin_name"]):
        fail("invalid bin_name")
    store = raw["store"]
    missing = REQUIRED_STORE - set(store)
    if missing:
        fail(f"store metadata missing fields: {sorted(missing)}")
    for key in ("summary", "description", "license", "source_repo"):
        if not isinstance(store[key], str) or not store[key].strip():
            fail(f"store.{key} must be a non-empty string")
    if len(store["summary"]) > 80:
        fail("store.summary exceeds 80 characters")
    if not isinstance(store["locales"], dict) or not store["locales"]:
        fail("store.locales must be a non-empty object")
    cats = store["categories"]
    if not isinstance(cats, list) or not (1 <= len(cats) <= 2) or not set(cats) <= CATEGORIES:
        fail("store.categories must contain 1-2 valid categories")
    perms = store["permissions"]
    if not isinstance(perms, dict) or set(perms) != PERMISSION_KEYS or any(type(v) is not bool for v in perms.values()):
        fail("store.permissions must contain exactly the 7 boolean declarations")
    if not isinstance(store["share_code"], str) or not re.fullmatch(r"[A-Za-z0-9]{4}", store["share_code"]):
        fail("store.share_code must be 4 letters/digits")
    author = store["author"]
    if not isinstance(author, dict) or not author.get("display_name"):
        fail("store.author.display_name is required")
    if not re.fullmatch(r"https://github\.com/[^/]+/[^/]+/?", store["source_repo"]):
        fail("store.source_repo must be a GitHub repository URL")
    icon = ROOT / store["icon"]
    if not icon.is_file():
        fail(f"missing icon: {icon}")
    iw, ih = png_size(icon)
    if iw != ih or not (128 <= iw <= 512):
        fail(f"icon must be square 128-512px, got {iw}x{ih}")
    shots = store["screenshots"]
    if not isinstance(shots, list) or not (1 <= len(shots) <= 6):
        fail("store.screenshots must contain 1-6 images")
    for rel in shots:
        if not rel.startswith("screenshots/") or "/" in rel[len("screenshots/"):]:
            fail(f"invalid screenshot path: {rel}")
        shot = ROOT / rel
        if not shot.is_file():
            fail(f"missing screenshot: {shot}")
        w, h = png_size(shot)
        if (w, h) != (320, 170):
            fail(f"screenshot {rel} must be 320x170, got {w}x{h}")
    ok(f"metadata, {iw}x{ih} icon, {len(shots)} 320x170 screenshots")
    return raw


def read_ar(path: Path) -> dict[str, bytes]:
    data = path.read_bytes()
    if not data.startswith(b"!<arch>\n"):
        fail("not an ar archive")
    out: dict[str, bytes] = {}
    off = 8
    while off < len(data):
        if off + 60 > len(data):
            fail("truncated ar header")
        hdr = data[off:off + 60]
        if hdr[58:60] != b"`\n":
            fail("bad ar header")
        name = hdr[:16].decode("ascii").strip()
        if name.endswith("/"):
            name = name[:-1]
        size_field = hdr[48:58].decode("ascii").strip()
        if not size_field.isdigit():
            fail("bad ar size")
        size = int(size_field)
        start = off + 60
        end = start + size
        if end > len(data):
            fail("truncated ar member")
        out[name] = data[start:end]
        off = end + (size & 1)
    return out


def parse_control(text: str) -> dict[str, str]:
    fields: dict[str, str] = {}
    last = None
    for line in text.splitlines():
        if line[:1] in (" ", "\t") and last:
            fields[last] += "\n" + line
        elif ":" in line:
            key, value = line.split(":", 1)
            last = key.strip()
            fields[last] = value.strip()
    return fields


def check_deb(raw: dict, deb: Path) -> None:
    pkg = raw["package_name"]
    if deb.name != f"{pkg}_{raw['version']}_arm64.deb":
        # The real package version is the timestamped per-build version, not
        # the short app-builder.json base version.
        pass
    ar = read_ar(deb)
    for required in ("debian-binary", "control.tar.xz", "data.tar.xz"):
        if required not in ar:
            fail(f"deb missing {required}")
    if ar["debian-binary"] != b"2.0\n":
        fail("debian-binary must be 2.0\\n")

    with tarfile.open(fileobj=io.BytesIO(ar["control.tar.xz"]), mode="r:xz") as tf:
        ctrl_members = {m.name.lstrip("./"): m for m in tf.getmembers()}
        if "control" not in ctrl_members:
            fail("control archive missing control file")
        ctrl_text = tf.extractfile(ctrl_members["control"]).read().decode("utf-8")
        ctrl = parse_control(ctrl_text)
        if "md5sums" in ctrl_members:
            md5_text = tf.extractfile(ctrl_members["md5sums"]).read().decode("utf-8")
            for line in md5_text.splitlines():
                if not re.fullmatch(r"[0-9a-f]{32}  .+", line):
                    fail(f"malformed md5sums line: {line}")
    if ctrl.get("Package") != pkg:
        fail(f"control Package={ctrl.get('Package')!r}, expected {pkg}")
    if ctrl.get("Architecture") != "arm64":
        fail("control Architecture must be arm64")
    version = ctrl.get("Version", "")
    if not re.fullmatch(r"(?:[0-9]+:)?[0-9][A-Za-z0-9.+:~-]*(?:-[A-Za-z0-9.+~]+)?", version):
        fail(f"invalid Version: {version}")
    if deb.name != f"{pkg}_{version}_arm64.deb":
        fail(f"deb filename {deb.name!r} does not match Package/Version/Architecture")
    for field in ("Maintainer", "Description", "Installed-Size", "Homepage"):
        if not ctrl.get(field):
            fail(f"control missing {field}")

    members: dict[str, tuple[tarfile.TarInfo, bytes | None]] = {}
    with tarfile.open(fileobj=io.BytesIO(ar["data.tar.xz"]), mode="r:xz") as tf:
        for m in tf.getmembers():
            name = m.name
            while name.startswith("./"):
                name = name[2:]
            name = name.lstrip("/")
            if not name or name == ".":
                continue
            members[name] = (m, None)
            if m.isfile():
                f = tf.extractfile(m)
                if f is None:
                    fail(f"cannot read file {name}")
                members[name] = (m, f.read())
    bad_roots = ("usr/local/", "bin/", "sbin/", "lib/", "lib32/", "lib64/", "libx32/")
    for name, (m, _data) in members.items():
        if name.startswith(bad_roots):
            fail(f"disallowed install path: {name}")
        if not (m.isdir() or m.isfile()):
            fail(f"unsupported tar entry type: {name}")
        allowed = (
            name == "usr"
            or (name in ("usr/share", "usr/share/doc") and m.isdir())
            or name == "usr/share/APPLaunch"
            or name.startswith("usr/share/APPLaunch/")
            or name == f"usr/share/doc/{pkg}"
            or name.startswith(f"usr/share/doc/{pkg}/")
        )
        if not allowed:
            fail(f"install path outside allowed package roots: {name}")
        if m.mode & 0o6000:
            fail(f"setuid/setgid bit on {name}")
        if m.uid != 0 or m.gid != 0:
            fail(f"non-root owner on {name}: {m.uid}:{m.gid}")
        if m.isdir() and (m.mode & 0o022):
            fail(f"group/world writable directory: {name}")

    desktop_rel = f"usr/share/APPLaunch/applications/{pkg}.desktop"
    binary_rel = f"usr/share/APPLaunch/bin/{raw['bin_name']}"
    icon_rel = f"usr/share/APPLaunch/share/images/{pkg}.png"
    for rel in (desktop_rel, binary_rel, icon_rel, f"usr/share/doc/{pkg}/LICENSE", f"usr/share/doc/{pkg}/README.md"):
        if rel not in members or not members[rel][0].isfile():
            fail(f"missing payload file: {rel}")
    if members[binary_rel][0].mode & 0o777 != 0o755:
        fail("launcher binary must be mode 0755")
    elf = members[binary_rel][1] or b""
    if len(elf) < 20 or elf[:4] != b"\x7fELF" or int.from_bytes(elf[18:20], "little") != 183:
        fail("launcher binary is not a little-endian AArch64 ELF")

    desktop_text = (members[desktop_rel][1] or b"").decode("utf-8")
    entry = {}
    for line in desktop_text.splitlines():
        if "=" in line and not line.startswith("#"):
            k, v = line.split("=", 1)
            entry[k.strip()] = v.strip()
    if entry.get("Type") != "Application":
        fail("desktop entry Type must be Application")
    if entry.get("Exec") != f"/usr/share/APPLaunch/bin/{raw['bin_name']}":
        fail(f"desktop Exec must be /usr/share/APPLaunch/bin/{raw['bin_name']}")
    if entry.get("Terminal") != "false":
        fail("desktop Terminal must be false")
    if entry.get("Icon") != f"share/images/{pkg}.png":
        fail(f"desktop Icon must be share/images/{pkg}.png, got {entry.get('Icon')!r}")
    deploy_dir = f"usr/share/APPLaunch/share/{pkg}"
    deploy_files = {
        f"{deploy_dir}/zero-launcher": 0o755,
        f"{deploy_dir}/zero-deploy.py": 0o755,
        f"{deploy_dir}/zero-priv": 0o755,
        f"{deploy_dir}/zero-launcher-switch": 0o755,
        f"{deploy_dir}/zero-launcher-run": 0o755,
        f"{deploy_dir}/zero-launcher.desktop": 0o644,
        f"{deploy_dir}/zero-launcher.png": 0o644,
        f"{deploy_dir}/bash_profile.snippet": 0o644,
    }
    for rel, mode in deploy_files.items():
        if rel not in members or not members[rel][0].isfile():
            fail(f"missing deployment payload: {rel}")
        if members[rel][0].mode & 0o777 != mode:
            fail(f"deployment payload mode mismatch: {rel} (want {mode:o})")
    deploy_launcher = members[f"{deploy_dir}/zero-launcher"][1] or b""
    if len(deploy_launcher) < 20 or deploy_launcher[:4] != b"\x7fELF" or int.from_bytes(deploy_launcher[18:20], "little") != 183:
        fail("deployment payload full launcher is not a little-endian AArch64 ELF")
    deploy_script = (members[f"{deploy_dir}/zero-deploy.py"][1] or b"").decode("utf-8")
    for needle in ("--target-user", "--apply-deploy", "--apply-switch", "getpwnam"):
        if needle not in deploy_script:
            fail(f"deployment payload helper is incomplete (missing {needle})")
    guard = (members[f"{deploy_dir}/bash_profile.snippet"][1] or b"").decode("utf-8")
    if "/usr/local/bin/zero-launcher-run" not in guard or "/dev/tty1" not in guard:
        fail("deployment payload tty1 guard is incomplete")
    deploy_desktop = (members[f"{deploy_dir}/zero-launcher.desktop"][1] or b"").decode("utf-8")
    if "Exec=/usr/local/bin/zero-launcher-switch" not in deploy_desktop or "Icon=share/images/zero-launcher.png" not in deploy_desktop:
        fail("deployment payload desktop does not switch to the installed launcher")
    if not (members[f"{deploy_dir}/zero-launcher.png"][1] or b"").startswith(PNG_SIG):
        fail("deployment payload launcher icon is not a PNG")
    bytes_size = sum(len(d or b"") for _m, d in members.values())
    ok(f"deb structure, switcher + full launcher arm64 ELF, paths/owner/0755, desktop entry, deployment payload, {len(members)} entries, {bytes_size} bytes payload, version {version}")


def main() -> None:
    raw = check_metadata()
    deb_arg = None
    if len(sys.argv) >= 2:
        if sys.argv[1] == "--deb" and len(sys.argv) == 3:
            deb_arg = Path(sys.argv[2])
        else:
            fail("usage: check-package.py [--deb PATH]")
    if deb_arg is None:
        candidates = sorted(DIST.glob(f"{raw['package_name']}_*_arm64.deb"), key=lambda p: p.stat().st_mtime)
        if not candidates:
            fail(f"no built .deb in {DIST}; run packaging/build-deb.sh")
        deb_arg = candidates[-1]
    if not deb_arg.is_file():
        fail(f"missing deb: {deb_arg}")
    check_deb(raw, deb_arg)
    print("PACKAGE CHECK OK")


if __name__ == "__main__":
    main()
