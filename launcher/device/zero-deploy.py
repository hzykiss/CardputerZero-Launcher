#!/usr/bin/python3
"""Store-friendly full deployment for Cardputer Zero Launcher.

The AppStore package is only allowed to install files below
/usr/share/APPLaunch.  At runtime the user can authorize a full deployment
with the root account or the current sudo-capable account; this helper then
installs the same files as a direct project deployment:

  /usr/local/bin/zero-launcher{,-switch,-run}
  /usr/local/bin/zero-priv
  /etc/sudoers.d/zero-launcher
  ~/.zprofile and ~/.bash_profile tty1 guard
  /usr/share/APPLaunch/applications/zero-launcher.desktop (+ icon)
  /usr/share/APPLaunch/share/images/zero-launcher.png

and finally restarts getty@tty1 so the new launcher starts on the device.
Passwords are read from stdin only and are never written to disk or logs.
"""
import errno
import os
import pty
import pwd
import re
import select
import shlex
import shutil
import subprocess
import sys
import tempfile
import termios
import time
from pathlib import Path

PAYLOAD_DIR = Path(__file__).resolve().parent
APP_ROOT = PAYLOAD_DIR.parent.parent
USER_RE = re.compile(r"^[a-z_][a-z0-9_-]{0,31}$")
PASSWORD_MAX = 127
GUARD_MARKER = "# Cardputer Zero: start the replacement launcher on the local tty1 autologin.\n"
GUARD_BODY = (
    "if [ -t 0 ] && [ \"$(tty)\" = \"/dev/tty1\" ]; then\n"
    "    exec /usr/local/bin/zero-launcher-run\n"
    "fi\n"
)
LOG_PATH = Path("/var/log/zero-launcher-deploy.log")


def fail(msg, code=1):
    print("ZERO_DEPLOY_ERR: " + str(msg), flush=True)
    return code


def log(msg):
    line = time.strftime("%Y-%m-%d %H:%M:%S ") + msg + "\n"
    try:
        with open(LOG_PATH, "a", encoding="utf-8") as f:
            f.write(line)
    except Exception:
        pass


def current_pw():
    return pwd.getpwuid(os.getuid())


def valid_target(username):
    if not username or not USER_RE.fullmatch(username):
        return "Invalid administrator username"
    try:
        pw = pwd.getpwnam(username)
    except KeyError:
        return "User does not exist"
    if pw.pw_uid == 0 or pw.pw_uid < 1000 or pw.pw_uid >= 60000:
        return "Refusing to deploy for a system account"
    if not pw.pw_dir or not os.path.isdir(pw.pw_dir):
        return "User home directory is missing"
    return None


def read_password():
    raw = sys.stdin.buffer.readline(PASSWORD_MAX + 2)
    if not raw:
        return None, "Password is empty"
    if raw.endswith(b"\n"):
        raw = raw[:-1]
    if raw.endswith(b"\r"):
        raw = raw[:-1]
    if not raw:
        return None, "Password is empty"
    if len(raw) > PASSWORD_MAX or b"\n" in raw or b"\r" in raw or b"\x00" in raw:
        return None, "Invalid password"
    try:
        s = raw.decode("utf-8")
    except UnicodeDecodeError:
        return None, "Invalid password"
    return s, None


def payload_sources():
    return {
        "binary": APP_ROOT / "bin" / "zero-launcher",
        "zero-priv": PAYLOAD_DIR / "zero-priv",
        "zero-launcher-switch": PAYLOAD_DIR / "zero-launcher-switch",
        "zero-launcher-run": PAYLOAD_DIR / "zero-launcher-run",
        "zero-launcher.desktop": PAYLOAD_DIR / "zero-launcher.desktop",
        "zero-launcher.png": PAYLOAD_DIR / "zero-launcher.png",
        "bash_profile.snippet": PAYLOAD_DIR / "bash_profile.snippet",
    }


def check_payload():
    for name, path in payload_sources().items():
        if not path.is_file():
            return "Missing deployment payload: %s" % name
    return None


def atomic_install(src, dst, mode):
    data = src.read_bytes()
    dst.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp = tempfile.mkstemp(prefix=".zero-deploy-", dir=str(dst.parent))
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        os.chmod(tmp, mode)
        try:
            os.chown(tmp, 0, 0)
        except PermissionError:
            pass
        os.replace(tmp, dst)
    finally:
        try:
            os.unlink(tmp)
        except FileNotFoundError:
            pass


def install_sudoers(user):
    dirpath = Path("/etc/sudoers.d")
    dirpath.mkdir(parents=True, exist_ok=True)
    content = ("%s ALL=(root) NOPASSWD: /usr/local/bin/zero-priv\n" % user).encode()
    fd, tmp = tempfile.mkstemp(prefix=".zero-launcher-", dir=str(dirpath))
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(content)
            f.flush()
        os.chmod(tmp, 0o440)
        os.chown(tmp, 0, 0)
        visudo = shutil.which("visudo") or "/usr/sbin/visudo"
        if not os.path.exists(visudo):
            raise RuntimeError("visudo not found; refusing to install sudoers rule")
        r = subprocess.run([visudo, "-cf", tmp], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           text=True, timeout=10)
        if r.returncode != 0:
            raise RuntimeError("visudo rejected the rule: %s" % (r.stdout.strip() or "syntax error"))
        os.replace(tmp, dirpath / "zero-launcher")
    finally:
        try:
            os.unlink(tmp)
        except FileNotFoundError:
            pass


def install_profile_guard(pw, snippet_text):
    block = GUARD_MARKER + snippet_text.strip() + "\n"
    home = Path(pw.pw_dir)
    for fname in (".zprofile", ".bash_profile"):
        path = home / fname
        if path.exists() and (path.is_symlink() or not path.is_file()):
            raise RuntimeError("%s is not a regular file" % path)
        old = ""
        mode = 0o644
        if path.exists():
            st = path.stat()
            mode = st.st_mode & 0o777
            old = path.read_text(encoding="utf-8", errors="replace")
            if "/usr/local/bin/zero-launcher-run" in old:
                continue
        new = old
        if new and not new.endswith("\n"):
            new += "\n"
        if new:
            new += "\n"
        new += block
        fd, tmp = tempfile.mkstemp(prefix=".zero-guard-", dir=str(home))
        try:
            with os.fdopen(fd, "w", encoding="utf-8") as f:
                f.write(new)
                f.flush()
                os.fsync(f.fileno())
            os.chmod(tmp, mode)
            os.chown(tmp, pw.pw_uid, pw.pw_gid)
            os.replace(tmp, path)
        finally:
            try:
                os.unlink(tmp)
            except FileNotFoundError:
                pass


def schedule_switch():
    unit = "zero-launcher-switch-%d" % int(time.time())
    systemd_run = shutil.which("systemd-run") or "/usr/bin/systemd-run"
    if os.path.exists(systemd_run):
        r = subprocess.run([
            systemd_run, "--quiet", "--collect", "--unit=" + unit,
            "--on-active=1", "/usr/bin/systemctl", "--no-block", "restart", "getty@tty1"
        ], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=8)
        if r.returncode == 0:
            return
    # Best-effort fallback if transient timers are unavailable.
    subprocess.Popen(["/usr/bin/systemctl", "--no-block", "restart", "getty@tty1"],
                     stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                     stderr=subprocess.DEVNULL, start_new_session=True)


def apply_deploy(target_user, do_switch):
    if os.geteuid() != 0:
        return fail("Deployment helper must run as root", 1)
    bad = valid_target(target_user)
    if bad:
        return fail(bad)
    bad = check_payload()
    if bad:
        return fail(bad)
    pw = pwd.getpwnam(target_user)
    src = payload_sources()
    try:
        installs = [
            ("binary", Path("/usr/local/bin/zero-launcher"), 0o755),
            ("zero-priv", Path("/usr/local/bin/zero-priv"), 0o755),
            ("zero-launcher-switch", Path("/usr/local/bin/zero-launcher-switch"), 0o755),
            ("zero-launcher-run", Path("/usr/local/bin/zero-launcher-run"), 0o755),
            ("zero-launcher.desktop", Path("/usr/share/APPLaunch/applications/zero-launcher.desktop"), 0o644),
            ("zero-launcher.png", Path("/usr/share/APPLaunch/share/images/zero-launcher.png"), 0o644),
        ]
        for key, dst, mode in installs:
            atomic_install(src[key], dst, mode)
        install_sudoers(target_user)
        snippet_text = src["bash_profile.snippet"].read_text(encoding="utf-8")
        install_profile_guard(pw, snippet_text)
        # The replacement launcher opens the framebuffer itself.
        try:
            subprocess.run(["/usr/bin/systemctl", "stop", "fb_load.service"],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=8)
        except Exception:
            pass
        if do_switch:
            schedule_switch()
        log("deploy ok target=%s switch=%d" % (target_user, 1 if do_switch else 0))
        print("ZERO_DEPLOY_OK", flush=True)
        return 0
    except Exception as e:
        log("deploy failed target=%s error=%s" % (target_user, str(e).replace("\n", " ")[:300]))
        return fail(str(e))


def extract_error(output, default):
    text = output.replace("\r", "\n")
    for line in text.splitlines():
        if "ZERO_DEPLOY_ERR:" in line:
            return line.split("ZERO_DEPLOY_ERR:", 1)[1].strip() or default
    lower = text.lower()
    if ("authentication failure" in lower or "sorry, try again" in lower or
            "incorrect password" in lower or "not in the sudoers" in lower or
            "3 incorrect password attempts" in lower):
        return "Authentication failed"
    lines = [ln.strip() for ln in text.splitlines() if ln.strip()]
    return lines[-1] if lines else default


def run_via_sudo(password, argv):
    env = os.environ.copy()
    env["LC_ALL"] = "C"
    cmd = ["sudo", "-S", "-p", "", "-u", "root", "--"] + argv
    try:
        p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, env=env)
    except Exception as e:
        return 127, str(e)
    try:
        data, _ = p.communicate(input=(password + "\n").encode(), timeout=30)
    except subprocess.TimeoutExpired:
        p.kill()
        p.communicate()
        return 124, "Authentication timed out"
    return p.returncode, data.decode("utf-8", "replace")


def run_via_su_root(password, argv):
    cmd = shlex.join(argv)
    env = os.environ.copy()
    env["LC_ALL"] = "C"
    pid, master = pty.fork()
    if pid == 0:
        try:
            os.execvpe("/bin/su", ["/bin/su", "-", "root", "-c", cmd], env)
        except Exception:
            os._exit(127)
    try:
        attrs = termios.tcgetattr(master)
        attrs[3] &= ~termios.ECHO
        termios.tcsetattr(master, termios.TCSANOW, attrs)
    except Exception:
        pass
    output = bytearray()
    sent = False
    password_b = (password + "\n").encode()
    deadline = time.monotonic() + 30.0
    rc = 1
    try:
        while True:
            if time.monotonic() > deadline:
                try:
                    os.kill(pid, 9)
                except OSError:
                    pass
                try:
                    os.waitpid(pid, 0)
                except ChildProcessError:
                    pass
                return 124, "Authentication timed out"
            try:
                r, _, _ = select.select([master], [], [], 0.1)
            except InterruptedError:
                r = []
            if r:
                try:
                    chunk = os.read(master, 4096)
                except OSError as e:
                    if e.errno == errno.EIO:
                        chunk = b""
                    else:
                        chunk = b""
                if chunk:
                    output.extend(chunk)
                    text = output.decode("utf-8", "replace")
                    prompts = text.count("Password:") + text.count("密码：")
                    if prompts >= 1 and not sent:
                        try:
                            os.write(master, password_b)
                        except OSError:
                            pass
                        sent = True
                    elif prompts >= 2 and sent:
                        try:
                            os.kill(pid, 9)
                        except OSError:
                            pass
                        try:
                            os.waitpid(pid, 0)
                        except ChildProcessError:
                            pass
                        return 1, "Authentication failed"
            wpid, status = os.waitpid(pid, os.WNOHANG)
            if wpid == pid:
                rc = os.waitstatus_to_exitcode(status)
                # drain remainder
                while True:
                    try:
                        r, _, _ = select.select([master], [], [], 0.05)
                    except InterruptedError:
                        break
                    if not r:
                        break
                    try:
                        chunk = os.read(master, 4096)
                    except OSError:
                        break
                    if not chunk:
                        break
                    output.extend(chunk)
                break
    finally:
        try:
            os.close(master)
        except OSError:
            pass
    time.sleep(0.05)
    return rc, output.decode("utf-8", "replace")


def bootstrap(argv):
    # `--apply` is only ever spawned as root below.
    if argv and argv[0] == "--apply":
        target_user = ""
        do_switch = False
        i = 1
        while i < len(argv):
            if argv[i] == "--target-user" and i + 1 < len(argv):
                target_user = argv[i + 1]
                i += 2
            elif argv[i] == "--switch":
                do_switch = True
                i += 1
            elif argv[i] == "--no-switch":
                do_switch = False
                i += 1
            else:
                return fail("Unknown deployment option")
        if not target_user:
            return fail("Missing target user")
        return apply_deploy(target_user, do_switch)

    username = "root"
    i = 0
    while i < len(argv):
        if argv[i] == "--user" and i + 1 < len(argv):
            username = argv[i + 1]
            i += 2
        elif argv[i] == "--switch":
            i += 1
        else:
            return fail("Unknown deployment option")
    if not USER_RE.fullmatch(username):
        return fail("Invalid administrator username")
    target = current_pw()
    if target.pw_uid == 0:
        return fail("Run the launcher as a normal user")
    bad = valid_target(target.pw_name)
    if bad:
        return fail(bad)
    password, perr = read_password()
    if perr:
        return fail(perr)
    root_cmd = [sys.executable, str(Path(__file__).resolve()), "--apply",
                "--target-user", target.pw_name, "--switch"]
    if username == "root":
        rc, out = run_via_su_root(password, root_cmd)
    elif username == target.pw_name:
        rc, out = run_via_sudo(password, root_cmd)
    else:
        return fail("Use root or current user '%s'" % target.pw_name)
    password = ""
    if rc == 0:
        return 0
    msg = extract_error(out, "Deployment failed")
    return fail(msg, rc if 0 < rc < 126 else 1)


def main():
    if len(sys.argv) < 2:
        print("Usage: zero-deploy.py --user <root|current-user> [--switch]", file=sys.stderr)
        return 2
    if sys.argv[1] == "--apply":
        return bootstrap(sys.argv[1:])
    if sys.argv[1] in ("-h", "--help"):
        print("Usage: zero-deploy.py --user <root|current-user> [--switch]")
        return 0
    # Normal bootstrap expects stdin password; dispatch flags directly.
    try:
        return bootstrap(sys.argv[1:])
    except Exception as e:
        return fail(str(e))


if __name__ == "__main__":
    sys.exit(main())
