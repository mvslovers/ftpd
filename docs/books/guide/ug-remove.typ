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

#note[*Did you install a development build of #cmd("main")?* A build of
1.4.0-dev carries #cmd("TFTP140"), which none of the steps below names. A build
of 1.3.4-dev carries #cmd("TFTP134") and a build of 1.3.3-dev carries
#cmd("TFTP133"), which they do name, but the release should not be installed
over either one unseen. Start with @ug-remove-dev.]

#note[*The removal instructions in older archives are wrong.* The file
#cmd("README.md") in #cmd("ftpd-1.0.?-dist.zip") says to run #cmd("RESTORE")
and then #cmd("REJECT"). Both are refused once the FMID has been accepted,
which the install job of those archives does in the same run as the
#cmd("APPLY") (from 1.3.4 the accept job does it, @ug-remove-why). From 1.1.0 the shipped README says so itself. The UCLIN job
of the installation guide as it stood up to 1.2.0 had a second flaw: it ran
both zones in one step, and on a system that never carried #cmd("TFTP100") the
step ended early and left the ACDS untouched (@ug-remove-uclin). Use this
chapter instead.]

== What FTPD Put on the System <ug-remove-what>

#tab(caption: [What release 1.3.4 installed])[
  #table(columns: (1.6in, 1fr),
    [Item], [Name],
    [FMID], [#cmd("TFTP134")],
    [Load module], [#cmd("FTPD")],
    [Target library], [#cmd("FTPD.LINKLIB")],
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
has run*. The accept job of 1.3.4 scratches it\; so did the install job of 1.3.3
and earlier. A system that stopped after the install job of 1.3.4 still has it,
and the removal has to scratch it by hand (step 5). Which of the two states your
system is in decides what step 2 and step 5 show\; the section
_Applied, Not Accepted_ (@ug-remove-applied) says what was measured in each.

*Earlier releases left their FMIDs behind.* Since 1.1.0 there is one FMID for
each release: #cmd("TFTP110") is 1.1.0 and nothing else, #cmd("TFTP120") is
1.2.0, #cmd("TFTP130") is 1.3.0, #cmd("TFTP131") is 1.3.1, #cmd("TFTP132")
is 1.3.2, #cmd("TFTP133") is 1.3.3 and #cmd("TFTP134") is 1.3.4.
#cmd("TFTP100") is the exception, from the policy that came before it: it
covered 1.0.0, 1.0.1 and 1.0.2 alike. Each upgrade deletes the release before
it (1.3.3 the three before it, 1.3.4 the four before it) and leaves its id in
the inventory as a mark, in both zones:

#screen(```
TFTP131   TYPE            = FUNCTION
          DELBY           = TFTP132
```)

A system that went from 1.0.x through 1.1.0, 1.2.0, 1.3.0, 1.3.1, 1.3.2 and
1.3.3 to 1.3.4 carries one such mark for every step. (The 1.3.3 install deletes
#cmd("TFTP132"), #cmd("TFTP131") and #cmd("TFTP130") at once, so after it all
three read #cmd("DELBY = TFTP133"), also on a system that never had one of
them. The 1.3.4 install deletes #cmd("TFTP133"), #cmd("TFTP132"),
#cmd("TFTP131") and #cmd("TFTP130") at once, and #cmd("TFTP133") then reads
#cmd("DELBY = TFTP134").) Deleting the id of the current release and of its
predecessor clears only the newest of them. Both ways below therefore name
every id that FTPD has ever used (#cmd("TFTP100"), #cmd("TFTP110"),
#cmd("TFTP120"), #cmd("TFTP130"), #cmd("TFTP131"), #cmd("TFTP132"),
#cmd("TFTP133") and #cmd("TFTP134")), and you need not know which releases the
system has seen. The jobs are written for releases up to 1.3.4. A later release
adds its own id to every list in this chapter.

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
function. #cmd("TFTPDEL") has no elements. It deletes all FTPD ids up to 1.3.4
in one #cmd("DELETE") statement.

*#cmd("TFTPDEL") is not a release FMID.* No release of FTPD ships it, the
job brings it in by itself, and step 3 frees it again in the same flow. Do not
use it for anything else, and do not keep it on the system.

Two things in the job matter:

- The #cmd("APPLY") and the #cmd("ACCEPT") step each carry a
  #cmd("HMASMP.LINKLIB") and a #cmd("HMASMP.AFTPDLOD") statement. SMP deletes
  the module from the libraries that these DD names point to. Without
  #cmd("HMASMP.AFTPDLOD"), the #cmd("ACCEPT") ends with return code 12 and the
  message #cmd("HMA2833 ** AFTPDLOD DDCARD MISSING"). Without
  #cmd("HMASMP.LINKLIB"), the #cmd("APPLY") still ends with return code 04 and
  prints the same #cmd("HMA2240") line, but it deletes from the library that
  the procedure names itself (#cmd("SYS1.LINKLIB") on the system measured),
  and #cmd("FTPD.LINKLIB") keeps its member. The member list of the last step
  is the only proof. The statements come after the #cmd("EXEC") statement and
  before #cmd("SMPCNTL"), as in the install job.
- The later steps run only on #cmd("COND=(4,LT,...)"). The #cmd("RECEIVE") ends
  with return code 04, because a function without elements raises
  #cmd("HMA3971"). With the usual #cmd("COND=(0,NE,...)") the job would stop
  right after the receive.

*Continue the #cmd("++VER") card on a second line.* With the eight ids the
card is 85 characters long. With the seven ids of 1.3.3 it was 77 characters,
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
            TFTP133,TFTP134) .
/*
//SMPCNTL  DD  *
 RESETRC .
 RECEIVE SELECT(TFTPDEL) .
/*
//APPLY   EXEC SMPAPP,COND=(4,LT,RECV.HMASMP)
//HMASMP.LINKLIB  DD  DISP=SHR,DSN=FTPD.LINKLIB
//HMASMP.AFTPDLOD DD  DISP=SHR,DSN=FTPD.AFTPDLOD
//SMPCNTL  DD  *
 APPLY S(TFTPDEL) DIS(WRITE) .
/*
//ACCEPT  EXEC SMPAPP,COND=(4,LT,APPLY.HMASMP)
//HMASMP.LINKLIB  DD  DISP=SHR,DSN=FTPD.LINKLIB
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

Read the three SMP steps one by one. The screens below were measured with the
published package of 1.3.4, on a TK5 test container that had gone from 1.2.0
through 1.3.0 and 1.3.3 to 1.3.4 and had accepted it (see _What has been
measured_ below). The receive ends with return code 04:

#screen(raw(read("../ex/ug-remove/dummy-recv.txt")))

The apply deletes the load module from the target library. When 1.3.4 is
accepted it also ends with return code 04, because SMP does not find the release
that you remove in the restore data set (#cmd("HMA2461")):

#screen(raw(read("../ex/ug-remove/dummy-apply.txt")))

*When 1.3.4 is only applied, not accepted,* the apply ends with return code 00
and prints no #cmd("HMA2461"): the restore data set holds the entry. Everything
else is the same. See _Applied, Not Accepted_ (@ug-remove-applied).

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

*What has been measured.* With the *published package of 1.3.4* (built by
mbt 3.0.1), the jobs of steps 2 to 4, and the scratch jobs of step 5, were run
on TK5 test containers in three states of the system:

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

*Not measured:* a system with a new installation of 1.3.4 that was accepted
without an upgrade before it\; a system on MVS/CE (the removal ran on TK5 only)\;
a system whose data sets carry the patch level in their names\; a dummy function
with a #cmd("++MAC") element instead of none\; and a system where
#cmd("PURGE=NO") is set. Whatever the system, the #cmd("LIST") in step 4 is the
proof.

== Step 3: Free the Ids <ug-remove-free>

#idx("UCLIN")
#idx("FMID", "removal")
The dummy function has not made the ids free. It has left #cmd("TFTPDEL")
itself in both zones, with the status #cmd("REC APP ACC"), and a mark
#cmd("DELBY = TFTPDEL") on every id it deleted. This job removes the nine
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
#cmd("UCLCDS") with nine entries, measured with the published package of 1.3.4
(identical in the three states of step 2):

#screen(raw(read("../ex/ug-remove/uclcds-free.txt")))

The step #cmd("UCLACDS") gives the same. Any other message is not expected.

*This job depends on step 2.* For an id that is not in the zone,
#cmd("DEL SYSMOD") ends the step with return code 08 (@ug-remove-uclin). Only
the marks of the dummy function make all nine ids exist, so run this job after
step 2 and not instead of it.

== Step 4: Read the LIST <ug-remove-list>

The last step of the job is the result. For every id, in both zones, it must
answer that the entry was not found. These are the first two of the eighteen
statements, as the step printed them with 1.3.4 (all eighteen answered the same
in the three states of step 2):

#screen(raw(read("../ex/ug-remove/list-gone.txt")))

The step must end with the highest return code 04. Return code 04 together
with this answer means that the FMID is free, and #cmd("TFTPDEL") with it.
Both zones count: an id gone from one and still in the other is not free.

*Read the stanzas, not the return code of the step.* A mark that is still
there answers with return code 00, so it does not raise the return code of
the step above the 04 that you expect. The job has eighteen #cmd("LIST")
statements, and all eighteen must show the id as not found. A stanza that names
#cmd("TYPE = FUNCTION") is an entry that is still there, whether it shows the
status #cmd("REC APP ACC") or only a #cmd("DELBY") of its successor. This is
what the statements #cmd("LIST CDS SYSMOD(TFTP132)") and
#cmd("LIST CDS SYSMOD(TFTPDEL)") print after step 2, before step 3 has run.
The screen was taken with release 1.3.2 and the dummy function of that release,
which ended with #cmd("TFTP132")\; it was not taken again with 1.3.3 or 1.3.4.
The stanzas have the same form, and with the job of this chapter the
#cmd("DELETE") line of #cmd("TFTPDEL") ends with #cmd("TFTP134") (the stanzas
of the #cmd("DELBY = TFTP134") marks of an installed 1.3.4 were seen in the
install runs):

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
The install job of 1.3.4 ends after the #cmd("APPLY"), and the accept job is a
job of its own (@ug-install-job). A system that has run the first and not the
second holds #cmd("TFTP134") as applied (#cmd("REC APP") in the target zone,
nothing in the distribution zone) and still has the staging library
#cmd("FTPD.FTPDLOAD"). What the removal does there, measured with the published
package of 1.3.4 on TK5 test containers, for a first install and for an upgrade
over an accepted 1.3.3:

- *The main way works unchanged* (steps 1 to 5). The job of step 2 ended with
  condition code 0004 in both states, like in the accepted state, with two
  differences: the #cmd("APPLY") ended with return code 00 and printed no
  #cmd("HMA2461") (the restore data set holds the entry), and, on the first
  install, the #cmd("ACCEPT") printed no #cmd("HMA2240") for the distribution
  library, which was empty. Both libraries were empty afterwards. The jobs of
  step 3 printed the same, and all eighteen #cmd("LIST") statements answered
  "not found".
- *The staging library has to be scratched by hand* (step 5): neither step 2 nor
  step 3 touches #cmd("FTPD.FTPDLOAD"), and the scratch job of step 5 does not
  name it.
- *On a first install, a #cmd("RESTORE") takes the function out too.* Measured:
  a job #cmd("RESTORE S(TFTP134)") with #cmd("HMASMP.LINKLIB") and
  #cmd("HMASMP.AFTPDLOD") statements, return code 00,
  #cmd("HMA2240 SUCCESSFULLY DELETED LMOD FTPD ON LINKLIB LIBRARY") and
  #cmd("HMA2270"). The entry of #cmd("TFTP134") is gone from the target zone
  afterwards, and the marks #cmd("DELBY = TFTP134") on #cmd("TFTP130") to
  #cmd("TFTP133") stay. A #cmd("REJECT S(TFTP134)") after it ends with return
  code 12 (#cmd("HMA2462 ** SYSMOD TFTP134 NOT FOUND ON SMPPTS LIBRARY")):
  nothing is left to reject. The install job of the same package ran again with
  every step ending with return code 00 afterwards. How to clear the four marks
  was not run\; the fallback (@ug-remove-uclin) is the way that does not need
  the function.
- *After an upgrade, a #cmd("RESTORE") is refused.* Measured with the new module
  in #cmd("FTPD.LINKLIB") and #cmd("TFTP133") accepted:

  #screen(raw(read("../ex/ug-remove/restore-refused.txt")))

  The job ended with return code 12 and changed nothing. The header of the
  shipped install job says that a #cmd("RESTORE") can still take the function out
  until the #cmd("ACCEPT"): that holds for the first install and not here. The
  main way is the way out.
- *A received, not applied #cmd("TFTP134")* (the install job ended in a JCL error
  at #cmd("APPLYCHK"), see the troubleshooting table in @ug-install-trouble) is
  taken out with #cmd("REJECT S(TFTP134)"), return code 00 (measured). The accept
  job on such a system was not run.
- *The accept job on a system where #cmd("TFTP134") is not applied*, for example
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
#cmd("TFTP134"):

#screen(```
//FTPDUCL  JOB (SYS),'FTPD UNINSTALL',
//             CLASS=A,MSGCLASS=H,MSGLEVEL=(1,1),
//             REGION=4096K
//UCLCDS  EXEC SMPAPP
//SMPCNTL  DD  *
 UCLIN CDS .
  DEL SYSMOD(TFTP134) MOD(FTPD) .
  DEL MOD(FTPD) .
  DEL LMOD(FTPD) .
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
  DEL SYSMOD(TFTP134) MOD(FTPD) .
  DEL MOD(FTPD) .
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
step #cmd("UCLCDS") on a system with a new installation of release 1.3.2,
with the job of that release, which named #cmd("TFTP132") where the job above
names #cmd("TFTP134") and had no line for #cmd("TFTP133") or #cmd("TFTP134").
The fallback was not run again with 1.3.3 or 1.3.4. #cmd("TFTP131") is in the
zone as the mark that the install left; #cmd("TFTP130"), #cmd("TFTP120"), #cmd("TFTP110") and
#cmd("TFTP100") were never in it:

#screen(raw(read("../ex/ug-remove/uclcds.txt")))

The step #cmd("UCLACDS") gives the same, without the #cmd("LMOD") statement.

*The two zones have a step each for a reason.* After a step has ended with
return code 08, SMP does not execute the next #cmd("UCLIN") of the same
step: it answers #cmd("HMA2293 ** CONTROL STATEMENT IGNORED DUE TO PREVIOUS ERROR") and does nothing. With both blocks in one step, the ids that the
system never had would leave the ACDS untouched. Measured on a system with
a new installation of 1.3.2 (not repeated with 1.3.3 or 1.3.4), with both
blocks of the job above in one step: the #cmd("UCLIN CDS") block ended with return code 08 at
#cmd("DEL SYSMOD(TFTP130)"), the #cmd("UCLIN ACDS") block that followed was
ignored, the step ended with return code 12, and
#cmd("LIST ACDS SYSMOD(TFTP132)") still showed the entry.

Then read the #cmd("LIST") as in step 4, here eighteen statements without
#cmd("TFTPDEL") and with the two module entries, and, if you remove FTPD for
good, scratch the libraries as in step 5. #cmd("UCLIN") changes only the
inventory: until you scratch them, the load module is still in the target
library, and the copy that SMP accepted is in the distribution library. (If the
accept job of 1.3.4 never ran, the distribution zone holds no entry for
#cmd("TFTP134") and the distribution library no copy, and
#cmd("FTPD.FTPDLOAD") is still there. The fallback was not run in that state, so
expect the #cmd("UCLACDS") statements for #cmd("TFTP134") to find nothing, and
take the #cmd("LIST") as the proof.)

== You Installed a Development Build <ug-remove-dev>

#idx("development build")
#idx("TFTP140")
#idx("TFTP134")
#idx("TFTP133")
A development build of #cmd("main") is packaged under the FMID of the release
that #cmd("main") is heading for. A build of 1.3.4-dev carries #cmd("TFTP134"),
the id of the released 1.3.4. A build packaged while #cmd("main") was 1.3.3-dev
carries #cmd("TFTP133"), the id of the released 1.3.3. A build that was
packaged before that was a build of 1.4.0-dev and carries #cmd("TFTP140"),
although 1.4.0 is not released. If you installed such a package by SMP, the
system holds an id that you have to deal with before you install a release.

- #cmd("TFTP140") is named by no step above. Neither the dummy function of
  step 2 nor the lists of step 3 know it, so it stays in both zones, and it
  still owns the load module. Install a release only after you have cleaned the
  system up as described here.
- #cmd("TFTP134") is named by the main way, which therefore removes such a
  build. To install release 1.3.4 over it, clean the system up with the steps
  below and leave out everything that they say about #cmd("TFTP140"). Both have
  the same id, so SMP cannot tell the development build from the release. What
  SMP does with the release package when its id is already installed has not
  been measured with FTPD, so remove the build first. The banner of a
  development build says #cmd("1.3.4-DEV").
- #cmd("TFTP133") is named by the main way in the same manner. Release 1.3.3
  carries the same id, and the banner of a development build says
  #cmd("1.3.3-DEV"). Clean the system up as for #cmd("TFTP134").

Ask SMP which id the system carries, with this job under the SMP procedure of
your system (it is the one of @ug-install-upgrade):

#screen(```
//LIST    EXEC SMPAPP
//SMPCNTL  DD  *
 LIST CDS  MOD(FTPD) .
/*
```)

#cmd("FMID = TFTP140") means that you are in the right section, and so does
any other id except #cmd("TFTP100"), #cmd("TFTP110"), #cmd("TFTP120"),
#cmd("TFTP130"), #cmd("TFTP131"), #cmd("TFTP132"), #cmd("TFTP133") and
#cmd("TFTP134"). Only #cmd("TFTP140") has been measured. If the #cmd("FMID") is
one of those eight, the main way removes what the system holds. This section is
then yours only if the id is #cmd("TFTP134") or #cmd("TFTP133"), the module is a
development build (its banner says #cmd("1.3.4-DEV") or #cmd("1.3.3-DEV")) and
you want to replace it with the release.

The steps are those of the main way, with three differences: the release
package is on the system before FTPD stops, #cmd("TFTP140") is named in every
list if that is your id (a #cmd("TFTP134") or #cmd("TFTP133") build needs no
addition), and the libraries stay.

=== Upload the Release Package First <ug-remove-dev-upload>

FTPD is the way the package gets onto the system, and you stop it in the next
step. Upload both #cmd(".xmit") files of the release now, in binary, as
described in @ug-install-upload, and edit the install job of the package for
your data set names. Do not run it yet.

=== Stop the Server, Then Delete the Development Build <ug-remove-dev-dummy>

Stop FTPD with #cmd("/P FTPD"). Then submit the job of step 2 with one change for a #cmd("TFTP140") build:
#cmd("TFTP140") is added to the #cmd("DELETE") operand after #cmd("TFTP134").
A #cmd("TFTP134") or #cmd("TFTP133") build needs no change. Everything else stays
as it is there: the #cmd("HMASMP.LINKLIB") and #cmd("HMASMP.AFTPDLOD")
statements, the #cmd("COND") on the later steps and the member lists at the
end.

*Continue the #cmd("++VER") card on a second line*, as in step 2. With
#cmd("TFTP140") the card is 93 characters long, and a card of 77 was rejected
already. The job below, for a #cmd("TFTP140") build, breaks the card after
#cmd("TFTP132,") and continues it on the next line. A break after a comma is the
shape that SMP accepted on the test systems. Do not type the card on one line.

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
//HMASMP.AFTPDLOD DD  DISP=SHR,DSN=FTPD.AFTPDLOD
//SMPCNTL  DD  *
 APPLY S(TFTPDEL) DIS(WRITE) .
/*
//ACCEPT  EXEC SMPAPP,COND=(4,LT,APPLY.HMASMP)
//HMASMP.LINKLIB  DD  DISP=SHR,DSN=FTPD.LINKLIB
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

The receive and the apply end with return code 04, the accept with 00, as in
step 2. The #cmd("APPLY") prints exactly one #cmd("HMA2461"), and it names the
development id. The first screen is from the measurement, when the card named
the ids up to #cmd("TFTP132") and #cmd("TFTP140") and no more; the card above
names the ids up to #cmd("TFTP134") and #cmd("TFTP140"):

#screen(raw(read("../ex/ug-remove/dev-recv.txt")))

#screen(raw(read("../ex/ug-remove/dev-apply.txt")))

#screen(raw(read("../ex/ug-remove/dev-accept.txt")))

The member lists are empty, as in step 2. Read them as there: both libraries
must list no member.

*Check this step before you go on.* If the #cmd("RECEIVE") ended with 08, as
it does with the one-line card, the job removed nothing: the member lists of its
last step still name #cmd("FTPD") in both libraries. Do not run the next step
then, because #cmd("UCLIN") changes only the inventory and leaves the load
module where it is. Fix the card and run this step again. Go on when the
#cmd("APPLY") and the #cmd("ACCEPT") have printed their #cmd("HMA2240") lines
and both member lists are empty.

=== Free the Ids, With TFTP140 in the Lists <ug-remove-dev-free>

For a #cmd("TFTP134") or #cmd("TFTP133") build, submit the job of step 3 as it
is. For a #cmd("TFTP140") build, submit it with #cmd("TFTP140") added to the
#cmd("DEL") statements of both #cmd("UCLIN") blocks and to the #cmd("LIST")
statements. #cmd("TFTP140") goes right after #cmd("TFTPDEL") and ahead of
#cmd("TFTP134"), in the #cmd("DEL") blocks and in the #cmd("LIST") statements
alike:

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

Both #cmd("UCLIN") steps end with return code 00. On the test systems each zone
reported eight #cmd("HMA2550 UPDATE COMPLETE"), one per id, #cmd("TFTP140")
among them. With #cmd("TFTP134") and #cmd("TFTP133") in the lists there are two
more. This is the step #cmd("UCLCDS"):

#screen(raw(read("../ex/ug-remove/dev-uclcds.txt")))

The step #cmd("UCLACDS") prints the same lines. On the test systems this job
was enough: no #cmd("HMA2532") or #cmd("HMA2560") appeared in either zone, and
the ACDS needed no statement beyond these.

Read the #cmd("LIST") as in step 4: twenty statements, and every one must show
its id as not found. On the test systems, with sixteen statements, every one
did, and the step ended with return code 04. A stanza with
#cmd("TYPE = FUNCTION") for #cmd("TFTP140") is an entry that is still there, in
whichever zone it shows.

If you install a release next, do not scratch the libraries (step 5 of the
main way). The release installs into #cmd("FTPD.LINKLIB") and
#cmd("FTPD.AFTPDLOD"), which are empty now.

*If you want FTPD gone and install no release,* you need no release package:
leave out the first step of this section, and scratch the libraries as in
@ug-remove-scratch after the step above. Then continue with @ug-remove-left.
The steps from stopping the server to freeing the ids have been run, and step 5
of the main way is the one that scratches the libraries. The combination of the
two has not been run.

=== Install the Release and Check the Result <ug-remove-dev-install>

Run the install job of the release package that you prepared in the first
step. *Do not run the allocation job.* It allocates both libraries #cmd("NEW"),
and the libraries exist. This has not been run: the test runs skipped the
allocation job after the development install. The steps and the checks are those of the
upgrade (@ug-install-upgrade).

The package of 1.3.4 has three jobs. Its install job ends after the
#cmd("APPLY"), and the accept job does the #cmd("ACCEPT") (@ug-install-job)\; the
flow of this section was not run with that package. The excerpts below are from
the package of 1.3.2, whose install job also accepted: #cmd("RECEIVE"),
#cmd("APPLY CHECK"), #cmd("APPLY") and #cmd("ACCEPT") all ended with return code
00\. The #cmd("APPLY") printed no #cmd("HMA2461"). Both steps copy the module, and
that is the line to look for (with the package of 1.3.4, the
#cmd("LIBRARY=AFTPDLOD") line is in the accept job):

#screen(raw(read("../ex/ug-remove/dev-apply-rc.txt")))

Then list the members of #cmd("FTPD.LINKLIB") and #cmd("FTPD.AFTPDLOD"):
#cmd("FTPD") must be in both (with the package of 1.3.4, #cmd("FTPD.AFTPDLOD") is
filled by the accept job, not by the install job).

#screen(raw(read("../ex/ug-remove/dev-members.txt")))

#cmd("LIST CDS MOD(FTPD) .") and #cmd("LIST ACDS MOD(FTPD) .") must each answer
with the release as #cmd("FMID") and #cmd("RMID"), and not #cmd("TFTP140").
This is the answer of the CDS:

#screen(raw(read("../ex/ug-remove/dev-listmod.txt")))

Start FTPD and read the banner. It must name the release (the line
#cmd("FTPD062W") depends on your parameter file):

#screen(raw(read("../ex/ug-remove/dev-banner.txt")))

After a development build of #cmd("TFTP134") or #cmd("TFTP133") the
#cmd("FMID") is the same either way. The banner tells them apart: it must say
#cmd("1.3.4") (#cmd("1.3.3")), not #cmd("1.3.4-DEV") (#cmd("1.3.3-DEV")).

*A banner that says #cmd("1.4.0-DEV"), #cmd("1.3.4-DEV") or #cmd("1.3.3-DEV")
after this means that the server was loaded from another library.* #cmd("mbt deploy") writes a development build to
#cmd("FTPD.DEV.LINKLIB") by default, and a procedure whose #cmd("STEPLIB")
names that library ahead of #cmd("FTPD.LINKLIB") loads the module from there.
An SMP #cmd("DELETE") acts only on the library that the
#cmd("HMASMP.LINKLIB") statement of its own job names, and the release install
writes to #cmd("FTPD.LINKLIB"). Neither touches #cmd("FTPD.DEV.LINKLIB"). So
every check above can pass, #cmd("FTPD.LINKLIB") can hold the release, and the
server that starts is still the development build. Read the #cmd("STEPLIB") of
your started task procedure. If #cmd("FTPD.DEV.LINKLIB") is named there, take
it out, or scratch the library if you do not need it any more, and start FTPD
again. The behaviour of SMP was measured on an MVS/CE system with another
product that is built and deployed the same way\; it has not been run with
FTPD.

*What has been measured.* The flow of this section was run on a test system
started from the TK5 image and on one started from the MVS/CE image, each with
its own run for the steps above and for the check that follows. Both carried a
development build of 1.4.0 (#cmd("TFTP140")) that was installed with its own
install job, but they did not hold the same history. On the MVS/CE system there
was no earlier FTPD in the inventory, and the #cmd("APPLY") of the development
build ended with return code 00. On the TK5 system the image held an SMP
installation of 1.2.0 (#cmd("TFTP120")) and the development build was
installed over it: its #cmd("APPLY") ended with return code 04 and one
#cmd("HMA2461 SYSMOD TFTP120 NOT FOUND ON SMPSCDS LIBRARY"). Both systems gave
the same return codes and the same messages in every step of this section, with
one difference in a report that this book does not quote: the status report of
the #cmd("APPLY") in the second step lists #cmd("TFTP110") as
#cmd("PREVIOUSLY DELETED") on the TK5 system and as
#cmd("NOT PREVIOUSLY INSTALLED") on the MVS/CE system.

Where this section speaks of release 1.3.2, the runs used the package of its
release candidate. It carries the same FMID, #cmd("TFTP132"), and the source of
the module did not change between the candidate and the release. The banner
hash is that of the candidate, and the screen shows a placeholder for it.
*This section was not run again for 1.3.3 or 1.3.4.* The screens of the release
step and of the check after it are those of 1.3.2 with #cmd("TFTP132") in them;
with 1.3.4 the same lines name #cmd("TFTP134") and 1.3.4. The case that the
release #cmd("TFTP134") is installed over a development build of 1.3.4 that
carries the same id was not measured at all, which is why this section tells you
to remove the development build first.

*The development id keeps the module.* The check was to install the 1.3.2
package over the development build without this section. #cmd("RECEIVE"),
#cmd("APPLY") and #cmd("ACCEPT") all end with return code 00, and the job
prints no #cmd("HMA2380") line: SMP copies nothing. The summary of the
#cmd("APPLY") and of the #cmd("ACCEPT") lists #cmd("MOD FTPD") as
#cmd("NOT SEL"). #cmd("LIST CDS MOD(FTPD)") still names #cmd("TFTP140") as
#cmd("FMID") and #cmd("RMID") in both zones, and the server that you start
announces itself as 1.4.0-DEV. Only the member lists, the #cmd("LIST") and the
banner show this. The return codes do not.

*What has not been measured.* A system with a longer history than the TK5
system, for example one that holds ids from earlier releases that SMP lost
track of. A development build of 1.3.4-dev (#cmd("TFTP134")) or of 1.3.3-dev
(#cmd("TFTP133")) has not been installed or removed with the steps of this
section, and the release has not been installed over one. The packages of 1.3.3
and 1.3.4 that were measured carry the same ids, but they are packages, not
development builds: the ones of 1.3.3 and 1.3.4 were removed with the main way
of this chapter (steps 1 to 5), not with the steps of this section. A
second development build installed over the first has not been
measured with FTPD either. A test with another product that is built the same
way showed that installing the same development id again ends with return code
0, and that a second, different development id deletes the first with one
#cmd("HMA2461") for it. If your development build carries another id than
#cmd("TFTP140"), #cmd("TFTP134") or #cmd("TFTP133"), put that id in the
#cmd("DELETE") operand of the dummy function and in the lists of the step that frees the ids.

== What Is Not Removed <ug-remove-left>

SMP never owned these, so you have to take care of them:

- the procedure and the member of the configuration that you copied into the
  procedure library and the parameter library of the system
  (@ug-install-proc);
- the entry for #cmd("FTPD.LINKLIB") in the APF list, if you made one;
- #cmd("FTPD.DEV.LINKLIB"), the library that #cmd("mbt deploy") writes a
  development build to, and its entry in the APF list, if you made one. SMP
  does not own it. Neither the steps above nor the install of a release clears
  it (@ug-remove-dev-install);
- your RAKF definitions: the #cmd("FTPAUTH") profile, and any identity that you
  mapped the started task #cmd("FTPD") to (@ug-security-stc). Releases before
  1.3.0 switched to an #cmd("FTPD") user at startup.

== Why RESTORE and REJECT Do Not Work <ug-remove-why>

Once the FMID is accepted, both of the usual ways back are closed. The accept
job of 1.3.4 does that\; the install job of 1.3.3 and earlier did it in the same
run in which it applied the FMID:

#screen(raw(read("../ex/ug-remove/restore-reject.txt")))

This screen is from release 1.3.2 and names #cmd("TFTP132"). It was not taken
again with 1.3.3 or 1.3.4 after an #cmd("ACCEPT")\; with 1.3.4 the same two
lines are expected to name #cmd("TFTP134"), but that has not been measured. What
was measured with 1.3.4 is the state before the accept job: see _Applied, Not
Accepted_ (@ug-remove-applied).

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
