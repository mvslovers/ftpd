#ifndef FTPD_LIN_H
#define FTPD_LIN_H
/*
** FTPD Command Line Assembly
**
** Builds one command line from the bytes of the control connection, one byte
** at a time.  A line that does not fit the buffer is never cut: it is
** thrown away up to its LF and reported once, so that the rest of it is not
** read as the next command (#458).
**
** Free of project and MVS headers on purpose: the assembly is pure, and a
** host unit test can link it (test/tstlin.c).  ftpd_session_getline() in
** ftpd#ses.c feeds it from recv().
*/

/* ftpd_line_feed() results */
#define FTPD_LINE_MORE  0           /* line not complete yet             */
#define FTPD_LINE_DONE  1           /* a line is ready in buf            */
#define FTPD_LINE_LONG  2           /* too long: discarded up to its LF  */

typedef struct ftpd_line {
    int len;                        /* characters stored in buf          */
    int overflow;                   /* 1 = line too long, skipping to LF */
} ftpd_line_t;

/* Start a new line. */
void ftpd_line_init(ftpd_line_t *ln)                       asm("FTPLINIT");

/*
** Feed one byte c as it came off the wire (ASCII).  xlat, if not NULL,
** maps it to the character stored in buf.  CR is dropped wherever it
** stands; LF ends the line.
**
** A line holds at most bufsize - 2 characters, which is what a buffer of
** bufsize bytes has always taken (510 of 512); the character after that
** makes the line too long, however long it goes on.
**
** FTPD_LINE_DONE   buf holds the NUL-terminated line, ln->len its length;
**                  the caller starts the next line with ftpd_line_init().
** FTPD_LINE_LONG   the line was longer than allowed and is gone; buf is the
**                  empty string and nothing of the line is left to run.
**                  Also followed by ftpd_line_init().
** FTPD_LINE_MORE   keep feeding.
*/
int ftpd_line_feed(ftpd_line_t *ln, char *buf, int bufsize,
                   unsigned char c, const unsigned char *xlat)
                                                           asm("FTPLFEED");

#endif /* FTPD_LIN_H */
