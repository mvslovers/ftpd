#import "../bookmaster/bookmaster.typ": *

= Removing FTPD <ug-remove>

#idx("removal")
#idx("uninstall")
This chapter takes FTPD off an MVS 3.8j system and frees its FMID, so that
it can be installed again. The main way lets SMP do the work: a dummy
function, #cmd("TFTPDEL"), deletes every release of FTPD, and the load module
leaves both libraries with it. A way that uses UCLIN alone stays as the
fallback (@ug-remove-uclin). If you want to move to a newer release, you are
in the wrong chapter: a release deletes the releases it replaces when it is
installed (@ug-install-upgrade), and the last step below would scratch the
libraries that the new release installs into.

#note[*Did you install a development build of #cmd("main")?* Such a build is
packaged under the FMID of a release. Read @ug-remove-dev before you install a
release over it.]

#note[*The removal instructions in older archives are wrong.* The file
#cmd("README.md") in #cmd("ftpd-1.0.?-dist.zip") says to run #cmd("RESTORE")
and then #cmd("REJECT"). Both are refused once the FMID has been accepted,
which the install job of those archives does in the same run as the
#cmd("APPLY") (from 1.3.4 the accept job does it, @ug-remove-why). From 1.1.0 the shipped
README says so itself. The UCLIN job
of the installation guide as it stood up to 1.2.0 had a second flaw: it ran
both zones in one step, and on a system that never carried #cmd("TFTP100") the
step ended early and left the ACDS untouched (@ug-remove-uclin). Use this
chapter instead.]

== What FTPD Put on the System <ug-remove-what>

#tab(caption: [What release 1.4.0 installed])[
  #table(columns: (1.6in, 1fr),
    [Item], [Name],
    [FMID], [#cmd("TFTP140")],
    [Load module], [#cmd("FTPD")],
    [Target library], [#cmd("FTPD.LINKLIB")],
    [DD name of the target library in SMP], [#cmd("FTPLINK")\; #cmd("LINKLIB") up to 1.3.4],
    [Distribution library], [#cmd("FTPD.AFTPDLOD")],
    [Sample library], [#cmd("FTPD.SAMPLIB")],
  )
]

The data set names carry no version, so there is only one FTPD installation
on a system, whichever release put it there. Before 1.1.0 the names carried the
patch level (#cmd("FTPD.V1R0M2.LINKLIB")) while the FMID moved only per minor.
If you find data sets of this kind, add the qualifier to every name below. The
jobs below have not been measured on such a system.

The staging library #cmd("FTPD.FTPDLOAD") is on the list *until the accept job
has run*. The accept job scratches it\; so did the install job of 1.3.3 and
earlier. A system that stopped after the install job still has it,
and the removal has to scratch it by hand (step 5). Which of the two states your
system is in decides what step 2 and step 5 show\; the section
_Applied, Not Accepted_ (@ug-remove-applied) says what was measured in each.

*Earlier releases left their FMIDs behind.* Since 1.1.0 there is one FMID for
each release: #cmd("TFTP110") is 1.1.0 and nothing else, #cmd("TFTP120") is
1.2.0, #cmd("TFTP130") is 1.3.0, #cmd("TFTP131") is 1.3.1, #cmd("TFTP132")
is 1.3.2, #cmd("TFTP133") is 1.3.3, #cmd("TFTP134") is 1.3.4 and
#cmd("TFTP140") is 1.4.0.
#cmd("TFTP100") is the exception, from the policy that came before it: it
covered 1.0.0, 1.0.1 and 1.0.2 alike. Each upgrade deletes the release before
it (1.3.3 the three before it, 1.3.4 the four before it, 1.4.0 the five
releases 1.3.x) and leaves its id in the inventory as a mark, in both zones:

#screen(```
TFTP131   TYPE            = FUNCTION
          DELBY           = TFTP132
```)

A system that went from 1.0.x through 1.1.0, 1.2.0, 1.3.0, 1.3.1, 1.3.2 and
1.3.3 to 1.3.4 and 1.4.0 carries one such mark for every step. (The 1.3.3 install deletes
#cmd("TFTP132"), #cmd("TFTP131") and #cmd("TFTP130") at once, so after it all
three read #cmd("DELBY = TFTP133"), also on a system that never had one of
them. The 1.3.4 install deletes #cmd("TFTP133"), #cmd("TFTP132"),
#cmd("TFTP131") and #cmd("TFTP130") at once, and #cmd("TFTP133") then reads
#cmd("DELBY = TFTP134"). The 1.4.0 install deletes #cmd("TFTP130") to
#cmd("TFTP134")\; on a new installation all five read #cmd("DELBY = TFTP140"),
after an upgrade from 1.3.4 #cmd("TFTP134") reads #cmd("DELBY = TFTP140") and
the others keep #cmd("DELBY = TFTP134").) Deleting the id of the current release and of its
predecessor clears only the newest of them. Both ways below therefore name
every id that FTPD has ever used (#cmd("TFTP100"), #cmd("TFTP110"),
#cmd("TFTP120"), #cmd("TFTP130"), #cmd("TFTP131"), #cmd("TFTP132"),
#cmd("TFTP133"), #cmd("TFTP134") and #cmd("TFTP140")), and you
need not know which releases the system has seen. The jobs are written for
releases up to 1.4.0. A later release adds its own id to every list in this
chapter.

== Step 1: Stop the Server <ug-remove-stop>

#screen(```
P FTPD
```)

== Step 2: Delete the Release with the Dummy Function <ug-remove-dummy>

#idx("TFTPDEL")
#idx("dummy function")
SMP deletes a function when a later function names it in a #cmd("DELETE")
operand, and it removes the load module of the deleted function from the
libraries on the way. The job below receives, applies and accepts such a
function. #cmd("TFTPDEL") has no elements. It deletes all FTPD ids up to 1.4.0
(#cmd("TFTP140")) in one #cmd("DELETE") statement.

*#cmd("TFTPDEL") is not a release FMID.* No release of FTPD ships it, the
job brings it in by itself, and step 3 frees it again in the same flow. Do not
use it for anything else, and do not keep it on the system.

Two things in the job matter:

- The #cmd("APPLY") and the #cmd("ACCEPT") step each carry three statements:
  #cmd("HMASMP.LINKLIB"), #cmd("HMASMP.FTPLINK") and #cmd("HMASMP.AFTPDLOD").
  SMP deletes the module from the library that a DD name points to, and it uses
  the name it recorded when the module was installed: #cmd("LINKLIB") for 1.3.4
  and earlier, #cmd("FTPLINK") for 1.4.0. The job carries both, so you need not
  know which release installed the module. Keep all three statements, with
  #cmd("LINKLIB") first:
  - Without #cmd("HMASMP.AFTPDLOD"), the #cmd("ACCEPT") ends with return code 12
    and the message #cmd("HMA2833 ** AFTPDLOD DDCARD MISSING").
  - Without #cmd("HMASMP.LINKLIB"), on a module of 1.3.x, the #cmd("APPLY") still
    ends with return code 04 and prints the same #cmd("HMA2240") line, but it
    deletes from the library that the procedure names itself
    (#cmd("SYS1.LINKLIB") on the systems measured), and #cmd("FTPD.LINKLIB")
    keeps its member.
  - Without #cmd("HMASMP.FTPLINK"), on a module of 1.4.0, the #cmd("APPLY") ends
    with return code 12, and that is not harmless: see
    @ug-remove-noftplink.

  The member list of the last step is the only proof. The statements come after
  the #cmd("EXEC") statement and before #cmd("SMPCNTL"), as in the install job.
- The later steps run only on #cmd("COND=(4,LT,...)"). The #cmd("RECEIVE") ends
  with return code 04, because a function without elements raises
  #cmd("HMA3971"). With the usual #cmd("COND=(0,NE,...)") the job would stop
  right after the receive.

*Continue the #cmd("++VER") card on a second line.* With the nine ids the
card is 93 characters long. With the seven ids of 1.3.3 it was 77 characters,
and a card of that length was rejected on the test systems: the
#cmd("RECEIVE") ended with return code 08 and printed
#cmd("HMA2032 ** SYNTAX ERROR IN CONTROL STATEMENT AT COL 68"), which is where
the seventh id starts, and the job ended with 12. The job below breaks the card
after #cmd("TFTP132,") and continues it on the next line, which SMP accepts. Do
not type the card on one line.

Submit this job:

#screen(```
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
```)

Read the three SMP steps one by one. The screens below were measured on a TK5
test container that had installed and accepted the published package of 1.3.4,
had then been upgraded to a package of 1.4.0 built from the source before its
release, and had accepted that (see _What has been measured_ below). The receive
ends with return code 04:

#screen(raw(read("../ex/ug-remove/dummy-recv.txt")))

The apply deletes the load module from the target library. When the release is
accepted it also ends with return code 04, because SMP does not find the release
that you remove in the restore data set (#cmd("HMA2461")):

#screen(raw(read("../ex/ug-remove/dummy-apply.txt")))

On a system that carries 1.3.4 the same step says #cmd("ON LINKLIB LIBRARY"),
and #cmd("HMA2461") names #cmd("TFTP134").

*When the release is only applied, not accepted,* the apply ends with return
code 00 and prints no #cmd("HMA2461"): the restore data set holds the entry.
Everything else is the same. This was measured with 1.3.4 and with 1.4.0, see
_Applied, Not Accepted_ (@ug-remove-applied).

The accept deletes the copy from the distribution library and ends with return
code 00:

#screen(raw(read("../ex/ug-remove/dummy-accept.txt")))

*The result is in the last step, not in the return codes.* Both libraries
must list no member. Everything else is the proof that the job ran, not that
the work happened:

#screen(raw(read("../ex/ug-remove/members-empty.txt")))

If a step ends higher than 04, the following #cmd("APPLY") or #cmd("ACCEPT")
step does not run; the last step does, and shows what is still there. Read
the output of the failed step; do not repeat the job before you know what it
did.

*What has been measured.* The jobs of steps 2 and 3 as printed here were run on
test containers started from the MVS/CE and from the TK5 image, with the
published package of 1.3.4 and a package of 1.4.0 built from the source before
its release:

#tab(caption: [Removal with the jobs of this chapter])[
  #table(columns: (1fr, 1.4in),
    [State of the system], [Run on],
    [1.3.4 installed and accepted], [MVS/CE and TK5],
    [1.4.0 accepted, upgraded from an accepted 1.3.4], [MVS/CE and TK5],
    [1.4.0 accepted, first installation], [MVS/CE and TK5],
  )
]

In all of them the #cmd("RECEIVE") ended with return code 04, the #cmd("APPLY")
with 04 and #cmd("HMA2461"), the #cmd("ACCEPT") with 00, both libraries were
empty afterwards and the job ended with condition code 0004. Both #cmd("UCLIN")
steps of step 3 ended with return code 00, and all twenty #cmd("LIST")
statements answered "not found". A test member named #cmd("FTPD") that had been
put into #cmd("SYS1.LINKLIB") was still there and unchanged after every step.

The job *as it was for 1.3.4*, without the #cmd("FTPLINK") statements and
without #cmd("TFTP140"), and the scratch jobs of step 5, were run with the
published package of 1.3.4 on TK5 test containers in three states of the system:

#tab(caption: [The three states of the system that were measured])[
  #table(columns: (1.4in, 1fr),
    [State], [How it was reached],
    [accepted], [1.3.3 installed, then the install job and the accept job of 1.3.4 (an upgrade)],
    [applied, first install], [the allocation job and the install job of 1.3.4, no accept job],
    [applied, upgrade], [1.3.3 installed, then the install job of 1.3.4 only],
  )
]

In all three states the #cmd("RECEIVE") ended with return code 04, the
#cmd("ACCEPT") ended with 00, both libraries were empty afterwards, and the job
ended with condition code 0004. The #cmd("APPLY") ended with return code 04 and
#cmd("HMA2461") in the accepted state, and with 00 and without it in both
applied states. The #cmd("ACCEPT") printed
#cmd("HMA2240 SUCCESSFULLY DELETED MODULE FTPD ON AFTPDLOD LIBRARY") where the
distribution library held a copy (the accepted state, and the applied upgrade,
where it still held the module of 1.3.3), and not in the applied first install,
where it was empty. The jobs of step 3 gave the same output in all three states,
and the scratch job of step 5 ended with condition code 0000.

The earlier runs, with the package of 1.3.3 (built from the source of the release
before it was published, banner #cmd("1.3.3-DEV")), on a system that started from
the TK5 image with 1.2.0 and had gone through 1.3.0, 1.3.1 and 1.3.2 to 1.3.3,
gave the same return codes. So did a system that carried 1.2.0 through SMP and
had received the install job of 1.3.3 on top of it, which copies nothing
(@ug-install-upgrade): there #cmd("TFTP120") still owned the module, and the
#cmd("APPLY") printed #cmd("HMA2461") twice, for #cmd("TFTP120") and for
#cmd("TFTP133").

The job of step 2 as printed here also removed a new installation of 1.3.4 that
was accepted without an upgrade before it, on an MVS/CE test container\; steps 3
and 5 were not run there. It also removed a system with 1.2.0 on which the
install job of 1.4.0 had run, which copies nothing (@ug-install-upgrade): steps
3 and 5 followed, and 1.4.0 then installed as a new installation with every step
ending with return code 00. A 1.4.0 that is applied and not accepted is in
_Applied, Not Accepted_ (@ug-remove-applied).

*Not measured:* a system with 1.4.0 applied over 1.3.4 and not accepted\; a
system whose data sets carry the patch level in their names\; a dummy function
with a #cmd("++MAC") element instead of none\; and a system where
#cmd("PURGE=NO") is set. Whatever the system, the #cmd("LIST") in step 4 is the
proof.

=== If the FTPLINK Statement Was Missing <ug-remove-noftplink>

#idx("FTPLINK")
A removal job without the two #cmd("HMASMP.FTPLINK") statements, run on a system
with 1.4.0, ends its #cmd("APPLY") with return code 12:

#screen(```
HMA2833 ** FTPLINK DDCARD MISSING
HMA3020    APPLY PROCESSING TERMINATED FOR SYSMOD TFTP140 - REASON = DELETE PROCESSING FAILURE
HMA3703 ** APPLY PROCESSING TERMINATED BECAUSE FUNCTION SYSMOD TFTP140 FAILED
```)

Both libraries still hold the module, but the inventory has changed already. In
the measured run, #cmd("LIST CDS MOD(FTPD)") found nothing afterwards and
#cmd("TFTP140") had the status #cmd("ERR"). *Running the correct job afterwards
is then not enough:* it removes the ids and empties #cmd("FTPD.AFTPDLOD"), but
#cmd("FTPD.LINKLIB") keeps its member #cmd("FTPD"), and the entry
#cmd("LMOD(FTPD)") stays in the CDS with #cmd("SYSTEM LIBRARY = FTPLINK"). A
later install of 1.3.4 on that system ended with
#cmd("HMA2832 ** FTPLINK DDCARD MISSING") at #cmd("APPLY CHECK").

The way out that was measured:

+ Take the received dummy function out again, or the job of step 2 cannot
  receive it a second time: #cmd("REJECT S(TFTPDEL) .") under #cmd("SMPAPP")
  (return code 00).
+ Submit the job of step 2, with all its statements.
+ Run step 3 and scratch the libraries as in step 5. That removes the member
  that is left in #cmd("FTPD.LINKLIB").
+ Delete the entry that is left in the CDS with the job below. It answers
  #cmd("HMA2550 UPDATE COMPLETE FOR FTPD"). After it, 1.3.4 installed with every
  step ending with return code 00.

#screen(```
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
```)

This was measured on an MVS/CE and on a TK5 test container, each with a first
installation of 1.4.0, accepted. The two installs of 1.3.4, the one that failed
and the one after the way out, were run on MVS/CE only.

== Step 3: Free the Ids <ug-remove-free>

#idx("UCLIN")
#idx("FMID", "removal")
The dummy function has not made the ids free. It has left #cmd("TFTPDEL")
itself in both zones, with the status #cmd("REC APP ACC"), and a mark
#cmd("DELBY = TFTPDEL") on every id it deleted. This job removes the ten
entries from the CDS (what is applied) and the ACDS (what is accepted). It
changes the two SMP data bases and no library:

#screen(```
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
```)

Every #cmd("DEL") finds its entry, because the dummy function left a mark for
every id it named, also for those that the system never had. Both #cmd("UCLIN")
steps end with return code 00, and each #cmd("DEL") reports
#cmd("HMA2550 UPDATE COMPLETE"). This is the output of the step
#cmd("UCLCDS") with ten entries, measured on the TK5 system of step 2:

#screen(raw(read("../ex/ug-remove/uclcds-free.txt")))

The step #cmd("UCLACDS") gives the same. Any other message is not expected.

*This job depends on step 2.* For an id that is not in the zone,
#cmd("DEL SYSMOD") ends the step with return code 08 (@ug-remove-uclin). Only
the marks of the dummy function make all ten ids exist, so run this job after
step 2 and not instead of it.

== Step 4: Read the LIST <ug-remove-list>

The last step of the job is the result. For every id, in both zones, it must
answer that the entry was not found. These are the first two of the twenty
statements, as the step printed them (all twenty answered the same in every run
of step 2):

#screen(raw(read("../ex/ug-remove/list-gone.txt")))

The step must end with the highest return code 04. Return code 04 together
with this answer means that the FMID is free, and #cmd("TFTPDEL") with it.
Both zones count: an id gone from one and still in the other is not free.

*Read the stanzas, not the return code of the step.* A mark that is still
there answers with return code 00, so it does not raise the return code of
the step above the 04 that you expect. The job has twenty #cmd("LIST")
statements, and all twenty must show the id as not found. A stanza that names
#cmd("TYPE = FUNCTION") is an entry that is still there, whether it shows the
status #cmd("REC APP ACC") or only a #cmd("DELBY") of its successor. This is
what the statements #cmd("LIST CDS SYSMOD(TFTP140)") and
#cmd("LIST CDS SYSMOD(TFTPDEL)") print after step 2, before step 3 has run,
measured on an MVS/CE test container with 1.4.0:

#screen(raw(read("../ex/ug-remove/list-present.txt")))

== Step 5: Scratch the Libraries <ug-remove-scratch>

After step 2 the two libraries are empty, but they still exist. The allocation
job of the installation creates both with #cmd("DISP=(NEW,CATLG,DELETE)") and
is meant for names that are free. Delete them in a job of your own:

#screen(```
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
```)

Each statement ends with #cmd("IDC0550I ENTRY (A) ... DELETED") and the job ends
with condition code 0000 (measured in the three states of step 2).

*If the accept job never ran, the staging library #cmd("FTPD.FTPDLOAD") is still
there* (#cmd("LISTCAT LEVEL(FTPD)") shows it), and the job above does not name
it. The removal of step 2 does not touch it either. Add

#screen(```
  DELETE FTPD.FTPDLOAD NONVSAM SCRATCH PURGE
```)

to the job in that case. It was scratched in the same way in the two applied
states of step 2, with #cmd("IDC0550I"). Do not add the statement when the
library is not there: a #cmd("DELETE") of a name that is not cataloged ends with
#cmd("IDC3012I") and a return code above 0 (not run here).

*Do this only when you remove FTPD for good.* After an upgrade, these are the
data sets that the next release installs into; leave them. #cmd("FTPD.SAMPLIB")
may stay. The install job scratches it itself the next time. If you remove it
too, #cmd("DELETE FTPD.SAMPLIB NONVSAM SCRATCH PURGE") ended with
#cmd("IDC0550I").

== Applied, Not Accepted <ug-remove-applied>

#idx("accept job")
The install job ends after the #cmd("APPLY"), and the accept job is a job of its
own (@ug-install-job). A system that has run the first and not the second holds
the release as applied (#cmd("REC APP") in the target zone, nothing in the
distribution zone) and still has the staging library #cmd("FTPD.FTPDLOAD"). What
the removal does there was measured with a package of 1.4.0 built from the source
before its release, on TK5 for a first installation, and with the published
package of 1.3.4, on TK5 for a first installation and for an upgrade over an
accepted 1.3.3:

- *The main way works unchanged* (steps 1 to 5). The job of step 2 ended with
  condition code 0004, like in the accepted state, with two differences: the
  #cmd("APPLY") ended with return code 00 and printed no #cmd("HMA2461") (the
  restore data set holds the entry), and, on a first installation, the
  #cmd("ACCEPT") printed no #cmd("HMA2240") for the distribution library, which
  was empty. Both libraries were empty afterwards. The jobs of step 3 ended with
  return code 00, and every #cmd("LIST") statement answered "not found".
- *The staging library has to be scratched by hand* (step 5): neither step 2 nor
  step 3 touches #cmd("FTPD.FTPDLOAD"), and the scratch job of step 5 does not
  name it.
- *On a first installation, a #cmd("RESTORE") takes the function out too.*
  Measured on MVS/CE with 1.4.0: a job #cmd("RESTORE S(TFTP140)") with
  #cmd("HMASMP.FTPLINK") and #cmd("HMASMP.AFTPDLOD") statements, return code 00,
  #cmd("HMA2240 SUCCESSFULLY DELETED LMOD FTPD ON FTPLINK LIBRARY") and
  #cmd("HMA2270"). The entry of #cmd("TFTP140") is gone from the target zone
  afterwards\; the mark #cmd("DELBY = TFTP140") on #cmd("TFTP134") stays. A
  #cmd("REJECT S(TFTP140)") after it ends with return code 12
  (#cmd("HMA2462 ** SYSMOD TFTP140 NOT FOUND ON SMPPTS LIBRARY")): nothing is
  left to reject. The install job of the same package ran again with every step
  ending with return code 00 afterwards. How to clear the marks was not run\; the
  fallback (@ug-remove-uclin) is the way that does not need the function. Up to
  1.3.4 the DD statement is #cmd("HMASMP.LINKLIB") instead of
  #cmd("HMASMP.FTPLINK").
- *After an upgrade, a #cmd("RESTORE") is refused.* Measured on MVS/CE with the
  new module in #cmd("FTPD.LINKLIB") and #cmd("TFTP134") accepted:

  #screen(raw(read("../ex/ug-remove/restore-refused.txt")))

  The job ended with return code 12 and changed nothing. The comments of the
  install and accept jobs promise a #cmd("RESTORE") for a first installation
  only. The main way is the way out.
- *A received, not applied #cmd("TFTP140")* (the install job ended in a JCL error
  at #cmd("APPLYCHK"), see the troubleshooting table in @ug-install-trouble) is
  taken out with #cmd("REJECT S(TFTP140)"), return code 00 (measured). The accept
  job on such a system was not run.
- *The accept job on a system where #cmd("TFTP140") is not applied*, for example
  after the removal, ends with condition code 0008: #cmd("GUARD") return code
  04, #cmd("NOTAPPL") return code 08, no #cmd("ACCEPT"), no #cmd("CLEANUP"),
  nothing changed (measured after a removal). So the accept job cannot undo a
  removal or accept something that is not there.

== The Fallback: UCLIN Alone <ug-remove-uclin>

#idx("UCLIN")
Use this way when the dummy function cannot be used. After step 1, submit this
job instead of steps 2 and 3. It changes the two SMP data bases and no
library. In the first line of each block, name the FMID that the system
carries (#cmd("LIST CDS MOD(FTPD) .") shows it as #cmd("FMID")); the job names
#cmd("TFTP140"):

#screen(```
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
```)

Every #cmd("DEL") that finds its entry reports #cmd("HMA2550 UPDATE COMPLETE").
An id that was never in the zone is reported as #cmd("HMA2532") and
#cmd("HMA2560"), and the step ends with return code 08. That is expected for
the ids your system never had; the statements after it are still processed. It
is no sign that a line did what you wanted, and a step that ends with return
code 08 can also hide a statement that failed for another reason. Read every
message, and take the #cmd("LIST") as the only proof. This is the output of the
step #cmd("UCLCDS") with the job above, on an MVS/CE test container with a new
installation of 1.4.0, accepted. #cmd("TFTP130") to #cmd("TFTP134") are in the
zone as the marks that the install left\; #cmd("TFTP120"), #cmd("TFTP110") and
#cmd("TFTP100") were never in it:

#screen(raw(read("../ex/ug-remove/uclcds.txt")))

The step #cmd("UCLACDS") gives the same, without the #cmd("LMOD") statement.
Both steps ended with return code 08, and all twenty #cmd("LIST") statements
answered "not found".

*The two zones have a step each for a reason.* After a step has ended with
return code 08, SMP does not execute the next #cmd("UCLIN") of the same
step: it answers #cmd("HMA2293 ** CONTROL STATEMENT IGNORED DUE TO PREVIOUS ERROR") and does nothing. With both blocks in one step, the ids that the
system never had would leave the ACDS untouched. Measured on a system with
a new installation of 1.3.2 (not repeated with 1.3.3 or 1.3.4), with both
blocks of the job of that release in one step: the #cmd("UCLIN CDS") block ended with return code 08 at
#cmd("DEL SYSMOD(TFTP130)"), the #cmd("UCLIN ACDS") block that followed was
ignored, the step ended with return code 12, and
#cmd("LIST ACDS SYSMOD(TFTP132)") still showed the entry.

Then read the #cmd("LIST") as in step 4, here twenty statements without
#cmd("TFTPDEL") and with the two module entries, and, if you remove FTPD for
good, scratch the libraries as in step 5. #cmd("UCLIN") changes only the
inventory: until you scratch them, the load module is still in the target
library, and the copy that SMP accepted is in the distribution library. (If the
accept job never ran, the distribution zone holds no entry for #cmd("TFTP140")
and the distribution library no copy, and #cmd("FTPD.FTPDLOAD") is still there.
The fallback was not run in that state, so expect the #cmd("UCLACDS")
statements for #cmd("TFTP140") to find nothing, and take the #cmd("LIST") as the
proof.)

== You Installed a Development Build <ug-remove-dev>

#idx("development build")
#idx("TFTP140")
#idx("TFTP134")
#idx("TFTP133")
A development build of #cmd("main") is packaged under the FMID of the release
that #cmd("main") is heading for, and SMP cannot tell it from that release. On
the way to 1.4.0, #cmd("main") carried #cmd("TFTP133"), #cmd("TFTP134") and
#cmd("TFTP140") at one time or another. The banner does not always name a
development build: some print #cmd("-DEV"), others the number of a release. The
commit hash in #cmd("FTPD000I") tells them apart from a release.

Ask SMP which id the system carries, with this job under the SMP procedure of
your system:

#screen(```
//LIST    EXEC SMPAPP
//SMPCNTL  DD  *
 LIST CDS  MOD(FTPD) .
/*
```)

#tab(caption: [A development build and the install of 1.4.0])[
  #table(columns: (1in, 1fr),
    [#cmd("FMID")], [What to do],
    [#cmd("TFTP134") or #cmd("TFTP133")], [1.4.0 deletes both ids. The build is
      replaced like a release: follow @ug-install-upgrade. This was run on TK5
      with a build under #cmd("TFTP134"), installed and accepted: the install
      job ended with CC 0004 (#cmd("HMA2461") named #cmd("TFTP134")) and the
      accept job with CC 0000. #cmd("TFTP133") was not run.],
    [#cmd("TFTP140")], [The build has the id of the release. *Remove the build
      first*, as described below, then install 1.4.0.],
    [another id], [Remove the build first, as described below, and put that id
      into the lists of the jobs.],
  )
]

*A build under #cmd("TFTP140"): remove it first.* This holds for every such
build, applied or accepted, and whichever DD name installed it. SMP cannot tell
the build from the release, and for this way you need not tell one build from
another.

+ Send the two XMIT files of 1.4.0 to the host (@ug-install-upload). If you send
  them with FTPD, do it while it still runs.
+ Stop FTPD (step 1).
+ Run the job of step 2 as it is, then the job of step 3, and read its
  #cmd("LIST") (step 4). Leave the libraries in place: do *not* run step 5.
+ Submit the install job of 1.4.0 *without the allocation job*, and the accept
  job when you have tried the server.
+ Check the result: both libraries list the member #cmd("FTPD") (the
  distribution library after the accept job),
  #cmd("LIST CDS MOD(FTPD) .") shows #cmd("FMID = TFTP140"), and the server
  announces 1.4.0.

This was run on an MVS/CE test container with a build of #cmd("main") that had
installed the module through #cmd("LINKLIB") (@ug-install-ftplink), applied and
accepted. The job of step 2 ended with condition code 0004
(#cmd("HMA2240 SUCCESSFULLY DELETED LMOD FTPD ON LINKLIB LIBRARY"), and
#cmd("HMA2461") naming #cmd("TFTP140")), both libraries were empty afterwards,
both #cmd("UCLIN") steps ended with return code 00 and all twenty #cmd("LIST")
statements answered "not found". The install job of 1.4.0 then ended with every
step at return code 00 (#cmd("HMA2380") with #cmd("LIBRARY=FTPLINK")), the
accept job ended with CC 0000, #cmd("LIST CDS LMOD(FTPD) .") showed
#cmd("SYSTEM LIBRARY = FTPLINK"), and the server started as 1.4.0. Such a build
that is applied and not accepted was not run.

*If the install job has already run over a build under #cmd("TFTP140")*, this is
what was measured, on TK5, with builds made from the source of the release, which
install through #cmd("FTPLINK"). It is not the recommended way. Over an accepted
build every step of the install job ended with return code 00, it copied the
module, the accept job ended with CC 0000 and the server started as 1.4.0. Over a
build that was applied and not accepted the install job ended with
#cmd("COND CODE 0008") in #cmd("RECV") (#cmd("HMA3862"))\; after
#cmd("REJECT S(TFTP140)"), which ended with return code 04 (#cmd("HMA4081")), it
ran again with every step at return code 00. Over a build that had installed
through #cmd("LINKLIB"), the install job was not run.

#note[If the #cmd("RECEIVE") of the job of step 2 ends with return code 08, as it
does with a one-line #cmd("++VER") card, the job removed nothing. Do not run step
3 then: #cmd("UCLIN") changes only the inventory and leaves the load module where
it is.]

*If the server still announces the development build after all this*, it was
loaded from another library. #cmd("mbt deploy") writes a development build to
#cmd("FTPD.DEV.LINKLIB") by default, and a procedure whose #cmd("STEPLIB") names
that library ahead of #cmd("FTPD.LINKLIB") loads the module from there. An SMP
job acts only on the libraries that its own #cmd("HMASMP") statements name. So
every check above can pass, #cmd("FTPD.LINKLIB") can hold the release, and the
server that starts is still the development build. Read the #cmd("STEPLIB") of
your started task procedure. If #cmd("FTPD.DEV.LINKLIB") is named there, take it
out, or scratch the library if you do not need it any more, and start FTPD again.

== What Is Not Removed <ug-remove-left>

SMP never owned these, so you have to take care of them:

- the procedure and the member of the configuration that you copied into the
  procedure library and the parameter library of the system
  (@ug-install-proc);
- the entry for #cmd("FTPD.LINKLIB") in the APF list, if you made one;
- #cmd("FTPD.DEV.LINKLIB"), the library that #cmd("mbt deploy") writes a
  development build to, and its entry in the APF list, if you made one. SMP
  does not own it. Neither the steps above nor the install of a release clears
  it (@ug-remove-dev);
- your RAKF definitions: the #cmd("FTPAUTH") profile, and any identity that you
  mapped the started task #cmd("FTPD") to (@ug-security-stc). Releases before
  1.3.0 switched to an #cmd("FTPD") user at startup.

== Why RESTORE and REJECT Do Not Work <ug-remove-why>

Once the FMID is accepted, both of the usual ways back are closed. The accept
job does that\; the install job of 1.3.3 and earlier did it in the same run in
which it applied the FMID:

#screen(raw(read("../ex/ug-remove/restore-reject.txt")))

This was measured on MVS/CE with 1.4.0, after the accept job. For the state
before the accept job see _Applied, Not Accepted_ (@ug-remove-applied).

#cmd("RESTORE") refuses a SYSMOD that has been accepted
(#cmd("HMA2452"), return code 12). #cmd("REJECT") then fails for a reason that
looks unrelated: #cmd("HMA2462") says that the SYSMOD is not on the
#cmd("SMPPTS") data set, although the job received it from there (return code
12).

The cause, on the system where this was measured, is the option
#cmd("PURGE=YES") in the system entry of the #cmd("SMPPTS"). With it, SMP
deletes a SYSMOD from the PTS as soon as it has accepted it. The entry shows
with #cmd("LIST PTS ."):

#screen(raw(read("../ex/ug-remove/pts-system.txt")))

Two things have not been measured: a system with #cmd("PURGE=NO"), and a
#cmd("REJECT") after the #cmd("ACCEPT") there. No #cmd("UCLIN") statement was
found that changes the system entry, so this book does not change it. It
removes the FMID in ways that do not need the PTS.

== Why There Is an Accept at All

The #cmd("ACCEPT") fills the distribution library, which is the base a later
#cmd("RESTORE") of a *PTF* returns to. Without it, a #cmd("RESTORE") would
delete the module rather than revert it, because there would be no previous
level to go back to. The price is what this chapter is about: the FMID itself
becomes permanent by documented means. Since 1.3.4 the accept is a job of its
own, so that you try the product first and decide then\; until it has run, the
function is applied and not accepted, and the section _Applied, Not Accepted_
(@ug-remove-applied) says what that allows and what it does not.
