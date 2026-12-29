#ifndef FTPD_RNM_H
#define FTPD_RNM_H
/*
** FTPD Resource Name
**
** The RNAME of the data set lock (ftpd#lck.h).  Other programs on the system
** build the same name to serialise against FTPD, so its form is fixed: the
** data set name in upper case, padded with blanks to 44 characters, with no
** member and no volume.
**
** __enqdeq() takes the length of the RNAME from strlen(), so the buffer
** holds a NUL behind the 44 characters, and a name with its blanks cut off
** would be another resource.
**
** Free of project and MVS headers on purpose, so a host unit test can link it
** (test/tstrnm.c).  No state of its own.
*/

#define FTPD_RNM_LEN    44

/*
** Build the RNAME for data set 'dsn': the real name, not a catalog alias of
** it.  Trailing blanks of 'dsn' do not count.
**
** Returns 0, or -1 when 'dsn' is empty, longer than 44 characters or names a
** member; 'out' is then empty.
*/
int ftpd_rnm_dsn(char out[FTPD_RNM_LEN + 1], const char *dsn)
                                                    asm("FTPRNMDS");

#endif /* FTPD_RNM_H */
