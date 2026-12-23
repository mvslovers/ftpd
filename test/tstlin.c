/* TSTLIN.C
** Tests for ftpd_line_feed() -- #458: a command line that does not fit the
** command buffer must be answered with one 500 and dropped, never cut.
**
** The read loop stopped at 511 characters and handed back what it had; the
** rest of the line stayed in the socket and was read as the next command.
** "A" x 600 + "DELE x" ran the front as a command and then DELE x, which the
** client had never sent as a line of its own.
**
** The driver below plays the part of ftpd_session_getline(): it feeds a
** byte stream, in chunks of a chosen size so that the state has to survive
** from one call to the next, and records what comes out -- a line, or a
** "too long".  Bytes are given as numbers (ASCII on the wire), not as
** character literals, so that the test means the same on MVS.
**
** ftpd#lin.c is free of project and MVS headers, so this is a DUAL test.
*/
#include <stdio.h>
#include <string.h>

#include "ftpd#lin.h"
#include <mbtcheck.h>

#define BUFSZ   512             /* FTPD_MAX_CMD_LEN */
#define MAXOK   (BUFSZ - 2)     /* the longest line that is accepted */
#define CR      0x0D
#define LF      0x0A
#define FILL    0x41            /* "A" on the wire */
#define MAXEV   8

struct events {
    int n;
    int kind[MAXEV];            /* FTPD_LINE_DONE or FTPD_LINE_LONG */
    int len[MAXEV];             /* length of a DONE line */
    unsigned char first[MAXEV]; /* its first byte, 0 when empty */
    int whole[MAXEV];           /* DONE line is all FILL bytes */
};

/* Feed data[0..n) in chunks of chunk bytes, like getline over recv(). */
static void
run(const unsigned char *data, int n, int chunk,
    const unsigned char *xlat, struct events *ev)
{
    static ftpd_line_t ln;
    static char buf[BUFSZ];
    int at;
    int i;
    int end;
    int rc;

    memset(ev, 0, sizeof(*ev));
    ftpd_line_init(&ln);
    memset(buf, 0x7F, sizeof(buf));

    for (at = 0; at < n; at += chunk) {
        end = (at + chunk < n) ? at + chunk : n;
        for (i = at; i < end; i++) {
            rc = ftpd_line_feed(&ln, buf, BUFSZ, data[i], xlat);
            if (rc == FTPD_LINE_MORE)
                continue;
            if (ev->n < MAXEV) {
                int k = ev->n++;
                int j;

                ev->kind[k] = rc;
                ev->len[k] = (rc == FTPD_LINE_DONE) ? ln.len : 0;
                ev->first[k] = (unsigned char)buf[0];
                ev->whole[k] = 1;
                for (j = 0; j < ln.len; j++)
                    if ((unsigned char)buf[j] != FILL)
                        ev->whole[k] = 0;
                /* the line is NUL-terminated whatever came before */
                if (rc == FTPD_LINE_DONE && buf[ln.len] != '\0')
                    ev->whole[k] = 0;
            }
            ftpd_line_init(&ln);
            memset(buf, 0x7F, sizeof(buf));
        }
    }
}

/* n FILL bytes, then the terminator, then "x" LF as the next line */
static int
mkstream(unsigned char *out, int n, int cr, int lf, int next)
{
    int len = 0;

    memset(out, FILL, n);
    len = n;
    if (cr)
        out[len++] = CR;
    if (lf)
        out[len++] = LF;
    if (next) {
        out[len++] = 0x58;      /* "X" */
        out[len++] = CR;
        out[len++] = LF;
    }
    return len;
}

static unsigned char stream[6000];

int
main(void)
{
    static const int lens[] = { 511, 512, 513, 1000, 5000 };
    static const int chunks[] = { 1, 7, 100, 511, 512, 6000 };
    struct events ev;
    unsigned char xlat[256];
    int i;
    int c;
    int n;

    printf("=== FTPD command line assembly tests (#458) ===\n");

    /* the longest accepted line, with and without CR, in every chunking */
    for (c = 0; c < (int)(sizeof(chunks) / sizeof(chunks[0])); c++) {
        n = mkstream(stream, MAXOK, 1, 1, 1);
        run(stream, n, chunks[c], NULL, &ev);
        CHECK(ev.n == 2 && ev.kind[0] == FTPD_LINE_DONE
              && ev.len[0] == MAXOK && ev.whole[0],
              "510 characters + CR LF are accepted whole");
        CHECK(ev.n == 2 && ev.kind[1] == FTPD_LINE_DONE && ev.len[1] == 1
              && ev.first[1] == 0x58,
              "the next line after the longest one is read");

        n = mkstream(stream, MAXOK, 0, 1, 1);
        run(stream, n, chunks[c], NULL, &ev);
        CHECK(ev.n == 2 && ev.kind[0] == FTPD_LINE_DONE
              && ev.len[0] == MAXOK && ev.whole[0],
              "510 characters + bare LF are accepted whole");
    }

    /* one more character and it is too long: one answer, nothing runs */
    for (i = 0; i < (int)(sizeof(lens) / sizeof(lens[0])); i++) {
        for (c = 0; c < (int)(sizeof(chunks) / sizeof(chunks[0])); c++) {
            n = mkstream(stream, lens[i], 1, 1, 1);
            run(stream, n, chunks[c], NULL, &ev);
            CHECK(ev.n == 2 && ev.kind[0] == FTPD_LINE_LONG
                  && ev.len[0] == 0 && ev.first[0] == 0,
                  "an overlong line is reported once, as nothing");
            CHECK(ev.n == 2 && ev.kind[1] == FTPD_LINE_DONE
                  && ev.len[1] == 1 && ev.first[1] == 0x58,
                  "the line after it is a command of its own");
        }
    }

    /* the attack: the part past the limit must not turn into a command */
    memset(stream, FILL, 600);
    memcpy(stream + 600, "\x44\x45\x4C\x45\x20\x78\x0D\x0A", 8);   /* DELE x */
    run(stream, 608, 1, NULL, &ev);
    CHECK(ev.n == 1 && ev.kind[0] == FTPD_LINE_LONG,
          "600 characters + \"DELE x\" is one rejected line, not two");

    /* the boundary, with the CR and the LF either side of it */
    n = mkstream(stream, MAXOK + 1, 1, 1, 0);
    run(stream, n, 1, NULL, &ev);
    CHECK(ev.n == 1 && ev.kind[0] == FTPD_LINE_LONG,
          "511 characters + CR LF are too long");

    memset(stream, FILL, MAXOK);
    stream[MAXOK] = CR;
    stream[MAXOK + 1] = CR;
    stream[MAXOK + 2] = LF;
    run(stream, MAXOK + 3, 1, NULL, &ev);
    CHECK(ev.n == 1 && ev.kind[0] == FTPD_LINE_DONE && ev.len[0] == MAXOK,
          "CR does not count towards the limit");

    memset(stream, FILL, MAXOK + 1);
    stream[MAXOK] = CR;             /* 511th byte is a CR: 510 characters */
    stream[MAXOK + 1] = LF;
    run(stream, MAXOK + 2, 1, NULL, &ev);
    CHECK(ev.n == 1 && ev.kind[0] == FTPD_LINE_DONE && ev.len[0] == MAXOK,
          "a CR in place of the 511th character leaves 510");

    memset(stream, FILL, MAXOK + 2);
    stream[MAXOK] = CR;             /* ... and one character after it */
    stream[MAXOK + 1] = FILL;
    stream[MAXOK + 2] = LF;
    run(stream, MAXOK + 3, 1, NULL, &ev);
    CHECK(ev.n == 1 && ev.kind[0] == FTPD_LINE_LONG,
          "510 characters, CR, one more character is too long");

    /* an overlong line with an LF as its very first byte past the limit */
    n = mkstream(stream, MAXOK + 1, 0, 1, 1);
    run(stream, n, 1, NULL, &ev);
    CHECK(ev.n == 2 && ev.kind[0] == FTPD_LINE_LONG
          && ev.kind[1] == FTPD_LINE_DONE,
          "511 characters + bare LF: one 500, then the next line");

    /* two overlong lines in a row are two answers */
    n = mkstream(stream, 700, 1, 1, 0);
    n += mkstream(stream + n, 800, 1, 1, 1);
    run(stream, n, 100, NULL, &ev);
    CHECK(ev.n == 3 && ev.kind[0] == FTPD_LINE_LONG
          && ev.kind[1] == FTPD_LINE_LONG && ev.kind[2] == FTPD_LINE_DONE,
          "each overlong line gets its own answer");

    /* ordinary lines: empty, short, translated */
    stream[0] = LF;
    run(stream, 1, 1, NULL, &ev);
    CHECK(ev.n == 1 && ev.kind[0] == FTPD_LINE_DONE && ev.len[0] == 0,
          "an empty line is a line of length 0");

    for (i = 0; i < 256; i++)
        xlat[i] = (unsigned char)(i ^ 0x01);
    stream[0] = FILL;
    stream[1] = CR;
    stream[2] = LF;
    run(stream, 3, 1, xlat, &ev);
    CHECK(ev.n == 1 && ev.kind[0] == FTPD_LINE_DONE && ev.len[0] == 1
          && ev.first[0] == (FILL ^ 0x01),
          "the translation table is applied to what is stored");

    return mbt_test_summary("TSTLIN");
}
