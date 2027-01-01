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

> **Did you install a development build of `main`?** Such a build is packaged
> under the FMID of a release. Read
> [the section on development builds](#you-installed-a-development-build-of-main)
> before you install a release over it.

> **If you are upgrading rather than removing, you are in the wrong document.**
> A release deletes the releases it replaces as part of its own install, and
> the scratch step below would delete the libraries the new release installs
> into.
> See the upgrade sections of [installation.md](installation.md).

## What release 1.4.0 put on the system

| | |
|---|---|
| FMID | `TFTP140` |
| Load module | `FTPD` |
| Target library | `FTPD.LINKLIB` |
| Distribution library | `FTPD.AFTPDLOD` |
| Sample library | `FTPD.SAMPLIB` |
| DD name SMP uses for the target library | `FTPLINK`; `LINKLIB` up to 1.3.4 |

The data set names carry no version, so there is only one FTPD installation on
a system, whichever release put it there. Before 1.1.0 the names carried the
patch level (`FTPD.V1R0M2.LINKLIB`) while the FMID moved only per minor. If you
find data sets of this kind, add the qualifier to every name below. The jobs
below have not been measured on such a system.

The staging library `FTPD.FTPDLOAD` is on the list **until the accept job has
run**. The accept job scratches it; so did the install job of 1.3.3 and
earlier. A system that stopped after the install job still has it, and the
removal has to scratch it by hand (step 5). Which of the two states your system
is in decides what step 2 and step 5 show; the section
[applied, not accepted](#applied-not-accepted) says
what was measured in each.

**Earlier releases left their FMIDs behind.** Since 1.1.0 there is one FMID per
*release*: `TFTP110` is 1.1.0 and nothing else, `TFTP120` is 1.2.0,
`TFTP130` is 1.3.0, `TFTP131` is 1.3.1, `TFTP132` is 1.3.2, `TFTP133` is
1.3.3, `TFTP134` is 1.3.4 and `TFTP140` is 1.4.0. `TFTP100` is the exception, from the policy that
came before it: it covered 1.0.0, 1.0.1 and 1.0.2 alike. Each upgrade deletes the
release before it (1.3.3 the three before it, 1.3.4 the four before it, 1.4.0
the five releases 1.3.x) and
leaves its id in the inventory as a mark, in both zones:

```
TFTP130   TYPE            = FUNCTION
          DELBY           = TFTP131
```

A system that went from 1.0.x through 1.1.0, 1.2.0, 1.3.0, 1.3.1, 1.3.2 and
1.3.3 to 1.3.4 and 1.4.0 carries one such mark for every step. (The 1.3.3 install deletes
`TFTP132`, `TFTP131` and `TFTP130` at once, so after it all three read
`DELBY = TFTP133`, also on a system that never had one of them. The 1.3.4
install deletes `TFTP133`, `TFTP132`, `TFTP131` and `TFTP130` at once, and
`TFTP133` then reads `DELBY = TFTP134`. The 1.4.0 install deletes `TFTP130` to
`TFTP134`; on a new installation all five read `DELBY = TFTP140`, after an
upgrade from 1.3.4 `TFTP134` reads `DELBY = TFTP140` and the others keep
`DELBY = TFTP134`.) Deleting the id of the current release
and of its predecessor clears only the newest of them. Both ways below
therefore name **every id FTPD has ever used** (`TFTP100`, `TFTP110`, `TFTP120`,
`TFTP130`, `TFTP131`, `TFTP132`, `TFTP133`, `TFTP134` and `TFTP140`), and you need not know which releases the system has seen. The jobs are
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
else is the same. This was measured with 1.3.4 and with 1.4.0, see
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
and 5 were not run there. It also removed a system with 1.2.0 on which the
install job of 1.4.0 had run, which copies nothing (see
[installation.md](installation.md)): steps 3 and 5 followed, and 1.4.0 then
installed as a new installation with every step ending with return code 00. A
1.4.0 that is applied and not accepted is in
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
`LIST CDS SYSMOD(TFTP140)` and `LIST CDS SYSMOD(TFTPDEL)` print after step 2,
before step 3 has run, measured on an MVS/CE test container with 1.4.0:

```
 LIST CDS  SYSMOD(TFTP140) .
SMPCDS   SYSMOD ENTRIES
  NAME
TFTP140   TYPE            = FUNCTION
          DELBY           = TFTPDEL

 LIST CDS  SYSMOD(TFTPDEL) .
SMPCDS   SYSMOD ENTRIES
  NAME
TFTPDEL   TYPE            = FUNCTION
          STATUS          = REC  APP  ACC
          FMID            = TFTPDEL
          DATE/TIME REC   = 27.001  06:14:50
                    APP   = 27.001  06:15:03
                    ACC   = 27.001  06:15:10
          DELETE VER(001) = TFTP100   TFTP110   TFTP120   TFTP130   TFTP131   TFTP132   TFTP133   TFTP134   TFTP140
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

The install job ends after the `APPLY`, and the accept job is a job of its own
([installation.md](installation.md), section 1 and step 9a). A system that has
run the first and not the second holds the release as applied (`REC APP` in the
target zone, nothing in the distribution zone) and still has the staging library
`FTPD.FTPDLOAD`. What the removal does there was measured with a package of
1.4.0 built from the source before its release, on TK5 for a first installation,
and with the published package of 1.3.4, on TK5 for a first installation and for
an upgrade over an accepted 1.3.3:

- **The main way works unchanged** (steps 1 to 5). The job of step 2 ended CC
  0004, like in the accepted state, with two differences: the `APPLY` ended RC 00
  and printed no `HMA2461` (the restore data set holds the entry), and, on a first
  installation, the `ACCEPT` printed no `HMA2240` for the distribution library,
  which was empty. Both libraries were empty afterwards. The jobs of step 3 ended
  RC 00, and every `LIST` statement answered "not found".
- **The staging library has to be scratched by hand** (step 5): neither step 2 nor
  step 3 touches `FTPD.FTPDLOAD`, and the scratch job of step 5 does not name it.
- **On a first installation, a `RESTORE` takes the function out too.** Measured on
  MVS/CE with 1.4.0: job `RESTORE S(TFTP140)` with `HMASMP.FTPLINK` and
  `HMASMP.AFTPDLOD` statements, RC 00, `HMA2240 SUCCESSFULLY DELETED LMOD FTPD ON
  FTPLINK LIBRARY` and `HMA2270`. The entry of `TFTP140` is gone from the target
  zone afterwards; the mark `DELBY = TFTP140` on `TFTP134` stays. A
  `REJECT S(TFTP140)` after it ends RC 12 (`HMA2462 ** SYSMOD TFTP140 NOT FOUND
  ON SMPPTS LIBRARY`): nothing is left to reject. The install job of the same
  package ran again with every step RC 00 afterwards. How to clear the marks was
  not run; the fallback below is the way that does not need the function. Up to
  1.3.4 the DD statement is `HMASMP.LINKLIB` instead of `HMASMP.FTPLINK`.
- **After an upgrade, a `RESTORE` is refused.** Measured on MVS/CE with the new
  module in `FTPD.LINKLIB` and `TFTP134` accepted:

  ```
  HMA2452 ** SYSMOD TFTP140 SELECTED FOR RESTORE DELETES SYSMODS
  HMA3703 ** RESTORE PROCESSING TERMINATED BECAUSE FUNCTION SYSMOD TFTP140 FAILED
  ```

  The job ended RC 12 and changed nothing. The comments of the install and accept
  jobs promise a `RESTORE` for a first installation only. The main way is the way
  out.
- **A received, not applied `TFTP140`** (the install job ended in a JCL error at
  `APPLYCHK`, see the troubleshooting table of
  [installation.md](installation.md)) is taken out with `REJECT S(TFTP140)`, RC 00
  (measured). The accept job on such a system was not run.
- **The accept job on a system where `TFTP140` is not applied**, for example after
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
proof. This is the output of step `UCLCDS` with the job above, on an MVS/CE test
container with a new installation of 1.4.0, accepted. `TFTP130` to `TFTP134` are
in the zone as the marks that the install left; `TFTP120`, `TFTP110` and
`TFTP100` were never in it:

```
 UCLIN CDS .
  DEL SYSMOD(TFTP140) MOD(FTPD) .
HMA2550    UPDATE COMPLETE FOR TFTP140
  DEL MOD(FTPD) .
HMA2550    UPDATE COMPLETE FOR FTPD
  DEL LMOD(FTPD) .
HMA2550    UPDATE COMPLETE FOR FTPD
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

Step `UCLACDS` gives the same, without the `LMOD` statement. Both steps ended with
return code 08, and all twenty `LIST` statements answered "not found".

**The two zones have a step each for a reason.** After a step has ended with
return code 08, SMP does not execute the next `UCLIN` of the same step: it
answers `HMA2293 ** CONTROL STATEMENT IGNORED DUE TO PREVIOUS ERROR` and does
nothing. With both blocks in one step, the ids that the system never had would
leave the ACDS untouched. Measured on a system with a new installation of
1.3.2 (not repeated with 1.3.3 or 1.3.4), with both blocks of the job of that
release in one step: the `UCLIN CDS` block ended with return code 08 at `DEL SYSMOD(TFTP130)`,
the `UCLIN ACDS` block that followed was ignored, the step ended with return
code 12, and `LIST ACDS SYSMOD(TFTP132)` still showed the entry.

Then read the `LIST` as in step 4, here twenty statements without `TFTPDEL` and
with the two module entries, and, if you remove FTPD for good, scratch the
libraries as in step 5. `UCLIN` changes only the inventory: until you scratch
them, the load module is still in the target library, and the copy that SMP
accepted is in the distribution library. (If the accept job never ran, the
distribution zone holds no entry for `TFTP140` and the distribution library no
copy, and `FTPD.FTPDLOAD` is still there. The fallback was not run in that state,
so expect the `UCLACDS` statements for `TFTP140` to find nothing, and take the
`LIST` as the proof.)

## You installed a development build of `main`

A development build of `main` is packaged under the FMID of the release that
`main` is heading for, and SMP cannot tell it from that release. On the way to
1.4.0, `main` carried `TFTP133`, `TFTP134` and `TFTP140` at one time or another.
The banner does not always name a development build: some print `-DEV`, others
the number of a release. The commit hash in `FTPD000I` tells them apart from a
release.

Ask SMP which id the system carries, with this job under the SMP procedure of
your system:

```
//LIST    EXEC SMPAPP
//SMPCNTL  DD  *
 LIST CDS  MOD(FTPD) .
/*
```

| `FMID` | What to do before and during the install of 1.4.0 |
|---|---|
| `TFTP134` or `TFTP133` | 1.4.0 deletes both ids. The build is replaced like a release: follow the upgrade in [installation.md](installation.md). This was run on TK5 with a build under `TFTP134`, installed and accepted: the install job ended CC 0004 (`HMA2461` named `TFTP134`) and the accept job CC 0000. `TFTP133` was not run. |
| `TFTP140` | The build has the id of the release. **Remove the build first**, as described below, then install 1.4.0. |
| another id | Remove the build first, as described below, and put that id into the lists of the jobs. |

**A build under `TFTP140`: remove it first.** This holds for every such build,
applied or accepted, and whichever DD name installed it. SMP cannot tell the
build from the release, and for this way you need not tell one build from
another.

1. Send the two XMIT files of 1.4.0 to the host (step 3 of
   [installation.md](installation.md)). If you send them with FTPD, do it while it
   still runs.
2. Stop FTPD ([step 1](#1-stop-the-server)).
3. Run the job of [step 2](#2-delete-the-release-with-the-dummy-function) as it
   is, then the job of [step 3](#3-free-the-ids), and read its `LIST`
   ([step 4](#4-read-the-list--this-is-the-actual-result)). Leave the libraries in
   place: do **not** run step 5.
4. Submit the install job of 1.4.0 **without the allocation job**, and the accept
   job when you have tried the server.
5. Check the result: both libraries list the member `FTPD` (the distribution
   library after the accept job), `LIST CDS MOD(FTPD) .` shows `FMID = TFTP140`,
   and the server announces 1.4.0.

This was run on an MVS/CE test container with a build of `main` that had installed
the module through `LINKLIB`, applied and accepted. The job of step 2 ended CC
0004 (`HMA2240 SUCCESSFULLY DELETED LMOD FTPD ON LINKLIB LIBRARY`, and `HMA2461`
naming `TFTP140`), both libraries were empty afterwards, both `UCLIN` steps ended
RC 00 and all twenty `LIST` statements answered "not found". The install job of
1.4.0 then ended with every step RC 00 (`HMA2380` with `LIBRARY=FTPLINK`), the
accept job ended CC 0000, `LIST CDS LMOD(FTPD) .` showed
`SYSTEM LIBRARY = FTPLINK`, and the server started as 1.4.0. Such a build that is
applied and not accepted was not run.

**If the install job has already run over a build under `TFTP140`**, this is what
was measured, on TK5, with builds made from the source of the release, which
install through `FTPLINK`. It is not the recommended way. Over an accepted build
every step of the install job ended RC 00, it copied the module, the accept job
ended CC 0000 and the server started as 1.4.0. Over a build that was applied and
not accepted the install job ended CC 0008 in `RECV` (`HMA3862`); after
`REJECT S(TFTP140)`, which ended RC 04 (`HMA4081`), it ran again with every step
RC 00. Over a build that had installed through `LINKLIB`, the install job was not
run.

> If the `RECEIVE` of the job of step 2 ends with return code 08, as it does with
> a one-line `++VER` card, the job removed nothing. Do not run step 3 then:
> `UCLIN` changes only the inventory and leaves the load module where it is.

**If the server still announces the development build after all this**, it was
loaded from another library. `mbt deploy` writes a development build to
`FTPD.DEV.LINKLIB` by default, and a procedure whose `STEPLIB` names that library
ahead of `FTPD.LINKLIB` loads the module from there. An SMP job acts only on the
libraries that its own `HMASMP` statements name. So every check above can pass,
`FTPD.LINKLIB` can hold the release, and the server that starts is still the
development build. Read the `STEPLIB` of your started task procedure. If
`FTPD.DEV.LINKLIB` is named there, take it out, or scratch the library if you do
not need it any more, and start FTPD again.

## What is not removed, because SMP never owned it

- The procedure and the configuration member you copied into your PROCLIB and
  PARMLIB.
- The entry for `FTPD.LINKLIB` in the APF list, if you made one.
- `FTPD.DEV.LINKLIB`, the library that `mbt deploy` writes a development build
  to, and its entry in the APF list, if you made one. SMP does not own it. Neither
  the steps above nor the install of a release clears it (see
  [development builds](#you-installed-a-development-build-of-main)).
- Your RAKF definitions — the `FTPAUTH` profile, and any identity you mapped
  the started task `FTPD` to (releases before 1.3.0 switched to an `FTPD` user
  at startup). See [FTPD_RAKF_SETUP.md](FTPD_RAKF_SETUP.md).

Those are yours to delete.

---

## Why `RESTORE` and `REJECT` do not work

Worth knowing, because the messages point away from the cause. Once the FMID is
accepted, both of the usual ways back are closed. The accept job does that; the
install job of 1.3.3 and earlier did it in the same run in which it applied the
FMID:

```
HMA2452 ** SYSMOD TFTP140 SELECTED FOR RESTORE HAS BEEN ACCEPTED
HMA2462 ** SYSMOD TFTP140 NOT FOUND ON SMPPTS LIBRARY
```

This was measured on MVS/CE with 1.4.0, after the accept job. For the state
before the accept job see [applied, not accepted](#applied-not-accepted).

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
