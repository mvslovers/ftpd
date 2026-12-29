/*
** FTPD Data Connection Management
**
** Handles PORT (active) and PASV (passive) data connections.
*/
#include "ftpd.h"
#include "ftpd#ses.h"
#include "ftpd#dat.h"
#include "ftpd#pvp.h"
#include <time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <mvs/socket.h>

/* --------------------------------------------------------------------
** Parse PORT command arguments: h1,h2,h3,h4,p1,p2
** Stores address and port in session.
** Returns 0 on success, -1 on parse error.
** ----------------------------------------------------------------- */
int
ftpd_data_port(ftpd_session_t *sess, const char *arg)
{
    unsigned h1, h2, h3, h4, p1, p2;

    if (sscanf(arg, "%u,%u,%u,%u,%u,%u", &h1, &h2, &h3, &h4, &p1, &p2) != 6)
        return -1;

    if (h1 > 255 || h2 > 255 || h3 > 255 || h4 > 255 ||
        p1 > 255 || p2 > 255)
        return -1;

    /* Close any existing data connection */
    ftpd_data_close(sess);

    sess->data_addr = (h1 << 24) | (h2 << 16) | (h3 << 8) | h4;
    sess->data_port = (p1 << 8) | p2;
    sess->data_mode = DATA_PORT;

    ftpd_trace("PORT: %u.%u.%u.%u:%u", h1, h2, h3, h4, sess->data_port);

    return 0;
}

/* --------------------------------------------------------------------
** Open passive listener.
** Picks a port from the configured range, binds, listens.
** Sends 227 response with address:port.
** Returns 0 on success, -1 on error.
** ----------------------------------------------------------------- */
/* --------------------------------------------------------------------
** Open a listening socket on a free port in the configured range.
**
** The bind address is PASVBIND, which is deliberately NOT PASVADR:
** PASVADR is the address the client is told to connect to, PASVBIND is
** where FTPD actually listens.  They differ when a TLS terminating proxy
** owns the public address on the same ports and forwards to FTPD on
** loopback -- binding INADDR_ANY would take those ports on every address
** of the host and lock the proxy out.
**
** Two sessions asking at the same moment can both bind() the same port;
** the second listen() then fails with EADDRINUSE.  ftpd_pvp_open() goes on
** with the next port then (#315).
**
** Returns the listening socket and stores the port in *port, or -1 when
** the whole range is taken or the stack fails.
** ----------------------------------------------------------------- */
static int
pvp_sock(void *ctx)
{
    int sock;

    (void)ctx;
    sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0)
        ftpd_log(LOG_ERROR, "%s: socket() failed, errno=%d", __func__, errno);
    return sock;
}

static int
pvp_bind(void *ctx, int sock, int port)
{
    struct sockaddr_in addr;

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = *(unsigned *)ctx;
    addr.sin_port = htons(port);

    return bind(sock, &addr, sizeof(addr));
}

static int
pvp_listen(void *ctx, int sock)
{
    int err;

    (void)ctx;
    if (listen(sock, 1) == 0)
        return 0;

    err = errno ? errno : EIO;
    if (err != EADDRINUSE)
        ftpd_log(LOG_ERROR, "%s: listen() failed, errno=%d", __func__, err);
    return err;
}

static void
pvp_close(void *ctx, int sock)
{
    (void)ctx;
    closesocket(sock);
}

static int
open_pasv_listener(ftpd_session_t *sess, int *port)
{
    ftpd_pvp_ops_t ops;
    unsigned bindaddr;
    const char *pb = sess->server->config.pasv_bind;
    int sock;

    ops.sock = pvp_sock;
    ops.bind = pvp_bind;
    ops.listen = pvp_listen;
    ops.close = pvp_close;

    /* ANY gives 0 = INADDR_ANY.  A value the parser rejects means the
    ** operator asked for an address FTPD cannot bind -- refuse the passive
    ** listener instead of quietly taking every address (issue #76).  The
    ** config parser already validated this, so it is a last line only. */
    if (ftpd_adr_parse(pb, NULL, &bindaddr) == FTPD_ADR_BAD) {
        ftpd_log(LOG_ERROR, "%s: PASVBIND %s is not an address", __func__, pb);
        return -1;
    }
    bindaddr = htonl(bindaddr);

    sock = ftpd_pvp_open(&ops, &bindaddr, sess->server->config.pasv_lo,
                         sess->server->config.pasv_hi, port);
    if (sock == FTPD_PVP_FULL)
        ftpd_log(LOG_ERROR, "%s: no port available in range %d-%d on %s",
                 __func__, sess->server->config.pasv_lo,
                 sess->server->config.pasv_hi, pb);

    return sock < 0 ? -1 : sock;
}

int
ftpd_data_pasv(ftpd_session_t *sess)
{
    struct sockaddr_in addr;
    int sock;
    int port;
    int len;
    unsigned advaddr;
    unsigned a1, a2, a3, a4;
    int p1, p2;
    const char *pasv_addr;

    /* Close any existing data connection */
    ftpd_data_close(sess);

    sock = open_pasv_listener(sess, &port);
    if (sock < 0)
        return -1;

    sess->pasv_sock = sock;
    sess->data_mode = DATA_PASV;

    /* The address the client is told to connect to.  PASVADR=ANY (the
    ** default) means "wherever this client reached us", which is the local
    ** end of the control connection -- right for a directly reachable
    ** server, wrong behind a proxy, which is why PASVADR exists at all. */
    pasv_addr = sess->server->config.pasv_addr;
    if (ftpd_adr_parse(pasv_addr, NULL, &advaddr) != FTPD_ADR_OK) {
        len = sizeof(addr);
        /* This is the default path now, not a rare fallback: without the rc
        ** check a failed getsockname() would put whatever addr happens to
        ** hold into the 227 reply and send the client there. */
        if (getsockname(sess->ctrl_sock, (struct sockaddr *)&addr, &len)
                != 0) {
            ftpd_log(LOG_ERROR, "%s: getsockname() failed, errno=%d",
                     __func__, errno);
            closesocket(sess->pasv_sock);
            sess->pasv_sock = -1;
            sess->data_mode = DATA_NONE;
            return -1;
        }
        advaddr = ntohl(addr.sin_addr.s_addr);
    }

    a1 = (advaddr >> 24) & 0xFF;
    a2 = (advaddr >> 16) & 0xFF;
    a3 = (advaddr >>  8) & 0xFF;
    a4 =  advaddr        & 0xFF;

    p1 = (port >> 8) & 0xFF;
    p2 = port & 0xFF;

    ftpd_session_reply(sess, FTP_227,
                       "Entering Passive Mode (%u,%u,%u,%u,%d,%d)",
                       a1, a2, a3, a4, p1, p2);

    ftpd_trace("PASV: listening on port %d", port);

    return 0;
}

/* --------------------------------------------------------------------
** Open passive listener for EPSV (RFC 2428).
** Same logic as PASV but sends 229 response with (|||port|) format.
** Returns 0 on success, -1 on error.
** ----------------------------------------------------------------- */
int
ftpd_data_epsv(ftpd_session_t *sess)
{
    int sock;
    int port;

    /* Close any existing data connection */
    ftpd_data_close(sess);

    sock = open_pasv_listener(sess, &port);
    if (sock < 0)
        return -1;

    sess->pasv_sock = sock;
    sess->data_mode = DATA_PASV;

    ftpd_session_reply(sess, FTP_229,
                       "Entering Extended Passive Mode (|||%d|)", port);

    ftpd_trace("EPSV: listening on port %d", port);

    return 0;
}

/* --------------------------------------------------------------------
** The data socket is non-blocking, and FTPD does the waiting.
**
** On a blocking socket recv() in libc370 returns only when the whole length
** asked for is there, and send() waits for room on its own: with a client
** that is slow or silent the call does not come back, and a shutdown is
** never seen (#464).
** ----------------------------------------------------------------- */
static void
data_nonblock(int sock)
{
    int nb = 1;

    if (ioctlsocket(sock, FIONBIO, &nb) != 0)
        ftpd_log(LOG_WARN, "%s: FIONBIO failed, errno=%d: a shutdown waits "
                 "for this transfer", __func__, errno);
}

/* One wait for the data socket: 0.08 seconds, the poll libc370 itself uses. */
static void
data_pause(void)
{
    __asm__("STIMER WAIT,BINTVL==F'8'" : : : "0", "1", "14", "15", "memory");
}

/* send() gives a client that takes nothing ten seconds, as libc370 does on a
** blocking socket.  By the clock, not by counting pauses: where FIONBIO did
** not take, every send() of libc370 has already waited that long. */
#define DATA_SEND_STALL     10      /* seconds without progress */

/* An upload that is silent for this long is over.  The client may be gone
** without the connection having been closed, and the data set it writes stays
** locked for as long as FTPD waits (#520).  Not IDLETIMEOUT: a transfer is
** not idle time.  By the clock, and from the first recv() that found nothing,
** so every byte that arrives starts it again. */
#define DATA_RECV_STALL     60      /* seconds without a byte */

/* What data_failed says about the transfer */
#define DATA_LOST           1
#define DATA_SILENT         2       /* DATA_RECV_STALL ran out */

/* --------------------------------------------------------------------
** Establish data connection.
** For PORT: connect to client.
** For PASV: accept from passive listener.
** Returns 0 on success, -1 on error.
** ----------------------------------------------------------------- */
int
ftpd_data_open(ftpd_session_t *sess)
{
    struct sockaddr_in addr;
    int sock;
    int len;
    fd_set rfds;
    struct timeval tv;
    int rc;

    sess->data_failed = 0;

    /* errno is a call in libc370, one that takes a lock (ENQ and DEQ).  A
    ** transfer passes here once per record: the address is taken once, on
    ** the task that runs the transfer. */
    sess->data_errno = &errno;

    if (sess->data_mode == DATA_PASV) {
        /* Accept connection on passive socket */
        FD_ZERO(&rfds);
        FD_SET(sess->pasv_sock, &rfds);
        tv.tv_sec = 30;
        tv.tv_usec = 0;

        rc = select(sess->pasv_sock + 1, &rfds, NULL, NULL, &tv);
        if (rc <= 0) {
            ftpd_log(LOG_WARN, "%s: accept timeout", __func__);
            closesocket(sess->pasv_sock);
            sess->pasv_sock = -1;
            sess->data_mode = DATA_NONE;
            return -1;
        }

        len = sizeof(addr);
        sock = accept(sess->pasv_sock, &addr, &len);
        closesocket(sess->pasv_sock);
        sess->pasv_sock = -1;

        if (sock < 0) {
            ftpd_log(LOG_ERROR, "%s: accept() failed, errno=%d", __func__,
                     errno);
            sess->data_mode = DATA_NONE;
            return -1;
        }

        data_nonblock(sock);
        sess->data_sock = sock;
        ftpd_trace("PASV: data connection accepted");
    }
    else if (sess->data_mode == DATA_PORT) {
        /* Connect to client */
        sock = socket(AF_INET, SOCK_STREAM, 0);
        if (sock < 0) {
            ftpd_log(LOG_ERROR, "%s: socket() failed, errno=%d", __func__,
                     errno);
            sess->data_mode = DATA_NONE;
            return -1;
        }

        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(sess->data_addr);
        addr.sin_port = htons(sess->data_port);

        if (connect(sock, &addr, sizeof(addr)) < 0) {
            ftpd_log(LOG_ERROR, "%s: connect() failed, errno=%d", __func__,
                     errno);
            closesocket(sock);
            sess->data_mode = DATA_NONE;
            return -1;
        }

        data_nonblock(sock);
        sess->data_sock = sock;
        ftpd_trace("PORT: data connection established");
    }
    else {
        return -1;
    }

    return 0;
}

/* --------------------------------------------------------------------
** Close data connection and passive listener.
** ----------------------------------------------------------------- */
void
ftpd_data_close(ftpd_session_t *sess)
{
    if (sess->data_sock >= 0) {
        closesocket(sess->data_sock);
        sess->data_sock = -1;
    }
    if (sess->pasv_sock >= 0) {
        closesocket(sess->pasv_sock);
        sess->pasv_sock = -1;
    }
    sess->data_mode = DATA_NONE;
}

/* --------------------------------------------------------------------
** A shutdown ends the transfer in flight.  Both directions ask before every
** call, so a client that is fast does not keep the server either.
** ----------------------------------------------------------------- */
static int
data_stopping(const ftpd_session_t *sess)
{
    return (sess->server->flags & FTPD_QUIESCE) != 0;
}

/* --------------------------------------------------------------------
** Why the data connection of the last transfer failed, for the reply.
** ----------------------------------------------------------------- */
#define DATA_STR(x)         #x
#define DATA_SECONDS(x)     DATA_STR(x)

const char *
ftpd_data_why(const ftpd_session_t *sess)
{
    if (data_stopping(sess))
        return "FTPD is shutting down";
    if (sess->data_failed == DATA_SILENT)
        return "no data for " DATA_SECONDS(DATA_RECV_STALL) " seconds";
    return "data connection lost";
}

/* A transfer that failed stays failed: what is left of a listing must not
** wait out the stall limit line by line. */
static int
data_fail(ftpd_session_t *sess)
{
    sess->data_failed = DATA_LOST;
    return -1;
}

/* --------------------------------------------------------------------
** Send data on data connection.
** Returns number of bytes sent, or -1 on error or shutdown.
** ----------------------------------------------------------------- */
int
ftpd_data_send(ftpd_session_t *sess, const void *buf, int len)
{
    int *err = sess->data_errno;
    int sent = 0;
    time_t stalled = 0;         /* when send() first found no room */
    int rc;

    if (sess->data_failed)
        return -1;

    while (sent < len) {
        if (data_stopping(sess)) {
            ftpd_log(LOG_INFO, "%s: stopped by the shutdown", __func__);
            return data_fail(sess);
        }

        rc = send(sess->data_sock, (const char *)buf + sent, len - sent, 0);
        if (rc > 0) {
            sent += rc;
            stalled = 0;
            continue;
        }
        if (rc < 0 && *err == EWOULDBLOCK) {
            if (stalled == 0)
                stalled = time(NULL);
            if (time(NULL) - stalled < DATA_SEND_STALL) {
                data_pause();
                continue;
            }
        }

        /* errno only carries a diagnosis when send() itself failed;
        ** for any other non-positive return it is a leftover from an
        ** earlier call and reads like a real cause. */
        ftpd_log(LOG_ERROR, "%s: send failed after %d of %d bytes, "
                 "rc=%d, errno=%d", __func__, sent, len, rc,
                 (rc < 0) ? *err : 0);
        return data_fail(sess);
    }

    /* The only place bytes are counted (with ftpd_data_recv). */
    sess->bytes_sent += sent;
    return sent;
}

/* --------------------------------------------------------------------
** Receive data from data connection.
** Returns number of bytes received, 0 on EOF, or -1 on error, shutdown or a
** client that has sent nothing for DATA_RECV_STALL seconds.
** -1 is never the end of the file: the caller must not take what it has
** for the whole of it.
** ----------------------------------------------------------------- */
int
ftpd_data_recv(ftpd_session_t *sess, void *buf, int len)
{
    int *err = sess->data_errno;
    time_t stalled = 0;         /* when recv() first found nothing */
    int rc;

    if (sess->data_failed)
        return -1;

    /* Asks for the full length.  It used to cap every receive at 256
    ** bytes, the X'75' copy segment, to work around libc370#154: recv() asked
    ** the emulator for up to 4096 per X'75', and a page translation exception
    ** part-way through restarted the instruction with the guest side resuming
    ** correctly and the host side starting over -- so the tail of a read came
    ** back as a replay of its head, silently, with the right byte count.  #122
    ** is what that looked like from outside: a 4577-byte upload stored as
    ** [0:2560] + [0:1536] + [4096:4577].
    **
    ** libc370 1.0.5 caps at the same 256 inside recv() itself, permanently --
    ** no return value or status bit lets a guest tell a patched emulator from
    ** an unpatched one, so it can never be raised again.  The cap here was
    ** therefore doing nothing the library was not already doing, while
    ** stating a fact about the emulator in a socket wrapper that has no
    ** business knowing it, and hiding any bulk path recv() might ever gain
    ** (#124).  The toolchain pin is at 2.29.2, so the runtime this links
    ** against has the library-side cap.
    **
    ** The mirror, send(), is capped the same way since libc370 2.24.0
    ** (libc370#160): one 256-byte segment per call and the short count
    ** returned, so ftpd_data_send() above needs no cap of its own, only
    ** the loop on partial writes it already has (#137).
    **
    ** The socket is non-blocking (data_nonblock), so what has arrived is
    ** returned and may be less than len. */
    for (;;) {
        if (data_stopping(sess)) {
            ftpd_log(LOG_INFO, "%s: stopped by the shutdown", __func__);
            return data_fail(sess);
        }

        *err = 0;
        rc = recv(sess->data_sock, buf, len, 0);

        /* recv() returns what it had read when a later segment fails, with
        ** that error in errno: it is a failed transfer, not a short read. */
        if (rc >= 0 && (rc == 0 || rc == len || *err == 0 ||
                        *err == EWOULDBLOCK))
            break;

        if (rc < 0 && *err == EWOULDBLOCK) {
            if (stalled == 0)
                stalled = time(NULL);
            if (time(NULL) - stalled < DATA_RECV_STALL) {
                data_pause();
                continue;
            }
            ftpd_log(LOG_ERROR, "%s: no data for %d seconds", __func__,
                     DATA_RECV_STALL);
            sess->data_failed = DATA_SILENT;
            return -1;
        }

        ftpd_log(LOG_ERROR, "%s: recv failed, errno=%d", __func__, *err);
        return data_fail(sess);
    }

    sess->bytes_recv += rc;
    return rc;
}

/* --------------------------------------------------------------------
** Send a formatted string on data connection with EBCDIC->ASCII
** translation (for LIST output etc.).
** Returns number of bytes sent, or -1 on error.
** ----------------------------------------------------------------- */
int
ftpd_data_printf(ftpd_session_t *sess, const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    int len;
    int i;

    va_start(ap, fmt);
    len = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    if (len <= 0)
        return 0;

    /* Always translate EBCDIC -> ASCII.
    ** ftpd_data_printf() is used for LIST/NLST output and protocol-
    ** formatted data which must always be ASCII on the wire, regardless
    ** of the current TYPE setting.  Binary transfers (RETR/STOR) use
    ** ftpd_data_send() directly and bypass this function.
    */
    for (i = 0; i < len; i++)
        buf[i] = ebc2asc[(unsigned char)buf[i]];

    return ftpd_data_send(sess, buf, len);
}
