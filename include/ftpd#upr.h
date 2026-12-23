#ifndef FTPD_UPR_H
#define FTPD_UPR_H
/*
** FTPD UFS Path Resolution
**
** Free of project and MVS headers on purpose: the resolution is pure, and a
** host unit test can link it (test/tstupr.c).  ftpd_ufs_resolve() in
** ftpd#ufs.c passes the session's CWD to it.
*/

/* Work buffer of the resolver: a path of this many characters or more is
** refused.  Same size as FTPD_MAX_PATH_LEN and the session's ufs_cwd. */
#define FTPD_UPR_WORK_LEN   256

/*
** Resolve arg against cwd into out: "." and ".." collapsed, "//" folded,
** never above the root.  An empty or NULL arg yields the CWD itself.
** Returns 0 on success, -1 if a path (absolute, or CWD plus relative arg)
** does not fit in FTPD_UPR_WORK_LEN - 1 characters, or out is too small.
*/
int ftpd_ufs_path_resolve(const char *cwd, const char *arg,
                          char *out, int outlen)           asm("FTPUFPTH");

#endif /* FTPD_UPR_H */
