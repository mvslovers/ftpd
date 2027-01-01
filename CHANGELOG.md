# Changelog

Changes that matter to someone who installs or runs FTPD. The notes for earlier
releases are on their [release pages](https://github.com/mvslovers/ftpd/releases).

## 1.4.0 — not yet released

SMP FMID `TFTP140`, which deletes `TFTP134`, `TFTP133`, `TFTP132`, `TFTP131`
and `TFTP130`.

**Read this first: the UFS view needs UFSD 2.0.0 or later.** FTPD 1.3.x works
with UFSD 1.5.x, FTPD 1.4.0 with UFSD 2.x, and neither reaches the other: UFS
commands then answer `550 UFS service not available`. MVS data sets and JES are
not affected. Upgrade FTPD and UFSD together.

UFSD 2.0 mounts disks of format 2 only, so the disks of a UFSD 1.x have to be
converted first (see the UFSD installation guide). It also checks Unix
permissions. `OWNER()` on a mount is no longer enough to write. On a disk as
`UFSFMT` formats it (root directory mode `0755`), the user ID needs a line in
UFSD's `/etc/passwd`, and the root directory must belong to the uid of that
line. Otherwise even the owner of the mount gets
`550 Permission denied`. The same holds for a shared directory such as `/tmp`
when it belongs to uid 0 with mode `0755`.

### Fixed

- **Two uploads into the same data set no longer mix.** Up to 1.3.4 sessions
  that stored members into one PDS at the same time, or that wrote the same
  sequential data set, wrote over each other: members held the lines of
  another member or were missing, although every upload was answered `250`.
  Now one `STOR` or `APPE` at a time writes a data set. A second one, and a
  `DELE` or `RNTO` of a member of that PDS, waits for it; after 10 seconds it
  is answered `450`, nothing is changed, and it can be sent again. The data
  set is taken from the start of the command, also while the first upload
  waits for its data connection. Deleting or renaming a whole data set does
  not wait: before the upload has the data set open such a command goes
  through, and the upload then ends with `550`. Uploads into one data set
  over several connections are no faster than over one, and large ones are
  better sent one after the other. Uploads into different data sets and
  downloads do not wait.
  Programs that write the same data set without FTPD, such as a TSO editor or
  a batch job, are not kept away; a program that wants to be can take the same
  ENQ: `MVSLDSW`, exclusive, `SCOPE=SYSTEM`, with the data set name (not an
  alias) padded to 44 characters.
- **An upload that goes silent is given up after 60 seconds.** Up to 1.3.4
  FTPD waited without a limit when a client stopped sending and did not close
  the connection, for example a machine that went to sleep. Such an upload
  would now keep its data set locked. After 60 seconds without a byte it ends
  like a lost connection, `426 Transfer aborted, no data for 60 seconds`: a
  new sequential data set is not kept, an existing data set, member or file is
  left incomplete, and a job being submitted is purged. This holds for data
  sets, UFS files and JES alike. A slow upload is not affected, every byte
  starts the 60 seconds again. The limit is fixed and has nothing to do with
  `IDLETIMEOUT`.
- **ABEND recovery no longer resets the identity while another session's
  window is open.** This could fail that session's request with S913.
- **Replies on the control connection are limited to a fixed length.** A
  reply longer than 509 characters is cut there and ends with CR LF like any
  other.
- **A list of data sets no longer stops after 1453 catalog entries.** Up to
  1.3.4 `LIST` and `NLST` read the catalog with a single query that holds no
  more than 1453 entries of all types, data and index components and aliases
  included. On a larger level the list ended early and was still answered
  `226`, and a data set behind that point was reported as
  `550 No data sets found.`, also when it was named exactly. Now the whole level
  is read. Two replies change with this: when the catalog cannot be read, FTPD
  answers `451 Cannot read the catalog for <level>.` where it answered `550`,
  and a list that fails part way ends with `451`, not `226`. A large level
  takes correspondingly longer.
- **A `STOR` or `APPE` in `TYPE E` that stores nothing is no longer answered
  `250`.** Up to 1.3.4 this happened when the data set had no usable record
  length (a spanned data set with an `LRECL` of 8 or less) or when FTPD had no
  storage for the record buffer: nothing was written, after a `STOR` an existing
  data set was empty, and the client was told that the transfer had worked. Now
  `TYPE E` answers `550`, as `TYPE I` does. In both types a data set that the
  command created is deleted again.
- **A `STOR` or `APPE` that is answered `425` leaves the server as it was.**
  Up to 1.3.4 FTPD opened the target before the data connection was there. When
  the connection could not be opened, which a client behind NAT or a firewall is
  enough for, an existing member, data set or UNIX file was empty afterwards,
  and a new one stayed behind, empty. Now nothing is created or opened for
  writing until the connection stands. One reply changes with this: when a new
  data set cannot be allocated, or a UNIX file cannot be opened, the `550`
  follows the `125` or `150`. A refusal because of missing authority, a
  retention period or a volume that is not mounted is still answered with the
  `550` alone.
- **`P FTPD` during a transfer no longer ends in an ABEND.** Up to 1.3.4 a
  running STOR or RETR did not look at the shutdown: FTPD ended with system
  ABEND S0C1 or SA03, the client got no reply, and a cut upload could stay on
  the system without a message. Now the transfer is ended, the client is
  answered `426`, and the session is closed. A data set that the STOR created
  is deleted; a data set that existed before, or a UNIX file, is kept and
  named in the reply as incomplete. A job that was being received through
  `SITE FILETYPE=JES` is purged, not submitted. One case remains: while FTPD
  waits up to 30 seconds for the client to open the passive data connection,
  `P FTPD` can still end in an ABEND.
- **A stream without a JOB statement no longer gets the job number of an
  earlier job.** With `SITE FILETYPE=JES`, JES2 throws away a stream that has
  no JOB statement, but FTPD answered `250-It is known to JES as JOBnnnnn`
  with the number of a job that had been submitted before, possibly by another
  user. The reply is now `550 No JOB statement found; job not submitted`. This
  includes an empty stream, JCL sent in binary mode (`TYPE I`) from an ASCII
  file, and a stream of JES2 control cards only, such as `/*$` commands; JES2
  still reads those cards.
- **A X'00' byte in submitted JCL is taken as a blank.** With `SITE
  FILETYPE=JES`, JES2 got a card only up to its first X'00', while FTPD looked
  at the whole card for the JOB statement. A card with X'00' in column 1 was
  answered `451`, although the cards before it ran as a job. FTPD now puts a
  blank for every X'00', so FTPD and JES2 read the same card. (#387)
- **An upload whose data connection fails is no longer answered `250`.** FTPD
  took the error for the end of the file. It now answers `426`, with the same
  clean-up as above.
- **Storing a PDS member no longer raises a RAKF violation for FTPD's own
  user.** Every `STOR`, and `APPE` of a new member, could put `RAKF000A` for the
  user of the started task and `IEC331I 056-006` on the console, although the
  member was stored and the client got `250`. It happened where that user may
  not access the data set, also for a logged-in user with no more than `UPDATE`
  on it. The DD is now released under the logged-in user. One case remains:
  when the upload of a member ends in an ABEND, the message can still appear.
  The usual case is a member that cannot be stored because the PDS directory is
  full (`552`).
- **A directory listing that was cut off is answered `426`,** not `226`.
- A session that does not end at a shutdown is now named (`FTPD096E`, user and
  data set), followed by `FTPD097E`; FTPD then does not write `FTPD099I`.
- **The installation and accept jobs no longer promise a `RESTORE` after an
  upgrade.** In the 1.3.4 package their comments said that a `RESTORE` can take
  the function out again until the `ACCEPT`. That holds after a first
  installation only. After an upgrade SMP refuses it, return code 12 with `HMA2452`, so take
  a copy of the product's libraries and the SMP data sets before you upgrade.
  `APPLYCHK` and `APPLY` of the installation job are now also skipped when
  `RECV2`, the step that receives the sample library, fails.
- **A data set on a volume that is not mounted is answered `550` at once**
  (`550 <dsn> is on a volume that is not mounted.`). Before, FTPD asked the
  operator to mount the volume (`IEF238D`) and the client got no reply until the
  request was answered. **Volumes needed for a transfer now have to be mounted
  beforehand.** This applies to `RETR`, `STOR`, `APPE`, `DELE`, `RMD`, `RNFR`
  and `RNTO`, and to listing a partitioned data set whose volume is taken away
  after the `CWD` into it. `LIST 'DSN(*)'` for a data set on a volume that is
  not mounted answers `550 No data sets found.`, as before.
- **A data set renamed to another high level qualifier is found under its new
  name.** Before, the new name could be entered in the catalog of the old one,
  where nothing looked for it.
- **`DELE` and `RNTO` of a member in a partitioned data set with an unexpired
  expiration date are answered `550` at once**, with the reply that `STOR`
  gives for such a data set
  (`550 <dsn> is retained until <date> and is not opened for writing before then.`).
  The data set is not changed. Before, the system asked the operator
  (`IEC507D`) and the client got no reply until the request was answered.
  Deleting or renaming the whole data set works as before.
- **Creating a data set without ALTER is refused with
  `550 Access denied to <dsn>`.** This applies to `STOR` and `APPE` to a new
  name and to `MKD`, both when a profile refuses ALTER and when no profile covers
  the name. Before, on TK5 the command ended in abend S130 with `451` (`MKD`
  did so only for a name without a profile), and on MVS/CE the client got
  `550 Cannot allocate dataset` or `550 Cannot create`. On TK5, every creation
  refused with that abend left storage allocated in FTPD until the next restart.
  Replacing or extending an existing data set still needs only UPDATE.
- **A data set that is RACF indicated and that no profile covers is refused with
  `550 Access denied to <dsn>` where FTPD has to open it.** This applies to
  `RETR`, `STOR`, `APPE`, to listing the members of a partitioned data set, and
  to `DELE`, `RNFR` and `RNTO` of a member. Before, `RETR`, `STOR`, `APPE`, the
  member list and `RNFR` of a member ended in abend S913 with `451`. **The
  owner is not affected:** a user still reaches a data set whose first qualifier
  is their own userid, because RAKF permits it without a profile. Everyone else
  is refused, administrators included. Data sets that a profile covers, and
  data sets without the RACF indicator, behave as before, and so do `DELE`,
  `RMD` and `RNTO` of a whole data set. The data sets of a standard system
  carry the indicator, so to give other users such a data set over FTP, define
  a profile for it. The profiles that MVS/CE and TK5 ship cover every name
  (`DATASET *`), so nothing changes while that line is there.
- **UFS access is refused when UFSD does not take the user ID of the session**
  (`550 UFS access refused`). Before, FTPD ignored the failure and went on.
- **A UFS path of 256 characters or more is refused** with `550 Invalid path`.
  Before, an absolute path was cut to 255 characters, and the command acted on
  whatever entry had that name.
- **A command line of more than 510 bytes is discarded** and answered with
  `500 Command line too long`. Before, FTPD cut it, ran the front as a command
  and read the rest as the next one.

### Changed

- **FTPD is built with LIBC/370 2.30.5 and the client library of UFSD 2.0.0.**
  Both are linked into the load module; nothing of them has to be installed on
  MVS apart from the UFSD server for the UFS view.
- **`LIST` and `NLST` show only the data sets the user may read.** Up to 1.3.4
  they showed every cataloged name of a level. Now FTPD asks the security system
  for `READ` in class `DATASET` for each name and leaves out the ones that are
  refused. A name that no profile covers is shown. A user who may read none of
  the data sets of a list is answered `550 No data sets found.`, as for an empty
  level. To show every name again, put `LISTFILTER=NO` into `FTPDPRM`; without
  the setting the filter is on, also after an upgrade. `F FTPD,CONFIG` shows the
  setting in the new message `FTPD063I`. One name can be shown that `RETR` still
  refuses: that of a data set which is marked as protected by the security
  system while no profile covers it. Member lists and the UFS view are as
  before.
- **The protocol trace no longer records the argument of `PASS`.** In the output
  of `TRACE DUMP` a `PASS` line reads `PASS ********`.
- **SMP installs `FTPD.LINKLIB` through the DD name `FTPLINK`**, no longer
  through `LINKLIB`, the name that the SMP procedures give to `SYS1.LINKLIB`.
  The data set keeps its name, and the upgrade from 1.3.x with the shipped jobs
  needs no extra step. Keep both statements of those jobs, `HMASMP.LINKLIB` and
  `HMASMP.FTPLINK`. After the upgrade, an SMP job of your own that deletes or
  restores the module needs an `//HMASMP.FTPLINK` statement; to remove FTPD, use
  the job of the 1.4.0 removal guide, not one you saved from an older release.
- In the UFS view, `LIST` shows the owner and the group of a file as numbers
  (uid and gid), not as names.
- The new return codes of UFSD 2.0 have replies of their own, such as
  `550 Operation not permitted` and `450 File is locked`.
- **A VSAM data set can no longer be renamed**
  (`550 Rename fails: <dsn> is a VSAM data set.`). `DELE` and `RMD` of one
  work as before.
- `DELE`, `RMD` and `RNTO` of a data set that another job holds answer
  `550 ... could not be allocated, it may be in use`.
- A renamed data set does not take over the owner and the expiration date that
  were recorded in its old catalog entry.
- A catalog alias stays with its data set when the data set is renamed. It
  cannot stand for an entry of another catalog: renamed to a high level
  qualifier in another catalog, the data set loses its aliases: the reply says
  that not every alias was kept, and `FTPD084W` on the console names them. A
  data set with more than 32 aliases is not renamed.
- A catalog entry whose data set is not on the volume can no longer be renamed
  (`550 ... is not a data set on volume ...`). `DELE` removes such an entry.
- **A data set can no longer be renamed to a name of the form
  `<group>.GnnnnVnn` when that generation data group exists**, also when the
  group has room for another generation. The reply is
  `550 Rename fails: <new> would be a generation of a generation data group.`,
  and nothing is renamed or deleted. It is also refused, with
  `550 Rename fails: cannot tell whether <new> would be a generation.`, when
  FTPD cannot find out whether the group exists. Before, the new name was
  cataloged but not entered into the group. A new name of this form without such
  a group is refused too, with `550 Rename fails: <new> cannot be cataloged.`
- A data set whose catalog entry is for the system residence volume (`******`)
  can be renamed. The new entry names that volume by its serial number, so it no
  longer follows the system residence volume when that gets another serial
  number.
- **Renaming a data set into the master catalog now needs UPDATE on that
  catalog**, as creating a data set there does. Without it the reply is
  `550 Rename fails: <new> cannot be cataloged.` Before, a data set from a user
  catalog was answered `250` there, but was not found under its new name.
- A data set in the master catalog can be renamed to the user's own high level
  qualifier in a user catalog with only READ on the master catalog. Before, the
  reply was `550`.

## 1.3.4 — 2026-11-08

A patch release for 1.3.3, cut from `main`. SMP FMID `TFTP134`, which deletes
`TFTP133`, `TFTP132`, `TFTP131` and `TFTP130`.

**Read this first: a text upload into a spanned data set could lose data in
1.3.0 to 1.3.3.** In FTPD 1.3.0 to 1.3.3 (measured with 1.3.3; earlier releases
were not measured), a text `put` into a data set with record format `VBS`, or
`VB` with a block size smaller than the record length plus 4 (which the C
library opens as spanned), lost the end of every record that crossed a block
boundary, and FTPD still answered `250 Transfer completed successfully.`. The
reply cannot tell you whether a data set is complete.
Upload the file again with 1.3.4. If the file is gone, the records after the
damaged segment can still be read when the data set is read as `RECFM=U`; the
lost end of each record is gone. A binary upload into such a data set failed
with `451` and stored nothing.

### Fixed

- **A text upload into a spanned data set stores every record.** FTPD 1.3.4 is
  linked with LIBC/370 2.29.2 (1.3.0 to 1.3.3: 2.25.1), which writes the
  records of a spanned data set completely. The longest line is the record
  length minus 8 bytes. A longer line is refused with `451`, or cut with
  `SITE TRUNCATE`. Before, the limit was the record length minus 4: a line of
  the record length minus 7 to minus 4 bytes passed the check, and the upload
  failed with `451 Write error on data set after N bytes received ...`.
- **A binary or EBCDIC upload into a spanned data set is accepted.** FTPD cuts
  the bytes into records of the record length minus 8. Before, it cut them into
  records of the record length, and every upload failed with
  `451 Requested action aborted: local error in processing`, also one of
  100 bytes.
- **`LIST JOBnnnnn` names the steps of a job with a procedure differently.**
  `STEPNAME` is the name on the `EXEC` statement of the job, and `PROCSTEP` the
  name of the step inside the procedure; it is empty for a step outside a
  procedure. Before, `STEPNAME` showed the step of the procedure and `PROCSTEP`
  the name of the procedure, and `PROCSTEP` kept its value for the steps after
  it. A script that reads these two columns for jobs with procedures must be
  checked.
- **The check at start writes `FTPD004E` again.** FTPD 1.3.4 is built with a
  newer C runtime, which reports one answer of the security system to a login
  differently from the runtime of 1.3.3. Built with the new runtime, the check
  at start took that report for a refusal and did not write `FTPD004E` where
  1.3.3 did. FTPD now reads the report as an accepted login and writes the two
  lines of `FTPD004E`, as 1.3.3 does; every login is then refused until the
  cause is corrected and FTPD restarted. No released FTPD was affected. Do not
  define the user ID `?FTPDPRB` in the security system; FTPD uses it only for
  this check.

## 1.3.3 — 2026-10-31

A patch release for 1.3.2: fixes only, no new function. It is cut from `main`.
SMP FMID `TFTP133`, which deletes `TFTP132`, `TFTP131` and `TFTP130`: a system
on 1.3.0, 1.3.1 or 1.3.2 installs it directly. A system on 1.2.0 or earlier
installs 1.3.0 first.

**Read this first: the layout of `LIST JOBnnnnn` changes.** In the JES view, the
list of the spool files of a job now has the layout of z/OS. A script that reads
the old layout must be changed (see the first entry under "Fixed"). The list of
the jobs, `LIST` without a job ID, is unchanged.

### Fixed

- **`LIST JOBnnnnn` answers in the layout of z/OS.** In the JES view, `LIST`
  with a job ID answered with a table of its own: no job line, no line of
  dashes, no ID column and no count, and every line began with the job name and
  the job ID. A client that reads the layout of z/OS found no table in it, so
  the Zowe CLI plug-in for z/OS FTP reported `No spool file.` for a job that
  had four. The list now has the job line, a line of dashes, the table with an
  ID column and, as its last line, the number of files:

  ```
  JOBNAME  JOBID    OWNER    STATUS CLASS
  PAYROLL  JOB00038 ALICE    OUTPUT  A   RC=0000
  --------
          ID  STEPNAME PROCSTEP C DDNAME   BYTE-COUNT
          001 JES2              H JESMSGLG        931
          002 JES2              H JESJCL          810
          003 JES2              H JESYSMSG       3192
          004 STEP1             H SYSPRINT        484
          005 STEP1             H SYSUT2           80
  5 spool files
  ```

  The ID is the number that `RETR` takes after the point
  (`RETR JOB00038.3`), counted from 1 and printed with three digits. The list
  shows the files that `RETR` can send and no others, so the input files of the
  job (`JESJCLIN`, `JESINTXT` and the `SYSIN` data) are gone from it and it has
  fewer lines than before. The files that JES2 wrote itself have the step
  `JES2`. A job without such a file (still in the input queue, or its output
  purged) gets the header and the job line alone. The last line says `files`
  also for one file. `RETR` is unchanged. (#370)

- **The Zowe CLI plug-in for z/OS FTP works without a JESSPOOL profile.** The
  plug-in sends `SITE JESOWNER=*` before every job access, and FTPD answered
  `501 JESOWNER is not permitted` to a user who had no right to read the jobs
  of all users. The plug-in stopped at that reply, so without a profile of the
  class `JESSPOOL` (and on a RAKF that has no such class, where the profile
  cannot be defined) a user could not list or read the spool files of their own
  job. `SITE JESOWNER=*`, and `SITE JESOWNER=` followed by the ID of another
  user, are now answered `200` with a line that says the user may not filter on
  that owner, as z/OS FTP does, and the filter stays at the user's own ID. A
  script that took the `501` as the sign of a missing right must read the text
  of the `200` instead. A value that is not a user ID (a pattern such as
  `ABC*`, more than eight characters, a character other than a letter, a
  digit, `$`, `#` or `@`) is still answered `501`. The jobs of other users stay
  hidden in `LIST`, `RETR` and `DELE` as before, because each job is checked on
  its own, whatever the filter says. A user who has the right to read the jobs
  gets the filter as before. (#398)

- **A comment card is no longer taken for the JOB statement.** When a job is
  submitted in the JES view, FTPD adds `NOTIFY`, `USER` and `PASSWORD` behind
  the JOB statement. It found the statement as the first card with the word JOB
  between blanks, so a comment card such as `//* RUN THE JOB NOW` before the
  real JOB statement was taken for it. The three operands went behind the
  comment, the real JOB statement got none, and the job ran without an owner
  instead of under the identity of the user. FTPD now takes a card for the JOB
  statement only if it starts with `//`, has a name of one to eight characters
  (letters, digits, `@`, `#`, `$`), one or more blanks, and the operation `JOB`
  followed by a blank or the end of the card. A card without a name is not a
  JOB statement. Comment cards and any other card before it are passed on to
  JES unchanged. Only the first JOB statement of a stream gets the operands; a
  later JOB card is passed on as it is. (#277)

- **`USER` and `PASSWORD` go on the JOB statement, or the job is refused.** When
  a job is submitted in the JES view, FTPD puts `USER` and `PASSWORD` on
  continuation cards behind the JOB statement, and `NOTIFY=DUMMY` as well when
  the statement has no `NOTIFY` of its own. It took the last card of the JOB
  statement from the last non-blank character of a card alone and put the
  comma that continues the statement there, and only if the card was shorter
  than 71 characters. Three shapes of input put the cards behind a card that
  is not part of the statement. A comment behind the operands, as in
  `//J JOB (A),'T',CLASS=A   NOTE, MORE`, got the comma behind its last
  word, so the comma stood in the comment and continued nothing. A comment
  that ended in a comma (`NOTE,`) was taken for a continuation, so the cards
  went behind the card that followed. A JOB card that reached column 71 had
  no room for the comma. The cards were then statements of their own. The job
  ended with a JCL error, had no owner, and the `PASSWORD=` card stood in its
  JCL listing in the spool.

  FTPD now ends the statement as JCL does. The operand field ends at the first
  blank outside a quoted string. Only a comma as the last character of
  the operand field continues the statement, and a comment card between
  continuation cards does not end it. The comma goes directly behind the
  operand field, and the cards that follow it are the credentials. FTPD holds
  the cards of the statement back until its end is known. When the statement
  cannot take the credentials, no card of it is put to JES2, the job is not
  submitted, and the answer is

  ```
  550 JOB statement cannot be continued with the credentials; job not submitted
  ```

  That is the case when the operand field ends in column 71 or beyond (no room
  for the comma), when a card ends inside a quoted string, when a parenthesis
  is still open at the end of the operand field (a blank inside the parentheses
  ends the field), when the card after a comma is not a continuation card
  (`//`, a blank, and operands that begin at column 16 at the latest), when the
  stream ends inside the statement, and when the statement has more than 16
  cards. For a refused statement the password is never written to the spool.
  A comma in the comment field and a comment card between continuation cards
  are submitted with the credentials on the JOB statement. (#383, #386)

- **`PASV` and `EPSV` go on with the next port when a session lost the race for
  one.** FTPD walks the range of `PASVPORTS` and takes the first port that
  `bind()` accepts, and calls `listen()` on it afterwards. When several
  sessions asked for a passive port at the same moment, two of them could be
  handed the same port; the second `listen()` failed with `EADDRINUSE`, and the
  session was answered `425 Cannot open passive connection` although the range
  had free ports. FTPD wrote `ftpd_data_pasv: listen() failed, errno=48` to the
  log for each. A `listen()` that fails with `EADDRINUSE` now counts as a port
  that is taken, like a failed `bind()`: FTPD closes the socket and tries the
  next port. `425` comes only when the whole range is in use, and any other
  `listen()` error still ends the walk at once. (#315)

- **`RETR` from UFS no longer answers `226` for a file that was not sent to the
  end.** The server loop ended at the first read that returned no data, and
  that is the result of the end of the file and of a failed read alike, so a
  read error was answered `226 Transfer complete` and a client kept a
  truncated file as a complete one. A send that failed on the data connection
  was answered `226` too. FTPD now asks the file handle whether the read
  failed. A read error is answered
  `451 Read error on the server after N bytes: transfer is incomplete.`, and a
  lost data connection `426 Connection closed; transfer aborted after N bytes.`
  (when both happened, `426`). A transfer that fails is not counted in the
  number of transfers of the session. FTPD writes a line to the log for each:
  `RETR: read failed on PATH after N bytes sent (rc=N)` or
  `RETR: data connection failed on PATH after N bytes`. (#313)

- **A burst of connections is greeted.** The listener takes the waiting
  connections once each second, and it asked the host for a queue of 10 for
  them. A burst of more clients than that lost some of them: the client's
  connect succeeded, and the `220` came late or not at all. FTPD now asks for
  128. Above `MAXSESSIONS`, the rest is still closed at once without a reply.
  The 128 is a request: the host limits the queue with a limit of its own.
  (#327)

- **A login is refused when the ACEE does not belong to the user who logged
  in.** After the security system had accepted a login, FTPD took the result
  for granted. FTPD now compares the user of the returned ACEE with the user ID
  of the login and answers `530 Login incorrect.` when they differ. The login
  is logged as a warning and counts as a failed attempt. The ACEE of FTPD's own
  started task is never released.

- **FTPD checks the security system once at start.** An authorized FTPD (see
  `FTPD008I`) logs in once with a user ID and a password that cannot be valid.
  A refusal is the expected answer and changes nothing, except that the
  security system writes one line for the refused login to the console. When
  the login is accepted instead, FTPD writes the new message `FTPD004E` (two
  lines) to the console and answers every login with `530 Login not possible:
  the security check of this server is not working. Ask the administrator to
  check the FTPD004E console message.` FTPD stays up. The check is made only at
  start: after the cause is corrected, restart FTPD. There is no setting for it.

## 1.3.2 — 2026-10-28

A patch release for 1.3.x: fixes only, no new function. It is a drop-in
replacement for 1.3.1. SMP FMID `TFTP132`, which deletes `TFTP131`.

### Fixed

- **`LIST` and `NLST` read the catalog at the level of the name you give.**
  `LIST 'SYS2.PROCLIB'` or `NLST 'SYS2.**'` returned nothing unless the working
  directory was `SYS2`: the catalog was read at the level of the working
  directory and the name only filtered that result, so a data set outside the
  working directory could never be in it. A client that sends absolute names
  without a `CWD` first now gets them listed. The level is the qualifiers in
  front of the first wildcard qualifier, or the parent level for a name without
  a wildcard; a pattern that starts with a wildcard keeps the working
  directory. A level that is not a plain data set name (one with a `(` or a
  quote in it) is not used. (#331)
- **The run time of the data set name match is bounded.** A pattern with
  several `**` between literal qualifiers tried the rest of the pattern at
  every qualifier boundary, and the number of tries was not limited, so such a
  pattern against a name with many qualifiers could keep a session busy for a
  long time (millions of tries for a 22-qualifier name). The match now
  gives up with "no match" after 10000 tries. Results are the same wherever the
  old matcher finished within that limit, and consecutive `**` in a pattern
  count as one. (#337)
- **A listing that shows nothing answers `550`.** `LIST` and `NLST` of a name
  or pattern that matched no data set sent `150`, an empty list and `226`, and
  a client that waits for at least one line hung. The matches are now counted
  before the data connection is opened, and none is answered
  `550 No data sets found.`, for a pattern, a name and an empty level alike.
  (#344)
- **A `**` that is not a qualifier of its own is refused.** `**ASM`,
  `SYS1.**NOTHERE` and `SYS1.A**` are answered with
  `501 ** must be preceded and followed by a period or blank`, the text z/OS
  FTP gives; a run of three or more `*` is refused the same way. They used to
  match like a single `*` with a wider reach, so `**ASM` found the data set
  `ASM`. `**`, `**.ASM`, `SYS1.**.ASM` and `**.**` are accepted as before.
  (#344)
- **A parenthesis in a data set name is checked to the end of the name.** The
  check stopped reading at the first `(`, so what followed was never looked at
  in `CWD`, in the arguments of `LIST` and `NLST`, or in the member of `DELE`,
  `RNFR`, `RNTO` and the transfer commands. A member now has to be exactly
  `(NAME)` at the end of the name, spelled with the characters a qualifier may
  hold; anything else is refused with `501`. `LIST` and `NLST` accept a member
  only in the form `DSN(pattern)`. (#335)
- **`CWD`, `MKD` and `RMD` refuse a name with a member.** These commands act on
  a data set as a whole. `RMD 'DSN(MEMBER)'` used to ask the security product
  about a name no profile can cover. On some systems it then deleted the member
  and answered `250`; on others it was answered `550` and deleted nothing. All
  three now answer `501` before the security product, the catalog or IDCAMS are
  asked, so the access check only ever sees the data set name. (#339)
- **IDCAMS commands no longer depend on the name.** The command text is passed
  to the IDCAMS call as an argument, not as the format string, so a `%` in a
  name cannot be read as a format directive. (#339)

### Upgrade

Install it like any other release: the install job receives, applies and
accepts `TFTP132`, and the `DELETE` operand removes `TFTP131` and its load
module. A system that still carries `TFTP130` (it skipped 1.3.1) installs 1.3.1
first. The data set names carry no version and the configuration is unchanged,
so the procedure and the parameter member stay as they are. Stop the started
task before the install replaces the load library.
