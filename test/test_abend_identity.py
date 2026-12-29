#!/usr/bin/env python3
"""ABEND recovery and the identity window: only the own window is reset.

Needs an FTPD built with -DFTPD_DEBUG_ABEND (SITE ABEND=...), on a system
whose started task identity may not create or delete the data sets of the
test user.  Run it against a throwaway container only.

  a  session B has its window open, session A ABENDs outside a window:
     B's command runs to its end under B's user
  b  the same while A ABENDs in the scratch of a data set it just created
  c  A ABENDs inside its own window: identity reset, ENQ free, B goes on
  d  a session ends while ASXBSENV is left on its ACEE: the STC identity is
     put back before the ACEE is deleted
  e  as d, and the reset fails too: the ACEE is kept, the ENQ is free

Exit status: 0 all cases pass, 1 a case failed, 2 the test could not run.

    test_abend_identity.py --host H [--port P] --user-a U --pass-a PW
                           --user-b U --pass-b PW [--only a,b,...]
"""
import argparse
import ftplib
import io
import sys
import threading
import time

FAILED = []


def check(case, what, ok, got):
    print("%s  %s  %-58s %s" % ("PASS" if ok else "FAIL", case, what, got))
    if not ok:
        FAILED.append(case)


def send(ftp, cmd):
    """The reply line of cmd, whether it is a success or not."""
    try:
        return ftp.sendcmd(cmd)
    except ftplib.Error as e:
        return str(e)


class Env:
    def __init__(self, args):
        self.args = args

    def login(self, who):
        user = getattr(self.args, "user_" + who)
        ftp = ftplib.FTP()
        ftp.connect(self.args.host, self.args.port, timeout=60)
        ftp.login(user, getattr(self.args, "pass_" + who))
        ftp.user = user
        return ftp

    def show(self, ftp):
        return send(ftp, "SITE ABEND=SHOW")


class Command(threading.Thread):
    """One FTP command in the background, with its reply and duration."""

    def __init__(self, ftp, cmd):
        super().__init__()
        self.ftp, self.cmd = ftp, cmd
        self.reply, self.seconds = "", 0.0

    def run(self):
        start = time.time()
        try:
            self.reply = send(self.ftp, self.cmd)
        except (OSError, EOFError) as e:
            self.reply = "connection lost: %r" % e
        self.seconds = time.time() - start


def cleanup(env, who, names):
    ftp = env.login(who)
    for n in names:
        send(ftp, "DELE '%s'" % n)
    ftp.quit()


def held_command(env, b, cmd):
    """Arm the hold in B and start cmd; returns once B is inside."""
    send(b, "SITE ABEND=HOLD")
    t = Command(b, cmd)
    t.start()
    time.sleep(2)
    return t


def case_a(env):
    b_user = env.args.user_b.upper()
    pds = b_user + ".ABID.PDSA"
    new = b_user + ".ABID.NEWA"
    cleanup(env, "b", [pds, new])
    a, b = env.login("a"), env.login("b")
    send(b, "MKD '%s'" % pds)
    b.storbinary("STOR '%s(M1)'" % pds, io.BytesIO(b"x" * 80))

    for cmd, good in (("DELE '%s(M1)'" % pds, "250"),
                      ("MKD '%s'" % new, "257")):
        t = held_command(env, b, cmd)
        r = send(a, "SITE ABEND")
        check("a", "A ABENDs outside a window: 451", r.startswith("451"), r)
        t.join()
        check("a", "B's %s in its held window: %s" % (cmd.split()[0], good),
              t.reply.startswith(good) and t.seconds > 6,
              "%s (%.1f s)" % (t.reply, t.seconds))
    a.quit()
    b.quit()
    cleanup(env, "b", [pds, new])


def case_b(env):
    a_new = env.args.user_a.upper() + ".ABID.SCRB"
    b_new = env.args.user_b.upper() + ".ABID.NEWB"
    cleanup(env, "a", [a_new])
    cleanup(env, "b", [b_new])
    a, b = env.login("a"), env.login("b")
    send(b, "SITE ABEND=HOLD")
    send(a, "SITE ABEND=SCRATCH")
    a.voidcmd("TYPE I")
    conn = a.transfercmd("STOR '%s'" % a_new)
    try:
        conn.sendall(b"x" * 80)
    except OSError:
        pass
    conn.close()
    try:
        r = a.voidresp()
    except ftplib.Error as e:
        r = str(e)
    check("b", "A ABENDs mid-STOR: 451", r.startswith("451"), r)
    time.sleep(1)                       # A now waits in its scratch
    t = Command(b, "MKD '%s'" % b_new)
    t.start()
    t.join()
    check("b", "B's MKD, open while A's scratch ABENDs: 257",
          t.reply.startswith("257") and t.seconds > 6,
          "%s (%.1f s)" % (t.reply, t.seconds))
    r = env.show(a)
    check("b", "afterwards identity STC, window free",
          "identity STC, window FREE" in r, r)
    a.quit()
    b.quit()
    cleanup(env, "a", [a_new])
    cleanup(env, "b", [b_new])


def case_c(env):
    b_new = env.args.user_b.upper() + ".ABID.NEWC"
    cleanup(env, "b", [b_new])
    a, b = env.login("a"), env.login("b")
    r = send(a, "SITE ABEND=LOCK")
    check("c", "A ABENDs inside its window: 451", r.startswith("451"), r)
    r = env.show(b)
    check("c", "identity STC, window free", "identity STC, window FREE" in r, r)
    t = Command(b, "MKD '%s'" % b_new)
    t.start()
    t.join()
    check("c", "B goes on without waiting",
          t.reply.startswith("257") and t.seconds < 5,
          "%s (%.1f s)" % (t.reply, t.seconds))
    a.quit()
    b.quit()
    cleanup(env, "b", [b_new])


def left_behind(env, case, keyword, want):
    b_new = env.args.user_b.upper() + ".ABID.NEW" + case.upper()
    cleanup(env, "b", [b_new])
    a, b = env.login("a"), env.login("b")
    send(a, "SITE ABEND=" + keyword)
    r = env.show(b)
    check(case, "before: identity of the other session",
          "identity OTHER, window FREE" in r, r)
    a.quit()
    time.sleep(2)
    r = env.show(b)
    check(case, "after A ended: identity %s, window free" % want,
          "identity %s, window FREE" % want in r, r)
    r = send(b, "MKD '%s'" % b_new)
    check(case, "B goes on", r.startswith("257"), r)
    r = env.show(b)
    check(case, "B's window leaves identity STC",
          "identity STC, window FREE" in r, r)
    b.quit()
    cleanup(env, "b", [b_new])


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--host", required=True)
    p.add_argument("--port", type=int, default=2121)
    for who in "ab":
        p.add_argument("--user-" + who, required=True)
        p.add_argument("--pass-" + who, required=True)
    p.add_argument("--only", default="a,b,c,d,e")
    env = Env(p.parse_args())

    probe = env.login("a")
    r = env.show(probe)
    probe.quit()
    if not r.startswith("200 DEBUG:"):
        print("not a FTPD_DEBUG_ABEND build: %s" % r)
        return 2

    cases = {
        "a": case_a,
        "b": case_b,
        "c": case_c,
        "d": lambda e: left_behind(e, "d", "STALE", "STC"),
        "e": lambda e: left_behind(e, "e", "KEEP", "OTHER"),
    }
    for name in env.args.only.split(","):
        cases[name](env)

    print("FAILED: %s" % ",".join(sorted(set(FAILED))) if FAILED
          else "all cases passed")
    return 1 if FAILED else 0


if __name__ == "__main__":
    sys.exit(main())
