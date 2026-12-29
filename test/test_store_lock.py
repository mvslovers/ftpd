#!/usr/bin/env python3
"""STOR, APPE, DELE and RNTO against one data set from several sessions
(ftpd#520, ftpd#526): does every 250 mean what it says?

FTPD serialises what changes one data set with an ENQ on its real name.  A
second upload waits for it and is answered 450 after 10 seconds, the data set
unchanged.  The cases hold an upload open on purpose, so most of them do not
depend on timing.

Cases (--only NAME[,NAME...], default: all but full, abend,
instances and shutdown):
    pds      1, 2 and 5 sessions STOR their own members into one PDS
    pdsappe  the same with APPE of new members
    alias    one session uses a catalog alias of the PDS, the other the name
    member   two APPE to the same new member: exactly one 250
    seq      two STOR into one existing sequential data set
    appeseq  two APPE to one existing sequential data set
    newseq   two STOR to a sequential data set that does not exist yet
    wait     the second writer gets 450 after 10 s and changes nothing;
             other targets and RETR do not wait; DELE and RNTO of a member
    pending  DELE, RNTO, RMD and MKD of a whole data set while an upload
             waits for its data connection: they go through, the upload
             ends 550
    abort    a client that goes away mid-upload leaves no lock behind
    silent   a client that stops sending and keeps the connection is given
             up after 60 seconds, 426, and the next writer gets through; a
             client that sends something every 35 seconds is not.  Also a
             JES submit, and with --ufsdir a UFS upload (takes 90 seconds)
    full     SB14 in a PDS with a full directory leaves no lock behind
    abend    a STOR that ABENDs, also with a recovery that ABENDs, leaves no
             lock behind (needs an FTPD built with -DFTPD_DEBUG_ABEND)
    instances  two servers (--port2) write into one PDS
    shutdown   P FTPD with a holder and a waiter ends the server, and the
               next upload after S FTPD does not wait (needs --console)

The rounds of seq, appeseq and newseq expect 250 from both sessions.  On a
loaded host one upload can take longer than the 10 seconds; a 450 is then
accepted when the other one was still running, and the rounds where that
happened are counted in the output.

Every line of an upload names what it belongs to, so a foreign or missing
line is seen.  Data sets are <USER>.R520.* and are deleted again.

Exit status: 0 nothing failed, 1 a case failed, 2 the test could not run.

    test_store_lock.py --host H --port P --user U --pass PW
        [--only ...] [--iterations 20] [--members 25] [--lines 150]
        [--port2 P2] [--console 'mbt target console env --']
        [--ufsdir /tmp]
"""
import argparse
import collections
import ftplib
import io
import shlex
import socket
import struct
import subprocess
import sys
import threading
import time

TIMEOUT = 180
WAIT = 10                   # the deadline of the lock, seconds
SILENCE = 60                # an upload without a byte for this long is over

FAILED = []
PASSED = [0]


def check(ok, text):
    print("  %s: %s" % ("PASS" if ok else "FAIL", text))
    if ok:
        PASSED[0] += 1
    else:
        FAILED.append(text)
    return ok


# ---------------------------------------------------------------- client

def connect(a, cwd=None, port=None):
    f = ftplib.FTP(timeout=TIMEOUT)
    f.connect(a.host, port or a.port)
    f.login(a.user, a.password)
    f.voidcmd("TYPE A")
    if cwd:
        f.cwd("'%s'" % cwd)
    return f


def quiet(fn, *args):
    try:
        return fn(*args)
    except ftplib.all_errors:
        return None


def code_of(exc):
    s = str(exc)
    return s[:3] if s[:3].isdigit() else type(exc).__name__


def reply(fn, *args):
    """The reply code of a command, also when it is a refusal."""
    try:
        return fn(*args)[:3]
    except ftplib.all_errors as e:
        return code_of(e)


def lines_of(tag, count):
    return ["%s line %05d %s" % (tag, i, tag * 6) for i in range(count)]


def wire(lines):
    return "".join(l + "\r\n" for l in lines).encode("ascii")


def put(f, target, lines, verb="STOR"):
    return reply(f.storlines, "%s %s" % (verb, target),
                 io.BytesIO(wire(lines)))


def get(f, target):
    got = []
    f.retrlines("RETR " + target, got.append)
    return [l.rstrip() for l in got]


def read(a, target, cwd=None):
    """The lines of a data set or member, or the error text."""
    f = connect(a, cwd)
    try:
        return get(f, target)
    except ftplib.all_errors as e:
        return str(e)
    finally:
        quiet(f.quit)


class Upload:
    """An upload that stays open: the first half is sent, the rest waits."""

    def __init__(self, a, target, lines, verb="STOR", port=None, cwd=None):
        self.f = connect(a, cwd, port)
        self.data = wire(lines)
        self.sock = self.f.transfercmd("%s %s" % (verb, target))
        self.sock.sendall(self.data[:len(self.data) // 2])
        time.sleep(1)

    def finish(self):
        try:
            self.sock.sendall(self.data[len(self.data) // 2:])
            self.sock.close()
            return self.f.voidresp()[:3]
        except ftplib.all_errors as e:
            return code_of(e)
        finally:
            quiet(self.sock.close)
            quiet(self.f.quit)

    def abort(self):
        """Both connections reset, as a client that was killed."""
        for s in (self.sock, self.f.sock):
            s.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER,
                         struct.pack("ii", 1, 0))
            s.close()


class Pending:
    """An upload that is answered 125 and has not made its data connection."""

    def __init__(self, a, target, verb="STOR"):
        self.f = connect(a)
        if "(" not in target:
            seq_site(self.f)
        self.addr = self.f.makepasv()
        self.f.putcmd("%s %s" % (verb, target))
        self.first = reply(self.f.getresp)

    def finish(self, lines):
        try:
            sock = socket.create_connection(self.addr, TIMEOUT)
            # a refused upload closes the connection under the sender
            quiet(sock.sendall, wire(lines))
            quiet(sock.close)
            return reply(self.f.getresp)
        finally:
            quiet(self.f.quit)


def timed(fn, *args):
    t = time.time()
    r = fn(*args)
    return r, time.time() - t


# ---------------------------------------------------------------- data sets

def drop(a, *names):
    f = connect(a)
    for dsn in names:
        quiet(f.voidcmd, "DELE '%s'" % dsn)
        quiet(f.rmd, "'%s'" % dsn)
    quiet(f.quit)


def make_pds(a, dsn, dirblks=60, pri=10):
    drop(a, dsn)
    f = connect(a)
    f.voidcmd("SITE CYLINDERS PRI=%d SEC=10 DIR=%d "
              "RECFM=FB LRECL=80 BLKSIZE=3120" % (pri, dirblks))
    f.mkd("'%s'" % dsn)
    quiet(f.quit)


def seq_site(f):
    f.voidcmd("SITE TRACKS PRI=150 SEC=50 RECFM=FB LRECL=80 BLKSIZE=3120")


def make_ps(a, dsn, lines):
    drop(a, dsn)
    f = connect(a)
    seq_site(f)
    r = put(f, "'%s'" % dsn, lines)
    quiet(f.quit)
    if r != "250":
        raise ftplib.error_temp("%s cannot create %s" % (r, dsn))


def name(a, tail):
    return "%s.R520.%s" % (a.user.upper(), tail)


# ---------------------------------------------------------------- PDS load

def writer(a, dsn, port, session, verb, barrier, replies, texts):
    # the full name, not a CWD: CWD does not take an alias as a PDS
    f = connect(a, None, port)
    barrier.wait()
    for i in range(a.members):
        member = "W%d%02d" % (session, i)
        try:
            data = io.BytesIO(wire(lines_of(member, a.lines)))
            replies[member] = f.storlines(
                "%s '%s(%s)'" % (verb, dsn, member), data)[:3]
        except ftplib.all_errors as e:
            replies[member] = code_of(e)
            texts.append(str(e))
            quiet(f.close)
            f = connect(a, None, port)
    quiet(f.quit)


def load(a, dsn, sessions, verb):
    """sessions is a list of (directory, port); returns (replies, wrong)."""
    barrier = threading.Barrier(len(sessions))
    replies, texts = {}, []
    threads = [threading.Thread(target=writer,
                                args=(a, d, p, s, verb, barrier, replies,
                                      texts))
               for s, (d, p) in enumerate(sessions)]
    t0 = time.time()
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    took = time.time() - t0

    f = connect(a, dsn)
    wrong, examples = 0, []
    for member in sorted(replies):
        if replies[member] != "250":
            continue
        try:
            got = get(f, member)
        except ftplib.all_errors as e:
            got = str(e)
            quiet(f.close)
            f = connect(a, dsn)
        if got != lines_of(member, a.lines):
            wrong += 1
            if isinstance(got, str):
                examples.append("%s: %s" % (member, got))
            else:
                owners = sorted({l.split()[0] for l in got if l.split()})
                examples.append("%s: %d lines, of %s" %
                                (member, len(got), ",".join(owners)))
    quiet(f.quit)

    acked = sum(1 for r in replies.values() if r == "250")
    other = collections.Counter(r for r in replies.values() if r != "250")
    total = len(sessions) * a.members
    print("  %s sessions=%d: sent=%d 250=%d wrong=%d other=%s in %.0f s" %
          (verb, len(sessions), total, acked, wrong, dict(other), took))
    for e in examples[:3]:
        print("    wrong " + e)
    for t in sorted(set(texts))[:4]:
        print("    reply " + t)
    check(wrong == 0, "%s %d sessions: every 250 holds its own lines" %
          (verb, len(sessions)))
    check(acked == total, "%s %d sessions: all %d uploads answered 250" %
          (verb, len(sessions), total))


def case_pds(a, verb="STOR"):
    for n in (1, 2, 5):
        dsn = name(a, "%s%d" % (verb[0], n))
        make_pds(a, dsn)
        load(a, dsn, [(dsn, None)] * n, verb)
        drop(a, dsn)


def case_pdsappe(a):
    case_pds(a, "APPE")


def submit(a, jcl):
    f = connect(a)
    f.voidcmd("SITE FILETYPE=JES")
    r = f.storlines("STOR R520", io.BytesIO(wire(jcl)))
    quiet(f.quit)
    return r


def define_alias(a, alias, real):
    submit(a, ["//R520ALI  JOB (ACCT),'R520 ALIAS',CLASS=A,MSGCLASS=H",
               "//S1       EXEC PGM=IDCAMS",
               "//SYSPRINT DD SYSOUT=*",
               "//SYSIN    DD *",
               " DELETE %s ALIAS" % alias,
               " SET MAXCC=0",
               " DEFINE ALIAS (NAME(%s) -" % alias,
               "               RELATE(%s))" % real,
               "/*"])
    f = connect(a)
    put(f, "'%s(PROBE)'" % real, ["probe"])
    for i in range(30):
        time.sleep(1)
        try:
            if get(f, "'%s(PROBE)'" % alias) == ["probe"]:
                break
        except ftplib.all_errors:
            pass
    else:
        quiet(f.quit)
        raise ftplib.error_temp("alias %s was not defined" % alias)
    quiet(f.voidcmd, "DELE '%s(PROBE)'" % real)
    quiet(f.quit)


def case_alias(a):
    dsn, alias = name(a, "AL"), name(a, "ALX")
    make_pds(a, dsn)
    define_alias(a, alias, dsn)

    up = Upload(a, "'%s(HOLD)'" % dsn, lines_of("HOLD", 40))
    f = connect(a)
    r, took = timed(put, f, "'%s(VIA)'" % alias, lines_of("VIA", 40))
    quiet(f.quit)
    check(r == "450" and WAIT - 1 < took < WAIT + 5,
          "alias waits for the upload under the real name: %s after %.1f s" %
          (r, took))
    check(up.finish() == "250", "the upload under the real name ends 250")

    up = Upload(a, "'%s(HOLD2)'" % alias, lines_of("HOLD2", 40))
    f = connect(a)
    r, took = timed(put, f, "'%s(VIA2)'" % dsn, lines_of("VIA2", 40))
    quiet(f.quit)
    check(r == "450", "the real name waits for the upload via the alias: "
          "%s after %.1f s" % (r, took))
    check(up.finish() == "250", "the upload via the alias ends 250")

    load(a, dsn, [(dsn, None), (alias, None)], "STOR")

    submit(a, ["//R520ALD  JOB (ACCT),'R520 ALIAS',CLASS=A,MSGCLASS=H",
               "//S1       EXEC PGM=IDCAMS",
               "//SYSPRINT DD SYSOUT=*",
               "//SYSIN    DD *",
               " DELETE %s ALIAS" % alias,
               "/*"])
    time.sleep(5)
    drop(a, dsn)


def pair(a, target, jobs, times=None):
    """Run Upload-like transfers of jobs [(key, verb, lines)] at once.

    times, if given, gets per key the seconds after the common start at
    which the command was sent, answered with 1xx, and finished."""
    barrier = threading.Barrier(len(jobs))
    out = {}

    def mark(key):
        if times is not None:
            times.setdefault(key, []).append(round(time.time() - t0, 1))

    def one(key, verb, lines):
        try:
            f = connect(a)
            if verb == "STOR":
                seq_site(f)
            mark(key)
            sock = f.transfercmd("%s %s" % (verb, target))
            mark(key)
        except ftplib.all_errors as e:
            mark(key)
            out[key] = code_of(e)
            return
        try:
            data = wire(lines)
            for off in range(0, len(data), 4096):
                sock.sendall(data[off:off + 4096])
            sock.close()
            out[key] = f.voidresp()[:3]
        except ftplib.all_errors as e:
            out[key] = code_of(e)
        finally:
            mark(key)
            quiet(sock.close)
            quiet(f.quit)

    def start(key, verb, lines):
        try:
            barrier.wait(timeout=30)
        except threading.BrokenBarrierError:
            pass
        one(key, verb, lines)

    threads = [threading.Thread(target=start, args=j) for j in jobs]
    t0 = time.time()
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    return out


def member_jobs(a):
    dsn = name(a, "MEM")
    make_pds(a, dsn)
    bad, results = 0, collections.Counter()
    for it in range(a.iterations):
        member = "N%03d" % it
        want = {"A": lines_of("A", 300), "B": lines_of("B", 200)}
        out = pair(a, "'%s(%s)'" % (dsn, member),
                   [(k, "APPE", want[k]) for k in want])
        got = read(a, "'%s(%s)'" % (dsn, member))
        ok = sorted(out.values()) == ["250", "550"] and all(
            got == want[k] for k in want if out[k] == "250")
        results["%s" % sorted(out.items())] += 1
        bad += not ok
    return dsn, bad, results


def case_member(a):
    dsn, bad, results = member_jobs(a)
    for k, n in sorted(results.items()):
        print("    %3d x %s" % (n, k))
    check(bad == 0, "two APPE to one new member, %d times: one 250, one 550, "
          "the member is the acknowledged upload" % a.iterations)
    drop(a, dsn)


def blocks(got):
    """The runs of lines in got as [(owner, count, complete_and_ordered)]."""
    runs = []
    for l in got if not isinstance(got, str) else []:
        tag = l.split()[0] if l.split() else ""
        if runs and runs[-1][0] == tag:
            runs[-1][1].append(l)
        else:
            runs.append([tag, [l]])
    return runs


def waited_out(out, times):
    """True if one side got 450 because the deadline really passed: it
    waited that long, and the other upload was still running by then."""
    if sorted(out.values()) != ["250", "450"]:
        return False
    lost = [k for k in out if out[k] == "450"][0]
    won = [k for k in out if out[k] == "250"][0]
    return (times[lost][-1] - times[lost][0] >= WAIT - 0.5 and
            times[won][-1] >= times[lost][-1] - 1)


def seq_round(a, dsn, verb, len_a, len_b, old, existing=True):
    want = {"A": lines_of("A", len_a), "B": lines_of("B", len_b)}
    bad, results, detail, longest = 0, collections.Counter(), [], []
    late = 0
    for it in range(a.iterations):
        if not existing:
            drop(a, dsn)
        elif verb == "APPE":
            make_ps(a, dsn, old)
        times = {}
        out = pair(a, "'%s'" % dsn, [(k, verb, want[k]) for k in want],
                   times)
        longest.append(max(t[-1] for t in times.values()))
        got = read(a, "'%s'" % dsn)
        acked = [k for k in want if out.get(k) == "250"]
        if verb == "APPE":
            allowed = []
            for order in (acked, list(reversed(acked))):
                allowed.append(old + [l for k in order for l in want[k]])
        else:
            allowed = [want[k] for k in acked]
        ok = bool(acked) and got in allowed
        # both are to succeed, unless the deadline really passed
        if ok and len(acked) < 2:
            ok = waited_out(out, times)
            late += ok
        shape = ",".join("%s:%d" % (t, len(r)) for t, r in blocks(got))[:60]
        results["%s -> %s" % (sorted(out.items()), shape or str(got)[:50])] += 1
        if not ok:
            bad += 1
            detail.append("iteration %d: %s %s cmd/1xx/end=%s" %
                          (it, out, shape, sorted(times.items())))
    for k, n in sorted(results.items()):
        print("    %3d x %s" % (n, k))
    for d in detail[:3]:
        print("    wrong " + d)
    print("    a round took %.1f s at most; %d of %d rounds ran into the "
          "%d s deadline" % (max(longest), late, a.iterations, WAIT))
    return bad


def case_seq(a):
    dsn = name(a, "SEQ")
    for la, lb in ((3000, 3000), (3000, 500)):
        make_ps(a, dsn, ["C old content"])
        bad = seq_round(a, dsn, "STOR", la, lb, None)
        check(bad == 0, "STOR %d+%d lines, %d times: both 250, the data set "
              "is exactly one of them" % (la, lb, a.iterations))
    drop(a, dsn)


def case_appeseq(a):
    dsn = name(a, "APP")
    old = lines_of("C", 50)
    for la, lb in ((1000, 1000), (1000, 200)):
        bad = seq_round(a, dsn, "APPE", la, lb, old)
        check(bad == 0, "APPE %d+%d lines, %d times: both 250, old content and "
              "each upload once, in one piece" % (la, lb, a.iterations))
    drop(a, dsn)


def case_newseq(a):
    dsn = name(a, "NEW")
    bad = seq_round(a, dsn, "STOR", 1000, 600, None, existing=False)
    check(bad == 0, "STOR to a new data set from two sessions, %d times: both "
          "250, the data set is exactly one of them" % a.iterations)
    drop(a, dsn)


def case_wait(a):
    pds, other, ps = name(a, "WT"), name(a, "WT2"), name(a, "WTS")
    make_pds(a, pds)
    make_pds(a, other)
    old = lines_of("OLD", 30)
    f = connect(a)
    put(f, "'%s(KEEP)'" % pds, old)
    put(f, "'%s(READ)'" % pds, old)
    quiet(f.quit)
    make_ps(a, ps, old)

    for verb, target, what in (
            ("STOR", "'%s(KEEP)'" % pds, "STOR of an existing member"),
            ("APPE", "'%s(ADD)'" % pds, "APPE of a new member"),
            ("STOR", "'%s'" % ps, "STOR of a sequential data set"),
            ("APPE", "'%s'" % ps, "APPE to a sequential data set")):
        isps = "(" not in target
        holdon = "'%s'" % ps if isps else "'%s(HOLD)'" % pds
        if isps:
            make_ps(a, ps, old)
        up = Upload(a, holdon, lines_of("HOLD", 60),
                    "APPE" if isps else "STOR")
        f = connect(a)
        r, took = timed(put, f, target, lines_of("LATE", 40), verb)
        quiet(f.quit)
        check(r == "450" and WAIT - 1 < took < WAIT + 5,
              "%s behind a held upload: %s after %.1f s" % (what, r, took))
        check(up.finish() == "250", "the held upload ends 250")
        got = read(a, target)
        if isps:
            check(got == old + lines_of("HOLD", 60),
                  "%s: the refused one changed nothing" % what)
        elif "KEEP" in target:
            check(got == old, "%s: the member is unchanged" % what)
        else:
            check(isinstance(got, str) and got.startswith("550"),
                  "%s: the member was not created" % what)

    up = Upload(a, "'%s(HOLD)'" % pds, lines_of("HOLD", 60))
    f = connect(a)
    r, took = timed(put, f, "'%s(X)'" % other, lines_of("X", 30))
    check(r == "250" and took < 5, "another PDS does not wait: %s after "
          "%.1f s" % (r, took))
    r, took = timed(put, f, "'%s'" % name(a, "WTN"), lines_of("N", 30))
    check(r == "250" and took < 5, "another data set does not wait: %s after "
          "%.1f s" % (r, took))
    got, took = timed(read, a, "'%s(READ)'" % pds)
    check(got == old and took < 5, "RETR from the same PDS does not wait: "
          "%.1f s" % took)
    r, took = timed(reply, f.voidcmd, "DELE '%s(KEEP)'" % pds)
    check(r == "450" and took > WAIT - 1, "DELE of a member waits: %s after "
          "%.1f s" % (r, took))
    quiet(f.sendcmd, "RNFR '%s(KEEP)'" % pds)
    r, took = timed(reply, f.voidcmd, "RNTO '%s(MOVED)'" % pds)
    check(r == "450" and took > WAIT - 1, "RNTO of a member waits: %s after "
          "%.1f s" % (r, took))
    check(up.finish() == "250", "the held upload ends 250")
    check(read(a, "'%s(KEEP)'" % pds) == old,
          "the member DELE and RNTO were refused for is unchanged")
    check(read(a, "'%s(HOLD)'" % pds) == lines_of("HOLD", 60),
          "the held member holds its own lines")
    r = reply(f.voidcmd, "DELE '%s(KEEP)'" % pds)
    check(r == "250", "DELE goes through once the upload ended: %s" % r)
    quiet(f.quit)

    # a DELE that waits and then gets the lock succeeds
    up = Upload(a, "'%s(HOLD)'" % pds, lines_of("HOLD", 60))
    f = connect(a)
    res = {}
    t = threading.Thread(target=lambda: res.update(
        r=reply(f.voidcmd, "DELE '%s(READ)'" % pds)))
    t.start()
    time.sleep(3)
    check("r" not in res, "DELE is still waiting after 3 s")
    check(up.finish() == "250", "the held upload ends 250")
    t.join()
    check(res.get("r") == "250", "the waiting DELE then ends 250: %s" %
          res.get("r"))
    quiet(f.quit)
    drop(a, pds, other, ps, name(a, "WTN"))


def case_pending(a):
    """A whole data set takes no lock.  Until the upload has it open, a
    command against it goes through and the upload is the one that fails."""
    ps, moved = name(a, "PN"), name(a, "PNM")
    pds, other = name(a, "PNP"), name(a, "PNO")
    old, new = lines_of("OLD", 30), lines_of("NEW", 40)
    drop(a, moved)
    f = connect(a)

    def rename(src, dst):
        quiet(f.sendcmd, "RNFR '%s'" % src)
        return reply(f.voidcmd, "RNTO '%s'" % dst)

    def held(target, what, run, verb="STOR"):
        up = Pending(a, target, verb)
        r, took = timed(run)
        end = up.finish(new)
        print("    %s: 125=%s command=%s after %.1f s, upload=%s" %
              (what, up.first, r, took, end))
        return up.first == "125" and took < WAIT - 1, r, end

    make_ps(a, ps, old)
    ok, r, end = held("'%s'" % ps, "DELE under STOR",
                      lambda: reply(f.voidcmd, "DELE '%s'" % ps))
    got = read(a, "'%s'" % ps)
    check(ok and r == "250" and end == "550" and str(got).startswith("550"),
          "DELE of the data set goes through, the STOR ends 550")

    make_ps(a, ps, old)
    ok, r, end = held("'%s'" % ps, "RNTO under APPE",
                      lambda: rename(ps, moved), "APPE")
    check(ok and r == "250" and end == "550" and
          read(a, "'%s'" % moved) == old,
          "RNTO of the data set goes through, the APPE ends 550, the old "
          "content has the new name")

    # a rename onto the name a STOR is about to create
    drop(a, ps)
    ok, r, end = held("'%s'" % ps, "RNTO onto a new data set",
                      lambda: rename(moved, ps))
    check(ok and r == "250" and end == "550" and read(a, "'%s'" % ps) == old,
          "RNTO onto a new name goes through, the STOR ends 550, the renamed "
          "content is intact")

    make_pds(a, pds)
    ok, r, end = held("'%s(M)'" % pds, "RMD under a member STOR",
                      lambda: reply(f.voidcmd, "RMD '%s'" % pds))
    got = read(a, "'%s(M)'" % pds)
    check(ok and r == "250" and end == "550" and str(got).startswith("550"),
          "RMD of the PDS goes through, the member STOR ends 550")

    drop(a, other)
    ok, r, end = held("'%s'" % other, "MKD of the name of a new data set",
                      lambda: reply(f.voidcmd, "MKD '%s'" % other))
    r2 = put(f, "'%s(M)'" % other, old)
    check(ok and r == "257" and end == "550" and r2 == "250" and
          read(a, "'%s(M)'" % other) == old,
          "MKD of the name goes through, the STOR ends 550, the PDS stays")
    quiet(f.quit)
    drop(a, ps, moved, pds, other)


def case_abort(a):
    pds, ps = name(a, "AB"), name(a, "ABS")
    make_pds(a, pds)
    make_ps(a, ps, ["old"])
    for target, nxt in (("'%s(GONE)'" % pds, "'%s(NEXT)'" % pds),
                        ("'%s'" % ps, "'%s'" % ps),
                        ("'%s'" % name(a, "ABN"), "'%s'" % name(a, "ABN"))):
        Upload(a, target, lines_of("GONE", 60)).abort()
        f = connect(a)
        seq_site(f)
        r, took = timed(put, f, nxt, lines_of("NEXT", 30))
        quiet(f.quit)
        check(r == "250" and took < WAIT - 2, "after a client went away on %s "
              "the next upload runs: %s after %.1f s" % (target, r, took))
    drop(a, pds, ps, name(a, "ABN"))


class Silent:
    """An upload of which the client sends a part and then nothing, with the
    data connection left open."""

    def __init__(self, a, target, data, site=None, cwd=None):
        self.f = connect(a)
        if site:
            self.f.voidcmd(site)
        if cwd:
            self.f.cwd(cwd)
        self.sock = self.f.transfercmd("STOR " + target)
        self.sock.sendall(data)
        self.since = time.time()
        self.text, self.took = "", 0.0
        self.thread = threading.Thread(target=self.answer)
        self.thread.start()

    def answer(self):
        try:
            self.text = self.f.voidresp()
        except ftplib.all_errors as e:
            self.text = str(e)
        self.took = time.time() - self.since

    def result(self):
        self.thread.join()
        quiet(self.sock.close)
        quiet(self.f.quit)
        return self.text, self.took


def gave_up(up, what, ends):
    text, took = up.result()
    print("    %s after %.1f s: %s" % (what, took, text))
    check(text.startswith("426") and
          "no data for %d seconds" % SILENCE in text and ends in text,
          "%s of a silent client ends 426 and says why" % what)
    check(SILENCE - 5 < took < SILENCE + 15,
          "%s is given up after %d s: %.1f s" % (what, SILENCE, took))


def case_silent(a):
    pds, slow, new = name(a, "SI"), name(a, "SIS"), name(a, "SIN")
    old, sent = lines_of("OLD", 30), lines_of("HOLD", 60)
    make_pds(a, pds)
    make_ps(a, slow, ["old"])
    drop(a, new)
    f = connect(a)
    put(f, "'%s(KEEP)'" % pds, old)
    quiet(f.quit)

    member = Silent(a, "'%s(KEEP)'" % pds, wire(sent[:50]))
    fresh = Silent(a, "'%s'" % new, wire(sent[:50]), site=(
        "SITE TRACKS PRI=5 SEC=5 RECFM=FB LRECL=80 BLKSIZE=3120"))
    jcl = ["//SILENTJ JOB (1),'SILENT',CLASS=A,MSGCLASS=A",
           "//S1 EXEC PGM=IEFBR14"]
    jes = Silent(a, "SILENT.JCL", wire(jcl), site="SITE FILETYPE=JES")
    ufs = None
    if a.ufsdir:
        ufs = Silent(a, "r520sil.txt", wire(sent[:50]), cwd=a.ufsdir)
    else:
        print("    SKIPPED: the UFS upload, no --ufsdir")

    # sends something every 35 seconds, 70 seconds in all: not silent
    trickled = {}

    def trickle():
        t = connect(a)
        sock = t.transfercmd("STOR '%s'" % slow)
        for i, line in enumerate(sent[:3]):
            if i:
                time.sleep(35)
            quiet(sock.sendall, wire([line]))
        quiet(sock.close)
        trickled["r"] = reply(t.voidresp)
        quiet(t.quit)

    slowly = threading.Thread(target=trickle)
    slowly.start()

    # the next writer of the PDS: 450 while the silent one holds it
    f = connect(a)
    first, r = None, "450"
    while r == "450" and time.time() - member.since < 2 * SILENCE:
        r = put(f, "'%s(NEXT)'" % pds, lines_of("NEXT", 30))
        first = first or r
    took = time.time() - member.since
    quiet(f.quit)
    check(first == "450" and r == "250" and took < SILENCE + 2 * WAIT,
          "the next writer of the PDS is answered %s, then %s %.1f s after "
          "the silence began" % (first, r, took))

    gave_up(member, "STOR of a member", "is incomplete")
    gave_up(fresh, "STOR of a new data set", "was not kept")
    gave_up(jes, "JES submit", "was purged")
    if ufs:
        gave_up(ufs, "UFS STOR", "is incomplete")
        f = connect(a, None)
        f.cwd(a.ufsdir)
        quiet(f.delete, "r520sil.txt")
        quiet(f.quit)

    got = read(a, "'%s(KEEP)'" % pds)
    print("    the member holds %d lines of the %d sent" %
          (0 if isinstance(got, str) else len(got), 50))
    check(not isinstance(got, str) and got == sent[:len(got)],
          "the member holds the front of what was sent, as after a lost "
          "connection")
    check(str(read(a, "'%s'" % new)).startswith("550"),
          "the new data set was not kept")
    slowly.join()
    check(trickled.get("r") == "250" and
          read(a, "'%s'" % slow) == sent[:3],
          "an upload with 35 s between its lines ends 250 and is whole: %s" %
          trickled.get("r"))
    drop(a, pds, slow, new)


def case_full(a):
    dsn = name(a, "FULL")
    make_pds(a, dsn, dirblks=1, pri=2)
    f = connect(a, dsn)
    r, n = "250", 0
    while r == "250" and n < 60:
        r = put(f, "M%03d" % n, ["x"])
        n += 1
        if r != "250":
            break
    check(r == "552", "the full directory answers 552 (SB14) at member %d: %s"
          % (n, r))
    g = connect(a, dsn)
    r2, took = timed(put, g, "M000", lines_of("M000", 20))
    check(r2 == "250" and took < 5, "the next upload into that PDS does not "
          "wait: %s after %.1f s" % (r2, took))
    r3, took = timed(put, f, "ONEMORE", ["x"])
    check(r3 == "552" and took < 5, "a second SB14 is answered at once: %s "
          "after %.1f s" % (r3, took))
    quiet(f.quit)
    quiet(g.quit)
    drop(a, dsn)


def case_abend(a):
    """Needs an FTPD built with -DFTPD_DEBUG_ABEND."""
    pds, new = name(a, "ABD"), name(a, "ABDN")
    make_pds(a, pds)
    drop(a, new)

    f = connect(a)
    if reply(f.voidcmd, "SITE ABEND=SCRATCH") != "200":
        check(False, "abend needs a FTPD_DEBUG_ABEND build")
        return
    target = "'%s(DIES)'" % pds
    r = put(f, target, lines_of("DIES", 30))
    check(r == "451", "ABEND in the middle of a STOR: %s" % r)
    g = connect(a)
    r, took = timed(put, g, target, lines_of("NEXT", 30))
    check(r == "250" and took < 5, "the next upload from another session "
          "does not wait: %s after %.1f s" % (r, took))
    r = put(f, target, lines_of("SAME", 30))
    check(r == "550" or r == "250", "the session that ABENDed goes on: %s" % r)
    quiet(f.quit)
    quiet(g.quit)

    # a new data set: the recovery scratches it, and that ABENDs as well,
    # five seconds later
    f = connect(a)
    f.voidcmd("SITE ABEND=SCRATCH")
    seq_site(f)
    res = {}
    t = threading.Thread(target=lambda: res.update(
        r=put(f, "'%s'" % new, lines_of("DIES", 30))))
    t.start()
    time.sleep(1.5)
    g = connect(a)
    seq_site(g)
    r, took = timed(put, g, "'%s'" % new, lines_of("NEXT", 30))
    t.join()
    check(res.get("r") == "451", "ABEND in the STOR of a new data set: %s" %
          res.get("r"))
    check(r == "250" and 1 < took < WAIT, "a session waiting for it goes on "
          "once the recovery is over, ABEND and all: %s after %.1f s" %
          (r, took))
    check(read(a, "'%s'" % new) == lines_of("NEXT", 30),
          "the data set holds the upload that was waiting")
    quiet(f.quit)
    quiet(g.quit)
    drop(a, pds, new)


def case_instances(a):
    if not a.port2:
        check(False, "instances needs --port2")
        return
    dsn = name(a, "TWO")
    make_pds(a, dsn)
    up = Upload(a, "'%s(HOLD)'" % dsn, lines_of("HOLD", 60))
    f = connect(a, port=a.port2)
    r, took = timed(put, f, "'%s(LATE)'" % dsn, lines_of("LATE", 30))
    quiet(f.quit)
    check(r == "450" and took > WAIT - 1, "the second server waits for the "
          "first one's upload: %s after %.1f s" % (r, took))
    check(up.finish() == "250", "the held upload ends 250")
    load(a, dsn, [(dsn, None), (dsn, a.port2)], "STOR")
    load(a, dsn, [(dsn, None), (dsn, None), (dsn, a.port2), (dsn, a.port2),
                  (dsn, a.port2)], "STOR")
    drop(a, dsn)


def console(a, command):
    return subprocess.run(shlex.split(a.console) + [command],
                          capture_output=True, text=True, timeout=120).stdout


def case_shutdown(a):
    if not a.console:
        check(False, "shutdown needs --console")
        return
    dsn = name(a, "SD")
    make_pds(a, dsn)
    up = Upload(a, "'%s(HOLD)'" % dsn, lines_of("HOLD", 60))
    f = connect(a)
    res = {}
    t = threading.Thread(target=lambda: res.update(
        r=put(f, "'%s(WAIT)'" % dsn, lines_of("WAIT", 30))))
    t.start()
    time.sleep(2)
    t0 = time.time()
    out = console(a, "P FTPD")
    t.join(30)
    check(res.get("r") in ("450", "421"), "the waiting upload is answered at "
          "the shutdown: %s" % res.get("r"))
    ended = False
    for i in range(30):
        time.sleep(1)
        jobs = [l.split()[:1] for l in console(a, "D A,L").splitlines()]
        if ["FTPD"] not in jobs and ["NET"] in jobs:
            ended = True
            break
    check(ended, "P FTPD ended the server, %.0f s" % (time.time() - t0))
    up.abort()
    console(a, "S FTPD")
    time.sleep(5)
    f = connect(a)
    r, took = timed(put, f, "'%s(AFTER)'" % dsn, lines_of("AFTER", 30))
    quiet(f.quit)
    check(r == "250" and took < 5, "after S FTPD the next upload does not "
          "wait: %s after %.1f s" % (r, took))
    got = read(a, "'%s(WAIT)'" % dsn)
    check(isinstance(got, str) and got.startswith("550"),
          "the upload that was waiting wrote nothing")
    drop(a, dsn)


CASES = ["pds", "pdsappe", "alias", "member", "seq", "appeseq", "newseq",
         "wait", "pending", "abort", "silent", "full", "abend", "instances",
         "shutdown"]
NOT_BY_DEFAULT = ("full", "abend", "instances", "shutdown")


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--host", required=True)
    p.add_argument("--port", type=int, default=2121)
    p.add_argument("--port2", type=int)
    p.add_argument("--user", required=True)
    p.add_argument("--pass", dest="password", required=True)
    p.add_argument("--only", default=",".join(
        c for c in CASES if c not in NOT_BY_DEFAULT))
    p.add_argument("--members", type=int, default=25)
    p.add_argument("--lines", type=int, default=150)
    p.add_argument("--iterations", type=int, default=20)
    p.add_argument("--console")
    p.add_argument("--ufsdir")
    a = p.parse_args()

    try:
        f = connect(a)
        print(f.getwelcome())
        quiet(f.quit)
    except (OSError,) + ftplib.all_errors as e:
        print("could not run: %s" % e)
        return 2
    for case in a.only.split(","):
        print("=== " + case)
        try:
            globals()["case_" + case](a)
        except (OSError,) + ftplib.all_errors as e:
            check(False, "%s broke off: %r" % (case, e))
    print("%d PASS, %d FAIL" % (PASSED[0], len(FAILED)))
    for t in FAILED:
        print("  - " + t)
    return 1 if FAILED else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(line_buffering=True)
    sys.exit(main())
