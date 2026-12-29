#ifndef FTPD_SES_H
#define FTPD_SES_H
/*
** FTPD Session Management
*/
#include "ftpd#xlt.h"
#include "ftpd#jwn.h"
#include "ftpd#lin.h"
#include "ftpd#rnm.h"

/* Forward declaration — full definition in libufs.h */
struct libufs_ufs;
struct libufs_file;

/* --- Session structure --- */
struct ftpd_session {
    char            eye[8];         /* eye catcher                   */
#define FTPD_SES_EYE "*FTSES*"

    /* Sockets */
    int             ctrl_sock;      /* control connection socket     */
    int             ctrl_dead;      /* 1 = control write failed      */
    int             data_sock;      /* data connection socket        */
    int             pasv_sock;      /* passive listen socket         */

    /* Data connection target (PORT mode) */
    unsigned        data_addr;      /* client IP for PORT            */
    int             data_port;      /* client port for PORT          */
    int             data_mode;      /* DATA_NONE, DATA_PORT, DATA_PASV */

    /* State */
    int             state;          /* session state                 */
    int             filetype;       /* FT_SEQ or FT_JES             */
    int             fsmode;         /* FS_MVS or FS_UFS             */
    int             prev_fsmode;    /* saved fsmode during JES mode  */
    char            type;           /* 'A','E','I' transfer type     */
    char            stru;           /* 'F','R' structure             */

    /* Authentication */
    char            user[9];        /* userid (8 chars + null)       */
    char            pass[9];        /* password (for JES USER= inj.) */
    int             authenticated;  /* login complete flag            */
    int             auth_attempts;  /* failed login attempts          */
    ACEE            *acee;          /* RACF ACEE pointer             */

    /* MVS context */
    char            hlq[45];        /* high-level qualifier/prefix   */
    char            mvs_cwd[45];    /* current MVS "directory"       */
    int             in_pds;         /* 1 = CWD is inside a PDS       */
    char            pds_name[45];   /* PDS dataset name when in_pds  */

    /* UFS context */
    struct libufs_ufs *ufs;         /* UFSD session handle (lazy)    */
    char            ufs_cwd[256];   /* current UFS path              */

    /* JES context */
    char            jes_owner[9];   /* JESOWNER filter               */
    char            jes_jobname[9]; /* JESJOBNAME filter             */
    char            jes_status[8];  /* JESSTATUS filter              */
    ftpd_jwn_sess_t jwn;            /* spool refusals of this session */

    /* SITE allocation defaults */
    ftpd_alloc_t    alloc;

    /* EPSV ALL lock (RFC 2428) */
    int             epsv_all;       /* 1 = EPSV ALL active           */

    /* Transfer modifiers (SITE toggles) */
    int             trailing;       /* SITE TRAILING (0=keep blanks) */
    int             truncate;       /* SITE TRUNCATE                 */

    /* Transfer state */
    long            rest_offset;    /* REST restart offset           */
    char            rnfr_path[46];  /* RNFR pending rename source    */

    int             data_failed;    /* ftpd_data_send() or _recv()
                                    ** gave up on the data connection, the
                                    ** value says why (ftpd#dat.c);
                                    ** ftpd_data_open() clears it       */
    int             *data_errno;    /* &errno of the transferring task,
                                    ** set by ftpd_data_open()          */
    char            xfer_name[64];  /* data set or file of the transfer
                                    ** in flight, "" otherwise: what
                                    ** FTPD096E names when a session does
                                    ** not end at a shutdown            */

    /* Command buffer */
    char            cmd[FTPD_MAX_CMD_LEN]; /* current command line   */
    ftpd_line_t     line;           /* command line being assembled   */
    int             dispatch_rc;    /* rc stashed by the try()-wrapped
                                    ** command dispatch (try() itself
                                    ** returns the ABEND code, not the
                                    ** handler's rc)                   */

    /* In-flight resources released by ABEND recovery */
    FILE            *cur_file;      /* open dataset FILE* during a
                                    ** RETR/STOR/APPE transfer; NULL
                                    ** otherwise. fclose() releases the
                                    ** DCB + fopen's dynalloc DD.       */
    char            cur_dd[9];      /* DD that alloc_existing()
                                    ** (ftpd#mvs.c) made and no FILE
                                    ** owns yet, "" otherwise.  Once a
                                    ** FILE is open on it, the FILE
                                    ** releases it at CLOSE.             */
    unsigned char   *cat_area;      /* work area of the catalog search
                                    ** of a LIST/NLST in flight, NULL
                                    ** otherwise; ftpd_mvs_free_cat()  */
    char            lock_rname[FTPD_RNM_LEN + 1];
                                    /* RNAME of the data set lock this
                                    ** session holds (ftpd#lck.h), ""
                                    ** otherwise.  Recovery releases it
                                    ** last, after the scratch.          */
    int             lock_held;      /* the ENQ of lock_rname is had; 0
                                    ** while the session waits for it   */
    ftpd_session_t  *lck_next;      /* next in server->lck_queue        */
    struct libufs_file *cur_ufs_file; /* open UFSD file during a UFS
                                    ** RETR/STOR transfer; NULL else.
                                    ** ufs_fclose() releases it.        */
    char            cur_new_dsn[FTPD_MAX_DSN_LEN + 1];
                                    /* data set THIS STOR created for the
                                    ** transfer in flight, "" otherwise.
                                    ** Scratched after an ABEND: the
                                    ** allocation is DISP=(NEW,CATLG,
                                    ** DELETE), but the DD is freed before
                                    ** the transfer starts, so nothing
                                    ** performs that conditional
                                    ** disposition and the partial data
                                    ** set stays catalogued -- after which
                                    ** every retry finds ds_exists, skips
                                    ** the allocation, and fails
                                    ** identically (#129).  Lives here and
                                    ** not on the stack because the
                                    ** ABEND unwinds every frame below
                                    ** try().                           */
#ifdef FTPD_DEBUG_ABEND
    int             debug_abend_xfer; /* armed by SITE ABEND=XFER: the
                                    ** next MVS RETR ABENDs mid-transfer
                                    ** (cur_file set, data conn open) —
                                    ** debug builds only.               */
    int             debug_hold;     /* SITE ABEND=HOLD: hold the next
                                    ** identity window open             */
    int             debug_abend_stor;    /* SITE ABEND=SCRATCH: ABEND
                                    ** the next STOR mid-transfer ...   */
    int             debug_abend_scratch; /* ... and the scratch of the
                                    ** data set it created              */
    int             debug_abend_reset;   /* SITE ABEND=KEEP: ABEND the
                                    ** identity reset at session end    */
#endif

    /* Idle tracking (heap — immune to SVC stack corruption) */
    time_t          idle_start;     /* getline idle timer start       */

    /* Statistics */
    long            bytes_sent;
    long            bytes_recv;
    int             xfer_count;

    /* Back-pointer to server */
    ftpd_server_t   *server;
};

/*
** Allocate and initialize a new session.
** Returns NULL on failure.
*/
ftpd_session_t *ftpd_session_new(ftpd_server_t *server, int sock)
                                                            asm("FTPSESNW");

/*
** Hand a new session to the worker pool.
** Returns 0 when it was queued; the worker owns the session from then on.
** Returns -1 when the pool refused it (manager quiescing or stopped, no
** storage for the queue element): the client gets 421, and the session and
** its control socket are released here -- the caller must not touch sess.
*/
int ftpd_session_queue(ftpd_server_t *server, ftpd_session_t *sess)
                                                            asm("FTPSESQU");

/*
** Main session loop (thread entry point).
** Runs the command-response loop until QUIT or error.
*/
int ftpd_session_run(void *udata, CTHDWORK *work)           asm("FTPSESRN");

/*
** Free session resources.
*/
void ftpd_session_free(ftpd_session_t *sess)                asm("FTPSESFR");

/*
** Write raw bytes to the control connection.  The buffer must already
** be in ASCII.  Short writes are completed; any failure closes the
** session (see ftpd_session_reply()).
** Returns 0 when everything was written, -1 otherwise.
*/
int ftpd_session_send(ftpd_session_t *sess,
                      const char *buf, int len)             asm("FTPSESSD");

/*
** Send an FTP reply on the control connection.
** Message is in EBCDIC internally, translated to ASCII before sending.
** A failed write marks the session closing; callers that ignore the
** return value still terminate, because the command loop tests state.
** Returns 0 when the reply was written, -1 otherwise.
*/
int ftpd_session_reply(ftpd_session_t *sess, int code,
                       const char *fmt, ...)                asm("FTPSESRP");

/*
** Send a multi-line FTP reply.
** First line uses "code-" prefix, last line uses "code " prefix.
*/
int ftpd_session_reply_multi(ftpd_session_t *sess, int code,
                             const char *first,
                             const char *last)              asm("FTPSESRM");

/*
** Read one command line from the control connection.
** ASCII -> EBCDIC translation is performed.
** Returns length of command, or -1 on error/disconnect.
*/
int ftpd_session_getline(ftpd_session_t *sess)              asm("FTPSESGL");

#endif /* FTPD_SES_H */
