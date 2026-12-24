/*
** FTPD UFSD return code mapping
**
** See include/ftpd#urc.h.
*/
#include "ufsdrc.h"

#include "ftpd#rep.h"
#include "ftpd#urc.h"

/* --------------------------------------------------------------------
** UFSD RC -> FTP reply code mapping
** ----------------------------------------------------------------- */
int
ftpd_ufs_rc_to_ftp(int rc)
{
    switch (rc) {
    case UFSD_RC_OK:          return FTP_250;
    case UFSD_RC_NOFILE:      return FTP_550;
    case UFSD_RC_EXIST:       return FTP_550;
    case UFSD_RC_NOTDIR:      return FTP_550;
    case UFSD_RC_ISDIR:       return FTP_550;
    case UFSD_RC_NOSPACE:     return FTP_452;
    /* INODES is fixed at format time: a full table stays full until a
    ** reformat, so this must not wear a code that invites a retry. */
    case UFSD_RC_NOINODES:    return FTP_552;
    case UFSD_RC_IO:          return FTP_451;
    case UFSD_RC_BADFD:       return FTP_451;
    case UFSD_RC_NOTEMPTY:    return FTP_550;
    case UFSD_RC_NAMETOOLONG: return FTP_553;
    case UFSD_RC_ROFS:        return FTP_550;
    case UFSD_RC_EACCES:      return FTP_550;
    /* UFSD 2.0 (#465).  A retry meets the same answer for all of these
    ** but WOULDBLOCK: the lock is held by another open file, which can be
    ** closed by the next attempt. */
    case UFSD_RC_LOOP:        return FTP_550;
    case UFSD_RC_XDEV:        return FTP_550;
    case UFSD_RC_PERM:        return FTP_550;
    case UFSD_RC_MLINK:       return FTP_550;
    case UFSD_RC_BUSY:        return FTP_550;
    case UFSD_RC_WOULDBLOCK:  return FTP_450;
    default:                  return FTP_451;
    }
}

/* --------------------------------------------------------------------
** UFSD RC -> human-readable message
** ----------------------------------------------------------------- */
const char *
ftpd_ufs_rc_message(int rc)
{
    switch (rc) {
    case UFSD_RC_OK:          return "Success";
    case UFSD_RC_NOFILE:      return "File or directory not found";
    case UFSD_RC_EXIST:       return "File or directory already exists";
    case UFSD_RC_NOTDIR:      return "Not a directory";
    case UFSD_RC_ISDIR:       return "Is a directory";
    case UFSD_RC_NOSPACE:     return "No space left on device";
    case UFSD_RC_NOINODES:    return "No inodes available";
    case UFSD_RC_IO:          return "I/O error";
    case UFSD_RC_BADFD:       return "Bad file descriptor";
    case UFSD_RC_NOTEMPTY:    return "Directory not empty";
    case UFSD_RC_NAMETOOLONG: return "Path name too long";
    case UFSD_RC_ROFS:        return "Read-only file system";
    case UFSD_RC_EACCES:      return "Permission denied";
    case UFSD_RC_LOOP:        return "Too many symbolic links";
    case UFSD_RC_XDEV:        return "Not on the same file system";
    case UFSD_RC_PERM:        return "Operation not permitted";
    case UFSD_RC_MLINK:       return "Too many links";
    case UFSD_RC_BUSY:        return "Resource busy";
    case UFSD_RC_WOULDBLOCK:  return "File is locked";
    default:                  return "UFS error";
    }
}

/* --------------------------------------------------------------------
** Text of the refusal after a failed ufs_setuser()
**
** -1 is libufs saying the call did not get through; it is answered like a
** UFSD that is not there.  Any other value is UFSD's answer, and the session
** is refused with it.
** ----------------------------------------------------------------- */
const char *
ftpd_ufs_setuser_message(int setuser_rc)
{
    switch (setuser_rc) {
    case UFSD_RC_PERM:    return "UFS access refused: Operation not permitted";
    case UFSD_RC_EACCES:  return "UFS access refused: Permission denied";
    default:
        /* -1: the call did not get through */
        if (setuser_rc < 0)
            return "UFS service not available";
        return "UFS access refused";
    }
}
