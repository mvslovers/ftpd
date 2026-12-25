#ifndef FTPD_URC_H
#define FTPD_URC_H
/*
** FTPD UFSD Return Code Mapping
**
** Free of project and MVS headers on purpose: the mapping is pure, and a
** host unit test can link it (test/tstuer.c).
*/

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
