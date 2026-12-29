#ifndef FTPD_CFG_H
#define FTPD_CFG_H
/*
** FTPD Configuration
*/

#include "ftpd#adr.h"               /* address parameter parsing     */

/* Largest space quantity SVC 99 can carry: DALPRIME / DALSECND / DALDIR
** are 3-byte binary fields, so 2^24-1 units.  Same ceiling z/OS documents
** for SITE PRIMARY / SECONDARY (1-16777215).                          */
#define FTPD_SPACE_MAX      16777215

/* Longest retention SITE RETPD takes: the z/OS FTP limit. */
#define FTPD_RETPD_MAX      9999

/* The ceiling on SITE RETPD when FTPDPRM has no MAXRETPD: a year. */
#define FTPD_MAXRETPD_DEFAULT 365

/* --- Server configuration --- */
/*
** The three address fields below are all written by ftpd_adr_parse(), so
** they hold either the literal "ANY" or a validated dotted quad -- never a
** value the socket layer would have to guess about.  What ANY means is per
** field, see the comments.
*/
typedef struct ftpd_config {
    /* Network */
    int             port;           /* listen port (default 21)      */
    char            bind_ip[FTPD_ADR_SIZE];
                                    /* control listener bind address,
                                    ** SRVBIND (alias SRVIP).
                                    ** "ANY" = 0.0.0.0                */
    int             bind_ip_alias;  /* 1 = set through the old SRVIP
                                    ** spelling; the CONFIG dump says so */
    char            pasv_addr[FTPD_ADR_SIZE];
                                    /* address the client is told to
                                    ** connect to, PASVADR.  "ANY" =
                                    ** take it from the control
                                    ** connection, per session        */
    char            pasv_bind[FTPD_ADR_SIZE];
                                    /* passive listener bind address,
                                    ** PASVBIND.  "ANY" = 0.0.0.0.
                                    ** NOT the same as pasv_addr: this
                                    ** is where FTPD listens, that is
                                    ** what the client is told to
                                    ** connect to                     */
    int             pasv_lo;        /* PASV port range low           */
    int             pasv_hi;        /* PASV port range high          */
    int             bind_tries;     /* BINDTRIES: how many times to
                                    ** retry a bind() that failed for
                                    ** a reason waiting can fix       */
    int             bind_wait;      /* BINDWAIT: seconds between those
                                    ** retries.  Both matter more since
                                    ** a bind that never succeeds ends
                                    ** the STC (#111) instead of
                                    ** leaving it idle                */
    /* Limits */
    int             max_sessions;   /* max concurrent sessions       */
    int             idle_timeout;   /* idle timeout in seconds       */
    char            banner[80];     /* custom 220 banner text        */
    int             max_retpd;      /* MAXRETPD: the most days SITE
                                    ** RETPD may ask for, 0..9999.
                                    ** 0 = no retention at all        */

    /* Security */
    int             sslproxy;       /* 1 = acknowledge PBSZ/PROT with
                                    ** 200 although FTPD encrypts
                                    ** nothing.  Only correct behind a
                                    ** TLS terminating proxy -- see
                                    ** SSLPROXY in the sample config  */
    int             listfilter;     /* LISTFILTER: 1 = LIST and NLST
                                    ** show only the data sets the user
                                    ** may read, 0 = every name        */

    /* Default allocation parameters.
    **
    ** These are the values a session starts with; SITE overrides them for
    ** the rest of that session.  The keys are named after the z/OS FTP.DATA
    ** statements they mirror (RECFM, LRECL, BLKSIZE, PRIMARY, SECONDARY,
    ** SPACETYPE, UNIT, VOLUME) with the DEF prefix FTPD has always used.  */
    struct {
        char        recfm[4];
        int         lrecl;
        int         blksize;
        int         primary;        /* DEFPRIMARY,   1..FTPD_SPACE_MAX  */
        int         secondary;      /* DEFSECONDARY, 0..FTPD_SPACE_MAX;
                                    ** 0 legitimately means "no secondary
                                    ** extents", as on z/OS             */
        char        spacetype[4];   /* DEFSPACETYPE: "TRK", "CYL" or
                                    ** "BLK".  BLK measures the space in
                                    ** units of BLKSIZE, so it needs a
                                    ** non-zero block size to mean
                                    ** anything -- see ftpdcfg_load()   */
        char        unit[5];
        char        volume[7];
        int         directory;      /* DEFDIRECTORY, 1..FTPD_SPACE_MAX:
                                    ** directory blocks of a new PDS   */
    } defaults;

    /* Lines of DD:FTPDPRM that name a setting FTPD no longer has (AUTHUSER,
    ** JESINTERFACELEVEL, "VOLSER,UNIT" volume lines) and were skipped */
    int             ignored;
} ftpd_config_t;

/*
** Load configuration from DD:FTPDPRM.
** If the DD is not allocated, defaults are used (returns 0).
*/
int ftpdcfg_load(ftpd_config_t *cfg)                        asm("FTPCFGLD");

/*
** Set default values in config structure.
*/
void ftpdcfg_defaults(ftpd_config_t *cfg)                   asm("FTPCFGDF");

/*
** Is this volume serial mounted and online?  Optionally returns its device
** type (0x3350, 0x3380, 0x3390) in *dasdtype.
**
** One UCB scan.  The reason it exists is not tidiness: SVC 99 asked to
** allocate on a volume that is not mounted does not fail, it asks the
** OPERATOR (IEF238D) and waits -- measured on mvsdev 2026-09-13, where a
** client's SITE VOLUME= of a nonexistent volume hung its session and left a
** WTOR on the console.  Every path that lets someone name a volume has to
** check it first.
*/
int ftpdcfg_volume_online(const char *volser, unsigned short *dasdtype)
                                                           asm("FTPCFGVO");

/*
** Dump configuration to log (for CONFIG console command).
*/
void ftpdcfg_dump(const ftpd_config_t *cfg)                 asm("FTPCFGDP");

#endif /* FTPD_CFG_H */
