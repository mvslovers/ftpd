# Removing FTPD

This is the supported way to take FTPD back off an MVS 3.8j system and free
its FMID for a re-install.

The main way lets SMP do the work: a dummy function, `TFTPDEL`, deletes every
release of FTPD, and the load module leaves both libraries with it. A way that
uses `UCLIN` alone stays as the [fallback](#the-fallback-uclin-alone).

> **The removal instructions in older archives are wrong.**
> `README.md` in `ftpd-1.0.?-dist.zip` says to run `RESTORE` and then
> `REJECT`. Both are refused once the FMID has been accepted, which the install
> job of those archives does in the same run as the APPLY (from 1.3.4 the accept
> job does it). From 1.1.0 the shipped README says so
> itself and points here. The `UCLIN` job in this document as it stood up to
> 1.2.0 has a second flaw: it ran both zones in one step, and on a system that
> never carried `TFTP100` the step ended early and left the ACDS untouched (see
> [the fallback](#the-fallback-uclin-alone)). Use this document instead.

> **Did you install a development build of `main`?** A build of 1.4.0-dev carries
> `TFTP140`, a build of 1.3.4-dev `TFTP134` and a build of 1.3.3-dev `TFTP133`.
> The jobs below name all three, but a release should not be installed over a
> development build unseen. Go to
> [the section on development builds](#you-installed-a-development-build-of-main)
> first.

> **If you are upgrading rather than removing, you are in the wrong document.**
> A release deletes the releases it replaces as part of its own install, and
> the scratch step below would delete the libraries the new release installs
> into.
> See the upgrade sections of [installation.md](installation.md).

## What this release put on the system

| | |
|---|---|
| FMID | `TFTP134` |
| Load module | `FTPD` |
| Target library | `FTPD.LINKLIB` |
| Distribution library | `FTPD.AFTPDLOD` |
| Sample library | `FTPD.SAMPLIB` |
| DD name SMP uses for the target library | `LINKLIB` up to 1.3.4, `FTPLINK` from 1.4.0 |

The data set names carry no version, so there is only one FTPD installation on
a system, whichever release put it there. Before 1.1.0 the names carried the
patch level (`FTPD.V1R0M2.LINKLIB`) while the FMID moved only per minor. If you
find data sets of this kind, add the qualifier to every name below. The jobs
below have not been measured on such a system.

The staging library `FTPD.FTPDLOAD` is on the list **until the accept job has
run**. The accept job of 1.3.4 scratches it; so did the install job of 1.3.3 and
earlier. A system that stopped after the install job of 1.3.4 still has it, and the
removal has to scratch it by hand (step 5). Which of the two states your system
is in decides what step 2 and step 5 show; the section
[applied, not accepted](#applied-not-accepted) says
what was measured in each.

**Earlier releases left their FMIDs behind.** Since 1.1.0 there is one FMID per
*release*: `TFTP110` is 1.1.0 and nothing else, `TFTP120` is 1.2.0,
`TFTP130` is 1.3.0, `TFTP131` is 1.3.1, `TFTP132` is 1.3.2, `TFTP133` is
1.3.3 and `TFTP134` is 1.3.4. `TFTP100` is the exception, from the policy that
came before it: it covered 1.0.0, 1.0.1 and 1.0.2 alike. Each upgrade deletes the
release before it (1.3.3 the three before it, 1.3.4 the four before it) and
leaves its id in the inventory as a mark, in both zones:

```
TFTP130   TYPE            = FUNCTION
          DELBY           = TFTP131
```

A system that went from 1.0.x through 1.1.0, 1.2.0, 1.3.0, 1.3.1, 1.3.2 and
1.3.3 to 1.3.4 carries one such mark for every step. (The 1.3.3 install deletes
`TFTP132`, `TFTP131` and `TFTP130` at once, so after it all three read
`DELBY = TFTP133`, also on a system that never had one of them. The 1.3.4
install deletes `TFTP133`, `TFTP132`, `TFTP131` and `TFTP130` at once, and
`TFTP133` then reads `DELBY = TFTP134`.) Deleting the id of the current release
and of its predecessor clears only the newest of them. Both ways below
therefore name **every id FTPD has ever used** (`TFTP100`, `TFTP110`, `TFTP120`,
`TFTP130`, `TFTP131`, `TFTP132`, `TFTP133`, `TFTP134` and `TFTP140`, the id of
1.4.0), and you need not know which releases the system has seen. The jobs are
written for releases up to 1.4.0. If a later release adds an id, it is added to
every list here.

---

## 1. Stop the server

```
/P FTPD
```

## 2. Delete the release with the dummy function

SMP deletes a function when a later function names it in a `DELETE` operand,
and it removes the load module of the deleted function from the libraries on
the way. The job below receives, applies and accepts such a function.
`TFTPDEL` has no elements. It deletes all FTPD ids up to 1.4.0 (`TFTP140`) in one
`DELETE` statement.

**`TFTPDEL` is not a release FMID.** No release of FTPD ships it, the job
brings it in by itself, and step 3 frees it again in the same flow. Do not use
it for anything else, and do not keep it on the system.

Two things in the job matter:

- The `APPLY` and the `ACCEPT` step each carry three statements:
  `HMASMP.LINKLIB`, `HMASMP.FTPLINK` and `HMASMP.AFTPDLOD`. SMP deletes the
  module from the library that a DD name points to, and it uses the name it
  recorded when the module was installed: `LINKLIB` for 1.3.4 and earlier,
  `FTPLINK` for 1.4.0. The job carries both, so you need not know which release
  installed the module. Keep all three statements, with `LINKLIB` first:
  - Without `HMASMP.AFTPDLOD`, the `ACCEPT` ends with return code 12 and the
    message `HMA2833 ** AFTPDLOD DDCARD MISSING`.
  - Without `HMASMP.LINKLIB`, on a module of 1.3.x, the `APPLY` still ends with
    return code 04 and prints the same `HMA2240` line, but it deletes from the
    library that the procedure names itself (`SYS1.LINKLIB` on the systems
    measured), and `FTPD.LINKLIB` keeps its member.
  - Without `HMASMP.FTPLINK`, on a module of 1.4.0, the `APPLY` ends with return
    code 12, and that is not harmless: see
    [if the statement was missing](#if-the-hmasmpftplink-statement-was-missing).

  The member list of the last step is the only proof. The statements come after
  the `EXEC` statement and before `SMPCNTL`, as in the install job.
- The later steps run only on `COND=(4,LT,...)`. The `RECEIVE` ends with return
  code 04, because a function without elements raises `HMA3971`. With the usual
  `COND=(0,NE,...)` the job would stop right after the receive.

**Continue the `++VER` card on a second line.** With the nine ids the card is 93
characters long. With the seven ids of 1.3.3 it was 77 characters, and a card of
that length was rejected on the test systems: the `RECEIVE` ended with return
code 08 and printed `HMA2032 ** SYNTAX ERROR IN CONTROL STATEMENT AT COL 68`,
which is where the seventh id starts, and the job ended with 12. The job below
breaks the card after `TFTP132,` and continues it on the next line, which SMP
accepts. Do not type the card on one line.

Submit this job:

```
//FTPDDEL  JOB (SYS),'FTPD DELETE',
//             CLASS=A,MSGCLASS=H,MSGLEVEL=(1,1),
//             REGION=4096K
//RECV    EXEC SMPREC
//SMPPTFIN DD  *
++FUNCTION(TFTPDEL) .
++VER(Z038) DELETE(TFTP100,TFTP110,TFTP120,TFTP130,TFTP131,TFTP132,
            TFTP133,TFTP134,TFTP140) .
/*
//SMPCNTL  DD  *
 RESETRC .
 RECEIVE SELECT(TFTPDEL) .
/*
//APPLY   EXEC SMPAPP,COND=(4,LT,RECV.HMASMP)
//HMASMP.LINKLIB  DD  DISP=SHR,DSN=FTPD.LINKLIB
//HMASMP.FTPLINK  DD  DISP=SHR,DSN=FTPD.LINKLIB
//HMASMP.AFTPDLOD DD  DISP=SHR,DSN=FTPD.AFTPDLOD
//SMPCNTL  DD  *
 APPLY S(TFTPDEL) DIS(WRITE) .
/*
//ACCEPT  EXEC SMPAPP,COND=(4,LT,APPLY.HMASMP)
//HMASMP.LINKLIB  DD  DISP=SHR,DSN=FTPD.LINKLIB
//HMASMP.FTPLINK  DD  DISP=SHR,DSN=FTPD.LINKLIB
//HMASMP.AFTPDLOD DD  DISP=SHR,DSN=FTPD.AFTPDLOD
//SMPCNTL  DD  *
 ACCEPT S(TFTPDEL) DIS(WRITE) .
/*
//MEMBERS EXEC PGM=IKJEFT01
//SYSTSPRT DD  SYSOUT=*
//SYSTSIN  DD  *
 LISTDS 'FTPD.LINKLIB' MEMBERS
 LISTDS 'FTPD.AFTPDLOD' MEMBERS
/*
//
```

Read the three SMP steps one by one. The output below was measured on a TK5
test container that had installed and accepted the published package of 1.3.4,
had then been upgraded to a package of 1.4.0 built from the source before its
release, and had accepted that (see *What has been measured* below). The receive
ends with return code 04:

```
 RECEIVE SELECT(TFTPDEL) .
----------++FUNCTION(TFTPDEL) .
----------++VER(Z038) DELETE(TFTP100,TFTP110,TFTP120,TFTP130,TFTP131,TFTP132,
----------            TFTP133,TFTP134,TFTP140) .
HMA3971    SYSMOD TFTPDEL HAS NO ELEMENTS
HMA3930    SYSMOD TFTPDEL SUCCESSFULLY RECEIVED
HMA2050    RECEIVE PROCESSING COMPLETED - HIGHEST RETURN CODE IS 04
```

The apply deletes the load module from the target library. When the release is
accepted it also ends with return code 04, because SMP does not find the release
that you remove in the restore data set (`HMA2461`):

```
 APPLY S(TFTPDEL) DIS(WRITE) .
HMA2240    SUCCESSFULLY DELETED LMOD FTPD ON FTPLINK LIBRARY
HMA2270    APPLY PROCESSING SUCCESSFULLY COMPLETED FOR SYSMOD TFTPDEL
HMA2461    SYSMOD TFTP140 NOT FOUND ON SMPSCDS LIBRARY
HMA2050    APPLY PROCESSING COMPLETED - HIGHEST RETURN CODE IS 04
```

On a system that carries 1.3.4 the same step says `ON LINKLIB LIBRARY`, and
`HMA2461` names `TFTP134`.

**When the release is only applied, not accepted**, the apply ends with return
code 00 and prints no `HMA2461`: the restore data set holds the entry. Everything
else is the same. This was measured with 1.3.4, see
[applied, not accepted](#applied-not-accepted).

The accept deletes the copy from the distribution library and ends with return
code 00:

```
 ACCEPT S(TFTPDEL) DIS(WRITE) .
HMA2240    SUCCESSFULLY DELETED MODULE FTPD ON AFTPDLOD LIBRARY
HMA2270    ACCEPT PROCESSING SUCCESSFULLY COMPLETED FOR SYSMOD TFTPDEL
HMA2050    ACCEPT PROCESSING COMPLETED - HIGHEST RETURN CODE IS 00
```

**The result is in the last step, not in the return codes.** Both libraries
must list no member. Everything else is the proof that the job ran, not that the
work happened:

```
 LISTDS 'FTPD.LINKLIB' MEMBERS
FTPD.LINKLIB
--RECFM-LRECL-BLKSIZE-DSORG
  U     **    15040   PO
--VOLUMES--
  TK5RES
--MEMBERS--
 LISTDS 'FTPD.AFTPDLOD' MEMBERS
FTPD.AFTPDLOD
--RECFM-LRECL-BLKSIZE-DSORG
  U     **    15040   PO
--VOLUMES--
  TK5DLB
--MEMBERS--
```

If a step ends higher than 04, the following `APPLY` or `ACCEPT` step does not
run; the last step does, and shows what is still there. Read the output of the
failed step; do not repeat the job before you know what it did.

**What has been measured.** The jobs of steps 2 and 3 as printed here were run on
test containers started from the MVS/CE and from the TK5 image, with the
published package of 1.3.4 and a package of 1.4.0 built from the source before
its release:

| State of the system | Run on |
|---|---|
| 1.3.4 installed and accepted | MVS/CE and TK5 |
| 1.4.0 accepted, upgraded from an accepted 1.3.4 | MVS/CE and TK5 |
| 1.4.0 accepted, first installation | MVS/CE and TK5 |

In all of them the `RECEIVE` ended RC 04, the `APPLY` RC 04 with `HMA2461`, the
`ACCEPT` RC 00, both libraries were empty afterwards and the job ended CC 0004.
Both `UCLIN` steps of step 3 ended RC 00, and all twenty `LIST` statements
answered "not found". A test member named `FTPD` that had been put into
`SYS1.LINKLIB` was still there and unchanged after every step.

The job **as it was for 1.3.4**, without the `FTPLINK` statements and without
`TFTP140`, and the scratch jobs of step 5, were run with the published package of
1.3.4 on TK5 test containers in three states of the system:

| State | How it was reached |
|---|---|
| accepted | 1.3.3 installed, then the install job and the accept job of 1.3.4 (an upgrade) |
| applied, first install | the allocation job and the install job of 1.3.4, no accept job |
| applied, upgrade | 1.3.3 installed, then the install job of 1.3.4 only |

In all three states the `RECEIVE` ended RC 04, `ACCEPT` ended RC 00, both
libraries were empty afterwards, and the job ended CC 0004. The `APPLY` ended RC 04
with `HMA2461` in the accepted state and RC 00 without it in both applied
states. The `ACCEPT` printed `HMA2240 SUCCESSFULLY DELETED MODULE FTPD ON AFTPDLOD
LIBRARY` where the distribution library held a copy (the accepted state, and the
applied upgrade, where it still held the module of 1.3.3), and not in the applied
first install, where it was empty. The jobs of step 3 gave the same output in all
three states, and the scratch job of step 5 ended CC 0000.

The earlier runs, with the package of 1.3.3 (built from the source of the release
before it was published, banner `1.3.3-DEV`), on a system that started from
the TK5 image with 1.2.0 and had gone through 1.3.0, 1.3.1 and 1.3.2 to 1.3.3,
gave the same return codes. So did a system that carried 1.2.0 through SMP and had
received the install job of 1.3.3 on top of it, which copies nothing (see
[installation.md](installation.md)): there `TFTP120` still owned the module, and the
`APPLY` printed `HMA2461` twice, for `TFTP120` and for `TFTP133`.

The job of step 2 as printed here also removed a new installation of 1.3.4 that
was accepted without an upgrade before it, on an MVS/CE test container; steps 3
and 5 were not run there. A 1.4.0 that is applied and not accepted is in
[Applied, not accepted](#applied-not-accepted).

**Not measured:** a system with 1.4.0 applied over 1.3.4 and not accepted; a
system whose data sets carry the patch level in their names; a dummy function with
a `++MAC` element instead of none; and a system where `PURGE=NO` is set. Whatever
the system, the `LIST` in step 4 is the proof.

### If the `HMASMP.FTPLINK` statement was missing

A removal job without the two `HMASMP.FTPLINK` statements, run on a system with
1.4.0, ends its `APPLY` with return code 12:

```
HMA2833 ** FTPLINK DDCARD MISSING
HMA3020    APPLY PROCESSING TERMINATED FOR SYSMOD TFTP140 - REASON = DELETE PROCESSING FAILURE
HMA3703 ** APPLY PROCESSING TERMINATED BECAUSE FUNCTION SYSMOD TFTP140 FAILED
```

Both libraries still hold the module, but the inventory has changed already. In
the measured run, `LIST CDS MOD(FTPD)` found nothing afterwards and `TFTP140` had
the status `ERR`. **Running the correct job afterwards is then not enough:** it
removes the ids and empties `FTPD.AFTPDLOD`, but `FTPD.LINKLIB` keeps its member
`FTPD`, and the entry `LMOD(FTPD)` stays in the CDS with
`SYSTEM LIBRARY = FTPLINK`. A later install of 1.3.4 on that system ended with
`HMA2832 ** FTPLINK DDCARD MISSING` at `APPLY CHECK`.

The way out that was measured:

1. Take the received dummy function out again, or the job of step 2 cannot
   receive it a second time: `REJECT S(TFTPDEL) .` under `SMPAPP` (return code
   00).
2. Submit the job of step 2, with all its statements.
3. Run step 3 and scratch the libraries as in step 5. That removes the member that
   is left in `FTPD.LINKLIB`.
4. Delete the entry that is left in the CDS:

```
//FTPDUCL  JOB (SYS),'FTPD UNINSTALL',
//             CLASS=A,MSGCLASS=H,MSGLEVEL=(1,1),
//             REGION=4096K
//UCL     EXEC SMPAPP
//SMPCNTL  DD  *
 UCLIN CDS .
  DEL LMOD(FTPD) .
 ENDUCL .
/*
//
```

   It answers `HMA2550 UPDATE COMPLETE FOR FTPD`. After it, 1.3.4 installed with
   every step RC 00.

This was measured on an MVS/CE and on a TK5 test container, each with a first
installation of 1.4.0, accepted. The two installs of 1.3.4, the one that failed
and the one after the way out, were run on MVS/CE only.

## 3. Free the ids

The dummy function has not made the ids free. It has left `TFTPDEL` itself in
both zones, with the status `REC APP ACC`, and a mark `DELBY = TFTPDEL` on every
id it deleted. This job removes the ten entries from the CDS (what is applied)
and the ACDS (what is accepted). It changes the two SMP data bases and no
library:

```
//FTPDUCL  JOB (SYS),'FTPD UNINSTALL',
//             CLASS=A,MSGCLASS=H,MSGLEVEL=(1,1),
//             REGION=4096K
//UCLCDS  EXEC SMPAPP
//SMPCNTL  DD  *
 UCLIN CDS .
  DEL SYSMOD(TFTPDEL) .
  DEL SYSMOD(TFTP140) .
  DEL SYSMOD(TFTP134) .
  DEL SYSMOD(TFTP133) .
  DEL SYSMOD(TFTP132) .
  DEL SYSMOD(TFTP131) .
  DEL SYSMOD(TFTP130) .
  DEL SYSMOD(TFTP120) .
  DEL SYSMOD(TFTP110) .
  DEL SYSMOD(TFTP100) .
 ENDUCL .
/*
//UCLACDS EXEC SMPAPP
//SMPCNTL  DD  *
 UCLIN ACDS .
  DEL SYSMOD(TFTPDEL) .
  DEL SYSMOD(TFTP140) .
  DEL SYSMOD(TFTP134) .
  DEL SYSMOD(TFTP133) .
  DEL SYSMOD(TFTP132) .
  DEL SYSMOD(TFTP131) .
  DEL SYSMOD(TFTP130) .
  DEL SYSMOD(TFTP120) .
  DEL SYSMOD(TFTP110) .
  DEL SYSMOD(TFTP100) .
 ENDUCL .
/*
//LIST    EXEC SMPAPP
//SMPCNTL  DD  *
 RESETRC .
 LIST CDS  SYSMOD(TFTPDEL) .
 LIST ACDS SYSMOD(TFTPDEL) .
 LIST CDS  SYSMOD(TFTP140) .
 LIST ACDS SYSMOD(TFTP140) .
 LIST CDS  SYSMOD(TFTP134) .
 LIST ACDS SYSMOD(TFTP134) .
 LIST CDS  SYSMOD(TFTP133) .
 LIST ACDS SYSMOD(TFTP133) .
 LIST CDS  SYSMOD(TFTP132) .
 LIST ACDS SYSMOD(TFTP132) .
 LIST CDS  SYSMOD(TFTP131) .
 LIST ACDS SYSMOD(TFTP131) .
 LIST CDS  SYSMOD(TFTP130) .
 LIST ACDS SYSMOD(TFTP130) .
 LIST CDS  SYSMOD(TFTP120) .
 LIST ACDS SYSMOD(TFTP120) .
 LIST CDS  SYSMOD(TFTP110) .
 LIST ACDS SYSMOD(TFTP110) .
 LIST CDS  SYSMOD(TFTP100) .
 LIST ACDS SYSMOD(TFTP100) .
/*
//
```

Every `DEL` finds its entry, because the dummy function left a mark for every id
it named, also for those that the system never had. Both `UCLIN` steps end with
return code 00, and each `DEL` reports `HMA2550 UPDATE COMPLETE`. This is the
output of step `UCLCDS` with ten entries, measured on the TK5 system of step 2:

```
 UCLIN CDS .
  DEL SYSMOD(TFTPDEL) .
HMA2550    UPDATE COMPLETE FOR TFTPDEL
  DEL SYSMOD(TFTP140) .
HMA2550    UPDATE COMPLETE FOR TFTP140
  DEL SYSMOD(TFTP134) .
HMA2550    UPDATE COMPLETE FOR TFTP134
  DEL SYSMOD(TFTP133) .
HMA2550    UPDATE COMPLETE FOR TFTP133
  DEL SYSMOD(TFTP132) .
HMA2550    UPDATE COMPLETE FOR TFTP132
  DEL SYSMOD(TFTP131) .
HMA2550    UPDATE COMPLETE FOR TFTP131
  DEL SYSMOD(TFTP130) .
HMA2550    UPDATE COMPLETE FOR TFTP130
  DEL SYSMOD(TFTP120) .
HMA2550    UPDATE COMPLETE FOR TFTP120
  DEL SYSMOD(TFTP110) .
HMA2550    UPDATE COMPLETE FOR TFTP110
  DEL SYSMOD(TFTP100) .
HMA2550    UPDATE COMPLETE FOR TFTP100
 ENDUCL .
HMA2050    UCLIN PROCESSING COMPLETED - HIGHEST RETURN CODE IS 00
```

Step `UCLACDS` gives the same. Any other message is not expected.

**This job depends on step 2.** For an id that is not in the zone, `DEL SYSMOD`
ends the step with return code 08 (see the fallback). Only the marks of the
dummy function make all ten ids exist, so run this job after step 2 and not
instead of it.

## 4. Read the LIST — this is the actual result

The last step of the job is the result. For every id, in both zones, it must
answer that the entry was not found. These are the first two of the twenty
statements, as the step printed them (all twenty answered the same in every run
of step 2):

```
 RESETRC .
 LIST CDS  SYSMOD(TFTPDEL) .
LIST     SELECT SUMMARY REPORT FOR SMPCDS
THE FOLLOWING SELECTED ENTRIES WERE NOT FOUND OR WERE NOT ELIGIBLE FOR PROCESSING
 TYPE        NAME
 SYSMOD      TFTPDEL
 LIST ACDS SYSMOD(TFTPDEL) .
LIST     SELECT SUMMARY REPORT FOR SMPACDS
THE FOLLOWING SELECTED ENTRIES WERE NOT FOUND OR WERE NOT ELIGIBLE FOR PROCESSING
 TYPE        NAME
 SYSMOD      TFTPDEL
```

The step must end with the highest return code 04. **Return code 04 together
with this answer means that the FMID is free**, and `TFTPDEL` with it. Both
zones count: an id gone from one and still in the other is not free.

**Read the stanzas, not the return code of the step.** A mark that is still
there answers with return code 00, so it does not raise the return code of the
step above the 04 that you expect. The job has twenty `LIST` statements, and all
twenty must show the id as not found. A stanza that names `TYPE = FUNCTION` is an
entry that is still there, whether it shows the status `REC APP ACC` or only a
`DELBY` of its successor. This is what the statements
`LIST CDS SYSMOD(TFTP132)` and `LIST CDS SYSMOD(TFTPDEL)` print after step 2,
before step 3 has run. The output was taken with release 1.3.2 and the dummy
function of that release, which ended with `TFTP132`; it was not taken again
with 1.3.3 or 1.3.4. The stanzas have the same form, and with the job of this
document the `DELETE` line of `TFTPDEL` ends with `TFTP140` (the stanzas of the
`DELBY = TFTP134` marks of an installed 1.3.4 were seen in the install runs):

```
 LIST CDS  SYSMOD(TFTP132) .
SMPCDS   SYSMOD ENTRIES
  NAME
TFTP132   TYPE            = FUNCTION
          DELBY           = TFTPDEL

 LIST CDS  SYSMOD(TFTPDEL) .
SMPCDS   SYSMOD ENTRIES
  NAME
TFTPDEL   TYPE            = FUNCTION
          STATUS          = REC  APP  ACC
          FMID            = TFTPDEL
          DATE/TIME REC   = 26.301  12:42:08
                    APP   = 26.301  12:42:23
                    ACC   = 26.301  12:42:37
          DELETE VER(001) = TFTP100   TFTP110   TFTP120   TFTP130   TFTP131   TFTP132
```

## 5. Scratch the libraries

After step 2 the two libraries are empty, but they still exist. The allocation
job of the installation creates both with `DISP=(NEW,CATLG,DELETE)` and is
meant for names that are free. Delete them in a job of your own:

```
//FTPDSCR  JOB (SYS),'FTPD SCRATCH',
//             CLASS=A,MSGCLASS=H,MSGLEVEL=(1,1),
//             REGION=4096K
//IDCAMS  EXEC PGM=IDCAMS
//SYSPRINT DD  SYSOUT=*
//SYSIN    DD  *
  DELETE FTPD.LINKLIB  NONVSAM SCRATCH PURGE
  DELETE FTPD.AFTPDLOD NONVSAM SCRATCH PURGE
/*
//
```

Each statement ends with `IDC0550I ENTRY (A) ... DELETED` and the job ends CC 0000
(measured in the three states of step 2).

**If the accept job never ran, the staging library `FTPD.FTPDLOAD` is still
there** (`LISTCAT LEVEL(FTPD)` shows it), and the job above does not name it. The
removal of step 2 does not touch it either. Add

```
  DELETE FTPD.FTPDLOAD NONVSAM SCRATCH PURGE
```

to the job in that case. It was scratched in the same way in the two applied states
of step 2, with `IDC0550I`. Do not add the statement when the library is not
there: a `DELETE` of a name that is not cataloged ends with `IDC3012I` and a return
code above 0 (not run here).

**Do this only when you remove FTPD for good.** After an upgrade, these are the
data sets that the next release installs into; leave them. `FTPD.SAMPLIB` may
stay. The install job scratches it itself the next time. If you remove it too,
`DELETE FTPD.SAMPLIB NONVSAM SCRATCH PURGE` ended with `IDC0550I`.

## Applied, not accepted

The install job of 1.3.4 ends after the `APPLY`, and the accept job is a job of
its own ([installation.md](installation.md), section 1 and step 9a). A system that
has run the first and not the second holds `TFTP134` as applied (`REC APP` in the
target zone, nothing in the distribution zone) and still has the staging library
`FTPD.FTPDLOAD`. What the removal does there, measured with the published package
of 1.3.4 on TK5 test containers, for a first install and for an upgrade over an
accepted 1.3.3:

- **The main way works unchanged** (steps 1 to 5). The job of step 2 ended CC 0004
  in both states, like in the accepted state, with two differences: the `APPLY`
  ended RC 00 and printed no `HMA2461` (the restore data set holds the entry), and,
  on the first install, the `ACCEPT` printed no `HMA2240` for the distribution
  library, which was empty. Both libraries were empty afterwards. The jobs of step 3
  printed the same, and all eighteen `LIST` statements answered "not found".
- **The staging library has to be scratched by hand** (step 5): neither step 2 nor
  step 3 touches `FTPD.FTPDLOAD`, and the scratch job of step 5 does not name it.
- **On a first install, a `RESTORE` takes the function out too.** Measured: job
  `RESTORE S(TFTP134)` with `HMASMP.LINKLIB` and `HMASMP.AFTPDLOD` statements, RC
  00, `HMA2240 SUCCESSFULLY DELETED LMOD FTPD ON LINKLIB LIBRARY` and `HMA2270`. The
  entry of `TFTP134` is gone from the target zone afterwards, and the marks
  `DELBY = TFTP134` on `TFTP130` to `TFTP133` stay. A `REJECT S(TFTP134)` after it
  ends RC 12 (`HMA2462 ** SYSMOD TFTP134 NOT FOUND ON SMPPTS LIBRARY`): nothing is
  left to reject. The install job of the same package ran again with every step RC
  00 afterwards. How to clear the four marks was not run; the fallback below is the
  way that does not need the function.
- **With 1.4.0 the statement is `HMASMP.FTPLINK`** instead of `HMASMP.LINKLIB`.
  On a first installation, `RESTORE S(TFTP140)` with `HMASMP.FTPLINK` and
  `HMASMP.AFTPDLOD` statements ended RC 00 with `HMA2240 SUCCESSFULLY DELETED LMOD
  FTPD ON FTPLINK LIBRARY`, and the install job ran again with every step RC 00.
  After the upgrade from 1.3.4 it was refused like the one below, with `HMA2452`
  and `TFTP140`, and changed nothing.
- **The job of step 2 removes a 1.4.0 that is applied and not accepted.** Measured
  on a TK5 test container with a first installation: the job ended CC 0004, the
  `APPLY` RC 00 without `HMA2461`, the `ACCEPT` RC 00 without an `HMA2240` for the
  distribution library, and both libraries were empty afterwards. Steps 3 and 5
  were not run there.
- **After an upgrade, a `RESTORE` is refused.** Measured with the new module in
  `FTPD.LINKLIB` and `TFTP133` accepted:

  ```
  HMA2452 ** SYSMOD TFTP134 SELECTED FOR RESTORE DELETES SYSMODS
  HMA3703 ** RESTORE PROCESSING TERMINATED BECAUSE FUNCTION SYSMOD TFTP134 FAILED
  ```

  The job ended RC 12 and changed nothing. The jobs of 1.3.4 say without a limit
  that a `RESTORE` can still take the function out until the `ACCEPT`: that holds
  for the first install and not here. From 1.4.0 the comments of the install and
  accept jobs give this promise for a first install only. The main way is the way
  out.
- **A received, not applied `TFTP134`** (the install job ended in a JCL error at
  `APPLYCHK`, see the troubleshooting table of
  [installation.md](installation.md)) is taken out with `REJECT S(TFTP134)`, RC 00
  (measured). The accept job on such a system was not run.
- **The accept job on a system where `TFTP134` is not applied**, for example after
  the removal, ends CC 0008: `GUARD` RC 04, `NOTAPPL` RC 08, no `ACCEPT`, no
  `CLEANUP`, nothing changed (measured after a removal). So the accept job cannot
  undo a removal or accept something that is not there.

## The fallback: UCLIN alone

Use this way when the dummy function cannot be used. After step 1, submit this
job instead of steps 2 and 3. It changes the two SMP data bases and no library.
In the first line of each block, name the FMID that the system carries
(`LIST CDS MOD(FTPD) .` shows it as `FMID`); the job names `TFTP140`:

```
//FTPDUCL  JOB (SYS),'FTPD UNINSTALL',
//             CLASS=A,MSGCLASS=H,MSGLEVEL=(1,1),
//             REGION=4096K
//UCLCDS  EXEC SMPAPP
//SMPCNTL  DD  *
 UCLIN CDS .
  DEL SYSMOD(TFTP140) MOD(FTPD) .
  DEL MOD(FTPD) .
  DEL LMOD(FTPD) .
  DEL SYSMOD(TFTP140) .
  DEL SYSMOD(TFTP134) .
  DEL SYSMOD(TFTP133) .
  DEL SYSMOD(TFTP132) .
  DEL SYSMOD(TFTP131) .
  DEL SYSMOD(TFTP130) .
  DEL SYSMOD(TFTP120) .
  DEL SYSMOD(TFTP110) .
  DEL SYSMOD(TFTP100) .
 ENDUCL .
/*
//UCLACDS EXEC SMPAPP
//SMPCNTL  DD  *
 UCLIN ACDS .
  DEL SYSMOD(TFTP140) MOD(FTPD) .
  DEL MOD(FTPD) .
  DEL SYSMOD(TFTP140) .
  DEL SYSMOD(TFTP134) .
  DEL SYSMOD(TFTP133) .
  DEL SYSMOD(TFTP132) .
  DEL SYSMOD(TFTP131) .
  DEL SYSMOD(TFTP130) .
  DEL SYSMOD(TFTP120) .
  DEL SYSMOD(TFTP110) .
  DEL SYSMOD(TFTP100) .
 ENDUCL .
/*
//LIST    EXEC SMPAPP
//SMPCNTL  DD  *
 RESETRC .
 LIST CDS  SYSMOD(TFTP140) .
 LIST ACDS SYSMOD(TFTP140) .
 LIST CDS  SYSMOD(TFTP134) .
 LIST ACDS SYSMOD(TFTP134) .
 LIST CDS  SYSMOD(TFTP133) .
 LIST ACDS SYSMOD(TFTP133) .
 LIST CDS  SYSMOD(TFTP132) .
 LIST ACDS SYSMOD(TFTP132) .
 LIST CDS  SYSMOD(TFTP131) .
 LIST ACDS SYSMOD(TFTP131) .
 LIST CDS  SYSMOD(TFTP130) .
 LIST ACDS SYSMOD(TFTP130) .
 LIST CDS  SYSMOD(TFTP120) .
 LIST ACDS SYSMOD(TFTP120) .
 LIST CDS  SYSMOD(TFTP110) .
 LIST ACDS SYSMOD(TFTP110) .
 LIST CDS  SYSMOD(TFTP100) .
 LIST ACDS SYSMOD(TFTP100) .
 LIST CDS  MOD(FTPD) LMOD(FTPD) .
 LIST ACDS MOD(FTPD) .
/*
//
```

Every `DEL` that finds its entry reports `HMA2550 UPDATE COMPLETE`. An id that
was never in the zone is reported as `HMA2532` and `HMA2560`, and the step ends
with return code 08. That is expected for the ids your system never had; the
statements after it are still processed. It is no sign that a line did what you
wanted, and a step that ends with return code 08 can also hide a statement that
failed for another reason. Read every message, and take the `LIST` as the only
proof. This is the output of step `UCLCDS` on a system with a new installation
of release 1.3.2, with the job of that release, which named `TFTP132` where the
job above names `TFTP140` and had no line for `TFTP133`, `TFTP134` or `TFTP140`.
`TFTP131` is in the zone as the mark that the install left; `TFTP130`,
`TFTP120`, `TFTP110` and `TFTP100` were never in it:

```
 UCLIN CDS .
  DEL SYSMOD(TFTP132) MOD(FTPD) .
HMA2550    UPDATE COMPLETE FOR TFTP132
  DEL MOD(FTPD) .
HMA2550    UPDATE COMPLETE FOR FTPD
  DEL LMOD(FTPD) .
HMA2550    UPDATE COMPLETE FOR FTPD
  DEL SYSMOD(TFTP132) .
HMA2550    UPDATE COMPLETE FOR TFTP132
  DEL SYSMOD(TFTP131) .
HMA2550    UPDATE COMPLETE FOR TFTP131
  DEL SYSMOD(TFTP130) .
HMA2532 ** SYSMOD ENTRY TFTP130 TO BE DELETED DOES NOT EXIST
HMA2560    UPDATE PROCESSING TERMINATED - UPDATE NOT COMPLETE
  DEL SYSMOD(TFTP120) .
HMA2532 ** SYSMOD ENTRY TFTP120 TO BE DELETED DOES NOT EXIST
HMA2560    UPDATE PROCESSING TERMINATED - UPDATE NOT COMPLETE
  DEL SYSMOD(TFTP110) .
HMA2532 ** SYSMOD ENTRY TFTP110 TO BE DELETED DOES NOT EXIST
HMA2560    UPDATE PROCESSING TERMINATED - UPDATE NOT COMPLETE
  DEL SYSMOD(TFTP100) .
HMA2532 ** SYSMOD ENTRY TFTP100 TO BE DELETED DOES NOT EXIST
HMA2560    UPDATE PROCESSING TERMINATED - UPDATE NOT COMPLETE
 ENDUCL .
HMA2050    UCLIN PROCESSING COMPLETED - HIGHEST RETURN CODE IS 08
HMA2050    HMASMP PROCESSING COMPLETED - HIGHEST RETURN CODE IS 08
```

Step `UCLACDS` gives the same, without the `LMOD` statement.

The fallback was not run with 1.3.3 or 1.3.4. It was run with the job above on an
MVS/CE test container with 1.4.0 accepted: both `UCLIN` steps ended with return
code 08 (`HMA2532` for `TFTP100`, `TFTP110` and `TFTP120`, which the system never
had), and all twenty `LIST` statements answered "not found".

**The two zones have a step each for a reason.** After a step has ended with
return code 08, SMP does not execute the next `UCLIN` of the same step: it
answers `HMA2293 ** CONTROL STATEMENT IGNORED DUE TO PREVIOUS ERROR` and does
nothing. With both blocks in one step, the ids that the system never had would
leave the ACDS untouched. Measured on a system with a new installation of
1.3.2 (not repeated with 1.3.3 or 1.3.4), with both blocks of the job above in one
step: the `UCLIN CDS` block ended with return code 08 at `DEL SYSMOD(TFTP130)`,
the `UCLIN ACDS` block that followed was ignored, the step ended with return
code 12, and `LIST ACDS SYSMOD(TFTP132)` still showed the entry.

Then read the `LIST` as in step 4, here twenty statements without `TFTPDEL` and
with the two module entries, and, if you remove FTPD for good, scratch the
libraries as in step 5. `UCLIN` changes only the inventory: until you scratch
them, the load module is still in the target library, and the copy that SMP
accepted is in the distribution library. (If the accept job of 1.3.4 never ran,
the distribution zone holds no entry for `TFTP134` and the distribution library
no copy, and `FTPD.FTPDLOAD` is still there. The fallback was not run in that
state, so expect the `UCLACDS` statements for `TFTP134` to find nothing, and take
the `LIST` as the proof.)

## You installed a development build of `main`

A development build of `main` is packaged under the FMID of the release that
`main` is heading for. A build of 1.3.4-dev carries `TFTP134`, the id of the
released 1.3.4. A build packaged while `main` was 1.3.3-dev carries `TFTP133`,
the id of the released 1.3.3. A build that was packaged before that was a build
of 1.4.0-dev and carries `TFTP140`, although 1.4.0 is not released. If you
installed such a package by SMP, the system holds an id that you have to deal
with before you install a release.

- **`TFTP140`, `TFTP134` and `TFTP133`** are named by the main way, which
  therefore removes such a build. A release carries the same id as the builds
  that were packaged on the way to it, so SMP cannot tell the development build
  from the release; if the module on your system says `-DEV` in its banner, it is
  the build. To install a release over it, clean the system up with the steps
  below first. What SMP does with a release package when its id is already
  installed has not been measured with FTPD, so remove the build first.
- A build that was packaged before the DD name changed installed the module
  through `LINKLIB`, a later one through `FTPLINK`. The jobs carry both
  statements.

Ask SMP which id the system carries, with this job under the SMP procedure of
your system (it is the one of step 2a in [installation.md](installation.md)):

```
//LIST    EXEC SMPAPP
//SMPCNTL  DD  *
 LIST CDS  MOD(FTPD) .
/*
```

If the banner of your server says `-DEV` and the `FMID` is `TFTP140`, `TFTP134`
or `TFTP133`, you are in the right section. So you are with any `FMID` that the
jobs of the main way do not name; put that id into them as described at the end of
this section.

The steps are those of the main way, with two differences: the release package is
on the system before FTPD stops, and the libraries stay.

### 1. Upload the release package first

FTPD is the way the package gets onto the system, and you stop it in the next
step. Upload both `.xmit` files of the release now, in binary, as described in
step 3 of [installation.md](installation.md), and edit the install job of the
package for your data set names. Do not run it yet.

### 2. Stop the server

```
/P FTPD
```

### 3. Delete the development build with the dummy function

Submit the job of [step 2](#2-delete-the-release-with-the-dummy-function) as it
is. The `APPLY` prints exactly one `HMA2461`, and it names the development id. The
member lists are empty, as in step 2.

**Check this step before you go on.** If the `RECEIVE` ended with 08, as it does
with the one-line `++VER` card, the job removed nothing: the member lists of its
last step still name `FTPD` in both libraries. Do not run step 4 then, because
`UCLIN` changes only the inventory and leaves the load module where it is. Fix
the card and run this step again. Go on when the `APPLY` and the `ACCEPT` have
printed their `HMA2240` lines and both member lists are empty.

### 4. Free the ids

Submit the job of [step 3](#3-free-the-ids) as it is, and read its `LIST` as in
[step 4](#4-read-the-list--this-is-the-actual-result).

### 5. Do not scratch the libraries

If you install a release next, leave out step 5 of the main way. The release
installs into `FTPD.LINKLIB` and `FTPD.AFTPDLOD`, which are empty now.

**If you want FTPD gone and install no release,** you need no release package:
leave out section 1 above, and scratch the libraries as in
[step 5](#5-scratch-the-libraries) of the main way after step 4 here. Then
continue with [what is not removed](#what-is-not-removed-because-smp-never-owned-it).
Steps 2 to 4 of this section have been run, and step 5 of the main way is the
one that scratches the libraries. The combination of the two has not been run.

### 6. Install the release

Run the install job of the release package that you prepared in section 1.
**Do not run the allocation job.** It allocates both libraries `NEW`, and the
libraries exist. This has not been run: the test runs skipped the allocation job
after the development install. The steps and the checks are those of the upgrade in
[installation.md](installation.md).

The package of 1.3.4 has three jobs. Its install job ends after the `APPLY`, and
the accept job does the `ACCEPT` (see [installation.md](installation.md)); the flow
of this section was not run with that package. The excerpts below are from the
package of 1.3.2, whose install job also accepted: `RECEIVE`, `APPLY CHECK`, `APPLY`
and `ACCEPT` all ended with return code 00. The `APPLY` printed no `HMA2461`. Both
steps copy the module, and that is the line to look for (with the package of 1.3.4,
the `LIBRARY=AFTPDLOD` line is in the accept job):

```
 APPLY S(TFTP132) DIS(WRITE) .
HMA2380    COPY SUCCESSFUL - MOD=FTPD - LMOD=FTPD - LIBRARY=LINKLIB - SYSMOD=TFTP132 - RETURN CODE=00
HMA2270    APPLY PROCESSING SUCCESSFULLY COMPLETED FOR SYSMOD TFTP132
HMA2050    APPLY PROCESSING COMPLETED - HIGHEST RETURN CODE IS 00

 ACCEPT S(TFTP132) DIS(WRITE) .
HMA2380    COPY SUCCESSFUL - MOD=FTPD - LMOD=FTPD - LIBRARY=AFTPDLOD - SYSMOD=TFTP132 - RETURN CODE=00
HMA2270    ACCEPT PROCESSING SUCCESSFULLY COMPLETED FOR SYSMOD TFTP132
HMA2050    ACCEPT PROCESSING COMPLETED - HIGHEST RETURN CODE IS 00
```

### 7. Check the result

List the members of `FTPD.LINKLIB` and `FTPD.AFTPDLOD`: `FTPD` must be in both
(with the package of 1.3.4, `FTPD.AFTPDLOD` is filled by the accept job, not by the
install job).
Then `LIST CDS MOD(FTPD) .` must show the `FMID` of the release you installed.
Start FTPD and read the banner; it must name the release:

```
FTPD000I FTPD 1.3.2 (xxxxxxx) STARTING
```

On the test systems the two member lists name `FTPD` in both libraries:

```
 LISTDS 'FTPD.LINKLIB' MEMBERS
FTPD.LINKLIB
--MEMBERS--
  FTPD
 LISTDS 'FTPD.AFTPDLOD' MEMBERS
FTPD.AFTPDLOD
--MEMBERS--
  FTPD
```

`LIST CDS MOD(FTPD) .` and `LIST ACDS MOD(FTPD) .` each answer with the release
as `FMID` and `RMID`. This is the answer of the `CDS`:

```
 LIST CDS  MOD(FTPD) .
FTPD      LASTUPD         = TFTP132  TYPE=ADD
          LIBRARIES       = DISTLIB=AFTPDLOD
          FMID            = TFTP132
          RMID            = TFTP132
          LMOD            = FTPD
```

The server starts under the release (the line `FTPD062W` in the output below
depends on your parameter file):

```
  FTPD000I FTPD 1.3.2 (xxxxxxx) STARTING
  FTPD005I LIBC370 2.25.1 (FCDE4E8)
  ...
  FTPD001I FTPD 1.3.2 READY
```

After a development build that carries the id of the release, the `FMID` is the
same either way. The banner tells them apart: it must not end in `-DEV`.

**A banner that says `1.4.0-DEV`, `1.3.4-DEV` or `1.3.3-DEV` after this means that the server was loaded
from another library.** `mbt deploy` writes a development build to
`FTPD.DEV.LINKLIB` by default, and a procedure whose `STEPLIB` names that
library ahead of `FTPD.LINKLIB` loads the module from there. An SMP `DELETE`
acts only on the libraries that the `HMASMP` statements of its own job
name, and the release install writes to `FTPD.LINKLIB`. Neither touches
`FTPD.DEV.LINKLIB`. So every check above can pass, `FTPD.LINKLIB` can hold the
release, and the server that starts is still the development build. Read the
`STEPLIB` of your started task procedure. If `FTPD.DEV.LINKLIB` is named there,
take it out, or scratch the library if you do not need it any more, and start
FTPD again. The behaviour of SMP was measured on an MVS/CE system with another
product that is built and deployed the same way; it has not been run with FTPD.

**What has been measured.** The flow of this section was run, with the jobs as
they were then (without the `FTPLINK` statements, and with `TFTP140` added to
their lists for a build that had installed through `LINKLIB`), on a test
system started from the TK5 image and on one started from the MVS/CE image,
each with its own run for the steps above and for the check that follows. Both
carried a development build of 1.4.0 (`TFTP140`) that was installed with its own
install job, but they did not hold the same history. On the MVS/CE system there
was no earlier FTPD in the inventory, and the `APPLY` of the development build
ended with return code 00. On the TK5 system the image held an SMP installation
of 1.2.0 (`TFTP120`) and the development build was installed over it: its
`APPLY` ended with return code 04 and one `HMA2461 SYSMOD TFTP120 NOT FOUND ON
SMPSCDS LIBRARY`. Both systems gave the same return codes and the same messages
in every step of this section, with one difference in a report that this
document does not quote: the status report of the `APPLY` in step 3 lists
`TFTP110` as `PREVIOUSLY DELETED` on the TK5 system and as `NOT PREVIOUSLY
INSTALLED` on the MVS/CE system.

Where this section speaks of release 1.3.2, the runs used the package of its
release candidate. It carries the same FMID, `TFTP132`, and the source of the
module did not change between the candidate and the release. The banner hash is
that of the candidate, and the text shows a placeholder for it. **This section
was not run again for 1.3.3 or 1.3.4.** The screens in steps 6 and 7 and the
check that follows them are those of 1.3.2 with `TFTP132` in them; with 1.3.4
the same lines name `TFTP134` and `1.3.4`. The case that the release `TFTP134`
is installed over a development build of 1.3.4 that carries the same id was not
measured at all, which is why this section tells you to remove the development
build first.

**The development id keeps the module.** The check was to install the 1.3.2
package over the development build without this section. `RECEIVE`, `APPLY` and `ACCEPT`
all end with return code 00, and the job prints no `HMA2380` line: SMP copies
nothing. The summary of the `APPLY` and of the `ACCEPT` lists `MOD FTPD` as `NOT SEL`. `LIST CDS MOD(FTPD)`
still names `TFTP140` as `FMID` and `RMID` in both zones, and the server that
you start announces itself as 1.4.0-DEV. Only the member lists, the `LIST` and
the banner show this. The return codes do not.

**What has not been measured.** A system with a longer history than the TK5
system, for example one that holds ids from earlier releases that SMP lost track
of. A development build of 1.3.4-dev (`TFTP134`) or of 1.3.3-dev (`TFTP133`) has not
been installed or removed with the steps of this section, and the release has not
been installed over one. The packages of 1.3.3 and 1.3.4 that were measured
carry the same ids, but they are packages, not development builds: the ones of
1.3.3 and 1.3.4 were removed with the main way of this document (steps 1 to 5), not
with the steps of this section. A second
development build installed over the first has not been measured
with FTPD either. A test with another product that is built the same way showed
that installing the same development id again ends with return code 0, and that
a second, different development id deletes the first with one `HMA2461` for it.
If your development build carries another id than `TFTP140`, `TFTP134` or `TFTP133`, put that id in the
`DELETE` operand of the job of step 2 and in the lists of the job of step 3.

## What is not removed, because SMP never owned it

- The procedure and the configuration member you copied into your PROCLIB and
  PARMLIB.
- The entry for `FTPD.LINKLIB` in the APF list, if you made one.
- `FTPD.DEV.LINKLIB`, the library that `mbt deploy` writes a development build
  to, and its entry in the APF list, if you made one. SMP does not own it. Neither
  the steps above nor the install of a release clears it (see
  [step 7](#7-check-the-result)).
- Your RAKF definitions — the `FTPAUTH` profile, and any identity you mapped
  the started task `FTPD` to (releases before 1.3.0 switched to an `FTPD` user
  at startup). See [FTPD_RAKF_SETUP.md](FTPD_RAKF_SETUP.md).

Those are yours to delete.

---

## Why `RESTORE` and `REJECT` do not work

Worth knowing, because the messages point away from the cause. Once the FMID is
accepted, both of the usual ways back are closed. The accept job of 1.3.4 does
that; the install job of 1.3.3 and earlier did it in the same run in which it
applied the FMID:

```
HMA2452 ** SYSMOD TFTP132 SELECTED FOR RESTORE HAS BEEN ACCEPTED
HMA2462 ** SYSMOD TFTP132 NOT FOUND ON SMPPTS LIBRARY
```

These lines are from release 1.3.2 and name `TFTP132`. They were not taken
again with 1.3.3 or 1.3.4 after an `ACCEPT`; with 1.3.4 the same two lines are
expected to name `TFTP134`, but that has not been measured. What was measured with
1.3.4 is the state before the accept job: see [applied, not
accepted](#applied-not-accepted).

`RESTORE` refuses a SYSMOD that has been accepted (`HMA2452`, return code 12).
`REJECT` then fails for a reason that looks unrelated: `HMA2462` says that the
SYSMOD is not on the `SMPPTS` data set, although the job received it from there
(return code 12).

The cause, on the system where this was measured, is the option `PURGE=YES` in
the system entry of the `SMPPTS`. With it, SMP deletes a SYSMOD from the PTS as
soon as it has accepted it. The entry shows with `LIST PTS .`:

```
SMPPTS  SYSTEM ENTRY

SYSTEM    OPTIONS         = PAGELEN=0061  PEMAX=9999  PURGE=YES  REJECT=YES
```

Two things have not been measured: a system with `PURGE=NO`, and a `REJECT`
after the `ACCEPT` there. No `UCLIN` statement was found that changes the system
entry, so this document does not change it. It removes the FMID in ways that do
not need the PTS.

## Why there is an accept at all

The `ACCEPT` fills the distribution library, which is the base a later
`RESTORE` of a **PTF** returns to. Without it, a `RESTORE` would delete the
module rather than revert it, because there would be no previous level to go
back to. The price is what this document is about: the FMID itself becomes
permanent by documented means. Since 1.3.4 the accept is a job of its own, so that
you try the product first and decide then; until it has run, the function is
applied and not accepted, and the section [applied, not
accepted](#applied-not-accepted) says what that allows and what it does not.
