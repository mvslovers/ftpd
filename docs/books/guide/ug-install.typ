#import "../bookmaster/bookmaster.typ": *

= Installing FTPD <ug-install>

#idx("installation")
This chapter installs FTPD 1.4.0 on an MVS 3.8j system (TK4-, TK5, MVS/CE or
a Hercules build of your own) from the release package. The installation is
done by SMP Release 4, the SMP that comes with MVS 3.8j, not SMP/E. SMP keeps
a record of what was installed, and so there is a defined way to remove it
again (@ug-remove).

*MVS/CE 4.1.2 and TK5 Update 6 already have FTPD.* On either system read
@ug-install-shipped first: it says what is there and which parts of this chapter
apply.

Report a problem as an issue at https://github.com/mvslovers/ftpd/issues.
Add the two build stamps that FTPD writes at the start (#cmd("FTPD000I") and
#cmd("FTPD005I"), @ug-install-start), the console messages and, for an
installation problem, the job output. Questions go to the Discord server of
the project.

The names of the data sets carry no version. #cmd("FTPD.LINKLIB") is the same
name in every release. The #cmd("STEPLIB") of the procedure and an APF entry
are written once. The price is that two releases cannot be installed side by
side: an upgrade replaces what is there. SMP has no way back to the previous
release. After an upgrade SMP refuses a #cmd("RESTORE") of the new level while
it is only applied (@ug-install-upgrade), and it refuses it for an accepted
function in every case (@ug-remove-why). To take FTPD out of the system, follow
@ug-remove.

== What Is in the Package <ug-install-files>

#idx("package", "contents")
The package #cmd("ftpd-1.4.0-dist.zip") (or #cmd("ftpd-1.4.0-dist.tar.gz")) has
six files. In their names, 1.4.0 is the release.

#tab(caption: [The files of the installation package])[
  #table(columns: (2.7in, 1fr),
    [File], [What it is],
    [#cmd("README.md")], [The installation guide as a text file.],
    [#cmd("ftpd-1.4.0-load.xmit")], [The load module, in a form that TSO
      RECEIVE reads.],
    [#cmd("ftpd-1.4.0-samplib.xmit")], [The sample library: the procedure of
      the started task and a configuration pattern.],
    [#cmd("ftpd-1.4.0-alloc.jcl")], [Job #cmd("FTPDALC"): allocates the data
      sets SMP installs into. Run it once, for the first installation, not for
      an upgrade.],
    [#cmd("ftpd-1.4.0-inst.jcl")], [Job #cmd("FTPDINS"): the steps
      #cmd("DELOLD"), #cmd("RECV1"), #cmd("RECV2"), #cmd("RECV") (RECEIVE),
      #cmd("APPLYCHK") (APPLY CHECK) and #cmd("APPLY"). It ends after the
      #cmd("APPLY"): the function is applied, not accepted.],
    [#cmd("ftpd-1.4.0-accept.jcl")], [Job #cmd("FTPDACC"): the steps
      #cmd("GUARD"), #cmd("NOTAPPL"), #cmd("ACCEPT") and #cmd("CLEANUP"). Submit
      it when you have tried the product.],
  )
]

There are three jobs, and you run them in this order: #cmd("FTPDALC") once,
#cmd("FTPDINS"), and later #cmd("FTPDACC").

FTPD is a single load module, #cmd("FTPD"). The sample library holds two
members: #cmd("FTPD") is the procedure of the started task and
#cmd("FTPDPRM0") is the configuration pattern. This is where everything ends up:

#deflist(width: 1.6in,
  [#cmd("FTPD.LINKLIB")], [The load module. The #cmd("STEPLIB") points here.],
  [#cmd("FTPD.SAMPLIB")], [The patterns that you copy in @ug-install-proc.],
  [#cmd("FTPD.AFTPDLOD")], [The distribution library of SMP, the base that a
    #cmd("RESTORE") returns to. It is empty after the install job and filled by
    the accept job. It is not a way back to the previous release
    (@ug-remove-why).],
  [#cmd("FTPD.FTPDLOAD")], [The staging library that the load module is received
    into. The accept job scratches it.],
)

*The install job ends after the APPLY, on purpose.* ACCEPT is the point without
a way back: SMP refuses #cmd("RESTORE") and #cmd("REJECT") for an accepted FMID
(@ug-remove-why). Until the ACCEPT, a #cmd("RESTORE") takes a first
installation out again. After an upgrade a #cmd("RESTORE") is refused
(@ug-install-upgrade)\; the header of the install job says so. So the
install job does not make the decision for you: try the product first, then
submit #cmd("FTPDACC") (@ug-install-accept).

#tab(caption: [What the jobs leave behind])[
  #table(columns: (1.2in, 1fr, 1fr, 1fr),
    [], [After #cmd("FTPDINS"), first installation], [After #cmd("FTPDINS"),
      upgrade], [After #cmd("FTPDACC")],
    [Job end], [CC 0000: every step RC 00], [CC 0004: #cmd("DELOLD"),
      #cmd("RECV1"), #cmd("RECV2"), #cmd("RECV"), #cmd("APPLYCHK") end RC 00,
      #cmd("APPLY") ends RC 04 (#cmd("HMA2461"), @ug-install-upgrade)],
      [CC 0000: #cmd("GUARD"), #cmd("ACCEPT"), #cmd("CLEANUP") end RC 00,
      #cmd("NOTAPPL") is not run],
    [#cmd("TFTP140") in the target zone (CDS)], [#cmd("REC APP")],
      [#cmd("REC APP")], [#cmd("REC APP ACC")],
    [#cmd("TFTP140") in the distribution zone (ACDS)], [not found],
      [not found], [#cmd("REC APP ACC RGN")],
    [#cmd("TFTP134") to #cmd("TFTP130")], [tombstones in the CDS
      (#cmd("DELBY = TFTP140")), none in the ACDS], [#cmd("TFTP134"): tombstone
      in the CDS, in the ACDS still #cmd("REC APP ACC RGN")\; #cmd("TFTP133")
      to #cmd("TFTP130"): tombstones (#cmd("DELBY = TFTP134")) in both zones],
      [tombstones in both zones, no #cmd("RGN") in the ACDS],
    [#cmd("FTPD.LINKLIB")], [#cmd("FTPD")], [the new #cmd("FTPD")],
      [the new #cmd("FTPD")],
    [#cmd("FTPD.AFTPDLOD")], [empty], [still the module of 1.3.4], [the new
      #cmd("FTPD"), the same as in #cmd("FTPD.LINKLIB")],
    [#cmd("FTPD.FTPDLOAD") (staging)], [present], [present], [scratched],
  )
]

This was measured on test containers with a package of 1.4.0 built from the
source before its release. The first column is a first installation, the second
an upgrade over an accepted 1.3.4. The tombstones appear on a first installation
too: the SYSMOD names the five predecessors that it deletes, and SMP records them
whether or not they were ever installed. The return codes of the first
installation were measured on MVS/CE and on TK5, those of the upgrade over 1.3.4
on MVS/CE. The zone entries were listed on MVS/CE.

== What You Need <ug-install-prereq>

#idx("prerequisites")
- MVS 3.8j running on Hercules, with SMP 4 in working order: the
  procedures #cmd("SMPREC") and #cmd("SMPAPP") and the #cmd("SYS1.SMP*") data
  sets. They are there on TK4-, TK5 and MVS/CE as delivered.
- RAKF, for the logins (@ug-install-rakf). This one is not optional. Which
  release matters for one thing only: letting users see the jobs of others
  takes RAKF 2.0.0 or later.
- UFSD, only if you want the UFS view (@ug-install-ufsd).
- A user ID that may submit jobs, change a procedure library of the started
  tasks and change a PARMLIB.
- A way to send a file to the host in binary (@ug-install-upload).
- About 15 cylinders of disk space: 10 for the two libraries that the
  allocation job creates, the rest for the two targets of TSO RECEIVE. One of
  them, the staging library #cmd("FTPD.FTPDLOAD"), is scratched again by the
  last step of the accept job\; until you submit that job it stays.

=== UFSD Is Optional <ug-install-ufsd>

#idx("UFSD")
FTPD reaches three views: MVS data sets, JES and the file systems of UFSD
(@ug-ufs). Only the third needs UFSD, and nothing about the installation
does. The SYSMOD declares no prerequisite, #cmd("libufs") is linked into the
load module, and FTPD asks UFSD for a session the first time a client uses a
UFS path. On a system without the UFSD started task those commands answer

#screen(```
550 UFS service not available
```)

and everything else works. Install FTPD now and add UFSD later if you want it.
UFSD has to be running, not just installed: it is a started task that FTPD
talks to across address spaces.

The client library #cmd("libufs") of UFSD is linked into the load module of
FTPD, and it reaches only a UFSD of its own generation:

#tab(caption: [The UFSD release that the UFS view needs])[
  #table(columns: (1.6in, 1fr),
    [FTPD], [UFSD],
    [1.4.0 and later], [2.0.0 or later],
    [1.3.0 to 1.3.4], [1.5.2, or a later release 1.5.x],
  )
]

With a pair that does not match, the UFS commands get
#cmd("550 UFS service not available"), and data sets and JES go on working.
*Upgrade FTPD and UFSD together.*

UFSD 2.0 brings two more changes that concern the UFS view. It mounts disks of
format 2 only, so the disks of a UFSD 1.x have to be converted first (see the
_UFSD User's Guide_, "Converting a Disk of Format 1"). And it checks the Unix
permissions of every directory and file, so a user who could write before may
now get #cmd("550 Permission denied") (@ug-ufs-perm).

#note[*FTPD 1.3.x: install UFSD 1.5.2 or a later release 1.5.x.* UFSD 1.5.1 and earlier releases
could give one disk block to two files, or twice to the same file, while a file
was being written, and reported no error. A file written this way holds
foreign data (measured on 1.4.0 and 1.5.1). The fix is in the UFSD server, not
in #cmd("libufs"), so a new FTPD does not help: the server must be upgraded.
UFSD 1.5.2 stops the damage. It does not undo it. A file that was damaged
before stays damaged, so compare such files with a copy, or write them again
after the upgrade. #cmd("F UFSD,REBUILD") is not a repair. The release notes
of UFSD 1.5.2 have the details.]

=== RAKF Is Required for Logins <ug-install-rakf>

#idx("RAKF")
FTPD has no user database of its own. Every #cmd("USER") and #cmd("PASS") is
verified by RAKF, and every data set access is checked against the RAKF class
#cmd("DATASET") under the identity of the user who is logged in
(@ug-security). On a system without RAKF nobody can log in, and no
configuration option turns that off. @ug-install-rakfsetup says what to set
up.

FTPD does not need RAKF 2.0.0 to run. On a RAKF without the class
#cmd("JESSPOOL") (RAKF 1.2.x has none) it installs and starts, and in the JES
view every user sees, reads and cancels only the own jobs. To let users see the
jobs of others you need RAKF 2.0.0 or later, because the profiles of the class
#cmd("JESSPOOL") are the way to allow it (@ug-security-jesspool).

=== Authority <ug-install-auth>

#idx("authorization")
#idx("APF")
FTPD is link-edited with AC(1) and needs to be authorized for the switch of
the security environment that makes the data set I/O of each session run under
the identity of the client. There are two ways to get that.

*Through RAKF.* FTPD asks for authority itself at the start, with the SVC 244
that RAKF supplies. You need RAKF anyway, so FTPD needs no other setup. The
start shows #cmd("FTPD008I AUTHORIZED BY SVC (MODULE KEY 8)").

*Through the APF list.* Add #cmd("FTPD.LINKLIB") to
#cmd("SYS1.PARMLIB(IEAAPF00)"). MVS 3.8j reads the APF list at the IPL only,
so the entry costs one IPL. The name of the library does not change in later
releases, so it costs only that one. The start shows
#cmd("FTPD008I AUTHORIZED BY LIBRARY (MODULE KEY 0)").

An APF entry on MVS 3.8j names the data set and the volume serial. An entry
that is already there does not only permit a volume, it dictates one. The
allocation job never lets #cmd("SYSDA") pick: it allocates
#cmd("FTPD.LINKLIB") on the volume that #cmd("TGTVOL") names and
#cmd("FTPD.AFTPDLOD") on #cmd("DLBVOL"). The defaults are #cmd("MVSRES") and
#cmd("SMP000"), the volumes of an MVS/CE system\; on TK5 it is
#cmd("TGTVOL=TK5RES,DLBVOL=TK5DLB") (@ug-install-alloc). The job does not read
the APF list and does not say if the volumes differ. So set #cmd("TGTVOL") to
the volume in the entry. If you do not, you get a library that exists, holds the
right module, passes every check of @ug-install-verify, and is not authorized.
(The allocation job of 1.3.3 and earlier said #cmd("UNIT=SYSDA") and no
#cmd("VOL=SER"), which put the library wherever #cmd("SYSDA") picked.)

Nothing reports the mismatch, because FTPD recovers from it: it falls back to
the SVC and comes up authorized. The only place where the two routes can be
told apart is #cmd("FTPD008I"). So #cmd("AUTHORIZED BY SVC") on a system where
you added an APF entry is not a decision of the site but a symptom. This was
measured on a test system with an #cmd("IEAAPF00") entry for a data set that did
not exist yet and the allocation job of 1.3.3, free to put it anywhere.

FTPD warns and keeps running when the authorization fails
(#cmd("FTPD003W APF SETUP FAILED RC=n")). The server starts and accepts
connections, but nobody can log in. Every #cmd("PASS") gets the reply
#cmd("530 Login not possible: FTPD is not APF authorized. Ask the administrator to check the FTPD003W console message.").
The session stays open. The client can send #cmd("USER"), #cmd("SYST"),
#cmd("NOOP") and #cmd("QUIT"), and a command that needs a login gets
#cmd("530 Not logged in."). The refused #cmd("PASS") does not count as a failed
login, so the session is not closed after three of them. The log in the DD
name #cmd("STDOUT") has one line with the level #cmd("[ERROR]") for it per run
of the server. Before FTPD
1.3.0 FTPD did not answer #cmd("PASS") at all, and it closed the session after
the third one with #cmd("FTPD071E") and no reply. Treat #cmd("FTPD003W") as an
installation that is not finished.

The two routes differ in one respect that matters when you debug FTPD. An APF
entry authorizes the job step before the program is fetched, so MVS loads FTPD
into key 0 storage. The SVC sets the authority after the fetch, and the module
stays in key 8. FTPD runs in problem state with key 8 either way, so under an
APF entry it must never store into its own module storage. It does not, since
1.0.1; FTPD 1.0.0 abends with S0C4 at the start from an APF-authorized library.

== MVS/CE 4.1.2 and TK5 Update 6 <ug-install-shipped>

#idx("MVS/CE", "shipped FTPD")
#idx("TK5", "shipped FTPD")
Both systems come with FTPD 1.3.4, set up and ready to run. To get FTPD 1.4.0,
install it as this section says.

#tab(caption: [What the two systems ship])[
  #table(columns: (1.6in, 1fr, 1fr),
    [], [MVS/CE 4.1.2], [TK5 Update 6],
    [Data sets #cmd("FTPD.*")], [#cmd("FTPD.LINKLIB"), #cmd("FTPD.SAMPLIB"),
      #cmd("FTPD.AFTPDLOD")], [#cmd("FTPD.LINKLIB"), #cmd("FTPD.SAMPLIB"), no
      #cmd("FTPD.AFTPDLOD")],
    [SMP], [#cmd("TFTP134"), applied and accepted], [does not know FTPD],
    [Procedure], [#cmd("SYS2.PROCLIB(FTPD)")], [#cmd("SYS2.PROCLIB(FTPD)")],
    [Configuration], [#cmd("SYS2.PARMLIB(FTPDPRM0)")],
      [#cmd("SYS2.SYSINLIB(FTPDPRM0)")],
    [FTPD starts at the IPL], [no], [yes, from the standard start script
      #cmd("SYS1.PARMLIB(STARTSTD)")],
    [For SMP, FTPD 1.4.0 is], [an upgrade], [a first installation],
  )
]

=== What Applies to Both <ug-install-shipped-both>

*Send the two XMIT files first* (@ug-install-upload), then stop FTPD. The FTPD
of the system can receive them\; on MVS/CE start it for that with #cmd("S FTPD").

*Stop FTPD before the jobs* with #cmd("P FTPD"). #cmd("D A,L") shows whether it
runs. The allocation job waits while FTPD holds #cmd("FTPD.LINKLIB"):

#screen(raw(read("../ex/ug-install/alloc-waiting.txt")))

The install job does *not* wait. It writes into #cmd("FTPD.LINKLIB") while FTPD
runs, so do not rely on the system to hold it back.

*Keep the procedure and the configuration member* of the system, and skip
@ug-install-proc and @ug-install-rakfsetup: the started task, the user and the
profile #cmd("FTPAUTH") are set up. The install job deletes
#cmd("FTPD.SAMPLIB") and receives the one of the new release, so copy a member of
your own out of it first. On TK5 do not replace
#cmd("SYS2.SYSINLIB(FTPDPRM0)") with the sample: it holds the settings of TK5,
such as #cmd("DEFVOLUME=TSO001").

*The UFS view needs a newer UFSD.* Both systems come with UFSD 1.5.2, and FTPD
1.4.0 needs UFSD 2.0.0. With UFSD 1.5.2 the UFS commands get
#cmd("550 UFS service not available"), and data sets and JES work
(@ug-install-ufsd).

*Lists get shorter.* From 1.4.0, #cmd("dir") and #cmd("nlist") show only the data
sets that the user may read (@ug-data-list-filter).

=== MVS/CE: An Upgrade <ug-install-shipped-ce>

#idx("upgrade", "MVS/CE")
+ Send the XMIT files (@ug-install-upload).
+ Take a copy of the libraries of FTPD and of the SMP data sets. SMP has no way
  back from an upgrade (@ug-install-upgrade).
+ Stop FTPD if it runs.
+ Skip the allocation job (@ug-install-alloc). The data sets exist.
+ Run the install job (@ug-install-job), with the #cmd("VOLUME") lines for
  #cmd("PUB000"). It ends with #cmd("COND CODE 0004"): the #cmd("APPLY") ends
  with RC 04 and #cmd("HMA2461 SYSMOD TFTP134 NOT FOUND ON SMPSCDS LIBRARY"),
  and every other step with RC 00.
+ Start FTPD with #cmd("S FTPD") and check that #cmd("FTPD000I") names the new
  release (@ug-install-start).
+ Try it, then run the accept job (@ug-install-accept). It ends with
  #cmd("COND CODE 0000").

=== TK5: A First Installation <ug-install-shipped-tk5>

#idx("installation", "TK5 Update 6")
SMP does not know the FTPD of TK5, so this is a first installation. The
allocation job refuses to run while #cmd("FTPD.LINKLIB") exists: its
#cmd("CHECK") step ends with RC 8 and nothing is allocated. Rename the library
out of the way first.

+ Send the XMIT files (@ug-install-upload).
+ Stop FTPD with #cmd("P FTPD").
+ Rename the load library that TK5 ships:

  #screen(```
  //FTPDREN  JOB (SYS),'FTPD RENAME',CLASS=A,MSGCLASS=H,MSGLEVEL=(1,1)
  //RENAME  EXEC PGM=IKJEFT01
  //SYSTSPRT DD  SYSOUT=*
  //SYSTSIN  DD  *
   RENAME 'FTPD.LINKLIB' 'FTPD.OLD.LINKLIB'
  /*
  //
  ```)

+ Run the allocation job with #cmd("TGTVOL=TK5RES,DLBVOL=TK5DLB")
  (@ug-install-alloc). It ends with CC 0000.
+ Run the install job (@ug-install-job) and leave the #cmd("VOLUME") lines alone.
  Every step ends with RC 00.
+ Start FTPD with #cmd("S FTPD") and check that #cmd("FTPD000I") names the new
  release (@ug-install-start). After the next IPL the standard start script of
  TK5 starts it from the same library.
+ Try it, then run the accept job (@ug-install-accept). It ends with
  #cmd("COND CODE 0000").
+ #cmd("FTPD.OLD.LINKLIB") still holds the module of 1.3.4. When you no longer
  want it, delete it under TSO:

  #screen(```
  DELETE 'FTPD.OLD.LINKLIB'
  ```)

Both ways were run on test containers of the two systems, as they come, with a
package of 1.4.0 built from the source before its release.

== Sending the Two XMIT Files <ug-install-upload>

#idx("upload")
Both XMIT files are EBCDIC NETDATA streams. Send them in binary: no
translation between ASCII and EBCDIC, no conversion of line ends. They go
into sequential data sets with #cmd("RECFM=FB"), #cmd("LRECL=80") and
#cmd("BLKSIZE=3120").

You choose the names of the data sets. The install job names them in its
own #cmd("RECEIVE") commands (@ug-install-job). This book uses
#cmd("IBMUSER.FTPD.LOAD.XMIT") and #cmd("IBMUSER.FTPD.SAMP.XMIT").

Some ways to send need a data set that already exists. Where this book says
_pre-allocate_, allocate both as #cmd("DSORG=PS"), #cmd("RECFM=FB"),
#cmd("LRECL=80") and #cmd("BLKSIZE=3120"), with a primary of about 50
tracks and a secondary of 20 (TSO or ISPF 3.2). Use one of these ways:

#deflist(width: 1.6in,
  [An FTPD that already runs, port 2121, no pre-allocation],
  [Log in, switch to binary and put each file. FTPD creates the data set. A
   #cmd("quote site") with #cmd("RECFM=FB LRECL=80 BLKSIZE=3120") is accepted,
   and you do not need it: a new sequential data set gets these attributes
   from the defaults of the server.],
  [mvsMF with zowe, pre-allocate],
  [#cmd("zowe zos-files upload file-to-data-set") with the option
   #cmd("--binary"), once for each file.],
  [Another FTP server, pre-allocate],
  [Switch to binary and put each file into the existing data set. The
   #cmd("SITE") keywords for data set attributes differ between the TCP/IP
   stacks of MVS 3.8j and are not the z/OS ones, so pre-allocating is the safe
   way.],
  [#cmd("IND$FILE") of a 3270 emulator, no pre-allocation],
  [Use the file transfer of the emulator in binary mode, with the attributes
   above. The syntax of the options depends on the emulator.],
)

An example with an FTPD that is already running:

#screen(```
ftp -P 2121 your-mvs-host
> binary
> put ftpd-1.4.0-load.xmit    'IBMUSER.FTPD.LOAD.XMIT'
> put ftpd-1.4.0-samplib.xmit 'IBMUSER.FTPD.SAMP.XMIT'
> quit
```)

If a file arrives in text mode, the start of FTPD from the freshly installed
library ends with an S106 abend (@ug-install-trouble).

== Allocating the Product Data Sets <ug-install-alloc>

#idx("alloc.jcl")
Submit #cmd("ftpd-1.4.0-alloc.jcl") after you have set the two volumes. The job
allocates every library on a volume you name, never on whatever #cmd("SYSDA")
picks:

#tab(caption: [The volume parameters of the allocation job])[
  #table(columns: (1in, 1fr, 1in),
    [Parameter], [Volume of], [Default],
    [#cmd("TGTVOL")], [The target library #cmd("FTPD.LINKLIB"), the one SMP
      installs into.], [#cmd("MVSRES")],
    [#cmd("DLBVOL")], [The distribution library #cmd("FTPD.AFTPDLOD"), the one
      the ACCEPT fills.], [#cmd("SMP000")],
  )
]

The defaults are the volumes of an MVS/CE system. On TK5 write
#cmd("TGTVOL=TK5RES,DLBVOL=TK5DLB"), either on the #cmd("PROC") statement or on
the statement #cmd("//ALLOC EXEC SMPALLOC,COND=(0,NE,CHECK)") at the end of the
job. Whatever your system uses, the volume must be online. If an
#cmd("IEAAPF00") entry for #cmd("FTPD.LINKLIB") exists, set #cmd("TGTVOL") to the
volume that it names (@ug-install-auth). The space on each DD statement is the
only other thing worth a change.

The job has two steps. #cmd("CHECK") looks in the catalog for the two libraries.
On a first run it prints #cmd("IDC3012I ENTRY ... NOT FOUND") for both, which is
the answer you want, and ends with RC 0. Then #cmd("ALLOC") creates
#cmd("FTPD.LINKLIB") and #cmd("FTPD.AFTPDLOD") and nothing else. The libraries
that the next step receives into are not allocated here, on purpose: TSO RECEIVE
creates its own target and refuses to merge into an existing data set. The
expected result is #cmd("COND CODE 0000").

*A second run does nothing.* If either library is already cataloged,
#cmd("CHECK") lists it and ends with RC 8, #cmd("ALLOC") is not run
(#cmd("IEF202I"), #cmd("IEF272I")) and the job ends with CC 0008. This was
measured on MVS/CE. Without the look, a second run would have ended with RC 0 and
left an uncataloged copy of the library on the other volume.

*A volume that is not mounted holds the job.* It does not fail it. This was
measured on TK5 with the default #cmd("MVSRES"), which TK5 does not have: the job
log shows #cmd("IEF244I ... UNABLE TO ALLOCATE") and the console
#cmd("IEF238D FTPDALC - REPLY DEVICE NAME OR 'CANCEL'"). Reply
#cmd("R nn,CANCEL") (the reply number is on the console line), and the job ends
in a JCL error. Correct the volume and submit the job again.

#note[Run this job once, for the first installation. An upgrade skips it when
the data sets are already there, as on MVS/CE 4.1.2. TK5 Update 6 runs it after
a rename (@ug-install-shipped-tk5). If you skip it where #cmd("FTPD.LINKLIB") does not exist, the
install job ends in a JCL error (@ug-install-ce-skip). The job has no DELETE step
on purpose. After the accept job, #cmd("FTPD.AFTPDLOD") holds the accepted copy
of the module that SMP keeps\; a re-run that scratched it would leave the SMP
inventory reporting an installation that is no longer on the system, and nothing
would say so. To start over, remove FTPD first, libraries included
(@ug-remove).]

== Stopping a Running FTPD <ug-install-stop>

When you upgrade, stop the running FTPD first. This is required. The
#cmd("APPLY") writes into #cmd("FTPD.LINKLIB"), and since 1.1.0 that is the
same data set every release uses, so it is the one that a running FTPD loads
from. Replacing it under a live started task risks a wild load.

#screen(```
P FTPD
```)

The install job does not wait for a running FTPD, so nothing holds you back if
you forget. The allocation job does wait, with
#cmd("IEF099I ... WAITING FOR DATA SETS"), when a running FTPD holds
#cmd("FTPD.LINKLIB").

*On a system that already runs an FTPD from another library, stop that one too.*
Otherwise the new one ends with

#screen(```
FTPD002E FTPD IS ALREADY ACTIVE ON PORT 2121, THIS INSTANCE ENDS
FTPD091E INITIALIZATION FAILED RC=8
```)

and starts only after #cmd("P FTPD"). This is the case on an MVS/CE whose started
task runs FTPD 1.2.0 from #cmd("MVSLOVER.FTPD.LOADLIB"). That FTPD is not an SMP
installation: run a first installation, allocation job included, and replace its
procedure and its configuration member (@ug-install-proc). The old library stays
where it is and is no longer used. For MVS/CE 4.1.2 and TK5 Update 6 see
@ug-install-shipped.

== Running the Install Job <ug-install-job>

#idx("inst.jcl")
Open #cmd("ftpd-1.4.0-inst.jcl") and replace the two placeholder data set
names with the names you sent in @ug-install-upload:

#screen(```
  RECEIVE INDSN('CHANGE.ME.FTPDLOAD') -      <- IBMUSER.FTPD.LOAD.XMIT
  RECEIVE INDSN('CHANGE.ME.SAMPLIB') -       <- IBMUSER.FTPD.SAMP.XMIT
```)

On most systems these are the only lines to change. On MVS/CE, name the volume.
TSO RECEIVE allocates #cmd("FTPD.FTPDLOAD") and #cmd("FTPD.SAMPLIB") itself and
lets the system pick the volume. Put the two data sets on the public pack
explicitly: in both #cmd("RECEIVE") commands of the job (the steps #cmd("RECV1")
and #cmd("RECV2")), take the comment marks off the #cmd("VOLUME") line and name
the volume, #cmd("PUB000") on a stock MVS/CE:

#screen(```
  RECEIVE INDSN('IBMUSER.FTPD.LOAD.XMIT') -
    VOLUME('PUB000') -
    DATASET('FTPD.FTPDLOAD')
  RECEIVE INDSN('IBMUSER.FTPD.SAMP.XMIT') -
    VOLUME('PUB000') -
    DATASET('FTPD.SAMPLIB')
```)

The header of the job says that steps 3 and 4 there (the names, and this volume)
are the only edits it needs. On TK5 leave the #cmd("VOLUME") lines alone. This was
measured on MVS/CE with this edit: #cmd("FTPD.FTPDLOAD") and #cmd("FTPD.SAMPLIB")
on #cmd("PUB000"), #cmd("FTPD.LINKLIB") on #cmd("MVSRES") and
#cmd("FTPD.AFTPDLOD") on #cmd("SMP000") (the defaults of the allocation job).
#cmd("FTPD.SAMPLIB") is the library that you keep, so check it with ISPF 3.4
after the job and read the volume from the listing. Without the
#cmd("VOLUME") lines the job was not run on MVS/CE with 1.4.0.

Submit the job. It has six steps and then ends. #cmd("DELOLD"), #cmd("RECV1")
and #cmd("RECV2") carry no condition. #cmd("RECV") runs only if #cmd("RECV2")
ended with RC 0, #cmd("APPLYCHK") only if #cmd("RECV2") and #cmd("RECV") did,
and #cmd("APPLY") only if #cmd("RECV2"), #cmd("RECV") and #cmd("APPLYCHK") did.
No step tests the return code of #cmd("RECV1"). The accept job is a job of its own. The SYSMOD is inline
in the job; there is no third file to send.

#tab(caption: [The steps of the install job])[
  #table(columns: (1.1in, 1fr),
    [Step], [What it does],
    [#cmd("DELOLD")], [Scratches the targets of the RECEIVE, so that the job
      can be run again.],
    [#cmd("RECV1")], [Receives the load XMIT into #cmd("FTPD.FTPDLOAD"), a
      staging library.],
    [#cmd("RECV2")], [Receives the samplib XMIT into #cmd("FTPD.SAMPLIB").],
    [#cmd("RECV")], [Receives the SYSMOD into the SMP inventory.],
    [#cmd("APPLYCHK")], [A dry run. The #cmd("APPLY") runs only if this one
      ends with RC 0.],
    [#cmd("APPLY")], [Copies the load module into #cmd("FTPD.LINKLIB").],
  )
]

At the end of the job, a comment says that the function is applied, not accepted,
and names #cmd("ftpd-1.4.0-accept.jcl") as the next job. Do not submit it yet.
Go on with @ug-install-proc to @ug-install-start, try the product, and then
submit it (@ug-install-accept).

=== What a Good Run Looks Like <ug-install-good>

On a new installation, every step ends with #cmd("COND CODE 0000"). The
screens below are the SMP output of a new installation. They were measured with
a package of 1.4.0 built from the source before its release, installed the way
this chapter describes (the allocation job, then the install job), on MVS/CE. All
six steps of the install job ended with #cmd("COND CODE 0000"), there and on
TK5. The #cmd("RECV") step receives the SYSMOD:

#screen(raw(read("../ex/ug-install/receive.txt")))

In the output of the #cmd("APPLY") step, #cmd("HMA2380") appears once for the
module and the step ends with return code 0:

#screen(raw(read("../ex/ug-install/apply-new.txt")))

The step then prints more reports; the screen shows the first lines. The status
#cmd("DELETED") for the previous releases also appears on a new installation,
because the SYSMOD names them in its #cmd("DELETE") operand. #cmd("HMA2380") is
the message that separates a real installation from one that copied nothing. If
it is not in the job log, nothing was installed, whatever the condition codes
say.

*On an upgrade the #cmd("APPLY") ends with #cmd("COND CODE 0004") instead, and
that is correct.* The message #cmd("HMA2461") says that the deleted level has
no backup entry to keep. It never will, because it was deleted rather than
superseded:

#screen(raw(read("../ex/ug-install/apply-upgrade.txt")))

The screen is the upgrade from 1.3.4 to 1.4.0, measured on an MVS/CE test
container over the accepted 1.3.4 that it ships. The install job ended with the
return codes #cmd("DELOLD") 0, #cmd("RECV1") 0, #cmd("RECV2") 0, #cmd("RECV") 0,
#cmd("APPLYCHK") 0 and #cmd("APPLY") 4. The line #cmd("HMA2240") is the old
module being deleted before the new one is copied. It names #cmd("LINKLIB") and
#cmd("HMA2380") names #cmd("FTPLINK"), two DD names for the same library
(@ug-install-ftplink). #cmd("HMA2270") is the line that says the #cmd("APPLY")
worked\; the return code is not. On an upgrade from 1.3.0 to 1.4.0, on TK5, the
#cmd("APPLY") also ended with #cmd("COND CODE 0004"), and #cmd("HMA2461") named
#cmd("TFTP130").

The accept job expects the 0004: its #cmd("GUARD") step looks for #cmd("TFTP140")
in the target zone and not at the return code of the install job, so the accept
job runs through after CC 0004 (it was run that way). A new installation has
nothing to delete and ends with 00 (measured on TK5 and on MVS/CE). On an
upgrade, a #cmd("RESTORE") does not take the new level back
(@ug-install-upgrade).

SMP copies the module and does not link it again, so the link attributes
(among them AC(1)) are exactly those of the build.

#note[*Development builds.* A build made from #cmd("main") is not a release.
It may print a development name in the banner, such as #cmd("1.4.0-DEV"), or the
number of a release. The commit hash in #cmd("FTPD000I") tells the builds apart
(@ug-remove-dev).]

=== List the Members <ug-install-verify>

#idx("verification")
The return codes show that the job ran. They do not show that the work
happened. #cmd("HMA2380") is the message that separates a real installation
from one that copied nothing: if it is not in the job log, nothing was
installed, whatever the condition codes say. SMP also names a library by its
ddname, and a ddname says nothing about the data set behind it. SMP keys the
ownership of an element on #cmd("MOD(name)"), and a SYSMOD that does not own an
element skips it: the element summary then prints

#screen(```
TYPE   NAME      STATUS
MOD    FTPD      NOT SEL
```)

Nothing is copied, and every other line still says success. An installation like
that ends with RC 00 in every step and an empty library. The line for the target
library is in the #cmd("APPLY") step of #cmd("FTPDINS"). It says
#cmd("LIBRARY=FTPLINK") (@ug-install-ftplink). The one
for #cmd("LIBRARY=AFTPDLOD") is in the #cmd("ACCEPT") step of #cmd("FTPDACC").
(This case was run with this package on a system with 1.2.0
(@ug-install-upgrade).) The words #cmd("NOT SEL") alone do not mean it: on a good
upgrade the report has them too, in a second line under #cmd("MOD FTPD APPLIED"),
for the release that was deleted. It is a failure when the line that starts with
#cmd("MOD    FTPD") says #cmd("NOT SEL"). So list the members, and take
that as the result. ISPF 3.4 does it, or submit this job:

#screen(```
//FTPDLIST JOB (SYS),'FTPD MEMBERS',
//             CLASS=A,MSGCLASS=H,MSGLEVEL=(1,1)
//MEMBERS EXEC PGM=IKJEFT01
//SYSTSPRT DD  SYSOUT=*
//SYSTSIN  DD  *
 LISTDS 'FTPD.LINKLIB' MEMBERS
 LISTDS 'FTPD.AFTPDLOD' MEMBERS
 LISTDS 'FTPD.SAMPLIB' MEMBERS
/*
//
```)

The job lists the directories. The screen shows the first two, after the install
job of a first installation on TK5:

#screen(raw(read("../ex/ug-install/members.txt")))

The member #cmd("FTPD") must be in #cmd("FTPD.LINKLIB"), and
#cmd("FTPD.SAMPLIB") must list #cmd("FTPD") and #cmd("FTPDPRM0"). The volumes
depend on your system. #cmd("FTPD.AFTPDLOD") is empty until the accept job has
run, and holds the member #cmd("FTPD") after it (@ug-install-accept).

If the list is empty although the job said success, the #cmd("APPLY") did not
print #cmd("HMA2380"). Another SYSMOD owns the module name in the SMP
inventory. FTPD 1.4.0 deletes #cmd("TFTP134"), #cmd("TFTP133"),
#cmd("TFTP132"), #cmd("TFTP131") and #cmd("TFTP130"), so the owner goes away
with the installation only if you come from a release 1.3.x. The usual cause
is an older release that was not installed first (@ug-install-upgrade). The
command #cmd("LIST CDS MOD(FTPD) .") names the owner.

=== When the Allocation Job Was Skipped <ug-install-ce-skip>

#idx("allocation job", "skipped")
On a system with no data set #cmd("FTPD.*"), a first installation needs the
allocation job. If you skip the allocation job (@ug-install-alloc), the job gets as far as
#cmd("APPLYCHK") and then ends in a JCL error, because
#cmd("FTPD.LINKLIB") is not there. By then the step #cmd("RECV") has run, so
the SYSMOD is in the SMP inventory:

#screen(raw(read("../ex/ug-install/ce-jclerr.txt")))

Run the allocation job and submit the install job again. This time #cmd("RECV")
ends with #cmd("COND CODE 0008"), because the SYSMOD is already received.
#cmd("APPLYCHK") and #cmd("APPLY") are not run, and *nothing is installed*. There
is no #cmd("ACCEPT") or #cmd("CLEANUP") in this job:

#screen(raw(read("../ex/ug-install/ce-rerun.txt")))

Take the received SYSMOD out first: #cmd("REJECT S(TFTP140)") (RC 0,
#cmd("HMA2270")). Then submit the install job again. It ends with CC 0000. This
was measured on MVS/CE with a package of 1.4.0 built from the source before its
release, the first
run ending in the JCL error at #cmd("APPLYCHK") that the screen above shows. If
you run the allocation job first, none of this happens.

The same #cmd("HMA3862") ends a second run of the install job when
#cmd("TFTP140") is already applied: CC 0008, nothing changed. The way out there is
a #cmd("RESTORE") (first installation only, @ug-install-upgrade) or the removal
chapter (@ug-remove).

== Procedures and Configuration <ug-install-proc>

#idx("procedure")
#idx("PARMLIB")
SMP does not touch your procedure library or your PARMLIB. The product owns
the patterns, and your system owns the copies. If SMP owned the running
procedure, every change you made to it would be replaced by the next update.
So this step is yours, and it is the one place where you must read what you
copy.

Copy these members from #cmd("FTPD.SAMPLIB"):

#tab(caption: [The members of the sample library])[
  #table(columns: (1.2in, 1.9in, 1fr),
    [Member], [Copy it to], [Change],
    [#cmd("FTPD")], [a procedure library in the started-task concatenation,
      usually #cmd("SYS2.PROCLIB")],
      [Usually nothing: #cmd("STEPLIB") names #cmd("FTPD.LINKLIB").],
    [#cmd("FTPDPRM0")], [a PARMLIB], [Yes, see below.],
  )
]

Look at the master JCL of your system if you are not sure which libraries the
started tasks search.

MVS/CE 4.1.2 and TK5 Update 6 ship the procedure and the configuration member:
keep them and skip this section (@ug-install-shipped). Where
#cmd("SYS2.PROCLIB(FTPD)") still has a #cmd("STEPLIB") of
#cmd("MVSLOVER.FTPD.LOADLIB") (@ug-install-stop), replace it with the member from
#cmd("FTPD.SAMPLIB"). Otherwise the started task keeps running the old module.

=== Which PARMLIB <ug-install-parmlib>

The procedure #cmd("FTPD") has two symbolic parameters. #cmd("D") names the
PARMLIB and defaults to #cmd("SYS2.PARMLIB"). #cmd("M") names the member and
defaults to #cmd("FTPDPRM0"). A second configuration can live next to the
first as another member, chosen with #cmd("M=").

On TK5 the data set #cmd("SYS2.PARMLIB") does not exist, and the
#cmd("SYS1.PARMLIB") of TK5 has no room for another member. A plain copy of
#cmd("FTPDPRM0") into it ends with the abend SD37, the out-of-space abend of
the system:

#screen(raw(read("../ex/ug-install/parmlib-d37.txt")))

There are two ways out. Use one of them.

*Compress #cmd("SYS1.PARMLIB"), then copy.* The compress gives back the space
that replaced members left behind. It needs the data set exclusively
(#cmd("DISP=OLD")), so nobody may be using it at the time:

#screen(raw(read("../ex/ug-install/parmlib-compress.txt")))

The job ends with #cmd("COND CODE 0000") and prints #cmd("IEB161I COMPRESS TO BE DONE USING INDD NAMED PARMLIB"). Then run the copy of #cmd("FTPDPRM0") again,
from #cmd("FTPD.SAMPLIB(FTPDPRM0)") to #cmd("SYS1.PARMLIB(FTPDPRM0)"). On a TK5
that had ended with #cmd("D37-04"), it then ended with 0000. Either change the
#cmd("D=") in your copy of the procedure to #cmd("SYS1.PARMLIB") or override it
when you start:

#screen(```
/S FTPD,D='SYS1.PARMLIB'
```)

*Use a PARMLIB of your own and leave #cmd("SYS1.PARMLIB") alone.* Allocate a
partitioned data set, copy the member into it with #cmd("IEBGENER"), and name
the data set with #cmd("D="). Use your own high-level qualifier instead of
#cmd("HERC01"):

#screen(raw(read("../ex/ug-install/parmlib-private.txt")))

#screen(```
/S FTPD,D='HERC01.PARMLIB'
```)

Put the same #cmd("D=") into your copy of the procedure if the plain
#cmd("/S FTPD") should find it. An #cmd("IEBCOPY") from #cmd("SYS1.PARMLIB") into
a library with a larger block size failed on the test system (#cmd("IEB139I"),
#cmd("IEB100I"), return code 8), which is why the job copies with
#cmd("IEBGENER").

On MVS/CE the default is right, because #cmd("SYS2.PARMLIB") exists there.
The procedure that TK5 Update 6 ships has #cmd("D='SYS2.SYSINLIB'").

=== The Procedure and JES <ug-install-jes>

The JES view (@ug-jes) reads the JES2 checkpoint and the spool. FTPD
finds both itself: the checkpoint through the catalog (or, if it is not
cataloged, by looking at the online volumes), and the spool from the volume
that the checkpoint names. The procedure therefore has no #cmd("HASPCKPT") and
#cmd("HASPACE1") DD statements, and for a standard JES2 nothing has to be
changed. Names come from #cmd("DSNPRFX") of JES2, which is #cmd("SYS1") unless
your site changed it. Add the DD statements only when your JES2 uses another
prefix, or when the checkpoint is neither cataloged nor on an online volume:

#screen(```
//HASPCKPT DD  DISP=SHR,DSN=SYS1.HASPCKPT,UNIT=unit,VOL=SER=volser
//HASPACE1 DD  DISP=SHR,DSN=SYS1.HASPACE,UNIT=unit,VOL=SER=volser
```)

Each DD overrides the search for its own data set, so you add only the one that
needs it. Use the unit and the volume of your system, with the data set name as
JES2 names it. Procedures of earlier releases carry both with the values of the
development system (#cmd("UNIT=3350"), #cmd("VOL=SER=MVS000") and
#cmd("SPOOL1")). On any other system, delete them or correct them: a DD with a
wrong data set name or volume makes the JES commands fail with #cmd("451"),
while a DD that only leaves out #cmd("UNIT") and #cmd("VOL") works when the data
set is cataloged.

=== Edit FTPDPRM0 <ug-install-prm>

The member that comes with FTPD is a working default, and four settings are
worth a look before the first start:

- #cmd("SRVPORT") is 2121, not 21, so nothing else on the system has to move
  out of the way.
- #cmd("PASVPORTS") must be a range that your firewall or NAT lets through, or
  a passive transfer stalls after the reply 227.
- #cmd("PASVADR") is #cmd("ANY"), which is right when the client reaches the
  host directly. Behind NAT, port forwarding or a container network, set it to
  the address that the client can reach, written as an IPv4 address, not as a
  name, and forward the whole #cmd("PASVPORTS") range to the host. Left at
  #cmd("ANY"), FTPD gives the client a private address, and some clients wait
  30 seconds for it before every transfer (@ug-install-trouble).
- #cmd("DEFPRIMARY"), #cmd("DEFSECONDARY") and #cmd("DEFSPACETYPE") decide how
  much space a data set gets when a client creates one. The shipped
  #cmd("TRACK 10,5") caps an upload at 85 tracks, roughly 4 MB at FB/80/3120,
  and a larger upload ends in an x37 abend (@ug-data-space). On a system that
  receives large files use #cmd("DEFSPACETYPE=CYLINDER"),
  #cmd("DEFPRIMARY=10") and #cmd("DEFSECONDARY=10").

Every parameter is described in @ug-ops-config and in full in the _FTPD
Reference_. A #cmd("\#") in the first non-blank column makes a line a comment;
a #cmd("\#") anywhere else is data.

== Setting Up RAKF <ug-install-rakfsetup>

#idx("RAKF")
MVS/CE 4.1.2 and TK5 Update 6 come with this set up (@ug-install-shipped).
Elsewhere, without it, FTPD starts and refuses every login. @ug-security
explains the two pieces; the short version for the installation:

+ Give the started task #cmd("FTPD") a low-privilege identity in RAKF. FTPD does
  not log on to one itself: it keeps the identity that RAKF assigned when the
  task was created. On a RAKF that assigns an identity by the name of the
  started task, map the name #cmd("FTPD") to a user ID with Operations
  authority N. On any other RAKF the task runs as #cmd("STC") in the group
  #cmd("STCGROUP"), which has Operations authority. #cmd("FTPD004I") at the
  start names the identity that you got (@ug-security-stc).

  RAKF 2.0.0 assigns by that name. The mapping is a user ID #cmd("FTPD") in
  #cmd("SYS1.SECURE.CNTL(USERS)"), and that user must be allowed READ on the
  profile #cmd("SVC244") in the class #cmd("FACILITY"). FTPD asks for its
  authority with SVC 244 under the identity of the started task
  (@ug-install-auth). If the user is not allowed, FTPD starts and reports
  #cmd("FTPD003W APF SETUP FAILED"). In the table of profiles that comes with
  RAKF 2.0.0 the groups #cmd("ADMIN"), #cmd("STARTED") and #cmd("STCGROUP")
  are allowed, and the seed files of RAKF put the user #cmd("FTPD") into
  #cmd("STARTED"), a group that has nothing else. Do not use #cmd("STCGROUP"):
  in the same table it has ALTER on all data sets and volumes, which is the
  broad authority that the note below rules out. A group of your own needs its
  own permission for #cmd("SVC244"): #cmd("PERMIT SVC244 CLASS(FACILITY) ID(group) ACCESS(READ)").
  Create the user with #cmd("ADDUSER FTPD PASSWORD(pw) DFLTGRP(STARTED)") and
  without #cmd("OPERATIONS"), reload with #cmd("S RAKFUSER"), and show it with
  #cmd("LISTUSER FTPD"). #cmd("LISTUSER") needs APF authorization: where it is
  not in the table of authorized TSO commands it ends with the abend S047 (see
  the documentation of RAKF). Your table of profiles is the one that counts.
  Maintain users with the RAKF commands (#cmd("ADDUSER"), #cmd("ALTUSER"),
  #cmd("CONNECT"), #cmd("DELUSER")), not by editing #cmd("USERS").

  #note[*RAKF 2.0.0: SPECIAL.* #cmd("ADDUSER"), #cmd("PERMIT") and the other
  RAKF commands run only for a user with the SPECIAL authority. It is the
  flag #cmd("Y") in column 30 of the lines of that user in
  #cmd("SYS1.SECURE.CNTL(USERS)"), and a blank column means no. A table of
  users that you keep from an earlier RAKF has nothing in column 30. Put the
  #cmd("Y") on every line of your administrator, then reload with
  #cmd("S RAKF") and look for #cmd("RAKFUIDS4  USER TABLE UPDATED") before the
  next IPL. The commands cannot set it for you, because they need it.
  The administrator must also be connected to the group #cmd("RAKFADM").]

  #idx("SVC244")#idx("RDELETE")#idx("user ID", "permission in a profile")#idx("TK5", "permission for FTPD")
  *A line for the user ID comes before the groups.* On RAKF 2.0.0, 2.1.0 and
  2.1.1 a line for the user ID in a profile takes precedence over the lines for
  the groups of the user. When there is one, the group lines do not count,
  whether it gives enough access or not. TK5 Update 6 ships such a line for
  #cmd("FTPD"), the third line of its profile #cmd("SVC244"):

  #screen(raw(read("../ex/ug-install/svc244-tk5.txt"), block: true))

  There #cmd("FTPD") keeps SVC 244 also in a group that has no line in the
  profile, for example #cmd("USER"). MVS/CE 4.1.2 does not ship the line. As
  TK5 comes, the user #cmd("FTPD") is in #cmd("STARTED"), which is allowed too,
  so the line makes a difference only after you move the user.

  To let the groups decide, delete the line with the TSO command
  #cmd("RDELETE"), which you run like the RAKF commands of the next step. Then
  reload the profiles with #cmd("S RAKFPROF"). The command and its answer on
  TK5 Update 6:

  #screen(raw(read("../ex/ug-install/rdelete-svc244.txt"), block: true))

  #note[*Always give #cmd("ID(FTPD)").* It limits the command to that one line.
  Without #cmd("ID"), #cmd("RDELETE") deletes every line of the profile, the
  universal line and those of all groups included.]

  Then every group that the user is connected to counts, not only the default
  group. #cmd("CONNECT") adds a group and keeps the others, and
  #cmd("LISTUSER FTPD") shows them all after a reload. Unless the library of
  FTPD is APF authorized, one of these groups must have READ.
+ Define the profile #cmd("FTPAUTH") in the class #cmd("FACILITY"). It
  controls who may use FTP at all (@ug-security-ftpauth). Use the RAKF
  commands #cmd("RDEFINE") and #cmd("PERMIT") in a TSO session or a TSO batch
  job of the administrator (SPECIAL authority and group #cmd("RAKFADM"), see the
  note above), each
  command starting in column 1:

  #note[*Do not edit #cmd("PROFILES") by hand; RAKF's maintainer recommends
  the commands.* They keep the file sorted, refuse a group line that has no
  universal line, and do not write a profile twice. A hand-edited file that
  is wrong aborts the reload (#cmd("U0300"), #cmd("U0400"), #cmd("U0500")) and,
  on RAKF 2.0.0, keeps JES2 from starting at the next IPL.]

  You need not look first whether the profile is there. MVS/CE ships it with
  the universal entry #cmd("NONE") and the group #cmd("ADMIN") at
  #cmd("READ"). On such a system #cmd("RDEFINE") answers that the profile is
  already defined and changes nothing, and #cmd("PERMIT") adds the line for
  your group (#cmd("USER") for every ordinary user, or your own group):

  #screen(raw(read("../ex/ug-install/ftpauth-commands.txt"), block: true))

+ Reload the tables. #cmd("S RAKFPROF") reloads the profiles and
  #cmd("S RAKF") reloads the users and the profiles. After the reload the
  console shows #cmd("RAKFPROF7  RAKF PROFILES UPDATED").

The profile now has these lines in #cmd("SYS1.SECURE.CNTL(PROFILES)"). They
are what the commands wrote, shown so that you can check the result. The lines
are column-positioned: the class in columns 1 to 8, the resource from column 9,
the group or user ID in columns 53 to 60 and the permission from column 61.

#screen(```
FACILITYFTPAUTH                                             NONE
FACILITYFTPAUTH                                     ADMIN   READ
FACILITYFTPAUTH                                     USER    READ
```)

`docs/FTPD_RAKF_SETUP.md` in the FTPD (ftpd) repository keeps the layout of
the file as a reference for reading and repairing it. A
second universal line for #cmd("FTPAUTH") is what a hand-edited file gets
wrong: the reload ends with #cmd("RAKFPROF3 I/P RECORDS OUT OF ORDER") and the
abend U0300.

FTPD asks RAKF for READ on #cmd("FTPAUTH"). If no profile covers it, RAKF
answers "not protected" (return code 4), and FTPD lets every authenticated user
in.

#note[*The identity of the started task has to stay least-privilege.* Give it
no broad #cmd("ID(FTPD) ACCESS(ALTER)") profiles for data sets. The access of
a user is checked against the identity of that user. While no such operation
is running, the address space rests on the identity of the started task, and
what is done then is checked against it. With a low identity such a check fails
closed; with a broad one it would be fail-open (@ug-security-stc).]

*Upgrading from 1.2.0 or earlier.* Those releases logged on as #cmd("FTPD") in
the group #cmd("USER") at the start, whatever RAKF assigned. FTPD 1.3.3 and
later do not. On a system whose RAKF has no mapping by the name of the started task,
such as TK5 before Update 6, the task now runs as #cmd("STC") in
#cmd("STCGROUP") again, with Operations authority. The line for #cmd("FTPD")
in the table of users is no longer used. On RAKF 2.0.0 the line is the
mapping again, and its group is the group of the started task. The group
#cmd("USER") of the FTPD 1.2.0 guide is not one that the profile
#cmd("SVC244") allows in the table that comes with RAKF 2.0.0. FTPD 1.2.0
asks for SVC 244 before it logs on as #cmd("FTPD") in #cmd("USER"), so the
identity of that line is what RAKF checks there too. A permission for the user
ID #cmd("FTPD") comes before its groups (@ug-install-rakfsetup).

== Starting FTPD and Checking the Start <ug-install-start>

#idx("start")
Start FTPD from the console:

#screen(```
/S FTPD                      default member (FTPDPRM0)
/S FTPD,M=FTPDPRM1           another member
/S FTPD,D='MY.PARMLIB'       another PARMLIB
```)

A healthy start ends with #cmd("FTPD001I ... READY"). The example is a start of
FTPD 1.4.0:

#screen(```
FTPD000I FTPD 1.4.0 (D32B20F) STARTING
FTPD005I LIBC370 2.30.5 (4D858448)
FTPD008I AUTHORIZED BY SVC (MODULE KEY 8)
FTPD004I STC RUNS AS user/group
RAKF0004 INVALID ATTEMPT TO ACCESS SYSTEM:  USER:?FTPDPRB~
FTPD054I LISTENING ON ANY PORT 2121
FTPD001I FTPD 1.4.0 READY
```)

These lines were measured with a package of 1.4.0 built from the source before
its release, on MVS/CE and on TK5, with FTPD started from the library of the
install job, before the accept job. There the #cmd("FTPD004I") line read
#cmd("FTPD/STARTED"), and the #cmd("RAKF0004") line carried one more character
behind the name, as explained below. The version and the hash in the first line,
and the LIBC/370 level and hash in the second, are those of the module you
installed\; the released package prints the hash of the released source. The
identity in the fourth line is the one that RAKF gave your started task. The
test system started by the SVC route, so #cmd("FTPD008I") says
#cmd("SVC (MODULE KEY 8)")\; on a system with the load library in the APF list
it says #cmd("LIBRARY (MODULE KEY 0)") (@ug-install-auth). If your parameter
file still has settings that no longer have an effect, the start also prints
#cmd("FTPD062W") before the line #cmd("FTPD054I").

*The #cmd("RAKF0004") line is expected.* It comes from RAKF and not from FTPD:
FTPD logs in a user ID that cannot be valid, to see that RAKF refuses it, and
RAKF reports the refusal. One such line per start is part of a healthy start
(@ug-ops-check). The user ID is #cmd("?FTPDPRB"). RAKF may print one more
character behind it (#cmd("?FTPDPRB~") above), so a rule that looks for the line
has to match the prefix. If you see two lines #cmd("FTPD004E") in this place instead,
the check has failed, and nobody can log in until the security tables are
corrected and FTPD is started again (@ug-security-check).

Two lines identify the build. #cmd("FTPD000I") gives the version and the commit
that the module was built from. #cmd("FTPD005I") gives the version of LIBC/370
(libc370) that it was linked with. Quote both in a bug report. #cmd("FTPD008I")
says which of the two authorization routes the start took (@ug-install-auth),
and #cmd("FTPD004I") names the identity of the started task
(@ug-install-rakfsetup). A build made from a modified working tree marks its
hash with #cmd("-DIRTY") and adds #cmd("FTPD006W")\; a released build never
does. The complete order of the messages of a start is in @ug-ops-msgs.

Then log in from a client with #cmd("ftp -P 2121 your-mvs-host")
(@ug-first-login). One look at #cmd("/F FTPD,CONFIG") after the first start is
worth it: it prints what FTPD parsed, not what the member says, so a typo that
fell back to a default shows there and nowhere else (@ug-ops-con).

== Accepting the Installation <ug-install-accept>

#idx("accept job")
#idx("accept.jcl")
Submit #cmd("ftpd-1.4.0-accept.jcl") (job #cmd("FTPDACC")) when you have tried the
product and want to keep this level. Nothing in it needs editing. It has four
steps and ends with CC 0000 when the function is applied:

#tab(caption: [The steps of the accept job])[
  #table(columns: (1.1in, 1fr),
    [Step], [What it does],
    [#cmd("GUARD")], [#cmd("LIST CDS SYSMOD(TFTP140)"): is the function applied?
      RC 0 if it is, RC 4 if it is not.],
    [#cmd("NOTAPPL")], [Runs only when #cmd("GUARD") did not end with RC 0, and
      ends the job with RC 8.],
    [#cmd("ACCEPT")], [#cmd("ACCEPT S(TFTP140)"): copies the module into
      #cmd("FTPD.AFTPDLOD"), the base that the #cmd("RESTORE") of a later PTF
      returns to.],
    [#cmd("CLEANUP")], [Scratches the staging library #cmd("FTPD.FTPDLOAD"),
      which is spent now.],
  )
]

*This is the point without a way back.* Once #cmd("TFTP140") is accepted, SMP
refuses #cmd("RESTORE") and #cmd("REJECT") for it (@ug-remove-why). Until then, a
first installation can still be taken out again with a #cmd("RESTORE")\; an
upgrade cannot (@ug-install-upgrade).

#cmd("ACCEPT") runs only when #cmd("GUARD") ended with RC 00, and
#cmd("CLEANUP") scratches #cmd("FTPD.FTPDLOAD") only when #cmd("GUARD") and
#cmd("ACCEPT") both ended with RC 00. The gate is the entry of #cmd("TFTP140") in
the target zone, not the return code of the install job: after an upgrade the
install job ends with CC 0004, and the accept job still runs through. The header
of the accept job says to submit it after an install job whose APPLY CHECK and
APPLY ended with RC 0, or with RC 4 for #cmd("HMA2461") (a predecessor in delete)
or #cmd("HMA4441") alone, and not after RC 8 or 12. The #cmd("ACCEPT") step prints
#cmd("HMA2380 COPY SUCCESSFUL ... LIBRARY=AFTPDLOD") for #cmd("FTPD"). These are
the messages to look for after a first installation:

#screen(raw(read("../ex/ug-install/accept-new.txt")))

and the cleanup step prints #cmd("IDC0550I ENTRY (A) FTPD.FTPDLOAD DELETED").
After an upgrade the #cmd("ACCEPT") also prints #cmd("HMA2240"): the module of
1.3.4 that the new one replaces is deleted from #cmd("FTPD.AFTPDLOD"):

#screen(raw(read("../ex/ug-install/accept-upgrade.txt")))

Both screens were measured with a package of 1.4.0 built from the source before
its release. Then check three
things: the member #cmd("FTPD") is in #cmd("FTPD.AFTPDLOD"), #cmd("FTPD.FTPDLOAD")
is gone, and

#screen(```
//LIST    EXEC SMPAPP
//SMPCNTL  DD  *
 LIST CDS  SYSMOD(TFTP140) .
 LIST ACDS SYSMOD(TFTP140) .
/*
```)

shows #cmd("TFTP140") as #cmd("REC APP ACC") in both zones. Verify by listing
the members of #cmd("FTPD.LINKLIB") and #cmd("FTPD.AFTPDLOD"), never by the
condition codes (@ug-install-verify).

*Submitting the accept job a second time* ends the job with #cmd("JCL ERROR"):
#cmd("IEF212I ... FTPDLOAD - DATA SET NOT FOUND"), because the first run scratched
the staging library. #cmd("GUARD") ends with RC 00 and no step after it runs, so
the second run changes nothing.

*Submitting it when #cmd("TFTP140") is not applied* (the install job never ran,
or the function was taken out again by a #cmd("RESTORE") or by the removal job)
ends #cmd("GUARD") with RC 04, because the entry is not in the target zone.
#cmd("NOTAPPL") then ends with RC 08, and #cmd("ACCEPT") and #cmd("CLEANUP") do
not run. The job ends with CC 0008, and nothing is accepted or scratched. This was
measured after a removal.

*The accept job may run while FTPD is up.* This was measured on MVS/CE: FTPD 1.4.0
was started from the applied-only #cmd("FTPD.LINKLIB"), the accept job ran through
(CC 0000), and #cmd("F FTPD,STATS") afterwards answered
#cmd("FTPD010I STATUS: ACTIVE"). The accept job does not write
#cmd("FTPD.LINKLIB").

If the #cmd("ACCEPT") fails, #cmd("CLEANUP") does not run and nothing is
scratched: fix the cause and submit the job again (that case was not run). If you
decide not to accept, because you took the function out with a #cmd("RESTORE") or
because you keep it applied, scratch the staging library yourself:

#screen(```
//SCRATCH EXEC PGM=IDCAMS
//SYSPRINT DD  SYSOUT=*
//SYSIN    DD  *
  DELETE FTPD.FTPDLOAD NONVSAM SCRATCH PURGE
/*
```)

The install job needs no such scratch before a second run: its #cmd("DELOLD")
step deletes #cmd("FTPD.FTPDLOAD") and #cmd("FTPD.SAMPLIB") itself.

*Not measured:* the accept job after an #cmd("APPLY") that printed
#cmd("NOT SEL")\; a system where #cmd("PURGE=NO") is set in the PTS options\; an
upgrade from 1.3.1, 1.3.2 or 1.3.3 straight to 1.4.0 (run were 1.3.4 to 1.4.0
and 1.3.0 to 1.4.0)\; and the accept job on a system where #cmd("TFTP140") is
received but not applied.

== Upgrading from an Earlier Release <ug-install-upgrade>

#idx("upgrade")
FTPD 1.4.0 deletes #cmd("TFTP134"), #cmd("TFTP133"), #cmd("TFTP132"),
#cmd("TFTP131") and #cmd("TFTP130"), so a system on any release 1.3.x upgrades
in one step. The UFS view of FTPD 1.4.0 needs UFSD 2.0.0 or later
(@ug-install-ufsd).

#idx("upgrade", "copy before")
*Take a copy before you upgrade.* SMP refuses to #cmd("RESTORE") an upgrade,
also before the accept job has run. Before you submit the install job, take a
copy of the libraries of FTPD and of the SMP data sets, together. The header of
the install job asks for this.

Ask SMP first which FMID owns the module. Run this under the SMP procedure:

#screen(```
//LIST    EXEC SMPAPP
//SMPCNTL  DD  *
 LIST CDS  MOD(FTPD) .
 LIST ACDS MOD(FTPD) .
/*
```)

#tab(caption: [What the owner of MOD(FTPD) tells you])[
  #table(columns: (1in, 1fr),
    [Owner], [What to do],
    [#cmd("TFTP134"), #cmd("TFTP133"), #cmd("TFTP132"), #cmd("TFTP131") or #cmd("TFTP130")], [An
      upgrade from a release 1.3.x. Stop FTPD, skip the allocation job (the data
      sets exist), run the install job, start FTPD, try the product, then run the
      accept job. The data sets, the procedure, the APF entry and the member of
      the configuration stay. On MVS/CE 4.1.2, which ships #cmd("TFTP134"), see
      @ug-install-shipped-ce.],
    [#cmd("TFTP120")], [1.2.0. Upgrade to 1.3.0 first, with the 1.3.0 package
      from the releases page, then come back here. *Do not run the install job
      of 1.4.0 before that* (see the note below).],
    [#cmd("TFTP110")], [1.1.0. Upgrade to 1.2.0 first, then to 1.3.0, each with
      its package from the releases page, then come back here.],
    [#cmd("TFTP100")], [1.0.x. Upgrade to 1.1.0 first (@ug-install-from10),
      then to 1.2.0 and 1.3.0, then come back here.],
    [#cmd("TFTP140")], [1.4.0 itself. If you did not install the release 1.4.0
      on this system, it is a development build of #cmd("main"): *remove it
      first*, then install (@ug-remove-dev).],
    [none], [FTPD is not installed through SMP on this system. This chapter is
      a new installation, allocation job included. On TK5 Update 6, which ships
      #cmd("FTPD.LINKLIB") without an SMP entry, see
      @ug-install-shipped-tk5.],
  )
]

#idx("NOT SEL")
#note[*The install job of 1.4.0 on 1.2.0 installs nothing and blocks the way
through 1.3.0.* FTPD 1.4.0 does not delete #cmd("TFTP120"). Every step of the job
ends with RC 0, but the #cmd("APPLY") prints no #cmd("HMA2380") and lists the
module as #cmd("NOT SEL"). SMP still records #cmd("TFTP130") to #cmd("TFTP134")
as deleted. The job of 1.3.0 then cannot be applied: its #cmd("APPLYCHK") ends
with RC 12 and #cmd("HMA3792 ** SYSMOD TFTP130 SELECTED FOR APPLY IS DELETED"),
and its #cmd("ACCEPT") step runs all the same and puts the module of 1.3.0 into
#cmd("FTPD.AFTPDLOD")\; the job ends with CC 0012. The way out is to remove FTPD
(@ug-remove) and to install 1.4.0 as a new installation. This was run on TK5 with
1.2.0 from its published package.]

#cmd("TFTP130") to #cmd("TFTP134") stay in the SMP zones after the install as
entries that only say #cmd("DELBY = TFTP140") or #cmd("DELBY = TFTP134"), also
the ones your system never had. That is how SMP records a deleted id. They are
not an install, and nothing needs to be done about them.

For an upgrade from a release 1.3.x there are five steps:

+ Stop FTPD (@ug-install-stop).
+ Skip the allocation job, if #cmd("FTPD.LINKLIB") and #cmd("FTPD.AFTPDLOD")
  exist, which they do after an SMP install of 1.3.x. The job allocates them
  new: its #cmd("CHECK") step looks in the catalog first and ends with RC 8 on an
  existing library, so nothing is allocated twice (@ug-install-alloc).
  #cmd("LISTCAT LEVEL(FTPD)") or ISPF 3.4 on #cmd("FTPD.*") tells which case you
  are in.
+ Run the install job (@ug-install-job). It ends with #cmd("COND CODE 0004"):
  the #cmd("APPLY") ends with #cmd("COND CODE 0004") on
  #cmd("HMA2461 SYSMOD TFTP13x NOT FOUND ON SMPSCDS LIBRARY"), where
  #cmd("TFTP13x") is the id that was installed (#cmd("TFTP130") to
  #cmd("TFTP134")). That is the expected result of a replacement
  (@ug-install-good). The job stops after the #cmd("APPLY"): the new module is in
  #cmd("FTPD.LINKLIB"), and #cmd("FTPD.AFTPDLOD") still holds the old one.
+ Start FTPD (@ug-install-start) and read the banner. It must name the new
  release: #cmd("FTPD000I FTPD 1.4.0"). A release 1.3.x on the first line means
  that the started task still runs the old load module. Check the member list of
  #cmd("FTPD.LINKLIB") and look for #cmd("HMA2380") in the job log, not at the
  condition codes alone.
+ Try the product, then run the accept job (@ug-install-accept). It ends with
  #cmd("COND CODE 0000"), scratches #cmd("FTPD.FTPDLOAD") and makes
  #cmd("TFTP140") the base for any later #cmd("RESTORE"). It does not need FTPD
  to be stopped (measured on MVS/CE with FTPD running). Until it has run, the
  system holds #cmd("TFTP140") as applied and the old release as the accepted
  level in the distribution zone.

The upgrade was measured with a package of 1.4.0 built from the source before its
release: from the accepted 1.3.4 on MVS/CE, and from 1.3.0 on a TK5 test
container that went from 1.2.0 to 1.3.0 with their published packages. Both
install jobs ended with #cmd("COND CODE 0004"): #cmd("DELOLD"), #cmd("RECV1"),
#cmd("RECV2"), #cmd("RECV") and #cmd("APPLYCHK") with RC 0, and #cmd("APPLY")
with RC 4 and #cmd("HMA2461"). Both accept jobs then ended with
#cmd("COND CODE 0000"). The upgrade from 1.3.1, 1.3.2 and 1.3.3 directly to
1.4.0 was not measured\; the SYSMOD of 1.4.0 names those ids in its delete list
all the same.

*Until the accept job has run, a #cmd("RESTORE") does not take the upgrade
back.* The comments of the jobs give that promise for a first installation only.
Measured with #cmd("RESTORE S(TFTP140)") after the install job of the upgrade
from 1.3.4, with the new module still in #cmd("FTPD.LINKLIB"):

#screen(```
HMA2452 ** SYSMOD TFTP140 SELECTED FOR RESTORE DELETES SYSMODS
HMA3703 ** RESTORE PROCESSING TERMINATED BECAUSE FUNCTION SYSMOD TFTP140 FAILED
```)

The #cmd("RESTORE") ended with RC 12 and changed nothing. So the way back from
an applied #cmd("TFTP140") over an earlier release is not a #cmd("RESTORE").
Either keep #cmd("TFTP140") and accept it, or remove FTPD as the removal
chapter describes (@ug-remove)\; installing the old release afterwards was not
run. On a first install, where nothing was deleted, a #cmd("RESTORE") does take
the function out (measured: RC 0, #cmd("HMA2240") deleted the load module from
#cmd("FTPD.LINKLIB")).

If the configuration member of 1.2.0 still has a line for
#cmd("JESINTERFACELEVEL"), #cmd("AUTHUSER") or a volume, the start also prints
#cmd("FTPD062W")\; the lines have no effect and can go.

=== From 1.4.0: The DD Name FTPLINK <ug-install-ftplink>

#idx("FTPLINK")
#idx("upgrade", "DD name FTPLINK")
From 1.4.0, SMP installs #cmd("FTPD.LINKLIB") through the DD name
#cmd("FTPLINK"). Up to 1.3.4 it used #cmd("LINKLIB"). The SMP procedures use that
name for #cmd("SYS1.LINKLIB"), and SMP records the DD name with the module, so a
later SMP run without the right statement acted on the system library. The data
set keeps its name: #cmd("STEPLIB"), an APF entry and #cmd("FTPDPRM0") stay as
they are.

You have nothing to do for this in the upgrade from a 1.3.x release. The
#cmd("APPLYCHK"), #cmd("APPLY") and #cmd("ACCEPT") steps of the shipped jobs
carry two statements for the same library:

#screen(```
//HMASMP.LINKLIB  DD  DISP=SHR,DSN=FTPD.LINKLIB
//HMASMP.FTPLINK  DD  DISP=SHR,DSN=FTPD.LINKLIB
```)

*Keep both, in this order.* SMP deletes the old module through #cmd("LINKLIB"),
the name it recorded when 1.3.x installed it, and then copies the new one through
#cmd("FTPLINK"). Without the #cmd("LINKLIB") statement the job ends with the same
return codes and the same #cmd("HMA2240") line, but the delete goes to
#cmd("SYS1.LINKLIB"): measured with a test member named #cmd("FTPD") there, which
was gone after the job.

The #cmd("APPLY") step of the upgrade from 1.3.4 prints both names (the screen in
@ug-install-good). The new module is in #cmd("FTPD.LINKLIB") afterwards, and
#cmd("LIST CDS LMOD(FTPD) .") shows #cmd("SYSTEM LIBRARY = FTPLINK"). A
#cmd("RESTORE") does not take this upgrade back: it ends with #cmd("HMA2452") and
changes nothing.

*Jobs of your own.* After this upgrade, an SMP job that deletes or restores the
module needs an #cmd("//HMASMP.FTPLINK") statement. This includes a removal job
that you saved from an older release: use the one of the removal chapter
(@ug-remove) in the book that comes with the release on your system.

This was measured on an MVS/CE and on a TK5 test container, from the published
and accepted package of 1.3.4, with a package of 1.4.0 built from the source
before its release.

=== From 1.0.x <ug-install-from10>

#idx("upgrade", "from 1.0.x")
1.1.0 changed both the FMID (#cmd("TFTP100") to #cmd("TFTP110")) and the names
of the data sets (#cmd("FTPD.V1R0M1.LINKLIB") and so on to
#cmd("FTPD.LINKLIB")). The FMID is handled for you: the SYSMOD of 1.1.0 carries
a #cmd("DELETE") of #cmd("TFTP100"), and SMP transfers the ownership of the
module during the #cmd("APPLY"). The data sets are not handled for you, and
cannot be.

SMP does not record in which data set an element lives. It records the ddname
that the install job used. Both the old and the new library end in
#cmd("LINKLIB"), so both installs use the ddname #cmd("LINKLIB"), and the
#cmd("APPLY") of 1.1.0 resolves it in its own job: it deletes the old module
from the new library, reports success, copies the new module in, and never
opens the old library. #cmd("FTPD.V1R0M2.LINKLIB") keeps its copy of the old,
still APF-authorized #cmd("FTPD") module, and nothing in the job log mentions
it. Measured on a test system with throwaway ids and a throwaway module name,
in this shape: the new library held the module, and the old target library
still held its own copy. The order of the procedure matters, because the old
libraries are the way back until the banner says that the new release runs:

+ Stop FTPD.
+ Run the allocation job and the install job of 1.1.0. No UCLIN, nothing to
  remove first.
+ Repoint the #cmd("STEPLIB") of the started task procedure to
  #cmd("FTPD.LINKLIB"). This decides whether you run 1.1.0 at all: while the
  old library exists it still holds a working module, and FTPD starts, serves
  and logs no error. It is simply the old one.
+ Replace the APF entry, if you use one, by editing the old #cmd("IEAAPF00")
  line into the new one. The list is read at the IPL only, so until then FTPD
  authorizes through the SVC. The old name stays authorized until that IPL; do
  not reuse it for anything before.
+ Start FTPD and check the banner. #cmd("FTPD005I") must say
  #cmd("LIBC370 1.0.6"). #cmd("LIBC370 1.0.4") means that the started task
  still loads the 1.0.2 module. Stop here if it does: the old libraries are
  untouched.
+ Scratch the old libraries, and only now. Their names carry the patch level
  of what you installed, so look them up (ISPF 3.4 on #cmd("FTPD.*"), or
  #cmd("LISTCAT LEVEL(FTPD)")). Expect three: #cmd("FTPD.V1R0M?.LINKLIB"),
  #cmd("FTPD.V1R0M?.AFTPDLOD") and #cmd("FTPD.V1R0M?.SAMPLIB"). SMP does not
  know them any more, so nothing but you will remove them.

== When Something Goes Wrong <ug-install-trouble>

#idx("troubleshooting", "installation")
#tab(caption: [Installation problems])[
  #table(columns: (1.9in, 1fr),
    [Symptom], [Likely cause],
    [The allocation job fails, the data set exists], [It was run before,
      #cmd("FTPD.*") exists from an SMP install of an earlier release, or this is
      TK5 Update 6, which ships #cmd("FTPD.LINKLIB")
      (@ug-install-shipped-tk5). The #cmd("CHECK") step ends with RC 8 and
      #cmd("ALLOC") is not run. Do not force it (@ug-install-alloc).],
    [A job does not start and the console shows
      #cmd("IEF099I ... WAITING FOR DATA SETS")], [A running FTPD holds
      #cmd("FTPD.LINKLIB"). Stop it with #cmd("P FTPD")\; the job then goes on
      (@ug-install-stop).],
    [The install job ends in a JCL error at #cmd("APPLYCHK"): #cmd("IEF212I")
      #cmd("LINKLIB - DATA SET NOT FOUND")], [#cmd("FTPD.LINKLIB") does not
      exist: the allocation job was skipped. Run the allocation job and submit
      the install job again (@ug-install-ce-skip).],
    [After the allocation job, the install job ends with #cmd("COND CODE 0008")
      in #cmd("RECV"): #cmd("HMA3862 SYSMOD TFTP140 ALREADY RECEIVED")], [The
      first run had already received the SYSMOD before it stopped at
      #cmd("APPLYCHK"). The run ends with RC 8 in #cmd("RECV") (#cmd("HMA3862"),
      #cmd("HMA3902"), #cmd("HMA3920"), #cmd("HMA2481")). #cmd("APPLYCHK") and
      #cmd("APPLY") are not run (#cmd("IEF202I")\; and #cmd("IEF272I")), and
      nothing is installed. There is no #cmd("ACCEPT") or #cmd("CLEANUP") in this
      job. Take the received SYSMOD out first with #cmd("REJECT S(TFTP140)")
      (RC 0, #cmd("HMA2270")), then submit the install job again\; it ends with
      #cmd("COND CODE 0000") (@ug-install-ce-skip). The same #cmd("HMA3862")
      ends a second run of the install job when #cmd("TFTP140") is already
      applied: #cmd("COND CODE 0008"), nothing changed. The way out there is a
      #cmd("RESTORE") (first install only, @ug-install-upgrade) or the removal
      chapter (@ug-remove).],
    [The accept job ends in a JCL error: #cmd("IEF212I") #cmd("FTPDLOAD - DATA SET NOT FOUND")], [The staging library is not there: an earlier accept job
      scratched it. #cmd("GUARD") ended with RC 0 and no step ran, so nothing
      changed (@ug-install-accept). Check with #cmd("LIST CDS SYSMOD(TFTP140)")
      that #cmd("REC APP ACC") is there.],
    [The accept job ends with #cmd("COND CODE 0008") in #cmd("NOTAPPL")],
      [#cmd("GUARD") did not find #cmd("TFTP140") in the target zone (it ended
      with RC 4): the install job never ran, ended with RC 8 or 12 before the
      #cmd("APPLY"), or the function was taken out again. #cmd("ACCEPT") and
      #cmd("CLEANUP") did not run\; nothing is accepted or scratched. Measured
      after a removal (@ug-install-accept).],
    [#cmd("IEC031I D37-04 ... SYS1.PARMLIB"), abend SD37, while copying
      #cmd("FTPDPRM0") (TK5)], [#cmd("SYS1.PARMLIB") is full. Compress it, or
      use a PARMLIB of your own (@ug-install-parmlib).],
    [#cmd("RECV1") or #cmd("RECV2") fails, the target exists], [Something else
      allocated it. RECEIVE refuses to merge; scratch it and run the job again.],
    [#cmd("APPLYCHK") ends non-zero, #cmd("APPLY") is skipped], [Read the SMP
      output. The check exists to stop before anything is written. A missing DD
      statement is the usual cause.],
    [On a system with FTPD 1.2.0 or earlier the install job ends with
      #cmd("COND CODE 0000"), and FTPD still shows the old release], [The old
      FMID still owns the module (@ug-install-upgrade).],
    [SMP reports success, but the module is not where you expected], [A ddname
      says nothing about the data set behind it. Check the JCL, then look at
      the library itself (@ug-install-verify).],
    [#cmd("HMA2832 ** FTPLINK DDCARD MISSING") or
      #cmd("HMA2833 ** FTPLINK DDCARD MISSING")], [An SMP job without an
      #cmd("//HMASMP.FTPLINK") statement on a system that has, or had, FTPD
      1.4.0 (@ug-install-ftplink). After #cmd("HMA2833") in the #cmd("APPLY") of
      a removal job, read @ug-remove-noftplink before you run anything else.],
    [#cmd("S806") at the start], [#cmd("STEPLIB") in the procedure does not
      name the library that the #cmd("APPLY") wrote to.],
    [The start is rejected, procedure not found], [The procedure is not copied
      into a procedure library of the started tasks.],
    [#cmd("S106") at the start of a new library], [The XMIT was sent in text
      mode. Send it again in binary and run the install job again.],
    [#cmd("S0C4") at the start, no #cmd("FTPD000I")], [FTPD 1.0.0 started from
      an APF-authorized library. Upgrade to 1.0.1, or take the APF entry out
      (@ug-install-auth).],
    [#cmd("FTPD003W APF SETUP FAILED"), and every #cmd("PASS") gets
      #cmd("530 Login not possible: FTPD is not APF authorized")], [No RAKF, so no SVC 244, and no APF
      entry (@ug-install-auth). Nobody can log in until this is fixed.],
    [#cmd("FTPD004E THE SECURITY SYSTEM ACCEPTS ANY USERID AND PASSWORD"), and
      every #cmd("PASS") gets #cmd("530 Login not possible: the security check of this server is not working ...")], [The security tables do not work
      as FTPD needs them (@ug-security-check). Nobody can log in. Correct the
      tables (#cmd("docs/FTPD_RAKF_SETUP.md")), then stop and start FTPD.],
    [#cmd("FTPD002E FTPD IS ALREADY ACTIVE")], [An older instance is up.
      #cmd("P FTPD") first.],
    [#cmd("530") for a valid user], [The RAKF user or password is wrong, or the
      profile #cmd("FTPAUTH") denies the user (@ug-security).],
    [#cmd("451") on every JES command], [A #cmd("HASPCKPT") or #cmd("HASPACE1")
      DD in the procedure names the wrong data set or volume
      (@ug-install-jes).],
    [#cmd("550 UFS service not available")], [UFSD does not answer: its
      started task is not running, or UFSD is of another release. Installed is
      not enough (@ug-install-ufsd).],
    [Every transfer waits about 30 seconds with some clients, and not with
      others], [The host is behind NAT, port forwarding or a container
      network, and #cmd("PASVADR") is still #cmd("ANY"). FTPD then puts the
      local address of the control connection into the #cmd("227") reply, and
      that address is private. A client that connects to the address in
      #cmd("227") waits for its time-out, then tries the address of the control
      connection. The Zowe FTP plugin 3.1.1 does so, with a time-out of 30
      seconds. curl and Python #cmd("ftplib") connect to the control address
      at once and see no delay. Set #cmd("PASVADR") to the address that the
      client can reach, forward the whole #cmd("PASVPORTS") range to the host,
      and start FTPD again (@ug-ops-config).],
  )
]
