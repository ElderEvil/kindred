# Runs inside the throwaway container only: it edits /etc/pam.d/sudo there.
import glob, os, pty, re, select, subprocess, sys, time
bad = 0
ARCH = os.path.exists("/usr/bin/pacman")
PART = sys.argv[1]  # each part runs in its own container, at the same time
def sh(c, **k): return subprocess.run(c, shell=True, text=True, capture_output=True, **k)
def check(name, ok, note=""):
    global bad
    bad += not ok; print(("ok     " if ok else "WRONG  ") + name + (f"   [{note.strip()[-160:]}]" if not ok else ""), flush=True)
def talk(cmd, answers, user="ann", limit=25, keep=False):
    """Runs cmd on a terminal, typing each answer at a prompt ending in ': '."""
    if ARCH and not keep: sh("faillock --user ann --reset")
    pid, fd = pty.fork()
    if pid == 0: os.execvp("runuser", ["runuser", "-u", user, "--", "sh", "-c", cmd]) if user else os.execvp("sh", ["sh", "-c", cmd])
    out = ""; seen = 0; end = time.time() + limit; answers = list(answers)
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.3)
        if r:
            try: b = os.read(fd, 4096)
            except OSError: break
            if not b: break
            out += b.decode(errors="replace")
        elif out[seen:].rstrip(" ").endswith(":"):
            if not answers: os.write(fd, b"\x03"); seen = len(out); continue
            os.write(fd, (answers.pop(0) + "\n").encode()); seen = len(out)
    try: os.kill(pid, 9)
    except ProcessLookupError: pass
    os.waitpid(pid, 0); return re.sub(r"\x1b\].*?(\x1b\\|\x07)|\x1b\[[0-9;?]*[a-zA-Z]", "", out, flags=re.S)  # without terminal markers
SUDO = "sudo -k; sudo id -u"
won = lambda o: "\n0\r" in o or o.rstrip().endswith("\n0")

print("== install")
if ARCH: sh("userdel -r build")
r = sh("pacman -U --noconfirm /dist/kindred-*.pkg.tar.zst" if ARCH else "rpm -i --nosignature /dist/kindred-*.rpm"); check("installs without complaint", r.returncode == 0, r.stderr)
sh("systemd-tmpfiles --create"); check("system user exists, in group video", "video" in sh("id kindred").stdout, sh("id kindred").stdout)
check("store is private", sh("stat -c '%a %U' /var/lib/kindred").stdout == "700 kindred\n")
check("sudo's settings untouched", "kindred" not in open("/etc/pam.d/sudo").read())
if ARCH: check("socket stays off until enabled, as usual on Arch", sh("systemctl is-enabled kindred.socket").stdout.strip() == "disabled"); sh("systemctl enable kindred.socket")
else: check("socket enabled by preset", sh("systemctl is-enabled kindred.socket").stdout.strip() == "enabled")
sh("systemctl start kindred.socket"); check("socket is root's alone", sh("stat -c '%a %U' /run/kindred/verify.sock").stdout == "600 root\n")
sh("useradd ann; useradd bob; echo ann:correct-horse | chpasswd; echo 'ann ALL=(ALL) ALL' > /etc/sudoers.d/ann")
# Arch's shared file starts by asking whether the account is locked, so Kindred's line needs that question before it.
GUARD = "auth required pam_faillock.so preauth\\nauth required pam_env.so\\n" if ARCH else ""
sh(f"sed -i '0,/^auth/s//{GUARD}auth sufficient pam_kindred.so\\nauth/' /etc/pam.d/sudo")
if ARCH: sh("sed -i '0,/^account/s//account required pam_faillock.so\\naccount/' /etc/pam.d/sudo")

def daemon(word):
    sh("systemctl stop kindred.socket kindred.service; pkill -f fake_daemon"); time.sleep(0.2)
    subprocess.Popen(["python3", "/tests/package/fake_daemon.py", word]); time.sleep(0.4)
fresh = lambda: sh("rm -f /run/kindred-pin/*; faillock --user ann --reset")
MATCH, NO = "6d3a91c5", "92c56e3a"
if PART != "service":
    talk("env -u SUDO_UID kindred pin --user ann", ["482913", "482913"], None); sh("touch /var/lib/kindred/1000.knd")

if PART == "service":
    print("== the real service")
    sh("cc -std=c11 -o /ask /tests/ask.c")
    o = sh("/ask /run/kindred 1000 3000").stdout; check("starts on demand and refuses a caller without a desktop session", o.startswith("REFUSED"), o + sh("journalctl -u kindred.service --no-pager | tail -5; systemctl status kindred.service --no-pager | tail -15").stdout)
    check("runs as kindred", sh("ps -o user= -C kindred").stdout.strip() == "kindred", sh("ps aux").stdout)
    check("an ordinary user cannot reach it", "Permission denied" in sh("runuser -u ann -- python3 -c \"import socket;socket.socket(1,5).connect('/run/kindred/verify.sock')\"").stderr)
    print("       " + sh("systemd-analyze security kindred.service --no-pager | tail -1").stdout.strip())
    

if PART == "service":
    print("== commands")
    check("needs sudo", "run it with sudo" in sh("runuser -u ann -- kindred list").stderr)
    o = talk("sudo -k; sudo kindred setup", ["correct-horse", "correct-horse"]); check("setup confirms the password again; no camera is said plainly", o.count("orrect") == 0 and "Confirm it is you, ann" in o and "no infrared camera found" in o, o)
    o = talk("sudo -k; sudo true; sudo kindred remove me", ["correct-horse", "wrong"]); check("a remembered sudo password is not enough to change faces", "not confirmed" in o, o)
    o = talk("sudo -k; sudo true; sudo kindred pin", ["correct-horse", "wrong"]); check("nor to set a PIN", "Nothing was changed" in o and not os.path.exists("/etc/kindred/pins/1000"), o)
    why = lambda: sh("journalctl -u kindred.service --no-pager -o cat | grep refusing | tail -1").stdout
    # As on a real desktop: a terminal under the user's own service manager, and a sudo that opens a session.
    print("       sudo opens sessions: " + str("pam_systemd" in sh("cat /etc/pam.d/system-auth").stdout))
    sh("systemctl start user@1000.service")
    G = "/sys/fs/cgroup/user.slice/user-1000.slice/user@1000.service/app.slice/terminal.scope"
    def under_manager(c): return sh(f"mkdir -p {G}; echo $$ > {G}/cgroup.procs; runuser -u ann -- sh -c '{c}; true'")
    # What pam_systemd does to a sudo command on a desktop: move it into a session scope of root's.
    open("/away", "w").write("#!/bin/sh\nd=/sys/fs/cgroup/user.slice/user-0.slice/session-c9.scope; mkdir -p $d; echo $$ > $d/cgroup.procs; \"$@\"\n"); os.chmod("/away", 0o755)
    o = under_manager("echo correct-horse | sudo -S /away /ask /run/kindred 1000 3000"); w = why(); check("a sudo command counts as root's session, not the caller's", "not at the desk" not in w and "refusing" in w, o.stdout + o.stderr + w)
    o = under_manager("echo correct-horse | sudo -S /away kindred test"); w = why(); check("the face test goes back to the caller's terminal", "refused" in o.stdout and "not at the desk" in w, o.stdout + o.stderr + w)
    o = sh("runuser -u bob -- true; SUDO_UID=1000 kindred test"); check("a test from elsewhere is still refused", o.returncode == 3 and "not at the desk" not in why(), o.stdout + why())
    o = sh("kindred dev serve /tmp"); check("no development commands inside", o.returncode == 2 and b"captures/" not in open("/usr/bin/kindred", "rb").read(), o.stdout)
    o = sh("SUDO_UID=1000 kindred list"); check("empty list works as root, with nothing on standard output", o.returncode == 0 and o.stdout == "" and "no faces yet" in o.stderr, o.stdout + o.stderr); check("the login guide is installed", "pam_kindred.so unlock" in open("/usr/share/doc/kindred/docs/LOGIN.md").read())
    check("root alone must name a user", "--user" in sh("env -u SUDO_UID kindred list").stderr)
    check("unknown user", "no user called" in sh("kindred list --user nobody-here").stderr)
    

if PART == "service":
    print("== sudo before anything is enrolled")
    o = talk(SUDO, ["correct-horse"]); check("only the usual password prompt", won(o) and "PIN" not in o, o)
    

if PART == "service":
    print("== PIN")
    o = talk("sudo -k; sudo kindred pin", ["correct-horse", "correct-horse", "482913", "482913"]); check("sets it through sudo, after the password again", "PIN set for ann" in o, o); sh("rm -f /etc/kindred/pins/1000")
    for a, why in ((["12345", ], "too short"), (["12345a"], "letters"), (["123456", "123457"], "typed differently")):
        o = talk("env -u SUDO_UID kindred pin --user ann", a, None); check("refuses a PIN: " + why, not os.path.exists("/etc/kindred/pins/1000"), o)
    o = talk("env -u SUDO_UID kindred pin --user ann", ["482913", "482913"], None)
    check("sets a PIN, hashed, root's alone", "PIN set" in o and "482913" not in o and open("/etc/kindred/pins/1000").read().startswith("$y$") and sh("stat -c '%a %U' /etc/kindred/pins/1000").stdout == "600 root\n", o)
    o = talk(SUDO, ["correct-horse"]); check("a PIN without a face changes nothing", won(o) and "PIN" not in o, o)
    

if PART == "face":
    print("== sudo with a face and a PIN")
    daemon(MATCH)
    o = talk(SUDO, ["482913"]); check("right PIN and right face", won(o) and "Look at the camera" in o, o)
    o = talk(SUDO, ["correct-horse"]); check("password at the same prompt, asked once", won(o) and "Look" not in o and o.count(": ") == 1, o)
    o = talk(SUDO, ["999999"]); check("right face, wrong PIN", not won(o) and "Look" not in o, o)
    o = talk(SUDO, [""]); check("right face, empty PIN", not won(o) and "Look" not in o, o)
    o = talk(SUDO, ["999999", "correct-horse"]); check("wrong PIN, then the password", won(o) and "Wrong PIN" in o, o)
    fresh(); daemon(NO)
    o = talk(SUDO, ["482913"]); check("right PIN, wrong face", not won(o) and "not recognised" in o, o)
    o = talk(SUDO, ["482913", "correct-horse"]); check("right PIN, wrong face, then the password", won(o), o)
    for word, name in (("1be7485d", "refused"), ("e418b7a2", "busy"), ("57a20cf6", "unavailable"), ("6d3a91c4", "one bit off"), ("0", "hangs up")):
        fresh(); daemon(word); o = talk(SUDO, ["482913", "correct-horse"]); check(f"daemon {name}: password still works", won(o) and o.count("Look") == 1, o)
    sh("pkill -f fake_daemon"); fresh()
    o = talk(SUDO, ["482913", "correct-horse"]); check("no daemon at all: password still works", won(o), o)
    

if PART == "face":
    print("== guessing the PIN")
    fresh(); daemon(MATCH)
    for _ in range(3): talk(SUDO, ["111111", "not-it", "333333"])
    o = talk(SUDO, ["482913", "correct-horse"]); check("paused after five wrong PINs, even for the right one", "paused" in o and "Look" not in o and won(o), o)
    o = talk(SUDO, ["correct-horse"]); check("password works while paused", won(o), o)
    fresh()
    

if PART == "other":
    print("== other ways in")
    daemon(MATCH)
    sh("sed -i 's/pam_kindred.so/pam_kindred.so nonsense/' /etc/pam.d/sudo"); o = talk(SUDO, ["correct-horse"]); check("a misspelt option switches it off", won(o) and "PIN" not in o, o)
    sh("sed -i 's/pam_kindred.so nonsense/pam_kindred.so/' /etc/pam.d/sudo")
    P = "/etc/pam.d/sudo"; plain = open(P).read()
    two = lambda second: open(P, "w").write(plain.replace("auth sufficient pam_kindred.so", "auth [success=ignore default=1] pam_kindred.so face\nauth sufficient " + second))
    two("pam_permit.so"); o = talk(SUDO, []); check("face and a key (pretend)", won(o), o)
    two("pam_deny.so"); o = talk(SUDO, []); check("face without the key", not won(o), o)
    daemon(NO); two("pam_permit.so"); o = talk(SUDO, []); check("key without the face", not won(o), o)
    o = talk(SUDO, ["correct-horse"]); check("then the password", won(o), o)
    two("pam_u2f.so authfile=/etc/u2f_mappings cue userpresence=1"); daemon(MATCH)
    o = talk(SUDO, ["correct-horse"]); check("real pam_u2f, no key registered: password", won(o) and "Look" in o, o)
    open("/etc/u2f_mappings", "w").write("ann:" + "A" * 86 + "," + "B" * 87 + "=,es256,+presence\n")
    o = talk(SUDO, ["correct-horse"]); check("real pam_u2f, key not plugged in: password", won(o), o)
    o = talk(SUDO, []); check("real pam_u2f, key not plugged in, nothing typed: no", not won(o), o)
    open(P, "w").write(plain)
    
    if ARCH:
        print("== Arch's own account lock")
        fresh(); [talk("sudo -k; sudo id -u", ["bad-word"] * 3, keep=True) for _ in range(2)]
        n = sum(l.rstrip().endswith("V") for l in sh("faillock --user ann").stdout.splitlines()); sh("rm -f /run/kindred-pin/*")
        o = talk(SUDO, ["482913"], keep=True); check("a locked account stays locked, even for the right PIN and face", n >= 3 and not won(o), f"{n} " + o)
        fresh(); tally = lambda: sum(l.rstrip().endswith("V") for l in sh("faillock --user ann").stdout.splitlines())
        for _ in range(3):
            talk("sudo -k; sudo id -u", ["bad-word"], keep=True); before = tally(); o = talk(SUDO, ["482913"], keep=True)
            check("a wrong password, then PIN and face: in, and the count starts again", before > 0 and won(o) and tally() == 0, f"{before} {tally()} " + o)
        fresh(); o = talk(SUDO, ["482913"]); check("and opens again once the lock is lifted", won(o), o)
    print("== an account lock after wrong passwords")
    fresh(); open(P, "w").write("""auth required pam_faillock.so preauth deny=3 silent
    auth sufficient pam_kindred.so
    auth sufficient pam_unix.so
    auth [default=die] pam_faillock.so authfail deny=3
    account required pam_faillock.so
    account required pam_unix.so
    session required pam_unix.so
    """)
    count = lambda: sum(l.rstrip().endswith("V") for l in sh("faillock --user ann").stdout.splitlines())
    # Ctrl-C at the password prompt may count too, so compare with the same typing without Kindred.
    locked = open(P).read(); without = locked.replace("auth sufficient pam_kindred.so\n", "")
    def failures(stack, typed, times=1):
        fresh(); sh("faillock --user ann --reset"); open(P, "w").write(stack)
        for _ in range(times): talk(SUDO, typed)
        return count()
    a, b = failures(without, ["wrong-word"]), failures(locked, ["111111", "wrong-word"])
    check("a wrong PIN adds nothing to the account's wrong passwords", a == b and a > 0, f"{a} {b}")
    a, b = failures(without, [], 2), failures(locked, ["999999"], 2)
    check("nor do abandoned wrong PINs", a == b, f"{a} {b}"); print(f"       (two abandoned prompts count {a} without Kindred, {b} with)")
    o = talk(SUDO, ["correct-horse"]); check("and the password still works", won(o), o)
    open(P, "w").write(plain)
    

if PART == "lock":
    print("== the lock screen")
    sh("cc -o /usr/local/bin/try_pam /tests/package/try_pam.c -lpam; systemctl start dbus.socket"); check("the lock screen helper is off until switched on", sh("systemctl is-active kindred-unlock.socket").stdout.strip() == "inactive")
    sh("systemctl start kindred-unlock.socket")
    open("/etc/pam.d/kde", "w").write("auth required pam_shells.so\nauth requisite pam_nologin.so\nauth required pam_faillock.so preauth\nauth required pam_env.so\nauth sufficient pam_kindred.so unlock\n" + open("/usr/lib/pam.d/kde").read().split("\n", 1)[1] if ARCH else "auth sufficient pam_kindred.so unlock\nauth substack password-auth\naccount include password-auth\n")
    # A real login of ann's at seat0, and a process under her service manager as KDE starts its lock screen.
    sh("systemd-run --unit desk -p PAMName=login -p User=ann -E XDG_SEAT=seat0 -E XDG_SESSION_TYPE=wayland -E XDG_SESSION_CLASS=user sleep 600"); time.sleep(1.5)
    sid = sh("loginctl show-seat seat0 -p ActiveSession --value").stdout.strip()
    show = sh(f"loginctl show-session {sid} -p Name -p Active -p Class -p Remote").stdout; check("ann is at the desk", "Name=ann" in show and "Active=yes" in show, show + sh("loginctl; journalctl -u desk --no-pager | tail -5").stdout)
    hint = lambda on: sh(f"busctl call org.freedesktop.login1 $(busctl call org.freedesktop.login1 /org/freedesktop/login1 org.freedesktop.login1.Manager GetSession s {sid} | cut -d'\"' -f2) org.freedesktop.login1.Session SetLockedHint b {on}")
    G = "/sys/fs/cgroup/user.slice/user-1000.slice/user@1000.service/app.slice/locker.scope"
    def screen(*typed, user="ann", keep=False):
        if ARCH and not keep: sh("faillock --user ann --reset")
        return sh(f"mkdir -p {G}; echo $$ > {G}/cgroup.procs; runuser -u {user} -- try_pam kde ann " + " ".join(f"'{t}'" for t in typed)).stdout
    log = lambda: sh("journalctl --no-pager -o cat -u 'kindred-unlock@*' | tail -3").stdout
    yes = lambda o: o.rstrip().endswith("UNLOCKED")
    r = hint("true"); check("the session says it is locked", "yes" in sh(f"loginctl show-session {sid} -p LockedHint").stdout, r.stderr)
    # The real camera service first: past every session rule, then stopped by the missing camera.
    sh("systemctl start kindred.socket"); o = screen("482913"); w = sh("journalctl -u kindred.service --no-pager -o cat").stdout
    check("the real service accepts the lock screen's question", "Look at the camera" in o and "refus" not in w and "uid 1000" in w and not yes(o), o + w + log())
    daemon(MATCH)
    o = screen("482913"); check("right PIN and right face", yes(o) and "Look" in o and "asked 1" in o, o + log())
    o = screen("999999"); check("wrong PIN, one question only", not yes(o) and "Look" not in o and "asked 1" in o, o)
    o = screen("correct-horse"); check("password", yes(o) and "Look" not in o and "asked 1" in o, o)
    o = screen(""); check("nothing typed", not yes(o) and "Look" not in o, o)
    o = screen("482913", user="bob"); check("somebody else's process", not yes(o) and "Look" not in o, o)
    o = sh("runuser -u bob -- python3 -c 'import socket;s=socket.socket(1,5);s.connect(\"/run/kindred/unlock.sock\");s.send(b\"482913\");print(s.recv(9).hex())'").stdout; check("asking from outside a desktop is refused", o.strip() == "5d48e71b", o)
    for bad_message in ('b\"4\"*5000', 'b\"482913\\0x\"', 'b\"\"'):
        o = sh(f"echo $$ > {G}/cgroup.procs; runuser -u ann -- python3 -c 'import socket;s=socket.socket(1,5);s.connect(\"/run/kindred/unlock.sock\");s.settimeout(3);s.send({bad_message});print(s.recv(9).hex())'").stdout; check(f"malformed message {bad_message[:14]}", o.strip() in ("5d48e71b", ""), o)
    daemon(NO); fresh(); o = screen("482913"); check("right PIN, wrong face", not yes(o) and "not recognised" in o and "asked 1" in o, o)
    daemon(MATCH); fresh()
    for _ in range(5): screen("111111")
    o = screen("482913"); check("paused after five wrong PINs", not yes(o) and "paused" in o, o)
    o = screen("correct-horse"); check("password works while paused", yes(o), o)
    if ARCH:
        fresh(); [screen("bad-word", keep=True) for _ in range(3)]; o = screen("482913", keep=True); check("a locked account stays locked here too", not yes(o), o)
    fresh(); hint("false"); o = screen("482913"); check("not while the screen is unlocked", not yes(o) and "Look" not in o, o)
    for _ in range(6): screen("111111")
    check("and wrong PINs are not even tried then", not glob.glob("/run/kindred-pin/*"), str(glob.glob("/run/kindred-pin/*")))
    hint("true"); sh("chpasswd <<< ann:20261231"); o = screen("20261231"); check("a password made of digits", yes(o), o); sh("echo ann:correct-horse | chpasswd"); fresh()
    hog = "import socket,time\nk=[]\nfor _ in range(30):\n s=socket.socket(1,5);s.setblocking(0)\n try: s.connect('/run/kindred/unlock.sock')\n except OSError: pass\n k.append(s)\ntime.sleep(6)"
    open("/hog.py", "w").write(hog); p = subprocess.Popen(["runuser", "-u", "bob", "--", "python3", "/hog.py"]); time.sleep(0.5)
    t = time.time(); o = screen("correct-horse"); check("password works while another user floods the helper", yes(o) and time.time() - t < 3, o)
    p.wait(); time.sleep(1.5); o = screen("482913"); check("and the helper recovers", yes(o), o + log())
    fresh(); sh("systemctl stop kindred-unlock.socket"); o = screen("482913"); check("helper gone: no", not yes(o), o)
    o = screen("correct-horse"); check("helper gone: password", yes(o), o)
    sh("systemctl start kindred-unlock.socket; pkill -f fake_daemon"); o = screen("482913"); check("camera service gone: no", not yes(o), o)
    o = screen("correct-horse"); check("camera service gone: password", yes(o), o)
    print("       " + sh("systemd-analyze security 'kindred-unlock@x.service' --no-pager | tail -1").stdout.strip())

if PART == "service":
    print("== doctor")
    doc = lambda: sh("env -u SUDO_UID kindred doctor --user ann")
    row = lambda o, what: next((l for l in o.stdout.splitlines() if l[5:].startswith(what + "  ") or l[5:].startswith(what + " ")), "")
    check("needs sudo", "run it with sudo" in sh("runuser -u ann -- kindred doctor").stderr)
    o = doc(); check("names what is missing and exits 1", o.returncode == 1 and row(o, "camera").startswith("FIX") and row(o, "faces").startswith("FIX") and "sudo kindred add me" in row(o, "faces"), o.stdout + o.stderr)
    check("sees the service, the models, the PIN and sudo", all(row(o, w).startswith("ok") for w in ("service", "models", "PIN", "sudo")), o.stdout)
    check("the lock screen is off, not wrong", row(o, "lock screen").startswith("off"), o.stdout)
    P = "/etc/pam.d/sudo"; plain = open(P).read()
    open("/etc/pam.d/kde", "w").write(("auth required pam_faillock.so preauth\n" if ARCH else "") + "auth sufficient pam_kindred.so unlock\nauth include " + ("system-auth" if ARCH else "password-auth") + "\n"); o = doc(); check("a lock screen without its helper", "enable --now kindred-unlock.socket" in row(o, "lock screen"), o.stdout)
    sh("systemctl start kindred-unlock.socket"); o = doc(); check("and with it", row(o, "lock screen").startswith("ok"), o.stdout); sh("systemctl stop kindred-unlock.socket")
    open(P, "w").write(plain.replace("pam_kindred.so", "pam_kindred.so face")); o = doc(); check("warns about a face alone", "DANGER" in row(o, "sudo"), o.stdout); open(P, "w").write(plain)
    shared = "/etc/pam.d/system-auth"; was = open(shared).read()
    open(P, "w").write("auth sufficient pam_kindred.so\nauth include system-auth\n"); open(shared, "w").write("auth required pam_faillock.so preauth\n" + was)
    o = doc(); check("notices a skipped account lock inside a shared file", "skips the lock" in row(o, "sudo"), o.stdout)
    open(P, "w").write("auth optional pam_faillock.so preauth\nauth sufficient pam_kindred.so\nauth include system-auth\n"); o = doc(); check("an optional check does not count", "skips the lock" in row(o, "sudo"), o.stdout)
    open(P, "w").write("auth required pam_faillock.so preauth\nauth sufficient pam_kindred.so\nauth include system-auth\n"); o = doc(); check("and is content once it comes first", row(o, "sudo").startswith("ok"), o.stdout); open(shared, "w").write(was); open(P, "w").write(plain)
    open("/etc/pam.d/other-login", "w").write("auth sufficient \\\n  pam_kindred.so face\n"); open("/etc/pam.d/su", "a").write("\nauth include other-login\n")
    o = doc(); check("finds it in any other login file, even on a continued line", "DANGER" in row(o, "other-login") and "does not belong" in row(o, "other-login"), o.stdout); sh("rm /etc/pam.d/other-login; sed -i '/other-login/d' /etc/pam.d/su")
    pid, fd = pty.fork()
    if pid == 0: os.execvp("env", ["env", "-u", "SUDO_UID", "kindred", "pin", "--user", "ann"])
    time.sleep(1); import termios; hidden = not termios.tcgetattr(fd)[3] & termios.ECHO; os.write(fd, b"\x03"); time.sleep(0.5)
    check("Ctrl-C at the PIN prompt gives the terminal its echo back", hidden and termios.tcgetattr(fd)[3] & termios.ECHO); os.close(fd); os.waitpid(pid, 0)
    sh("touch /var/lib/kindred/1000.knd; chown kindred /var/lib/kindred/1000.knd; chmod 600 /var/lib/kindred/1000.knd"); o = doc(); check("a damaged face file", "Keep a copy" in row(o, "faces"), o.stdout); sh("rm /var/lib/kindred/1000.knd")
    sh("systemctl stop kindred.socket"); o = doc(); check("a stopped service", row(o, "service").startswith("FIX"), o.stdout); sh("systemctl start kindred.socket")
    o = talk("env -u SUDO_UID kindred pin --remove --user ann", [], None); o = doc(); check("removing the PIN", row(o, "PIN").startswith("FIX"), o.stdout); print(o.stdout)

if PART == "service":
    print("== removing the package")
    sh("pkill -f fake_daemon"); r = sh("pacman -R --noconfirm kindred" if ARCH else "rpm -e kindred"); check("uninstalls", r.returncode == 0, r.stderr)
    check("nothing left in the system folders", not sh("find /usr -iname '*kindred*'").stdout.strip(), sh("find /usr -iname '*kindred*'").stdout)
    o = talk(SUDO, ["correct-horse"]); print("       sudo with the line left behind: " + ("password still works" if won(o) else "LOCKED OUT: " + o.strip()[-120:]))

print("PASS" if not bad else f"FAIL: {bad}"); sys.exit(bad > 0)
