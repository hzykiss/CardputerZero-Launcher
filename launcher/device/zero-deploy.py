#!/usr/bin/env python3
"""Zero Launcher Switcher - credential deployment and switching helper.

The store package only ships files under /usr/share/APPLaunch.  This helper is
started by the unprivileged switcher UI with a user supplied administrator
account and password.  It authenticates through sudo (current sudoer) or a PTY
su (root), runs the privileged phases, and never persists or logs the password.
"""
import os
import pwd
import sys
import re
import stat
import time
import shutil
import pty
import select
import signal
import shlex
import termios
import subprocess
import tempfile
from pathlib import Path

USER_RE = re.compile(r"^[a-z_][a-z0-9_-]{0,31}$")
PASS_MAX = 127

PACKAGE_NAME = "zero-launcher-switcher"
PAYLOAD_DIR = Path(__file__).resolve().parent
APP_ROOT = PAYLOAD_DIR.parent.parent  # /usr/share/APPLaunch
SCRIPT = Path(__file__).resolve()

LAUNCHER_BIN = Path("/usr/local/bin/zero-launcher")
PRIV_BIN = Path("/usr/local/bin/zero-priv")
SWITCH_SCRIPT = Path("/usr/local/bin/zero-launcher-switch")
RUN_SCRIPT = Path("/usr/local/bin/zero-launcher-run")
SUDOERS_FILE = Path("/etc/sudoers.d/zero-launcher")

OFFICIAL_DESKTOP = Path("/usr/share/APPLaunch/applications/zero-launcher.desktop")
OFFICIAL_ICON = Path("/usr/share/APPLaunch/share/images/zero-launcher.png")

AUTOLOGIN_DIR = Path("/etc/systemd/system/getty@tty1.service.d")
AUTOLOGIN_FILE = AUTOLOGIN_DIR / "autologin.conf"
OFFICIAL_APP = "/usr/share/APPLaunch/bin/M5CardputerZero-APPLaunch"
SWITCHER_BIN = "/usr/share/APPLaunch/bin/zero-launcher-switcher"
SYSTEMCTL = shutil.which("systemctl") or "/usr/bin/systemctl"
SYSTEMD_RUN = shutil.which("systemd-run") or "/usr/bin/systemd-run"
PYTHON = sys.executable or shutil.which("python3") or "/usr/bin/python3"
VISUDO = shutil.which("visudo") or "/usr/sbin/visudo"
LOG_FILE = Path("/var/log/zero-launcher-deploy.log")
SWITCH_LOG = Path("/var/log/zero-launcher-switch.log")

GUARD_MARKER = "# Cardputer Zero: start the replacement launcher on the local tty1 autologin."


def clean_msg(s, limit=180):
    s = re.sub(r"[\r\n\t]+", " ", str(s)).strip()
    s = re.sub(r"\s{2,}", " ", s)
    return s[:limit] or "unknown error"


def log(msg, path=LOG_FILE):
    try:
        path.parent.mkdir(parents=True, exist_ok=True)
        line = time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()) + " " + clean_msg(msg, 500) + "\n"
        fd = os.open(str(path), os.O_WRONLY | os.O_CREAT | os.O_APPEND, 0o600)
        try:
            os.write(fd, line.encode("utf-8", "replace"))
        finally:
            os.close(fd)
    except Exception:
        pass


def fail(msg):
    print("ZERO_DEPLOY_ERR: %s" % clean_msg(msg))
    sys.exit(1)


def ok():
    print("ZERO_DEPLOY_OK")
    return 0


def running_pw():
    uid = os.getuid()
    try:
        pw = pwd.getpwuid(uid)
    except KeyError:
        fail("无法确定当前用户")
    if pw.pw_uid < 1000 or pw.pw_uid > 59999:
        fail("请以普通设备用户运行启动器切换工具")
    return pw


def target_pw(name):
    if not name or not USER_RE.fullmatch(name):
        fail("目标用户名无效")
    try:
        pw = pwd.getpwnam(name)
    except KeyError:
        fail("目标用户不存在：%s" % name)
    if pw.pw_uid < 1000 or pw.pw_uid > 59999:
        fail("目标用户不是普通设备账号")
    return pw


def read_password():
    data = sys.stdin.buffer.readline(4096)
    if not data:
        fail("未收到管理员密码")
    if data.endswith(b"\n"):
        data = data[:-1]
    if data.endswith(b"\r"):
        data = data[:-1]
    if len(data) > PASS_MAX:
        fail("密码过长")
    if not data:
        fail("请输入密码")
    if any(c in data for c in (b"\n", b"\r", b"\x00")):
        fail("密码包含无效字符")
    return data.decode("utf-8", "surrogateescape")


def root_env():
    env = os.environ.copy()
    env["LC_ALL"] = "C"
    env["PATH"] = "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"
    return env


def run_cmd(cmd, timeout=10, input_bytes=None):
    try:
        p = subprocess.run(cmd, input=input_bytes, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, timeout=timeout,
                           env=root_env(), start_new_session=True)
        return p.returncode, p.stdout or b""
    except subprocess.TimeoutExpired as e:
        return 124, (e.stdout or b"")
    except OSError as e:
        return 127, str(e).encode()


def systemctl(*args, timeout=10):
    return run_cmd([SYSTEMCTL] + list(args), timeout=timeout)


def unit_enabled(unit):
    rc, out = systemctl("is-enabled", unit, timeout=5)
    return rc == 0 and out.strip() in (b"enabled", b"enabled-runtime", b"static")


def unit_active(unit):
    rc, _ = systemctl("is-active", unit, timeout=5)
    return rc == 0


def visudo_check(path):
    rc, out = run_cmd([VISUDO, "-cf", str(path)], timeout=6)
    if rc != 0:
        raise RuntimeError("sudoers 校验失败：" + clean_msg(out.decode("utf-8", "replace")))


def write_all(fd, data):
    view = memoryview(data)
    while view:
        n = os.write(fd, view)
        if n <= 0:
            raise OSError("short write")
        view = view[n:]


def atomic_install(src, dst, mode=0o755, uid=0, gid=0):
    dst = Path(dst)
    dst.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp = tempfile.mkstemp(prefix=".zero-launcher-", dir=str(dst.parent))
    tmp = Path(tmp)
    try:
        with open(src, "rb") as f:
            while True:
                chunk = f.read(65536)
                if not chunk:
                    break
                write_all(fd, chunk)
        os.fchown(fd, uid, gid)
        os.fchmod(fd, mode)
        os.fsync(fd)
        os.close(fd)
        fd = -1
        os.replace(str(tmp), str(dst))
    except Exception:
        if fd >= 0:
            try:
                os.close(fd)
            except Exception:
                pass
        try:
            tmp.unlink()
        except Exception:
            pass
        raise


def atomic_data(dst, data, mode=0o644, uid=0, gid=0):
    dst = Path(dst)
    dst.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp = tempfile.mkstemp(prefix=".zero-launcher-", dir=str(dst.parent))
    tmp = Path(tmp)
    try:
        if data:
            write_all(fd, data)
        os.fchown(fd, uid, gid)
        os.fchmod(fd, mode)
        os.fsync(fd)
        os.close(fd)
        fd = -1
        os.replace(str(tmp), str(dst))
    except Exception:
        if fd >= 0:
            try:
                os.close(fd)
            except Exception:
                pass
        try:
            tmp.unlink()
        except Exception:
            pass
        raise


def ensure_user_dir(path, pw):
    path = Path(path)
    missing = []
    cur = path
    while not cur.exists():
        missing.append(cur)
        cur = cur.parent
    for d in reversed(missing):
        os.mkdir(str(d), 0o755)
        try:
            os.chown(str(d), pw.pw_uid, pw.pw_gid)
        except OSError:
            pass


class Rollback:
    def __init__(self):
        self.items = {}

    def remember(self, path):
        path = Path(path)
        key = str(path)
        if key in self.items:
            return
        try:
            st = os.lstat(str(path))
            if stat.S_ISLNK(st.st_mode):
                self.items[key] = ("link", os.readlink(str(path)))
            elif stat.S_ISREG(st.st_mode):
                with open(str(path), "rb") as f:
                    data = f.read()
                self.items[key] = ("file", data, stat.S_IMODE(st.st_mode), st.st_uid, st.st_gid)
            elif stat.S_ISDIR(st.st_mode):
                self.items[key] = ("dir", stat.S_IMODE(st.st_mode), st.st_uid, st.st_gid)
            else:
                self.items[key] = ("other",)
        except FileNotFoundError:
            self.items[key] = ("absent",)

    def restore(self):
        for key, rec in reversed(list(self.items.items())):
            path = Path(key)
            try:
                kind = rec[0]
                if kind == "absent":
                    if os.path.lexists(key):
                        if os.path.isdir(key) and not os.path.islink(key):
                            os.rmdir(key)
                        else:
                            os.unlink(key)
                elif kind == "link":
                    if os.path.lexists(key):
                        if os.path.isdir(key) and not os.path.islink(key):
                            os.rmdir(key)
                        else:
                            os.unlink(key)
                    os.symlink(rec[1], key)
                elif kind == "file":
                    _, data, mode, uid, gid = rec
                    atomic_data(path, data, mode, uid, gid)
                elif kind == "dir":
                    _, mode, uid, gid = rec
                    if not os.path.isdir(key):
                        os.makedirs(key, exist_ok=True)
                    os.chmod(key, mode)
                    os.chown(key, uid, gid)
            except Exception as e:
                log("rollback failed %s: %s" % (key, e))


def install_sudoers(pw, rb):
    SUDOERS_FILE.parent.mkdir(parents=True, exist_ok=True)
    rb.remember(SUDOERS_FILE)
    content = ("%s ALL=(root) NOPASSWD: /usr/local/bin/zero-priv\n" % pw.pw_name).encode()
    fd, tmp = tempfile.mkstemp(prefix=".zero-sudoers-", dir="/etc/sudoers.d")
    try:
        write_all(fd, content)
        os.fchown(fd, 0, 0)
        os.fchmod(fd, 0o440)
        os.fsync(fd)
        os.close(fd)
        fd = -1
        visudo_check(tmp)
        os.replace(tmp, str(SUDOERS_FILE))
    except Exception:
        if fd >= 0:
            try:
                os.close(fd)
            except Exception:
                pass
        try:
            os.unlink(tmp)
        except Exception:
            pass
        raise


def install_profile_guard(pw, rb):
    snippet = (PAYLOAD_DIR / "bash_profile.snippet").read_text(encoding="utf-8").strip("\n")
    if "/usr/local/bin/zero-launcher-run" not in snippet or "/dev/tty1" not in snippet:
        raise RuntimeError("部署负载中的自启片段无效")
    guard = GUARD_MARKER + "\n" + snippet + "\n"
    home = Path(pw.pw_dir)
    if not home.is_dir():
        raise RuntimeError("用户主目录不存在")
    for name in (".zprofile", ".bash_profile"):
        path = home / name
        try:
            st = os.lstat(str(path))
        except FileNotFoundError:
            st = None
        if st is not None:
            if stat.S_ISLNK(st.st_mode) or not stat.S_ISREG(st.st_mode):
                raise RuntimeError(str(path) + " 不是普通文件")
            existing = path.read_text(encoding="utf-8", errors="replace")
            if "/usr/local/bin/zero-launcher-run" in existing and "/dev/tty1" in existing:
                continue
        else:
            existing = ""
        rb.remember(path)
        if existing and not existing.endswith("\n"):
            existing += "\n"
        if existing and not existing.endswith("\n\n"):
            existing += "\n"
        mode = stat.S_IMODE(st.st_mode) if st is not None else 0o644
        uid = st.st_uid if st is not None else pw.pw_uid
        gid = st.st_gid if st is not None else pw.pw_gid
        atomic_data(path, (existing + guard).encode("utf-8"), mode, uid, gid)


def write_autologin(pw, rb):
    AUTOLOGIN_DIR.mkdir(parents=True, exist_ok=True)
    desired = ("[Service]\n"
               "ExecStart=\n"
               "ExecStart=-/sbin/agetty --autologin %s --noclear %%I $TERM\n" % pw.pw_name)
    try:
        old = AUTOLOGIN_FILE.read_text(encoding="utf-8", errors="replace")
    except FileNotFoundError:
        old = None
    if old != desired:
        rb.remember(AUTOLOGIN_FILE)
        atomic_data(AUTOLOGIN_FILE, desired.encode("utf-8"), 0o644, 0, 0)


def remove_wants_links(base, unit, rb):
    base = Path(base)
    if not base.is_dir():
        return
    for link in sorted(base.glob("*.wants/" + unit)):
        try:
            if link.is_dir() and not link.is_symlink():
                continue
            rb.remember(link)
            link.unlink()
        except FileNotFoundError:
            pass


def mask_official_applaunch(pw, rb):
    # User mask for the official APPLaunch socket/service (per-user unit).
    user_base = Path(pw.pw_dir) / ".config/systemd/user"
    ensure_user_dir(user_base, pw)
    mask = user_base / "APPLaunch.service"
    if os.path.lexists(str(mask)):
        if not (mask.is_symlink() and os.readlink(str(mask)) == "/dev/null"):
            rb.remember(mask)
            if mask.is_dir() and not mask.is_symlink():
                raise RuntimeError("用户 APPLaunch.service 掩码位置是目录")
            mask.unlink()
            os.symlink("/dev/null", str(mask))
        try:
            os.lchown(str(mask), pw.pw_uid, pw.pw_gid)
        except OSError:
            pass
    else:
        rb.remember(mask)
        os.symlink("/dev/null", str(mask))
        try:
            os.lchown(str(mask), pw.pw_uid, pw.pw_gid)
        except OSError:
            pass

    # System-wide mask + remove all enabled wants links.
    sys_base = Path("/etc/systemd/user")
    sys_base.mkdir(parents=True, exist_ok=True)
    smask = sys_base / "APPLaunch.service"
    if os.path.lexists(str(smask)):
        if not (smask.is_symlink() and os.readlink(str(smask)) == "/dev/null"):
            rb.remember(smask)
            if smask.is_dir() and not smask.is_symlink():
                raise RuntimeError("/etc/systemd/user/APPLaunch.service 是目录")
            smask.unlink()
            os.symlink("/dev/null", str(smask))
    else:
        rb.remember(smask)
        os.symlink("/dev/null", str(smask))

    remove_wants_links(user_base, "APPLaunch.service", rb)
    remove_wants_links(sys_base, "APPLaunch.service", rb)
    # Some images also place the user unit under /usr/lib/systemd/user wants.
    remove_wants_links(Path("/usr/lib/systemd/user"), "APPLaunch.service", rb)
    remove_wants_links(Path("/lib/systemd/user"), "APPLaunch.service", rb)


def disable_fb_load(rb):
    # fb_load keeps the boot logo on /dev/fb0 for APPLaunch. Mask it so it
    # cannot come back after a reboot or package update, as well as stopping
    # the current instance.
    remove_wants_links(Path("/etc/systemd/system"), "fb_load.service", rb)
    mask_path = Path("/etc/systemd/system/fb_load.service")
    try:
        linked_to_null = mask_path.is_symlink() and os.readlink(str(mask_path)) == "/dev/null"
    except OSError:
        linked_to_null = False
    if not linked_to_null:
        rb.remember(mask_path)
        if os.path.lexists(str(mask_path)):
            if mask_path.is_dir() and not mask_path.is_symlink():
                raise RuntimeError("/etc/systemd/system/fb_load.service 是目录")
            mask_path.unlink()
        os.symlink("/dev/null", str(mask_path))
    systemctl("stop", "fb_load.service", timeout=8)


def install_desktop_and_icon(rb):
    icon_src = PAYLOAD_DIR / "zero-launcher.png"
    desktop_src = PAYLOAD_DIR / "zero-launcher.desktop"
    for src, dst in ((icon_src, OFFICIAL_ICON), (desktop_src, OFFICIAL_DESKTOP)):
        if not src.is_file():
            raise RuntimeError("缺少文件：" + str(src))
        rb.remember(dst)
        atomic_install(src, dst, 0o644, 0, 0)


def apply_deploy(pw):
    required = {
        PAYLOAD_DIR / "zero-launcher": LAUNCHER_BIN,
        PAYLOAD_DIR / "zero-priv": PRIV_BIN,
        PAYLOAD_DIR / "zero-launcher-switch": SWITCH_SCRIPT,
        PAYLOAD_DIR / "zero-launcher-run": RUN_SCRIPT,
    }
    for src in required:
        if not src.is_file():
            fail("部署负载缺少文件：%s" % src.name)
    if not (PAYLOAD_DIR / "bash_profile.snippet").is_file():
        fail("部署负载缺少 bash_profile.snippet")
    fb_was_enabled = unit_enabled("fb_load.service")
    getty_was_enabled = unit_enabled("getty@tty1.service")
    lightdm_was_enabled = unit_enabled("lightdm.service")
    rb = Rollback()
    try:
        for src, dst in required.items():
            rb.remember(dst)
            atomic_install(src, dst, 0o755, 0, 0)
        install_desktop_and_icon(rb)
        install_sudoers(pw, rb)
        install_profile_guard(pw, rb)
        write_autologin(pw, rb)
        mask_official_applaunch(pw, rb)
        disable_fb_load(rb)
        if lightdm_was_enabled:
            # Disable only; do not stop a live display manager while the
            # user is still interacting with the switcher.
            systemctl("disable", "lightdm.service", timeout=8)
        if not getty_was_enabled:
            systemctl("enable", "getty@tty1.service", timeout=8)
        rc, out = systemctl("daemon-reload", timeout=10)
        if rc != 0:
            raise RuntimeError("systemctl daemon-reload 失败")
    except Exception as e:
        rb.restore()
        if not getty_was_enabled:
            systemctl("disable", "getty@tty1.service", timeout=8)
        if lightdm_was_enabled:
            systemctl("enable", "lightdm.service", timeout=8)
        if fb_was_enabled:
            systemctl("enable", "fb_load.service", timeout=8)
        systemctl("daemon-reload", timeout=10)
        log("deploy failed target=%s: %s" % (pw.pw_name, e))
        fail("部署失败，已恢复原配置：%s" % clean_msg(e))
    log("deploy ok target=%s uid=%d" % (pw.pw_name, pw.pw_uid))
    ok()


def schedule_switch_worker(pw):
    ts = int(time.time())
    unit = "zero-launcher-switch-%d-%d" % (ts, os.getpid())
    cmd = [SYSTEMD_RUN, "--quiet", "--collect", "--unit=" + unit, "--on-active=2",
           PYTHON, str(SCRIPT), "--apply-switch-worker", "--target-user", pw.pw_name]
    try:
        p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           timeout=8, env=root_env(), start_new_session=True)
        if p.returncode == 0:
            log("switch scheduled via systemd-run unit=%s target=%s" % (unit, pw.pw_name))
            return True
        log("systemd-run failed rc=%d out=%s" %
            (p.returncode, clean_msg(p.stdout.decode("utf-8", "replace"), 200)))
    except Exception as e:
        log("systemd-run exception: %s" % e)
    try:
        subprocess.Popen([PYTHON, str(SCRIPT), "--apply-switch-worker", "--target-user", pw.pw_name,
                          "--delay", "2"], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                         stderr=subprocess.DEVNULL, start_new_session=True, close_fds=True,
                         env=root_env())
        log("switch scheduled via fallback target=%s" % pw.pw_name)
        return True
    except Exception as e:
        log("fallback scheduling failed: %s" % e)
        return False


def apply_switch(pw):
    for p in (LAUNCHER_BIN, PRIV_BIN, SWITCH_SCRIPT, RUN_SCRIPT):
        if not (p.is_file() and os.access(str(p), os.X_OK)):
            fail("启动器尚未部署，请先执行 Deploy")
    if not OFFICIAL_DESKTOP.is_file():
        fail("启动器桌面入口尚未部署，请先执行 Deploy")
    if not schedule_switch_worker(pw):
        fail("无法安排切换任务")
    print("ZERO_SWITCH_SCHEDULED")
    ok()


def proc_uid(pid):
    try:
        with open("/proc/%d/status" % pid, "r", encoding="utf-8", errors="ignore") as f:
            for line in f:
                if line.startswith("Uid:"):
                    return int(line.split()[1])
    except Exception:
        pass
    return -1


def pids_for_exe(path, uid):
    out = []
    path = os.path.realpath(path)
    for name in os.listdir("/proc"):
        if not name.isdigit():
            continue
        pid = int(name)
        if pid == os.getpid():
            continue
        try:
            exe = os.readlink("/proc/%d/exe" % pid)
            if exe.endswith(" (deleted)"):
                exe = exe[:-10]
        except Exception:
            continue
        if os.path.realpath(exe) != path:
            continue
        if proc_uid(pid) != uid:
            continue
        out.append(pid)
    return out


def pids_for_cmd(needle, uid):
    out = []
    nb = needle.encode()
    for name in os.listdir("/proc"):
        if not name.isdigit():
            continue
        pid = int(name)
        if pid == os.getpid():
            continue
        try:
            cmd = open("/proc/%d/cmdline" % pid, "rb").read()
        except Exception:
            continue
        if nb not in cmd:
            continue
        if proc_uid(pid) != uid:
            continue
        out.append(pid)
    return out


def kill_pids(pids, sig):
    for pid in pids:
        try:
            os.kill(pid, sig)
        except ProcessLookupError:
            pass
        except OSError:
            pass


def user_systemctl(pw, *args, timeout=7):
    runuser = shutil.which("runuser") or "/usr/sbin/runuser"
    if not os.path.exists(runuser):
        runuser = "/usr/bin/runuser"
    if not os.path.exists(runuser):
        return 127, b""
    env_args = ["/usr/bin/env",
                "XDG_RUNTIME_DIR=/run/user/%d" % pw.pw_uid,
                "DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/%d/bus" % pw.pw_uid]
    cmd = [runuser, "-u", pw.pw_name, "--"] + env_args + [SYSTEMCTL, "--user"] + list(args)
    return run_cmd(cmd, timeout=timeout)


def apply_switch_worker(pw, delay):
    if delay > 0:
        time.sleep(delay)
    log("switch worker start target=%s uid=%d" % (pw.pw_name, pw.pw_uid), SWITCH_LOG)
    uid = pw.pw_uid
    rb = Rollback()
    try:
        write_autologin(pw, rb)
        mask_official_applaunch(pw, rb)
        install_profile_guard(pw, rb)
        disable_fb_load(rb)
        rc, _ = systemctl("daemon-reload", timeout=10)
        if rc != 0:
            raise RuntimeError("daemon-reload failed")

        # Stop stock boot/display services that could hold the panel.
        if unit_active("lightdm.service"):
            systemctl("stop", "lightdm.service", timeout=8)
        if unit_enabled("lightdm.service"):
            systemctl("disable", "lightdm.service", timeout=8)

        # Ask the user's manager to reload masks and stop the official APPLaunch.
        user_systemctl(pw, "daemon-reload", timeout=6)
        user_systemctl(pw, "stop", "APPLaunch.service", timeout=8)

        # Kill official APPLaunch and this switcher UI (no window survives).
        targets = [OFFICIAL_APP, SWITCHER_BIN]
        pids = []
        for exe in targets:
            pids += pids_for_exe(exe, uid)
        kill_pids(pids, signal.SIGTERM)
        time.sleep(0.25)
        pids = []
        for exe in targets:
            pids += pids_for_exe(exe, uid)
        kill_pids(pids, signal.SIGKILL)

        # Stop only the tty1 autologin instance, leaving SSH/session intact.
        systemctl("enable", "getty@tty1.service", timeout=8)
        systemctl("stop", "getty@tty1.service", timeout=8)
        systemctl("reset-failed", "getty@tty1.service", timeout=5)
        time.sleep(0.2)

        # Remove leftover replacement launcher/supervisor processes.
        leftovers = []
        for exe in (str(LAUNCHER_BIN), OFFICIAL_APP, SWITCHER_BIN):
            leftovers += pids_for_exe(exe, uid)
        for needle in ("/usr/local/bin/zero-launcher-run", "/usr/local/bin/zero-launcher-switch"):
            leftovers += pids_for_cmd(needle, uid)
        kill_pids(sorted(set(leftovers)), signal.SIGTERM)
        time.sleep(0.25)
        leftovers = []
        for exe in (str(LAUNCHER_BIN), OFFICIAL_APP, SWITCHER_BIN):
            leftovers += pids_for_exe(exe, uid)
        for needle in ("/usr/local/bin/zero-launcher-run", "/usr/local/bin/zero-launcher-switch"):
            leftovers += pids_for_cmd(needle, uid)
        kill_pids(sorted(set(leftovers)), signal.SIGKILL)
        time.sleep(0.15)

        rc, out = systemctl("start", "getty@tty1.service", timeout=10)
        if rc != 0:
            log("getty start rc=%d out=%s" % (rc, out.decode("utf-8", "replace")), SWITCH_LOG)

        deadline = time.time() + 14.0
        found = []
        while time.time() < deadline:
            found = pids_for_exe(str(LAUNCHER_BIN), uid)
            if found:
                break
            time.sleep(0.25)
        if not found:
            log("new launcher not seen after getty start; spawning supervisor fallback", SWITCH_LOG)
            runuser = shutil.which("runuser") or "/usr/sbin/runuser"
            env_args = ["/usr/bin/env", "HOME=" + pw.pw_dir,
                        "USER=" + pw.pw_name,
                        "XDG_RUNTIME_DIR=/run/user/%d" % pw.pw_uid,
                        "DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/%d/bus" % pw.pw_uid]
            subprocess.Popen([runuser, "-u", pw.pw_name, "--"] + env_args +
                             ["/bin/sh", str(RUN_SCRIPT)], stdin=subprocess.DEVNULL,
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                             start_new_session=True, close_fds=True, env=root_env())
            time.sleep(1.0)
            found = pids_for_exe(str(LAUNCHER_BIN), uid)
        if not found:
            raise RuntimeError("启动器进程未出现")
        log("switch ok target=%s launcher_pids=%s" %
            (pw.pw_name, ",".join(str(p) for p in found[:4])), SWITCH_LOG)
        ok()
    except Exception as e:
        rb.restore()
        systemctl("daemon-reload", timeout=10)
        # Never leave tty1 dead after a failed switch attempt.
        try:
            systemctl("reset-failed", "getty@tty1.service", timeout=5)
            systemctl("start", "getty@tty1.service", timeout=8)
        except Exception:
            pass
        log("switch failed target=%s: %s" % (pw.pw_name, e), SWITCH_LOG)
        fail("切换失败：%s" % clean_msg(e))


def require_root():
    if os.geteuid() != 0:
        fail("需要 root 权限才能执行部署或切换")
    return True


def run_via_sudo(password, argv):
    sudo = shutil.which("sudo") or "/usr/bin/sudo"
    cmd = [sudo, "-k", "-S", "-p", "", "-u", "root", "--"] + list(argv)
    try:
        p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, env=root_env(), start_new_session=True)
    except OSError as e:
        fail("无法执行 sudo：%s" % clean_msg(e))
    try:
        out, _ = p.communicate((password + "\n").encode("utf-8", "surrogateescape"), timeout=60)
        return p.returncode, out or b""
    except subprocess.TimeoutExpired:
        try:
            os.killpg(p.pid, signal.SIGKILL)
        except OSError:
            pass
        p.wait()
        fail("sudo 执行超时")


def run_via_su(password, argv):
    su = shutil.which("su") or "/bin/su"
    inner = shlex.join(argv)
    pid, master = pty.fork()
    if pid == 0:
        try:
            os.execvpe(su, [su, "-", "root", "-c", inner], root_env())
        except Exception:
            os._exit(127)
    try:
        attrs = termios.tcgetattr(master)
        attrs[3] &= ~termios.ECHO
        termios.tcsetattr(master, termios.TCSANOW, attrs)
    except Exception:
        pass
    os.set_blocking(master, False)
    buf = bytearray()
    prompts = 0
    sent = False
    deadline = time.monotonic() + 60.0
    status = None
    pw_bytes = (password + "\n").encode("utf-8", "surrogateescape")
    while time.monotonic() < deadline:
        try:
            r, _, _ = select.select([master], [], [], 0.08)
        except InterruptedError:
            r = []
        if r:
            try:
                data = os.read(master, 4096)
            except OSError:
                data = b""
            if data:
                buf.extend(data)
                text = bytes(buf)
                cnt = text.count(b"Password:") + text.count("密码：".encode("utf-8"))
                if cnt > prompts:
                    prompts = cnt
                    if not sent:
                        try:
                            os.write(master, pw_bytes)
                        except OSError:
                            pass
                        sent = True
                    elif prompts >= 2:
                        try:
                            os.kill(pid, signal.SIGKILL)
                        except OSError:
                            pass
                        try:
                            os.close(master)
                        except OSError:
                            pass
                        fail("认证失败：用户名或密码错误")
        try:
            wpid, st = os.waitpid(pid, os.WNOHANG)
        except ChildProcessError:
            wpid, st = pid, 0
        if wpid == pid:
            status = st
            # Drain remaining data for a short moment.
            for _ in range(8):
                try:
                    data = os.read(master, 4096)
                    if data:
                        buf.extend(data)
                    else:
                        break
                except OSError:
                    break
            break
    if status is None:
        try:
            os.kill(pid, signal.SIGKILL)
        except OSError:
            pass
        try:
            os.close(master)
        except OSError:
            pass
        fail("su 执行超时")
    try:
        os.close(master)
    except OSError:
        pass
    if os.WIFEXITED(status):
        rc = os.WEXITSTATUS(status)
    elif os.WIFSIGNALED(status):
        rc = 128 + os.WTERMSIG(status)
    else:
        rc = 1
    return rc, bytes(buf)


def extract_error(out):
    text = out.decode("utf-8", "replace")
    for line in text.splitlines():
        if "ZERO_DEPLOY_ERR:" in line:
            return clean_msg(line.split("ZERO_DEPLOY_ERR:", 1)[1])
    low = text.lower()
    if ("authentication failure" in low or "incorrect password" in low or
            "sorry, try again" in low or "a password is required" in low or
            "密码" in text and "错误" in text):
        return "认证失败：用户名或密码错误"
    lines = []
    for line in text.splitlines():
        t = line.strip()
        if not t or t.endswith("Password:") or t.endswith("密码："):
            continue
        lines.append(t)
    if lines:
        return clean_msg(lines[-1])
    return "操作失败，请检查用户名和密码"


def dispatch_privileged(admin, password, root_action, target_name):
    root_argv = [PYTHON, str(SCRIPT), root_action, "--target-user", target_name]
    if admin == "root":
        rc, out = run_via_su(password, root_argv)
    else:
        rc, out = run_via_sudo(password, root_argv)
    if rc != 0:
        fail(extract_error(out))
    print("ZERO_DEPLOY_OK")
    return 0


def main(argv):
    if not argv:
        fail("用法：zero-deploy.py --user NAME --action deploy|switch")
    admin = None
    action = None
    target = None
    apply_mode = None
    delay = 0
    i = 0
    while i < len(argv):
        a = argv[i]
        if a in ("--user", "--action", "--target-user", "--delay"):
            if i + 1 >= len(argv):
                fail("参数缺少取值")
            v = argv[i + 1]
            i += 2
            if a == "--user":
                admin = v
            elif a == "--action":
                action = v
            elif a == "--target-user":
                target = v
            else:
                try:
                    delay = int(v)
                except ValueError:
                    fail("无效延迟参数")
        elif a in ("--apply-deploy", "--apply-switch", "--apply-switch-worker"):
            apply_mode = a[2:]
            i += 1
        else:
            fail("未知参数：%s" % a)

    if apply_mode:
        require_root()
        pw = target_pw(target)
        if apply_mode == "apply-deploy":
            return apply_deploy(pw)
        if apply_mode == "apply-switch":
            return apply_switch(pw)
        if apply_mode == "apply-switch-worker":
            if delay < 0 or delay > 30:
                fail("延迟参数超出范围")
            return apply_switch_worker(pw, delay)
        fail("未知内部动作")

    if not admin or not USER_RE.fullmatch(admin):
        fail("管理员用户名无效")
    if action not in ("deploy", "switch"):
        fail("动作必须是 deploy 或 switch")
    cur = running_pw()
    if admin != "root" and admin != cur.pw_name:
        fail("管理员用户名必须是 root 或当前用户 %s" % cur.pw_name)
    password = read_password()
    root_action = "--apply-deploy" if action == "deploy" else "--apply-switch"
    try:
        return dispatch_privileged(admin, password, root_action, cur.pw_name)
    finally:
        # Drop references to the credential as far as Python allows.
        password = ""  # noqa: F841


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except SystemExit:
        raise
    except KeyboardInterrupt:
        fail("操作已取消")
    except Exception as e:
        fail("内部错误：%s" % clean_msg(e))
