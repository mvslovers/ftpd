#ifndef FTPD_MVS_H
#define FTPD_MVS_H
/*
** FTPD MVS Dataset Operations
**
** Catalog-based dataset access using libc370 functions:
** __listds(), __listpd(), __locate(), __dscbdv()
*/
#include <mvs/dslist.h>
#include <mvs/dscb.h>

/*
** Resolve CWD path.
** Quoted ('DSN') = absolute. Unquoted = relative to HLQ.
** Sets sess->mvs_cwd. Returns 0 on success, -1 on error.
*/
int ftpd_mvs_cwd(ftpd_session_t *sess, const char *arg)
                                                    asm("FTPMVCWD");

/*
** CDUP — remove last qualifier from CWD.
** SYS1.MACLIB. → SYS1.
*/
int ftpd_mvs_cdup(ftpd_session_t *sess)             asm("FTPMVCDU");

/*
** Check if a dataset name refers to a PDS.
** Uses __locate() + __dscbdv() to read DSORG.
** Returns 1 if PDS, 0 if not, -1 on error.
*/
int ftpd_mvs_is_pds(const char *dsn)               asm("FTPMVPDS");

/*
** List datasets matching the current CWD prefix.
** Sends formatted listing on the data connection.
** Returns 0 on success, -1 on error.
*/
int ftpd_mvs_list(ftpd_session_t *sess, const char *arg, int nlst)
                                                    asm("FTPMVLST");

/*
** RETR — send dataset/member to client via data connection.
*/
int ftpd_mvs_retr(ftpd_session_t *sess, const char *arg)
                                                    asm("FTPMVRET");

/*
** STOR — receive data from client, write to dataset/member.
*/
int ftpd_mvs_stor(ftpd_session_t *sess, const char *arg)
                                                    asm("FTPMVSTO");

/*
** APPE — append data to an existing sequential dataset; a dataset or member
** that does not exist yet is created, as STOR creates it.
** Exception: APPE to an existing PDS member answers 550 and changes nothing
** (BPAM cannot extend a member in place; waits for libc370#204).  APPE to a
** PDS named without a member answers 550 as well.
*/
int ftpd_mvs_appe(ftpd_session_t *sess, const char *arg)
                                                    asm("FTPMVAPP");

/*
** DELE — delete dataset or PDS member.
*/
int ftpd_mvs_dele(ftpd_session_t *sess, const char *arg)
                                                    asm("FTPMVDEL");

/*
** MKD — create a new PDS.
*/
int ftpd_mvs_mkd(ftpd_session_t *sess, const char *arg)
                                                    asm("FTPMVMKD");

/*
** RMD — remove (scratch) a PDS.
*/
int ftpd_mvs_rmd(ftpd_session_t *sess, const char *arg)
                                                    asm("FTPMVRMD");

/*
** RNFR — store rename source, check existence.
*/
int ftpd_mvs_rnfr(ftpd_session_t *sess, const char *arg)
                                                    asm("FTPMVRNF");

/*
** RNTO — execute rename from rnfr_path to new name.
*/
int ftpd_mvs_rnto(ftpd_session_t *sess, const char *arg)
                                                    asm("FTPMVRNT");

/*
** The DCB attributes SITE DCBDSN takes from a model data set.
** recfm is the string SITE RECFM would take (F, FB, V, VB, U, with A for
** ASA control characters).  note is empty, or names a model attribute that
** could not be carried over (spanned, track overflow, machine control).
*/
typedef struct ftpd_dcbmodel {
    char    recfm[4];
    int     lrecl;
    int     blksize;
    char    note[96];
} ftpd_dcbmodel_t;

/*
** Read RECFM, LRECL and BLKSIZE from the Format-1 DSCB of the cataloged data
** set dsn (a plain, fully qualified name).  READ access is checked first,
** against the session's identity.  Sends no reply.
**
** Returns 0 and fills *m, or -1 and fills err with the reason in words:
** access denied, not cataloged, no readable DSCB, or no RECFM recorded.
*/
int ftpd_mvs_dcbmodel(ftpd_session_t *sess, const char *dsn,
                      ftpd_dcbmodel_t *m, char *err, int errsz)
                                                    asm("FTPMVDCM");

/*
** Scratch a data set a failed transfer created, under the session's
** identity.  Sends no reply -- the caller has its own to send -- and logs
** the outcome for the operator.
**
** The caller MUST have released the transfer's FILE first: this opens an
** identity window, and ftpd#aut.h forbids entering one while a data set
** ENQ is held.
**
** Returns 0 when the data set is gone, non-zero otherwise.
*/
int ftpd_mvs_scratch(ftpd_session_t *sess, const char *dsn)
                                                    asm("FTPMVSCR");

/*
** Release the DD in sess->cur_dd, if there is one.  ABEND recovery calls
** it after the transfer's FILE is gone.
*/
void ftpd_mvs_free_dd(ftpd_session_t *sess)         asm("FTPMVFDD");

/*
** Release the work area in sess->cat_area, if there is one.  A data set
** listing calls it when the catalog search is over, ABEND recovery when the
** search never returned.
*/
void ftpd_mvs_free_cat(ftpd_session_t *sess)        asm("FTPMVFCT");

#endif /* FTPD_MVS_H */
