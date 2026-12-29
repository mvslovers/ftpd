/* TSTDAT.C
** Test for ftpd#464: the data connection does not keep a shutdown waiting.
**
** The data socket is non-blocking.  ftpd_data_recv() hands out what has
** arrived instead of waiting for the full length, and both ftpd_data_recv()
** and ftpd_data_send() answer -1 once FTPD_QUIESCE is set.  A send to a
** client that takes nothing still gives up after ten seconds, and a receive
** from a client that sends nothing after sixty (ftpd#520): the section takes
** that minute.
**
** A real loopback connection, opened through ftpd_data_open() as a passive
** transfer opens it.  On a blocking socket the first recv() below never
** returns: the job then ends at its time limit.
**
** PARM='<port>' is the loopback listen port (default 21773).
**
** MVS-only: SVC 75 sockets.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <errno.h>

#include <sys/socket.h>
#include <netinet/in.h>
#include <mvs/socket.h>
#include <mvs/ecb.h>
#include <mbtcheck.h>

#include "ftpd.h"
#include "ftpd#ses.h"
#include "ftpd#dat.h"
#include "tstloop.h"

#define DFLT_PORT       21773

static ftpd_server_t    server;
static ftpd_session_t   sess;
static char             block[4096];

/* A passive data connection over loopback; the client end is returned. */
static int
open_data(unsigned short port)
{
    struct sockaddr_in sa;
    int                lsn = loop_listen(port);
    int                cli;

    if (lsn < 0)
        return -1;
    cli = socket(AF_INET, SOCK_STREAM, 0);
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    sa.sin_addr.s_addr = htonl(LOOPBACK);
    if (cli < 0 || connect(cli, (struct sockaddr *)&sa, sizeof(sa)) < 0)
        return -1;

    memset(&sess, 0, sizeof(sess));
    sess.server = &server;
    sess.ctrl_sock = -1;
    sess.data_sock = -1;
    sess.pasv_sock = lsn;
    sess.data_mode = DATA_PASV;
    server.flags = FTPD_ACTIVE;

    return ftpd_data_open(&sess) == 0 ? cli : -1;
}

static void
close_data(int cli)
{
    ftpd_data_close(&sess);
    closesocket(cli);
}

int
main(int argc, char **argv)
{
    unsigned short port = DFLT_PORT;
    int            cli, n, i, rc;
    long           sent;
    time_t         start, secs;
    char           buf[128];

    if (argc > 1 && argv[1] && argv[1][0])
        port = (unsigned short)atoi(argv[1]);

    (void)connected_pair;   /* ftpd_data_open() does the accept here */

    printf("=== FTPD data connection tests (#464, port %d) ===\n", port);
    memset(block, 'x', sizeof(block));

    /* ---- receive ---------------------------------------------------- */

    cli = open_data(port);
    CHECK(cli >= 0, "recv: data connection open");
    if (cli < 0)
        return mbt_test_summary("TSTDAT");

    CHECK_EQ(send(cli, "0123456789", 10, 0), 10, "recv: ten bytes sent");
    nap(5);
    n = ftpd_data_recv(&sess, buf, sizeof(buf));
    CHECK_EQ(n, 10, "recv: what has arrived is returned, the client idle");

    server.flags |= FTPD_QUIESCE;
    CHECK_EQ(ftpd_data_recv(&sess, buf, sizeof(buf)), -1,
             "recv: -1 at a shutdown, the client idle");
    server.flags &= ~FTPD_QUIESCE;
    CHECK_EQ(ftpd_data_recv(&sess, buf, sizeof(buf)), -1,
             "recv: a connection that failed stays failed");
    close_data(cli);

    cli = open_data(port + 1);
    CHECK(cli >= 0, "eof: data connection open");
    closesocket(cli);
    nap(5);
    CHECK_EQ(ftpd_data_recv(&sess, buf, sizeof(buf)), 0,
             "eof: end of file is 0, not -1");
    ftpd_data_close(&sess);

    /* ---- a silent client --------------------------------------------- */

    cli = open_data(port + 4);
    CHECK(cli >= 0, "silent: data connection open");
    start = time(NULL);
    n = ftpd_data_recv(&sess, buf, sizeof(buf));
    secs = time(NULL) - start;
    printf("silent: gave up after %ld s\n", (long)secs);
    CHECK_EQ(n, -1, "silent: a client that sends nothing is -1, not EOF");
    CHECK(secs >= 58 && secs <= 75, "silent: after about sixty seconds");
    CHECK(strstr(ftpd_data_why(&sess), "no data for 60 seconds") != NULL,
          "silent: the reason is named");
    close_data(cli);

    /* ---- send ------------------------------------------------------- */

    cli = open_data(port + 2);
    CHECK(cli >= 0, "stall: data connection open");
    sent = 0;
    rc = 0;
    start = time(NULL);
    /* the client reads nothing: the buffers fill, then send() gives up */
    for (i = 0; i < 4096 && rc >= 0; i++) {
        rc = ftpd_data_send(&sess, block, sizeof(block));
        if (rc > 0)
            sent += rc;
        start = rc >= 0 ? time(NULL) : start;
    }
    secs = time(NULL) - start;
    printf("stall: %ld bytes taken, gave up after %ld s\n", sent,
           (long)secs);
    CHECK(rc < 0, "stall: send() to a client that reads nothing gives up");
    CHECK(secs >= 8 && secs <= 30, "stall: after about ten seconds");
    CHECK(sess.data_failed != 0, "stall: the connection is marked failed");
    close_data(cli);

    cli = open_data(port + 3);
    CHECK(cli >= 0, "stop: data connection open");
    CHECK_EQ(ftpd_data_send(&sess, block, 100), 100, "stop: send works");
    server.flags |= FTPD_QUIESCE;
    CHECK_EQ(ftpd_data_send(&sess, block, 100), -1,
             "stop: -1 at a shutdown");
    close_data(cli);

    return mbt_test_summary("TSTDAT");
}
