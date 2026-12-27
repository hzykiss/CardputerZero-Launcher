#!/usr/bin/env bash
# Build a CardputerZero AppStore-compliant arm64 .deb.
#
# The package version is the semantic version in ./VERSION. By default every
# package build bumps the patch number (0.1.0 -> 0.1.1 -> 0.1.2 ...), writes it
# back to VERSION and app-builder.json, and embeds it in the binaries so each
# release has a newer name + version.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_DIR="$ROOT/dist"
VERSION=""
SKIP_BUILD=0
NO_BUMP=0

usage() {
    cat <<'EOF'
Usage: packaging/build-deb.sh [options]

Options:
  --version VER     Use an explicit semantic version (X.Y.Z, no auto bump)
  --no-bump         Build the current VERSION without incrementing it
  --output-dir DIR  Output directory (default: ./dist)
  --skip-build      Reuse launcher/build/zero-launcher-switcher and zero-launcher
  -h, --help        Show this help

The output file is:
  dist/<package_name>_<version>_arm64.deb
EOF
}

while [ "$#" -gt 0 ]; do
    case "$1" in
        --version)
            [ "$#" -ge 2 ] || { echo "error: --version needs a value" >&2; exit 2; }
            VERSION="$2"
            shift 2
            ;;
        --no-bump)
            NO_BUMP=1
            shift
            ;;
        --output-dir)
            [ "$#" -ge 2 ] || { echo "error: --output-dir needs a value" >&2; exit 2; }
            OUT_DIR="$2"
            shift 2
            ;;
        --skip-build)
            SKIP_BUILD=1
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "error: unknown argument: $1" >&2
            usage >&2
            exit 2
            ;;
    esac
done

manifest_get() {
    python3 - "$ROOT/app-builder.json" "$1" <<'PY'
import json, sys
with open(sys.argv[1], encoding="utf-8") as f:
    raw = json.load(f)
value = raw
for key in sys.argv[2].split("."):
    value = value[key]
print(value)
PY
}

PACKAGE_NAME="$(manifest_get package_name)"
APP_NAME="$(manifest_get app_name)"
BIN_NAME="$(manifest_get bin_name)"
ICON_REL="$(manifest_get store.icon)"

for tool in python3 tar xz ar sha256sum; do
    command -v "$tool" >/dev/null || { echo "error: missing required tool: $tool" >&2; exit 1; }
done

VERSION_FILE="$ROOT/VERSION"
MANIFEST="$ROOT/app-builder.json"
if [ -z "$VERSION" ]; then
    if [ -f "$VERSION_FILE" ]; then
        VERSION="$(tr -d ' \r\n' < "$VERSION_FILE")"
    else
        VERSION="$(manifest_get version)"
    fi
    if [ "$NO_BUMP" -ne 1 ]; then
        VERSION="$(python3 - "$VERSION" <<'PY'
import re, sys
v = sys.argv[1]
m = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)", v)
if not m:
    raise SystemExit(f"error: VERSION must use semantic X.Y.Z form, got {v!r}")
print(f"{m.group(1)}.{m.group(2)}.{int(m.group(3)) + 1}")
PY
)"
    fi
fi
if ! python3 - "$VERSION" <<'PY'
import re, sys
v = sys.argv[1]
if not re.fullmatch(r"\d+\.\d+\.\d+", v):
    raise SystemExit(1)
PY
then
    echo "error: invalid semantic version: $VERSION (expected X.Y.Z)" >&2
    exit 1
fi

# Keep VERSION, app-builder metadata and embedded binary version in lockstep.
printf '%s\n' "$VERSION" > "$VERSION_FILE"
python3 - "$MANIFEST" "$VERSION" <<'PY'
import re, sys
from pathlib import Path
path = Path(sys.argv[1])
version = sys.argv[2]
text = path.read_text(encoding="utf-8")
new, count = re.subn(r'(^\s*"version"\s*:\s*")[^"]*(")', lambda m: m.group(1) + version + m.group(2), text, count=1, flags=re.M)
if count != 1:
    raise SystemExit("error: could not update version in app-builder.json")
path.write_text(new, encoding="utf-8")
PY

if [ "$SKIP_BUILD" -ne 1 ]; then
    echo "Building aarch64 launcher $BIN_NAME $VERSION ..."
    # -B: APP_VERSION is not a tracked prerequisite, so force a fresh compile
    # to embed the package version into `--version` and About.
    make -s --no-print-directory -C "$ROOT/launcher" -B device APP_VERSION="$VERSION"
fi

BIN="$ROOT/launcher/build/zero-launcher-switcher"
LAUNCHER_BIN="$ROOT/launcher/build/zero-launcher"
[ -f "$BIN" ] || { echo "error: missing binary $BIN" >&2; exit 1; }
[ -f "$LAUNCHER_BIN" ] || { echo "error: missing binary $LAUNCHER_BIN" >&2; exit 1; }

mkdir -p "$OUT_DIR"
OUT_DIR="$(cd "$OUT_DIR" && pwd)"
DEB_NAME="${PACKAGE_NAME}_${VERSION}_arm64.deb"
DEB_PATH="$OUT_DIR/$DEB_NAME"

STAGE="$(mktemp -d)"
cleanup() { rm -rf "$STAGE"; }
trap cleanup EXIT
DATA="$STAGE/data"
CTRL="$STAGE/control"
AR="$STAGE/ar"
mkdir -p "$DATA" "$CTRL" "$AR"

install -d -m 0755 \
    "$DATA/usr/share/APPLaunch/bin" \
    "$DATA/usr/share/APPLaunch/applications" \
    "$DATA/usr/share/APPLaunch/share/images" \
    "$DATA/usr/share/APPLaunch/share/$PACKAGE_NAME" \
    "$DATA/usr/share/doc/$PACKAGE_NAME"
install -m 0755 "$BIN" "$DATA/usr/share/APPLaunch/bin/$BIN_NAME"
install -m 0644 "$ROOT/packaging/zero-launcher-switcher.desktop" \
    "$DATA/usr/share/APPLaunch/applications/$PACKAGE_NAME.desktop"
install -m 0644 "$ROOT/$ICON_REL" \
    "$DATA/usr/share/APPLaunch/share/images/$PACKAGE_NAME.png"
# Self-contained payload for credential-based full deployment and switching.
# The runtime helper copies these files into /usr/local/bin, /etc/sudoers.d
# and /usr/share/APPLaunch after the user supplies root/admin credentials.
DEPLOY_DIR="$DATA/usr/share/APPLaunch/share/$PACKAGE_NAME"
install -m 0755 "$LAUNCHER_BIN" "$DEPLOY_DIR/zero-launcher"
install -m 0755 "$ROOT/launcher/device/zero-deploy.py" "$DEPLOY_DIR/zero-deploy.py"
install -m 0755 "$ROOT/launcher/device/zero-priv" "$DEPLOY_DIR/zero-priv"
install -m 0755 "$ROOT/launcher/device/zero-launcher-switch" "$DEPLOY_DIR/zero-launcher-switch"
install -m 0755 "$ROOT/launcher/deploy/zero-launcher-run" "$DEPLOY_DIR/zero-launcher-run"
install -m 0644 "$ROOT/packaging/bash_profile.snippet" "$DEPLOY_DIR/bash_profile.snippet"
install -m 0644 "$ROOT/README.md" "$DATA/usr/share/doc/$PACKAGE_NAME/README.md"
install -m 0644 "$ROOT/LICENSE" "$DATA/usr/share/doc/$PACKAGE_NAME/LICENSE"
install -m 0644 "$ROOT/LICENSE" "$DATA/usr/share/doc/$PACKAGE_NAME/copyright"

INSTALLED_KB="$(du -sk "$DATA" | awk '{print $1}')"
HOMEPAGE="$(manifest_get store.source_repo)"
cat > "$CTRL/control" <<EOF
Package: $PACKAGE_NAME
Version: $VERSION
Architecture: arm64
Maintainer: hzykiss <hzykiss@users.noreply.github.com>
Installed-Size: $INSTALLED_KB
Section: utils
Priority: optional
Homepage: $HOMEPAGE
Description: $APP_NAME - launcher deployment and switching tool for Cardputer Zero
 Standalone CardputerZero launcher switcher. Enter an administrator account
 and password to deploy the complete Zero Launcher, then switch from APPLaunch
 to it. Credentials are used only for privileged deployment and are not saved.
EOF
chmod 0644 "$CTRL/control"

(
    cd "$DATA"
    find usr -type f -print0 | LC_ALL=C sort -z | xargs -0 md5sum
) > "$CTRL/md5sums"
chmod 0644 "$CTRL/md5sums"

printf '2.0\n' > "$AR/debian-binary"
chmod 0644 "$AR/debian-binary"

EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$ROOT" log -1 --format=%ct 2>/dev/null || date +%s)}"
TAR_OPTS=(--sort=name "--mtime=@$EPOCH" --owner=0 --group=0 --numeric-owner --format=gnu)
tar -C "$CTRL" "${TAR_OPTS[@]}" -cJf "$AR/control.tar.xz" .
tar -C "$DATA" "${TAR_OPTS[@]}" -cJf "$AR/data.tar.xz" .

rm -f "$DEB_PATH"
(
    cd "$AR"
    ar rcD "$DEB_PATH" debian-binary control.tar.xz data.tar.xz
)
chmod 0644 "$DEB_PATH"

python3 "$ROOT/packaging/check-package.py" --deb "$DEB_PATH"
echo "Created: $DEB_PATH"
echo "Version: $VERSION"
sha256sum "$DEB_PATH"
ls -lh "$DEB_PATH"
