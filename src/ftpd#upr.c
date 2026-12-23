/*
** FTPD UFS path resolution
**
** See include/ftpd#upr.h.
*/
#include <string.h>
#include <stdio.h>

#include "ftpd#upr.h"

/* --------------------------------------------------------------------
** Resolve path argument against a UFS CWD.
**
** Rules:
**   - Absolute path (/...) → use as-is
**   - "." → current directory
**   - ".." → parent directory
**   - relative → append to cwd
**   - Normalize: collapse "//", "/./" and "/../"
**   - Prevent traversal above root "/"
**
** Returns 0 on success, -1 on error (path too long, invalid).  A path
** of FTPD_UPR_WORK_LEN or more characters, absolute or made absolute by
** the CWD, is refused; it is never shortened.
** ----------------------------------------------------------------- */
int
ftpd_ufs_path_resolve(const char *cwd, const char *arg,
                      char *out, int outlen)
{
    char work[FTPD_UPR_WORK_LEN];
    char *src;
    char *dst;
    char *seg;
    char *next;
    int len;

    if (!arg || !arg[0]) {
        // No argument — return current directory
        strncpy(out, cwd, outlen - 1);
        out[outlen - 1] = '\0';
        return 0;
    }

    // Build absolute path in work buffer
    if (arg[0] == '/') {
        // Absolute path: one that does not fit is refused, never cut
        // short -- the cut name could be another entry (#456)
        size_t alen = strlen(arg);

        if (alen >= sizeof(work))
            return -1;
        memcpy(work, arg, alen + 1);
    } else {
        // Relative to CWD
        len = snprintf(work, sizeof(work), "%s/%s", cwd, arg);
        if (len >= (int)sizeof(work))
            return -1;
    }

    // Normalize: resolve . and .. components
    // Output always starts with /
    dst = out;
    *dst = '\0';

    src = work;
    if (*src == '/')
        src++;

    // Start with root
    if (outlen < 2)
        return -1;
    dst[0] = '/';
    dst[1] = '\0';
    len = 1;

    // Process each path segment
    seg = src;
    while (*seg) {
        // Find end of segment
        next = seg;
        while (*next && *next != '/')
            next++;

        // Temporarily null-terminate segment
        if (*next == '/') {
            *next = '\0';
            next++;
        }

        // Skip empty segments and "."
        if (seg[0] == '\0' || strcmp(seg, ".") == 0) {
            seg = next;
            continue;
        }

        // Handle ".." — go up one level
        if (strcmp(seg, "..") == 0) {
            // Find last slash (not the trailing one)
            char *last = out + len - 1;
            if (len > 1) {
                // Remove trailing slash if present
                if (*last == '/')
                    last--;
                // Find previous slash
                while (last > out && *last != '/')
                    last--;
                len = last - out + 1;
                out[len] = '\0';
            }
            // At root — stay at root (prevent traversal)
            seg = next;
            continue;
        }

        // Append segment
        if (len > 1) {
            // Need slash separator (unless we're at root "/")
            if (len + 1 >= outlen)
                return -1;
            out[len++] = '/';
        }
        if (len + (int)strlen(seg) >= outlen)
            return -1;
        strcpy(out + len, seg);
        len += strlen(seg);

        seg = next;
    }

    // Ensure at least "/"
    if (len == 0) {
        out[0] = '/';
        out[1] = '\0';
    }

    return 0;
}
