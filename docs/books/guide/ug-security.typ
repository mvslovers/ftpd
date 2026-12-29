#import "../bookmaster/bookmaster.typ": *

= Setting Up Security <ug-security>

#idx("security")#idx("RAKF")
FTPD has no user database of its own. RAKF verifies every user ID and
password, and RAKF decides every access to a data set. Without RAKF nobody can
log in, and no parameter turns that off. This chapter says what FTPD asks RAKF,
what a client sees when RAKF says no, which identity the started task
itself has, and how an administrator lets users see the jobs of others. The tables, the profiles and the steps to change them are in
`docs/FTPD_RAKF_SETUP.md` in the FTPD (ftpd) repository. This book does not
repeat them.

#note[*Do not edit #cmd("PROFILES") by hand; RAKF's maintainer recommends the commands.* Create profiles with #cmd("RDEFINE"), #cmd("PERMIT") and #cmd("ADDSD"), then reload with #cmd("S RAKFPROF"). A hand-edited file that is wrong aborts the reload and, on RAKF 2.0.0, keeps JES2 from starting at the next IPL.]

== Checking How Users Log In <ug-security-login>

#idx("login")#idx("password")
A session ends in the state "logged in" only after RAKF has accepted the user
ID and the password and the user may use FTP (@ug-security-ftpauth). FTPD
folds both to upper case before it asks RAKF, so the case of the password
does not matter. A password longer than eight characters is cut to eight.

A client has three tries:

- *RAKF refuses the user ID or the password:* #cmd("530 Login incorrect.")
  and the client may start again with #cmd("USER").
- *The third try fails:* #cmd("530 Login incorrect. Too many attempts, disconnecting.") and FTPD closes the control connection.
- *The login works:* #cmd("230 USERID is logged on.  Working directory is \"USERID.\".") The working directory is the user ID and a period
  (@ug-data-cwd).

The count is per connection. It starts again at zero after a successful
login. The replies are the same for an unknown user and for a wrong password,
so a client cannot find out which user IDs exist.

Before the login FTPD answers only a short list of commands. The list is
#cmd("USER"), #cmd("PASS"), #cmd("QUIT"), #cmd("SYST"), #cmd("FEAT"),
#cmd("HELP"), #cmd("NOOP") and #cmd("STAT"). #cmd("AUTH") is answered with
#cmd("504 Security mechanism not implemented."). When the parameter
#cmd("SSLPROXY") is #cmd("YES"), #cmd("PBSZ") and #cmd("PROT") are answered as
well. Every other command gets #cmd("530 Not logged in.").

#note[*FTPD does not encrypt.* The user ID, the password and the data cross the
network as they are. FTPD does not do TLS itself. With #cmd("SSLPROXY=YES") it
accepts #cmd("PBSZ") and #cmd("PROT") from a client that talks to a TLS proxy
in front of FTPD (@ug-ops-config). It does not check that a proxy exists.]

FTPD also compares the user of the security environment that RAKF returns with
the user ID of the login, in upper case and up to eight characters. If they
differ, the login is refused with #cmd("530 Login incorrect."). It counts as a
failed attempt, and the log has a line with the level #cmd("[WARN]") for it.

== Checking the Security System at Start <ug-security-check>

#idx("FTPD004E")#idx("security system", "check at start")#idx("restart")
Since FTPD 1.3.3 an authorized FTPD checks the security system once, when it
starts. FTPD asks RAKF to log in a user ID and a password that cannot be valid.
RAKF refuses the login, and the start goes on. The console then has one line of
RAKF for it, which is expected (@ug-ops-check). *Do not define the user ID
#cmd("?FTPDPRB") in RAKF.* FTPD uses it only for this check.

If RAKF accepts the login, the security tables do not work as FTPD needs them,
and FTPD writes #cmd("FTPD004E") on the console. FTPD stays up, but nobody can
log in. This is what a client sees:

- *Every #cmd("PASS")* gets
  #cmd("530 Login not possible: the security check of this server is not working. Ask the administrator to check the FTPD004E console message.")
- The session stays open. The client can send #cmd("USER"), #cmd("SYST"),
  #cmd("NOOP") and #cmd("QUIT"). The refused #cmd("PASS") does not count as a
  failed login, so the session is not closed after three of them.
- The log in the DD name #cmd("STDOUT") has one line with the level
  #cmd("[ERROR]") for it per run of the server.

Typing the user ID and the password again does not help. The reply is not about
them, and it is the same for every user ID. Tell the administrator.

The administrator corrects the security tables
(`docs/FTPD_RAKF_SETUP.md` in the FTPD (ftpd) repository) and then *stops and
starts FTPD* (@ug-ops-start). The check is made only at the start. After the
correction the server keeps refusing until it is restarted. There is no
parameter that turns the check off and no command that repeats it.

Without the authorization (#cmd("FTPD003W")) there is no check. Every
#cmd("PASS") is refused for the other reason (@ug-install-auth).

== Allowing a User to Use FTP: FTPAUTH <ug-security-ftpauth>

#idx("FTPAUTH")#idx("FACILITY class")
After the password is right, FTPD asks RAKF whether the user has READ access to
the resource #cmd("FTPAUTH") in the class #cmd("FACILITY"). If not, the answer
is the same as for a wrong password, with another text:

```
530 Not authorized for FTP access.
```

The third refusal ends the connection: #cmd("530 Not authorized for FTP access. Disconnecting."). A refused attempt counts like a wrong password.

#note[*Define the profile.* When no profile covers #cmd("FTPAUTH"), RAKF
answers that the resource is not protected, and FTPD lets the user in. This is
not a safe default: every user who knows a password can use FTP. Create it with
#cmd("RDEFINE") and #cmd("PERMIT") (@ug-install-rakfsetup).]

== Controlling Access to Data Sets <ug-security-dsn>

#idx("data set", "access")#idx("DATASET class")
For every command that touches a data set, FTPD asks RAKF whether the
_logged-in user_ may do it. The class is #cmd("DATASET"). FTPD does not use the
identity of the started task for this check.

#tab(caption: [The access that each command needs])[
  #table(columns: (1.6in, 1fr),
    [Command], [Access],
    [#cmd("RETR")], [READ],
    [#cmd("LIST") and #cmd("NLST") of the members of a partitioned data set],
      [READ],
    [#cmd("STOR") and #cmd("APPE") of a data set that exists, or of a member of
      a partitioned data set that exists], [UPDATE],
    [#cmd("STOR") and #cmd("APPE") that create a data set], [ALTER],
    [#cmd("DELE"), #cmd("MKD"), #cmd("RMD")], [ALTER],
    [#cmd("RNFR")\; #cmd("RNTO") for the new name too], [ALTER],
  )
]

A refusal is answered with the name of the data set:

```
550 Access denied to IBMUSER.PAYROLL.DATA
```

#idx("RACF indicator")#idx("data set", "without a profile")#idx("S913")
*A data set that exists and that no profile covers* is open or closed to FTP
according to its _RACF indicator_, a flag in its entry in the VTOC. The data
sets of a standard system have the indicator.

- *With the indicator* FTPD does not open the data set. #cmd("get"),
  #cmd("put"), #cmd("append"), a list of the members, and delete and rename of a
  member answer #cmd("550 Access denied to NAME"). Nothing is changed, and the
  session goes on. The one exception is the user whose user ID is the first
  qualifier of the name: RAKF permits that user without a profile. Everyone else
  is refused, administrators included.
- *Without the indicator* FTPD allows the access.

This is so since FTPD 1.4.0. Before, a data set with the indicator and no
profile ended #cmd("get"), #cmd("put"), #cmd("append"), a list of the members
and the rename of a member in the abend S913 and the reply #cmd("451").

Delete and rename of a whole data set do not open it. FTPD lets them pass when
no profile covers the name, and MVS then applies its own check.

To let others reach a data set, define a profile for it. MVS/CE and TK5 ship the
profile #cmd("*") in the class #cmd("DATASET"). It covers every name, so while
it is there, no data set is without a profile.

#idx("data set", "creating")#idx("ALTER")#idx("550", "access denied")
*Creating a data set needs ALTER.* This holds for #cmd("put") and
#cmd("append") of a name that does not exist, and for #cmd("mkdir")
(#cmd("STOR"), #cmd("APPE") and #cmd("MKD")), since FTPD 1.4.0. FTPD goes on
only when RAKF says yes:

- a profile gives the user ALTER for the name,
- a profile covers the name, the user has Operations authority, and the profile
  has no line for the user or for one of the user's groups, or
- the first qualifier of the name is the user ID. Such a name needs no profile.

A name that no profile covers is refused like a name whose profile refuses
ALTER. The reply is #cmd("550 Access denied to NAME"), no data set is created,
and the session goes on. The log has a line with the access that was refused,
the data set and the user ID. When FTPD refuses ALTER for a new data set, or
does not open a data set because of its RACF indicator, the line also has the
return code of RAKF: 4 when no profile covers the name, 8 when a profile
refuses it. To let users create data sets outside their own
qualifier, define a profile that gives them ALTER
(`docs/FTPD_RAKF_SETUP.md`). A new member of a partitioned data set that exists
needs UPDATE only.

#idx("master catalog")#idx("SYS1.MCAT.*")#idx("SYS1.VSAM.MASTER.CAT")
#idx("550", "cannot allocate data set")#idx("550", "cannot create")#idx("RAKF000A")
*In the master catalog, ALTER is not enough.* When the first qualifier of the
new name has no alias, MVS catalogs the data set in the master catalog, and the
user also needs UPDATE on that catalog. This holds for a name under the own user
ID too. Without the access, #cmd("put") and #cmd("append") answer
#cmd("550 Cannot allocate dataset NAME"), #cmd("mkdir") answers
#cmd("550 Cannot create NAME"), no data set is created, and the console shows
#cmd("RAKF000A") with the name of the master catalog.

#idx("alias", "for a first qualifier")#idx("user catalog")#idx("DEFINE ALIAS")
*Give the first qualifier an alias.* This is the normal way. With an alias that
leads to a user catalog, MVS catalogs the new data sets of that qualifier in
the user catalog, and the user needs no UPDATE on the master catalog. An
administrator defines the alias once, with a job like this one, here for the
qualifier #cmd("PROJ"). Put your job card in front, and the name of a user
catalog of your system in the place of #cmd("your.user.catalog"):

#screen(```
//ALIAS    EXEC PGM=IDCAMS
//SYSPRINT DD SYSOUT=*
//SYSIN    DD *
  DEFINE ALIAS (NAME(PROJ) RELATE(your.user.catalog))
/*
```)

For names under a user ID, the user ID is the name of the alias. The IDCAMS
command #cmd("LISTCAT USERCATALOG") lists the user catalogs, and
#cmd("LISTCAT ENTRIES(PROJ) ALL") shows whether the alias exists. The job
writes into the master catalog, so run it under a user who may do that. Define
the alias before the first data set of the qualifier is created: the command
does not move entries that are already in the master catalog.

#idx("master catalog", "UPDATE as an exception")
*UPDATE on the master catalog, as an exception.* Use it only where an alias does
not solve the case.

#note[*Normal users should not have UPDATE on the master catalog.* The access
holds for the whole master catalog, not only for the names that the user works
with. Give it to single users or to a small group of its own, never to a group
such as #cmd("USER").]

RAKF gives access to groups. So connect the few users concerned to a group of
their own in the RAKF table of users, here #cmd("CATUPD"), and permit that
group. The user keeps the line they have and gets a second line for
#cmd("CATUPD") without #cmd("*"). The #cmd("*") marks the default group of the
user.

#idx("default group")#idx("U0200")On RAKF 2.0.0 and later the #cmd("*") is in
column 18, and #cmd("CONNECT userid GROUP(CATUPD)") writes the second line. The
line the user has keeps its #cmd("*"), so the default group stays as it is. On
RAKF 2.0.0, first check that a line of the user has a #cmd("*") in column 18. If
none has, also run #cmd("ALTUSER userid DFLTGRP(group)") with the group that is
to stay the default, before you reload. Otherwise #cmd("CATUPD") can become the
default group.

On RAKF 1.2.x column 18 does not count. Write the second line by hand, with the
same password and Operations flag as the line the user has: RAKF takes both from
the first line of the user, and the #cmd("CATUPD") line can come first. Keep the
lines sorted by userid, then by group. Column 9 depends on where the group that
is to stay the default sorts among all groups of the user, #cmd("CATUPD")
included:

- *First* (for example #cmd("ADMIN")): leave column 9 blank in all lines of the
  user.
- *Last* (for example #cmd("USER")): put a #cmd("*") in column 9 of that line,
  and only there.
- *In between:* RAKF 1.2.x cannot keep it as the default group. Use another
  group name instead of #cmd("CATUPD"), one that makes the default group sort
  first or last.

A #cmd("*") in a line whose group does not sort last can make the reload end
with #cmd("U0200"). RAKF then keeps the old table. Correct the member before
the next IPL: RAKF 1.2.x that starts without a valid table of users allows
every login.

On TK5 Update 6 the profile #cmd("SYS1.MCAT.*") is there already:

#screen(```
PERMIT 'SYS1.MCAT.*' ID(CATUPD) ACCESS(UPDATE)
```)

On MVS/CE, define the profile first:

#screen(```
ADDSD SYS1.VSAM.MASTER.CAT UACC(READ)
PERMIT SYS1.VSAM.MASTER.CAT ID(ADMIN) ACCESS(ALTER)
PERMIT SYS1.VSAM.MASTER.CAT ID(CATUPD) ACCESS(UPDATE)
```)

The line for #cmd("ADMIN") is needed because the new profile hides the lines of
#cmd("DATASET *") for this catalog. Without it, the group #cmd("ADMIN") loses
the ALTER access that it has there through #cmd("DATASET *"). Look at the lines
of #cmd("DATASET *") on your system: every other group that must keep its access
to the master catalog needs a line in the new profile too.

Then reload the profiles with #cmd("S RAKFPROF"), or with #cmd("S RAKF") when
you have changed the table of users too. A new group of a user counts from the
next login.

=== What a List of Data Sets Shows <ug-security-list>

#idx("LIST", "read access")#idx("NLST", "read access")#idx("LISTFILTER")
#idx("data set", "names in a list")#idx("FTPD063I")
Since FTPD 1.4.0, #cmd("LIST") and #cmd("NLST") of data sets
(#cmd("dir"), #cmd("ls") and #cmd("nlist")) show only the data sets that the
user may read, class #cmd("DATASET"), access READ. A data set name can be
information too, so a refused name is left out. A user who may read none of the
data sets of a list gets #cmd("550 No data sets found."), as for an empty
level. FTPD writes no message for a name that it leaves out.
@ug-data-list-filter shows a session.

- A name that no profile covers is shown. Where the profile #cmd("*") of the
  class #cmd("DATASET") gives READ to everyone, as on MVS/CE, a list hides only
  what a more specific profile refuses.
- One name can be shown that #cmd("get") still refuses: that of a data set
  with the RACF indicator that no profile covers (see above).
- Member lists need READ access to the partitioned data set, as before. The UFS
  view does not change.

#note[*After an upgrade, lists can be shorter.* The filter is on without any
change to the configuration. A user or a script that relied on seeing a name
without READ access needs that access, or the filter has to be off.]

*To show every cataloged name again*, as FTPD 1.3.4 and earlier did, add this
line to #cmd("FTPDPRM") and restart FTPD:

#screen(```
LISTFILTER=NO
```)

#cmd("/F FTPD,CONFIG") shows the value that FTPD uses, in the message
#cmd("FTPD063I") (the _FTPD Reference_, "Sessions", describes the parameter).
With #cmd("LISTFILTER=NO") the list needs no READ access to a data set\;
#cmd("get") of a data set that the user may not read is still refused with
#cmd("550").

#note[*The filter hides names in lists, not in every reply.* A user who already
knows a name can still find out whether it is a partitioned data set, also
without READ access: #cmd("cd") answers that it is one, and
#cmd("LIST 'NAME(*)'") answers #cmd("550 Access denied to NAME") for it. This
was so before. Attributes, member names and contents stay protected. The filter
is also a filter of FTPD only: #cmd("LISTCAT") in TSO still shows every name of
a level.]

== Giving the Started Task Its Identity <ug-security-stc>

#idx("started task", "identity")#idx("FTPD004I")#idx("FTPD004W")
The started task is not a user, and it has an identity of its own: the one that
RAKF gives it when the system starts it. FTPD uses this identity for what the
started task itself does. It puts it back after every operation that runs
under a user's identity, and after an ABEND inside such an operation. An ABEND
outside one has switched nothing, so FTPD leaves the identity as it is. This is
so since FTPD 1.4.0; earlier releases put it back after every ABEND.

Since FTPD 1.3.0 FTPD takes the identity as RAKF gave it. It reports the
identity at startup:

```
FTPD004I STC RUNS AS STC/STCGROUP
```

Earlier releases logged on as the user #cmd("FTPD") in the group #cmd("USER") at
startup. FTPD 1.3 does not, and the line for #cmd("FTPD") in the RAKF table
of users is no longer used by FTPD.

What the message shows depends on the RAKF release:

- *RAKF maps the name of the started task to an identity:* the message shows
  that identity. This is what you want, with an identity that has no
  Operations authority. RAKF 2.0.0 does this: the identity is the user ID in
  the table of users that is named like the started procedure,
  #cmd("FTPD"), with the group and the Operations flag of its entry.
  @ug-install-rakfsetup says what the group of that user needs.
- *RAKF has no such mapping:* the message shows #cmd("STC/STCGROUP"), the
  identity that RAKF gives every started task. #cmd("STC") has Operations
  authority. This is the case on TK5 before Update 6 and on RAKF 1.2.x. On
  RAKF 2.0.0 it is the case when the table of users has no user ID
  #cmd("FTPD").
- *The address space has no security environment:* the message is
  #cmd("FTPD004W NO SECURITY ENVIRONMENT FOR THE STC: RAKF PERMITS ANY ACCESS WITHOUT AN ACEE"). RAKF treats the missing environment as "access permitted",
  so the checks that do not run in a user's session permit everything. Do not
  start FTPD like this in production.

#note[*The identity of the started task has to stay least-privilege.* Sessions
run in parallel and share one security field of the address space. The
operations that run under a user's identity take turns. While none of them is
running, the address space rests on the identity of the started task, and what
is done then is checked against it, not against a user. That is safe only while
this identity has little authority. With #cmd("STC/STCGROUP"), which has
Operations authority, such a check can permit what it should refuse. So do not
give the started task access to data sets, and map it to a low identity if your
RAKF can. Read the message at every start.]

== Checking the Jobs That Users Submit <ug-security-jes>

#idx("JES", "security")
When a client stores a job in the JES view (@ug-jes), FTPD adds the
user ID and the password of the session to the JOB statement
(#cmd("USER=") and #cmd("PASSWORD=")), so the job runs as that user and not as
the started task. FTPD keeps the password in the memory of the session for
this. FTPD looks for the JOB statement, adds #cmd("NOTIFY=DUMMY") when the
statement has no #cmd("NOTIFY"), and does not look at the rest of the JCL. It
adds the two operands only when it finds a JOB statement. A JOB statement that
cannot take them is refused, and the job does not start (@ug-jes-credentials).
What the job may do is what RAKF allows this user.

Jobs of other users are a separate matter: FTPD asks RAKF for each one
(@ug-security-jesspool).

== Letting Users See the Jobs of Others: JESSPOOL <ug-security-jesspool>

#idx("JESSPOOL")#idx("JES", "security")#idx("RAKF", "JESSPOOL")
This section needs RAKF 2.0.0 or later, the release whose class table contains
#cmd("JESSPOOL"). FTPD 1.3 does not need that release to run: on a RAKF 1.2.x
it installs and starts, and every user sees, reads and cancels only the own
jobs.

In the JES view (@ug-jes) FTPD decides for every job whether the user may list
it, read its output and cancel it. A user always works on the own jobs. For a
job of another user FTPD asks RAKF, in the class #cmd("JESSPOOL"), for READ
access, and for a #cmd("delete") for UPDATE access. The entity is the owner, the
job name and the job ID, separated by dots:

```
ALICE.PAYROLL.JOB00038
```

A job without an owner has the entity #cmd(".PAYROLL.JOB00038"). The owner comes
first because RAKF compares only the first eight characters of an entity, so a
profile #cmd("ALICE.*") is a rule about the user ALICE.

When no profile covers the entity, or the profile gives #cmd("NONE"), the job
is hidden: it is not in the list, and #cmd("get"), #cmd("delete") and
#cmd("dir JOBnnnnn") answer #cmd("550 Jobid ... not found ..."), the reply for
a job that does not exist. #cmd("READ") lists and reads the job, and a
#cmd("delete") gets #cmd("550 Access denied - cannot cancel JOBnnnnn").
#cmd("UPDATE"), #cmd("CONTROL") and #cmd("ALTER") allow everything
(@ug-jes-others has the sessions). #cmd("site jesowner=*") and
#cmd("site jesowner=USERID") need READ on the jobs they would show: the check
for #cmd("*") asks for the entity #cmd("..") and the check for another user ID
asks for #cmd("USERID.."). The profile #cmd("*") covers both, and the profile
#cmd("USERID.*") covers the second.

*Without any profile every user sees only the own jobs.* That is the state
after the upgrade to FTPD 1.3, and it is the most restrictive one. FTPD 1.2.0
let every user list, read and cancel the jobs of everybody. An administrator
who relied on that creates the profiles before the upgrade.

=== Creating the Profiles

#note[*Do not edit #cmd("PROFILES") by hand; RAKF's maintainer recommends the commands.* Create profiles with #cmd("RDEFINE"), #cmd("PERMIT") and #cmd("ADDSD"), then reload with #cmd("S RAKFPROF"). A hand-edited file that is wrong aborts the reload and, on RAKF 2.0.0, keeps JES2 from starting at the next IPL.]

The profiles are lines in #cmd("SYS1.SECURE.CNTL(PROFILES)"). Create them with
the RAKF commands #cmd("RDEFINE") (#cmd("RDEF")) and #cmd("PERMIT")
(#cmd("PE")), and reload the tables with the procedure #cmd("RAKFPROF"). The
commands come with RAKF 2.0.0 and run in a TSO batch job. The user of the job
must be connected to the group #cmd("RAKFADM") and have the SPECIAL authority
(@ug-install-rakfsetup says how to give it). The job below sets this up:

- Everyone sees only the own jobs (#cmd("*") with #cmd("NONE")).
- The group #cmd("AUDIT") reads the jobs of all users (#cmd("PE") with
  #cmd("READ")).
- The started tasks stay closed to everyone (#cmd("SYSTEM.*") with
  #cmd("NONE")).

#screen(```
//JESSPOOL JOB (ACCT),'JESSPOOL',CLASS=A,MSGCLASS=H,GROUP=RAKFADM
//TSO      EXEC PGM=IKJEFT01,REGION=4096K
//SYSPRINT DD SYSOUT=*
//SYSTSPRT DD SYSOUT=*
//SYSTSIN  DD *
RDEF * CL(JESSPOOL) UACC(NONE)
PE * CL(JESSPOOL) ID(AUDIT) ACCESS(READ)
RDEF SYSTEM.* CL(JESSPOOL) UACC(NONE)
/*
//RAKFPROF EXEC RAKFPROF
```)

The first command defines the universal access of the profile #cmd("*"), and
the second adds the group. The output of the step shows the answers of the
second and the third command:

#screen(raw(read("../ex/ug-security/js-profile.txt"), block: true))

#cmd("RAKFPROF") reloads the tables, and the job log says
#cmd("RAKFPROF7  RAKF PROFILES UPDATED"). Without the reload the profiles are
not in effect. A change applies from the next command of a session that is
running, and a change of the groups of a user applies at the next login.

The group #cmd("ADMIN") of MVS/CE gets the right to cancel jobs in the same
way, with one more command and the reload:

#screen(raw(read("../ex/ug-security/js-admin.txt"), block: true))

After the two jobs #cmd("SYS1.SECURE.CNTL(PROFILES)") has these lines for the
class #cmd("JESSPOOL"). The lines are column-positioned: the class in columns 1 to 8, the entity from column 9,
the group in columns 53 to 60 and the access from column 61
(@ug-install-rakfsetup):

#screen(raw(read("../ex/ug-security/js-lines.txt"), block: true))

Everybody sees the own jobs, #cmd("AUDIT") reads all jobs, #cmd("ADMIN") reads
and cancels all jobs, and the jobs of the started tasks, which have the owner
#cmd("SYSTEM"), are closed to all of them. The sessions in @ug-jes-others ran
against these profiles.

=== Rules for the Profiles

The setup guide (`docs/FTPD_RAKF_SETUP.md`, section 7) has all the rules and
more examples. The ones that decide most cases are:

- *Write an owner profile with a star:* #cmd("ALICE.*"), never #cmd("ALICE").
  Write at most one #cmd("*") profile.
- *The last matching profile wins, not the longest.* RAKF orders the profiles
  by the EBCDIC collating sequence, and #cmd("*") sorts after #cmd("."). A
  profile for an owner therefore beats #cmd("*") for the jobs of that owner.
  The exceptions are the owners that sort before #cmd("*"), such as a user ID
  that starts with #cmd("$").
- *Write #cmd("SYSTEM.*") with #cmd("NONE")* as soon as a universal line gives
  READ. Otherwise the logs of all started tasks, those of FTPD included, are
  open to every reader. Nothing enforces this line.
- *Every entity with a group line needs a universal line:* #cmd("*"),
  #cmd("SYSTEM.*") and #cmd("ALICE.*") each. #cmd("PE") refuses a profile
  without one.
- *Put the line of the administrators into every owner block.* A block
  without it falls back to its universal access, and as the last matching
  profile it wins against #cmd("*").
- *One connected group is enough.* The right comes from any group the user is
  connected to in #cmd("USERS"). The authority OPERATIONS grants nothing in the
  class #cmd("JESSPOOL").
- *The prefix trap:* the profile #cmd("MIKE1.*") does not cover the jobs of
  #cmd("MIKE10").

#note[*What the profiles do not do.* They never restrict the own jobs of a
user, so a user ID that must not use the spool is kept out at the login
(@ug-security-ftpauth). They regulate FTP only, not TSO, SDSF or any other
interface. And the owner of a job is what the submitter wrote into the job, so
the view of the spool in FTP is no audit trail.]
