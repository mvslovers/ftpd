#ifndef FTPD_URC_H
#define FTPD_URC_H
/*
** FTPD UFSD Return Code Mapping
**
** Free of project and MVS headers on purpose: the mapping is pure, and a
** host unit test can link it (test/tstuer.c).
*/

/*
** The return codes UFSD 2.0 adds to ufsdrc.h.  A build against libufs 1.x
** (the range of mbt.toml until a UFSD 2.0 pre-release is tagged) has headers
** without them; the values are what UFSD puts on the wire and do not change.
*/
#ifndef UFSD_RC_LOOP
#define UFSD_RC_LOOP        76
#endif
#ifndef UFSD_RC_XDEV
#define UFSD_RC_XDEV        80
#endif
#ifndef UFSD_RC_PERM
#define UFSD_RC_PERM        84
#endif
#ifndef UFSD_RC_MLINK
#define UFSD_RC_MLINK       88
#endif
#ifndef UFSD_RC_BUSY
#define UFSD_RC_BUSY        92
#endif
#ifndef UFSD_RC_WOULDBLOCK
#define UFSD_RC_WOULDBLOCK  96
#endif

/*
** Map UFSD return code to FTP reply code.
*/
int ftpd_ufs_rc_to_ftp(int ufsd_rc)                        asm("FTPUFRC");

/*
** Get human-readable error message for UFSD return code.
*/
const char *ftpd_ufs_rc_message(int ufsd_rc)                asm("FTPUFMSG");

/*
** The text of the refusal when ufs_setuser() failed (#465).  rc is what it
** returned: a UFSD return code, or -1 when the call did not get through.  The
** text never says why the service is unreachable: a stopped UFSD and one of
** another release look the same to the client.
*/
const char *ftpd_ufs_setuser_message(int setuser_rc)       asm("FTPUFSUM");

#endif /* FTPD_URC_H */
