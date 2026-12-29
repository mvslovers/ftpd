#ifndef FTPD_LCK_H
#define FTPD_LCK_H
/*
** FTPD Data Set Lock
**
** One ENQ per data set around everything FTPD does to change its content or
** a member of it: STOR, APPE, DELE and RNTO of a member (ftpd#520, ftpd#526).
** Sessions are tasks of one address space, and neither DISP=OLD nor the
** SYSDSN ENQ keeps two tasks of one job apart: two OPENs for output on one
** data set write over each other while both report success.
**
** The ENQ is an interface between programs.  Another program that writes
** the same data set takes it the same way, so none of this changes alone:
**
**   QNAME   MVSLDSW (with a trailing blank)
**   RNAME   44 characters, the real data set name (ftpd#rnm.h)
**   kind    exclusive, SCOPE=SYSTEM
**   wait    RET=USE only, every 100 ms, for at most 10 seconds -- nobody
**           queues for it, so no side overtakes the other
**
** ORDER, load-bearing for deadlock freedom: take the data set lock first,
** then open an identity window (ftpd_acee_enter(), ftpd#aut.h).  Never wait
** for it inside a window or with a DD allocated: the holder needs the window
** to get on.
**
** Asking every 100 ms alone would starve: a session that has just released
** the lock asks again at once and gets there before one that sleeps.  So the
** sessions of one server wait in line, in server->lck_queue, and only the
** one waiting longest for a data set asks for it.  The line is inside FTPD;
** the ENQ is used as above, and another program is not behind anybody.
**
** A task holds at most one of them.  It is named in the session, so that
** ABEND recovery can release it: the worker task lives on, and MVS releases
** an ENQ only when its task ends.
*/

#define FTPD_LCK_QNAME      "MVSLDSW "
#define FTPD_LCK_SECONDS    10

enum ftpd_lck_rc {
    FTPD_LCK_HELD = 0,      /* the caller has the data set              */
    FTPD_LCK_BUSY,          /* somebody else had it for 10 seconds      */
    FTPD_LCK_STOPPING,      /* FTPD is stopping, not waited any longer  */
    FTPD_LCK_FAILED         /* no usable name, or ENQ refused           */
};

/*
** Take the lock of data set 'dsn', the real name and no member.
** Returns an enum ftpd_lck_rc; only FTPD_LCK_HELD leaves something to
** release.
*/
int ftpd_lck_acquire(ftpd_session_t *sess, const char *dsn) asm("FTPLCKAQ");

/*
** Release the lock the session holds.  Does nothing when it holds none, and
** is safe in recovery: DEQ RET=HAVE does not ABEND.
*/
void ftpd_lck_release(ftpd_session_t *sess)                 asm("FTPLCKRL");

#endif /* FTPD_LCK_H */
