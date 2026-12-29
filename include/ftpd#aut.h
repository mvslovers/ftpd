#ifndef FTPD_AUT_H
#define FTPD_AUT_H
/*
** FTPD Authentication via RAKF (libc370 racf module)
*/

/*
** Authenticate user via RAKF.
** Called from the PASS command handler.
**
** - Answers 530 at once, without calling RACF, when the server is not
**   APF-authorized (server->authorized): racf_login() would ABEND S047.
**   The attempt does not count towards the 3 failed logins.
** - Calls racf_login() to verify userid/password
** - Checks FACILITY class resource FTPAUTH for authorization
** - Sets session state (authenticated, hlq, mvs_cwd, acee)
** - Sends FTP reply (230 on success, 530 on failure)
** - After 3 failed attempts, closes the connection
**
** Returns 0 to continue the session, -1 to close it.
*/
int ftpd_auth_pass(ftpd_session_t *sess, const char *password)
                                                    asm("FTPAUTPS");

/*
** Check once that the security system verifies userids.
**
** Logs in with a userid and password that cannot be valid.  A refusal (RC 28
** on RAKF) is the expected answer.  If the login is accepted, the security
** check of this server is not working, and every login is refused
** afterwards (server->open_security).
**
** racf_login() reports an accepted login either as an ACEE or, since libc370
** 2.28.0, as NULL with RC 8 when the ACEE is not the one of the user asked
** for.  ftpd_probe_accepted() (ftpd#prb.h) reads both as accepted.
**
** Does nothing when the server is not APF authorized (racf_login() would
** ABEND S047; every PASS is refused anyway).  Called once, from
** initialize(), before the first client is served.
**
** Returns 1 when the check login was accepted (and sets
** server->open_security), 0 otherwise.
*/
int ftpd_auth_probe(ftpd_server_t *server)          asm("FTPAUTPB");

/* racf_auth() return code: no profile covers the resource.  SAF calls this
** "resource not protected"; it is an ALLOW, not a denial — the same answer
** data set OPEN, IDCAMS and the catalog act on. */
#define FTPD_RACF_NOTPROT       4

/*
** True if a racf_auth() return code means the access may proceed: 0 (a
** profile permits it) or 4 (no profile covers the resource).  Everything
** else — 8 and up — is a refusal.
**
** Testing rc != 0 alone is wrong and was only ever harmless by accident:
** libc370 set RACHECK flag byte 0x10 believing it meant LOG=NONE, when it
** is DSTYPE=V, and with that flag RAKF answered 0 where it should answer 4.
** With the flag corrected (libc370 #63) the 4 becomes visible, so both call
** sites must accept it or every unprotected resource turns into a denial —
** for FACILITY/FTPAUTH that means refusing every login on a system without
** that profile, which docs/FTPD_RAKF_SETUP.md §3.4 documents as allowed.
*/
int ftpd_racf_allowed(int rc)                       asm("FTPRACOK");

/*
** Identity switch around MVS services that must authorize against the
** logged-in user (dataset OPEN, SVC 99, IDCAMS, JES internal reader).
**
** racf_set_acee() writes ASXBSENV, which is ADDRESS-SPACE-wide, while FTPD
** runs one TCB per session.  Enter sets the session's ACEE; leave restores
** the STC identity captured at startup — never the value observed on entry.
** Restoring an observed value lets a worker inherit a concurrent session's
** ACEE and leave it in ASXBSENV after both sides "restored" (#64); the AS
** then rests on a user ACEE, and that user's racf_logout() clears ASXBSENV
** to zero — which RAKF treats as "access permitted" (ICHSFR00: no ACEE ->
** RACHGOOD).  Restoring a constant makes both states unreachable.
**
** Enter also takes an ENQ on server->acee_lock, so only one window is open
** in the address space at a time (#79).  One field cannot hold two
** identities: without it, a worker dispatching inside another session's
** window authorizes as that session's user, which for a pre-checked
** operation means a spurious denial — S913 out of OPEN, i.e. an ABEND and
** a recovery, for what should be a wait of a few milliseconds.
**
** INVARIANT, load-bearing for deadlock freedom: a session must not enter a
** window while holding a data set ENQ (an open DCB or an allocated DD).
** Every window today opens or allocates INSIDE itself and releases before
** the next one — RETR/STOR fopen and then transfer outside the window, MKD
** frees its DD right after, DELE/RMD/RNTO hold nothing.  So a worker inside
** a window never waits on a resource another worker can only release after
** acquiring this ENQ.  Keep it that way: a window opened around an already
** open data set can deadlock the address space.
**
** The same holds for the data set lock of ftpd#lck.h: it is taken before a
** window is entered and before a DD is allocated, and it is never waited for
** inside a window or with a DD allocated.  The one holding it may need a
** window to get done.
**
** ONE EXCEPTION to the rule on data sets: store_close() in ftpd#mvs.c
** releases the DD of a PDS member that STOR or APPE has written inside a
** window, so the DD is allocated -- the data set ENQ is held -- while the
** window is entered.  It has to be in a window: releasing it makes MVS check catalog access against ASXBSENV,
** which under the STC identity ends in RAKF000A (#123).  No DCB is open at
** that point, and the only service in the window is the unallocation.  It
** does not deadlock because the data set ENQ belongs to the job, not to the
** task: the session that owns the window is never made to wait for it.
** Do not take this as a reason to open a window around an open data set.
**
** store_close() holds the data set lock at that point, which is the order
** above: it was taken before the window, is not waited for inside it, and
** is released only after the DD.  Recovery from an ABEND releases the DD
** before the lock as well.
**
** Both are no-ops for an unauthenticated session (sess->acee == NULL), and
** must be used in matched pairs around the shortest possible window.  They
** must NOT nest: the ENQ is not recursive, so an inner leave() would end
** the outer window's exclusivity.
*/
void ftpd_acee_enter(ftpd_session_t *sess)          asm("FTPACEEN");
void ftpd_acee_leave(ftpd_session_t *sess)          asm("FTPACELV");

/*
** ABEND recovery: restore the STC identity only if this task holds the
** window's ENQ.  Does not release it.
*/
void ftpd_acee_restore(ftpd_server_t *server)       asm("FTPACERS");

#ifdef FTPD_DEBUG_ABEND
/* "NONE", "STC", "OWN" or "OTHER": whose ACEE ASXBSENV holds. */
const char *ftpd_debug_identity(ftpd_session_t *sess)  asm("FTPDBGID");
#endif

#endif /* FTPD_AUT_H */
