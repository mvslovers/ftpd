/*
** FTPD Configuration Parser
**
** Reads key=value configuration from DD:FTPDPRM (the FTPDPRM DD card
** in the STC JCL procedure). Supports comments (#).
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include <mvs/dslist.h>             /* __listvl(), __freevl() */

#include "ftpd#cfg.h"
#include "ftpd#log.h"
#include "ftpd#ret.h"

/* --------------------------------------------------------------------
** Default configuration values
** ----------------------------------------------------------------- */
void
ftpdcfg_defaults(ftpd_config_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));

    /* Network */
    cfg->port = 2121;
    strcpy(cfg->bind_ip, "ANY");    /* listen on every address       */
    cfg->bind_ip_alias = 0;
    strcpy(cfg->pasv_addr, "ANY");  /* advertise the address the client
                                    ** reached us on -- a literal default
                                    ** cannot be right for every client */
    strcpy(cfg->pasv_bind, "ANY");  /* bind every address, as before */
    cfg->pasv_lo = 22000;
    cfg->pasv_hi = 22200;
    /* 15 seconds of patience, not HTTPD's 100.  HTTPD's number predates a
    ** stale port sweep: there, a repeated bind was the only defence against
    ** a port a dead instance still held.  Here close_stale_port() has
    ** already cleared that case before the retry loop is reached (#109), so
    ** what still answers EADDRINUSE afterwards is most likely a LIVE foreign
    ** listener -- and waiting on one does not help, it does not go away.
    **
    ** The cost of waiting also changed: since #111 a bind that never
    ** succeeds ends the STC, so the operator who typed /S and is watching
    ** the console waits out the whole budget for a verdict.  15 seconds
    ** covers TIME_WAIT and a tight restart; a failed start is recognisable
    ** as one while someone is still looking at it.
    **
    ** The one case that wants far more patience is EADDRNOTAVAIL early in an
    ** IPL, and that is what raising BINDTRIES is for. */
    cfg->bind_tries = 3;
    cfg->bind_wait = 5;
    /* Limits */
    cfg->max_sessions = 10;
    cfg->idle_timeout = 300;
    strcpy(cfg->banner, "MVS 3.8j FTPD Server");
    /* Finite on purpose: with no ceiling any authenticated user can create
    ** data sets that only the operator can remove (#201).  A year is long
    ** enough for what a file transfer is retained for, and far below the
    ** 9999 days SITE RETPD would take. */
    cfg->max_retpd = FTPD_MAXRETPD_DEFAULT;

    /* Security */
    cfg->sslproxy = 0;              /* off: PBSZ/PROT stay unimplemented */
    cfg->listfilter = 1;            /* on: a name is information, too */

    /* Default allocation parameters.
    ** TRK(10,5) is what every session used to get hardcoded (#100); keeping
    ** it as the shipped default means an upgrade changes nothing until an
    ** administrator sets DEFPRIMARY/DEFSECONDARY/DEFSPACETYPE.  It also caps
    ** an upload at 85 tracks -- 10 plus 15 secondary extents -- which is
    ** exactly why the keys exist. */
    strcpy(cfg->defaults.recfm, "FB");
    cfg->defaults.lrecl = 80;
    cfg->defaults.blksize = 3120;
    cfg->defaults.primary = 10;
    cfg->defaults.secondary = 5;
    cfg->defaults.directory = 10;   /* what MKD allocated hardcoded (#130) */
    strcpy(cfg->defaults.spacetype, "TRK");
    /* Empty means "let the system choose", which is what FTPD has always
    ** done in practice: until #133 neither of these reached SVC 99 at all,
    ** so the shipped 3390/PUB001 described a placement that never happened.
    ** Starting to honour them had to come with a default that changes
    ** nothing for an installation that never set them. */
    cfg->defaults.unit[0] = '\0';
    cfg->defaults.volume[0] = '\0';

    cfg->ignored = 0;
}

/* --------------------------------------------------------------------
** Trim leading and trailing whitespace in place.
** Returns pointer to the trimmed string (within the original buffer).
** ----------------------------------------------------------------- */
static char *
trim(char *s)
{
    char *end;

    while (*s == ' ' || *s == '\t')
        s++;
    if (*s == '\0')
        return s;

    end = s + strlen(s) - 1;
    while (end > s && (*end == ' ' || *end == '\t' || *end == '\n' ||
           *end == '\r'))
        *end-- = '\0';

    return s;
}

/* --------------------------------------------------------------------
** Settings that have no effect.
**
** AUTHUSER, JESINTERFACELEVEL and the "VOLSER,UNIT" volume lines were read
** into the configuration and never looked at again (#207).  Reading them
** without a word let an installation believe it had restricted who may
** terminate the server, or scoped the JES interface, or told FTPD which
** volumes to scan.  They are still recognised -- so an old FTPDPRM keeps
** loading -- but each one is reported, and ftpdcfg_load() adds up the count
** in a console message.
** ----------------------------------------------------------------- */
static void
ignore_setting(ftpd_config_t *cfg, const char *what)
{
    ftpd_log(LOG_WARN, "%s: %s has no effect in this release and is "
             "ignored", __func__, what);
    cfg->ignored++;
}

/* --------------------------------------------------------------------
** Is this a "VOLSER,UNIT  comment" volume line (the old DASD table)?
** Returns 1 if it looks like one, 0 if not.  Nothing is stored: FTPD scans
** the VTOCs of the volumes the catalog and the UCBs name, not a table from
** the configuration.
** ----------------------------------------------------------------- */
static int
is_volume_line(const char *line)
{
    const char *p;
    int i;

    /* Volume lines start with a letter and contain a comma */
    if (!isalpha((unsigned char)line[0]))
        return 0;

    p = strchr(line, ',');
    if (!p)
        return 0;

    i = (int)(p - line);
    if (i < 1 || i > 6)
        return 0;

    p++;
    if (*p == '\0' || *p == ' ' || *p == '\t')
        return 0;

    return 1;
}

/* --------------------------------------------------------------------
** Map a DEFSPACETYPE value to the three-character form kept in the
** config and in ftpd_alloc_t.
**
** z/OS FTP.DATA spells the SPACETYPE values out (TRACK / CYLINDER /
** BLOCK) while SITE uses the plurals and JCL uses the abbreviations.
** All three reach an administrator's fingers, so all three are taken.
**
** Returns "TRK", "CYL", "BLK", or NULL when the value is none of them.
** ----------------------------------------------------------------- */
static const char *
spacetype_of(const char *value)
{
    char u[12];
    int i;

    for (i = 0; i < (int)sizeof(u) - 1 && value[i]; i++)
        u[i] = (char)toupper((unsigned char)value[i]);
    u[i] = '\0';

    if (strcmp(u, "TRACK") == 0 || strcmp(u, "TRACKS") == 0 ||
        strcmp(u, "TRK") == 0)
        return "TRK";
    if (strcmp(u, "CYLINDER") == 0 || strcmp(u, "CYLINDERS") == 0 ||
        strcmp(u, "CYL") == 0)
        return "CYL";
    if (strcmp(u, "BLOCK") == 0 || strcmp(u, "BLOCKS") == 0 ||
        strcmp(u, "BLK") == 0)
        return "BLK";

    return NULL;
}

/* --------------------------------------------------------------------
** Parse a key=value line.
** ----------------------------------------------------------------- */
static void
parse_keyvalue(ftpd_config_t *cfg, const char *key, const char *value)
{
    if (strcmp(key, "SRVPORT") == 0) {
        cfg->port = atoi(value);
        if (cfg->port < 1 || cfg->port > 65535) {
            ftpd_log(LOG_WARN, "%s: invalid SRVPORT %s, using default 21",
                     __func__, value);
            cfg->port = 21;
        }
    }
    else if (strcmp(key, "SRVBIND") == 0 || strcmp(key, "SRVIP") == 0) {
        /* Where the control listener binds -- ANY or one address.  SRVIP is
        ** the old spelling, still read so existing PARMLIB members keep
        ** working; SRVBIND is what the dump and the sample call it. */
        if (ftpd_adr_parse(value, cfg->bind_ip, NULL) == FTPD_ADR_BAD) {
            ftpd_log(LOG_WARN, "%s: invalid %s %s, listening on every "
                     "address (ANY)", __func__, key, value);
            strcpy(cfg->bind_ip, "ANY");
        }
        cfg->bind_ip_alias = (strcmp(key, "SRVIP") == 0);
    }
    else if (strcmp(key, "BINDTRIES") == 0 ||
             strcmp(key, "BINDWAIT") == 0) {
        /* How long to keep trying a bind that failed for a reason waiting
        ** can fix.  Clamped rather than refused: an out-of-range value here
        ** is a typo, and the nearest legal one is what was meant.  100 is
        ** the ceiling on both, so the longest possible wait is bounded --
        ** the operator can always /P, the retry checks for it every second.
        **
        ** HTTPD spells these BIND_TRIES and BIND_SLEEP with the same
        ** defaults; the underscore is dropped here because every other FTPD
        ** keyword is written without one (SRVPORT, PASVPORTS, MAXSESSIONS).
        */
        int v = atoi(value);

        if (v < 1 || v > 100) {
            int clamped = (v < 1) ? 1 : 100;
            ftpd_log(LOG_WARN, "%s: %s %s out of range 1-100, using %d",
                     __func__, key, value, clamped);
            v = clamped;
        }
        if (strcmp(key, "BINDTRIES") == 0)
            cfg->bind_tries = v;
        else
            cfg->bind_wait = v;
    }
    else if (strcmp(key, "PASVADR") == 0) {
        /* What the client is told to connect to.  ANY -- and anything
        ** unreadable -- means the address the client reached us on, which
        ** the session resolves from the control connection. */
        if (ftpd_adr_parse(value, cfg->pasv_addr, NULL) == FTPD_ADR_BAD) {
            ftpd_log(LOG_WARN, "%s: invalid PASVADR %s, using the control "
                     "connection address", __func__, value);
            strcpy(cfg->pasv_addr, "ANY");
        }
    }
    else if (strcmp(key, "PASVBIND") == 0) {
        /* Where the passive listener binds -- ANY or one address.  A
        ** co-located TLS proxy owns the public address on the same
        ** ports, so FTPD must be able to stay off it. */
        if (ftpd_adr_parse(value, cfg->pasv_bind, NULL) == FTPD_ADR_BAD) {
            ftpd_log(LOG_WARN, "%s: invalid PASVBIND %s, binding every "
                     "address (ANY)", __func__, value);
            strcpy(cfg->pasv_bind, "ANY");
        }
    }
    else if (strcmp(key, "PASVPORTS") == 0) {
        /* Format: low-high */
        char *dash = strchr(value, '-');
        if (dash) {
            cfg->pasv_lo = atoi(value);
            cfg->pasv_hi = atoi(dash + 1);
        }
    }
    else if (strcmp(key, "MAXSESSIONS") == 0) {
        cfg->max_sessions = atoi(value);
        if (cfg->max_sessions < 1)
            cfg->max_sessions = 1;
    }
    else if (strcmp(key, "IDLETIMEOUT") == 0) {
        cfg->idle_timeout = atoi(value);
        if (cfg->idle_timeout <= 0) {
            ftpd_log(LOG_WARN, "%s: IDLETIMEOUT must be > 0, using 300",
                     __func__);
            cfg->idle_timeout = 300;
        }
    }
    else if (strcmp(key, "MAXRETPD") == 0) {
        /* The ceiling on SITE RETPD, in days.  0 is a real value -- no
        ** retention at all -- so a value that is not a plain number in
        ** 0..9999 is refused and the current one kept; atoi() would have
        ** turned a typo into 0.  Above 9999 there is nothing left to limit,
        ** SITE RETPD stops there anyway. */
        int v;
        if (!ftpd_ret_parse_days(value, FTPD_RETPD_MAX, &v))
            ftpd_log(LOG_WARN, "%s: MAXRETPD must be 0..%d, keeping %d",
                     __func__, FTPD_RETPD_MAX, cfg->max_retpd);
        else
            cfg->max_retpd = v;
    }
    else if (strcmp(key, "BANNER") == 0) {
        strncpy(cfg->banner, value, sizeof(cfg->banner) - 1);
    }
    else if (strcmp(key, "AUTHUSER") == 0) {
        ignore_setting(cfg, "AUTHUSER");
    }
    else if (strcmp(key, "SSLPROXY") == 0) {
        /* YES makes FTPD answer PBSZ/PROT with 200 without encrypting
        ** anything -- correct only when a TLS terminating proxy is in
        ** front of it.  Anything but YES leaves the option off. */
        if (strcmp(value, "YES") == 0 || strcmp(value, "yes") == 0) {
            cfg->sslproxy = 1;
        } else if (strcmp(value, "NO") == 0 || strcmp(value, "no") == 0) {
            cfg->sslproxy = 0;
        } else {
            ftpd_log(LOG_WARN, "%s: SSLPROXY must be YES or NO, "
                     "got %s, staying off", __func__, value);
            cfg->sslproxy = 0;
        }
    }
    else if (strcmp(key, "LISTFILTER") == 0) {
        /* NO makes LIST and NLST show every cataloged name of a level
        ** again, whatever the user may read.  Anything but NO keeps the
        ** filter on. */
        if (strcmp(value, "YES") == 0 || strcmp(value, "yes") == 0) {
            cfg->listfilter = 1;
        } else if (strcmp(value, "NO") == 0 || strcmp(value, "no") == 0) {
            cfg->listfilter = 0;
        } else {
            ftpd_log(LOG_WARN, "%s: LISTFILTER must be YES or NO, "
                     "got %s, staying on", __func__, value);
            cfg->listfilter = 1;
        }
    }
    else if (strcmp(key, "JESINTERFACELEVEL") == 0) {
        ignore_setting(cfg, "JESINTERFACELEVEL");
    }
    else if (strcmp(key, "DEFRECFM") == 0) {
        strncpy(cfg->defaults.recfm, value, sizeof(cfg->defaults.recfm) - 1);
    }
    else if (strcmp(key, "DEFLRECL") == 0) {
        cfg->defaults.lrecl = atoi(value);
    }
    else if (strcmp(key, "DEFBLKSIZE") == 0) {
        cfg->defaults.blksize = atoi(value);
    }
    else if (strcmp(key, "DEFPRIMARY") == 0) {
        /* z/OS range is 1-16777215.  Zero is not "unset" here: a data set
        ** with no primary quantity cannot be allocated, and silently
        ** substituting one is how the old hardcoded path hid its limits. */
        int v = atoi(value);
        if (v < 1 || v > FTPD_SPACE_MAX)
            ftpd_log(LOG_WARN, "%s: DEFPRIMARY must be 1..%d, keeping %d",
                     __func__, FTPD_SPACE_MAX, cfg->defaults.primary);
        else
            cfg->defaults.primary = v;
    }
    else if (strcmp(key, "DEFSECONDARY") == 0) {
        /* 0 is a legitimate request -- "no secondary extents" -- and must
        ** survive, so the range starts one lower than DEFPRIMARY's. */
        int v = atoi(value);
        if (v < 0 || v > FTPD_SPACE_MAX)
            ftpd_log(LOG_WARN, "%s: DEFSECONDARY must be 0..%d, keeping %d",
                     __func__, FTPD_SPACE_MAX, cfg->defaults.secondary);
        else
            cfg->defaults.secondary = v;
    }
    else if (strcmp(key, "DEFDIRECTORY") == 0) {
        /* A PDS with no directory blocks cannot hold a member, so 0 is not
        ** "unset" here either. */
        int v = atoi(value);
        if (v < 1 || v > FTPD_SPACE_MAX)
            ftpd_log(LOG_WARN, "%s: DEFDIRECTORY must be 1..%d, keeping %d",
                     __func__, FTPD_SPACE_MAX, cfg->defaults.directory);
        else
            cfg->defaults.directory = v;
    }
    else if (strcmp(key, "DEFSPACETYPE") == 0) {
        /* Spelled as the z/OS FTP.DATA statement does (TRACK/CYLINDER/
        ** BLOCK); the JCL short forms and the plural SITE spellings are
        ** taken too, because both are what a reader expects to work. */
        const char *st = spacetype_of(value);
        if (!st)
            ftpd_log(LOG_WARN, "%s: DEFSPACETYPE must be TRACK, CYLINDER "
                     "or BLOCK, keeping %s", __func__,
                     cfg->defaults.spacetype);
        else
            strcpy(cfg->defaults.spacetype, st);
    }
    else if (strcmp(key, "DEFUNIT") == 0) {
        strncpy(cfg->defaults.unit, value, sizeof(cfg->defaults.unit) - 1);
    }
    else if (strcmp(key, "DEFVOLUME") == 0) {
        strncpy(cfg->defaults.volume, value,
                sizeof(cfg->defaults.volume) - 1);
    }
    else {
        ftpd_log(LOG_WARN, "%s: unknown config key: %s", __func__, key);
    }
}

/* --------------------------------------------------------------------
** Parse a single line from the config file.
** ----------------------------------------------------------------- */
static void
parse_line(ftpd_config_t *cfg, char *line)
{
    char *p;
    char *key;
    char *value;

    p = trim(line);

    /* Skip empty lines and comments */
    if (*p == '\0' || *p == '#')
        return;

    /* An old "VOLSER,UNIT" volume line */
    if (is_volume_line(p)) {
        ignore_setting(cfg, "a VOLSER,UNIT volume line");
        return;
    }

    /* Look for key=value */
    key = p;
    value = strchr(p, '=');
    if (!value) {
        ftpd_log(LOG_WARN, "%s: unrecognized config line: %.40s", __func__, p);
        return;
    }

    *value = '\0';
    value++;

    key = trim(key);
    value = trim(value);

    /* Convert key to uppercase for case-insensitive matching */
    for (p = key; *p; p++)
        *p = (char)toupper((unsigned char)*p);

    parse_keyvalue(cfg, key, value);
}

/* --------------------------------------------------------------------
** Check the configured placement against the volumes that are actually
** online, and give up whatever does not fit (#133).
**
** A named volume is the whole point of DEFVOLUME, so getting it wrong must
** not be silent -- but it must not cost an upload either.  The shipped
** sample named PUB001 for years while nothing read it, so the first system
** to honour it is quite likely to be one where that volume was never
** checked: on the development system it is not there at all, next to a
** PUB000 that is.  An installation that upgrades into a failed allocation
** on every STOR would have no idea why.
**
** So: warn and fall back to what works.  Whoever reads the warning fixes
** the value and gets the placement they asked for; whoever does not keeps
** the behaviour they already had.
**
** Only the CONFIGURED default is treated this way.  SITE VOLUME= and
** SITE UNIT= are deliberately not checked: the client naming them is
** watching this session and reads the reply, so a failed allocation is the
** honest answer there, not a substitution it never asked for.
**
** One UCB scan at startup, never per transfer.
** ----------------------------------------------------------------- */
int
ftpdcfg_volume_online(const char *volser, unsigned short *dasdtype)
{
    VOLLIST **vols;
    int       online = 0;

    if (!volser || !volser[0])
        return 0;

    vols = __listvl(volser, 0, NULL);
    if (vols && vols[0] && (vols[0]->status & VOLLIST_STATUS_ONLI)) {
        online = 1;
        if (dasdtype)
            *dasdtype = vols[0]->dasdtype;
    }

    if (vols)
        __freevl(&vols);

    return online;
}

static void
check_placement(ftpd_config_t *cfg)
{
    unsigned short dasdtype = 0;

    if (!cfg->defaults.volume[0])
        return;                 /* system chooses: nothing to check */

    if (!ftpdcfg_volume_online(cfg->defaults.volume, &dasdtype)) {
        ftpd_log_wto("FTPD059W DEFVOLUME=%s IS NOT ONLINE -- NEW DATA SETS "
                     "WILL GO WHERE THE SYSTEM CHOOSES",
                     cfg->defaults.volume);
        cfg->defaults.volume[0] = '\0';
        cfg->defaults.unit[0] = '\0';
        return;
    }

    if (cfg->defaults.unit[0]) {
        /* A device type disagreeing with the volume's own is the other half
        ** of the same typo, and SVC 99 would refuse the pair.  The volume is
        ** the more specific request and the system derives the device from
        ** it, so the unit is what gets dropped.
        **
        ** Only compared when DEFUNIT reads as a device number -- an esoteric
        ** name (SYSDA, SYSALLDA) is not one and is left to SVC 99. */
        const char *u = cfg->defaults.unit;
        int digits = (strlen(u) == 4) &&
                     isdigit((unsigned char)u[0]) &&
                     isdigit((unsigned char)u[1]) &&
                     isdigit((unsigned char)u[2]) &&
                     isdigit((unsigned char)u[3]);

        if (digits &&
            (unsigned short)strtol(u, NULL, 16) != dasdtype) {
            ftpd_log_wto("FTPD060W DEFUNIT=%s DOES NOT MATCH DEFVOLUME=%s "
                         "(A %04X) -- UNIT IGNORED",
                         u, cfg->defaults.volume, dasdtype);
            cfg->defaults.unit[0] = '\0';
        }
    }
}

/* --------------------------------------------------------------------
** Load configuration from DD:FTPDPRM.
** If the DD is not allocated, log a warning and use defaults.
** ----------------------------------------------------------------- */
int
ftpdcfg_load(ftpd_config_t *cfg)
{
    FILE *fp;
    char line[256];

    ftpdcfg_defaults(cfg);

    ftpd_log(LOG_INFO, "%s: loading config from DD:FTPDPRM", __func__);

    fp = fopen("DD:FTPDPRM", "r");
    if (!fp) {
        ftpd_log(LOG_WARN, "%s: cannot open DD:FTPDPRM, using defaults",
                 __func__);
        return 0;
    }

    while (fgets(line, sizeof(line), fp)) {
        parse_line(cfg, line);
    }

    /* Since libc370 1.0.4 an I/O error the access method could not correct
    ** is ferror() + errno instead of ABEND S001, and feof() is deliberately
    ** NOT set -- so a bad track ends the loop above exactly like a clean end
    ** of member.  Left
    ** unchecked that starts FTPD on whatever was parsed before the error,
    ** with the rest silently back at ftpdcfg_defaults(): ports, limits and
    ** allocation defaults at their built-in values.  A
    ** server that looks healthy and is not configured is worse than one
    ** that does not come up, so abandon the start (ftpd.c turns the
    ** non-zero return into RC 4). */
    if (ferror(fp)) {
        ftpd_log_wto("FTPD009E PARMLIB (DD:FTPDPRM) READ FAILED -- "
                     "CONFIGURATION INCOMPLETE, SHUTTING DOWN");
        fclose(fp);
        return 4;
    }

    fclose(fp);

    /* DEFSPACETYPE=BLOCK measures the space in units of DEFBLKSIZE, so the
    ** two keys are only meaningful together -- and they can be given in
    ** either order, which is why this is checked here and not while
    ** parsing.  A block count against no block size would reach SVC 99 as
    ** a zero-length block, so fall back to tracks and say so rather than
    ** allocate something nobody asked for. */
    if (strcmp(cfg->defaults.spacetype, "BLK") == 0 &&
        cfg->defaults.blksize <= 0) {
        ftpd_log(LOG_WARN, "%s: DEFSPACETYPE=BLOCK needs a non-zero "
                 "DEFBLKSIZE, using TRACK", __func__);
        strcpy(cfg->defaults.spacetype, "TRK");
    }

    check_placement(cfg);

    if (cfg->ignored > 0)
        ftpd_log_wto("FTPD062W %d SETTING(S) IN DD:FTPDPRM HAVE NO EFFECT "
                     "AND WERE IGNORED -- SEE THE LOG", cfg->ignored);

    ftpd_log(LOG_INFO, "%s: loaded, port=%d, max_sessions=%d", __func__,
             cfg->port, cfg->max_sessions);

    return 0;
}

/* --------------------------------------------------------------------
** Dump configuration (for CONFIG console command).
** ----------------------------------------------------------------- */
void
ftpdcfg_dump(const ftpd_config_t *cfg)
{
    ftpd_log_wto("FTPD040I CONFIGURATION:");
    ftpd_log_wto("FTPD041I   SRVPORT=%d SRVBIND=%s%s", cfg->port,
                 cfg->bind_ip,
                 cfg->bind_ip_alias ? " (SET AS SRVIP)" : "");
    /* PASVADR=ANY is not an address the client could use -- say what it
    ** resolves to instead, the operator is reading this to find out why a
    ** client connects where it does. */
    ftpd_log_wto("FTPD042I   PASVADR=%s PASVPORTS=%d-%d PASVBIND=%s",
                 strcmp(cfg->pasv_addr, "ANY") == 0
                     ? "ANY (CONTROL CONNECTION)" : cfg->pasv_addr,
                 cfg->pasv_lo, cfg->pasv_hi,
                 cfg->pasv_bind);
    ftpd_log_wto("FTPD057I   BINDTRIES=%d BINDWAIT=%d",
                 cfg->bind_tries, cfg->bind_wait);
    ftpd_log_wto("FTPD043I   MAXSESSIONS=%d IDLETIMEOUT=%d",
                 cfg->max_sessions, cfg->idle_timeout);
    ftpd_log_wto("FTPD061I   MAXRETPD=%d", cfg->max_retpd);
    ftpd_log_wto("FTPD044I   BANNER=%s", cfg->banner);
    ftpd_log_wto("FTPD049I   SSLPROXY=%s",
                 cfg->sslproxy ? "YES" : "NO");
    ftpd_log_wto("FTPD063I   LISTFILTER=%s",
                 cfg->listfilter ? "YES" : "NO");
    ftpd_log_wto("FTPD045I   DEFRECFM=%s DEFLRECL=%d DEFBLKSIZE=%d",
                 cfg->defaults.recfm, cfg->defaults.lrecl,
                 cfg->defaults.blksize);
    ftpd_log_wto("FTPD046I   DEFUNIT=%s DEFVOLUME=%s",
                 cfg->defaults.unit[0] ? cfg->defaults.unit
                                       : "(SYSTEM CHOOSES)",
                 cfg->defaults.volume[0] ? cfg->defaults.volume
                                         : "(SYSTEM CHOOSES)");
    ftpd_log_wto("FTPD058I   DEFPRIMARY=%d DEFSECONDARY=%d DEFSPACETYPE=%s "
                 "DEFDIRECTORY=%d",
                 cfg->defaults.primary, cfg->defaults.secondary,
                 cfg->defaults.spacetype, cfg->defaults.directory);
}
