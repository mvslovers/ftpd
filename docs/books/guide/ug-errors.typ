#import "../bookmaster/bookmaster.typ": *

= Typical Errors and What They Mean <ug-errors>

#idx("errors")#idx("reply codes", "errors")
Every task chapter of this book shows the errors that belong to its task. This
chapter collects the ones that a user meets most often, says what each one
means, and sends the reader to the section that has the session. A reply that
is not here is in "Reply Codes" in the _FTPD Reference_. How to read the first
digit of a code is in @ug-first-replies.

== Names and the Working Directory <ug-errors-names>

#idx("name", "errors")
The most common cause of a #cmd("550") is a name that FTPD read in another way
than the reader meant. An unquoted name is a name below the working directory,
and a name in single quotes is a full name (@ug-data-names). The session shows
the replies to names that do not exist, to names that are not valid, and to a
working directory that does not exist:

#screen(raw(read("../ex/ug-data/d-errors.txt"), block: true))

- *#cmd("550 Data set IBMUSER.NOSUCH not found"):* the first #cmd("get") had no
  quotes, so FTPD put the working directory in front of the name. The reply
  names the data set that it looked for. When this is not the one the reader
  meant, the working directory or the quotes are wrong. The second #cmd("get")
  had the full name in quotes, and the data set is not there.
- *#cmd("501 A qualifier in \"TE*\" contains an invalid character"):* a name
  that is a pattern cannot be fetched. A #cmd("*") is a pattern character only
  for a list and for #cmd("mget") (@ug-data-list).
- *#cmd("501 Invalid data set name ..."):* the name has a character that a data
  set name cannot have, or a member in parentheses that is not exactly
  #cmd("(NAME)") at the end of the name, such as #cmd("'DSN(A'") or
  #cmd("'DSN(A)X'"). The same reply answers a #cmd("cd"), #cmd("mkdir") or
  #cmd("rmdir") to a name with a parenthesis (@ug-data-parens). *#cmd("501 Invalid dataset name"):* the whole
  name is longer than 44 characters, or no member name is left.
- *#cmd("250 \"IBMUSER.NOSUCH.\" is the working directory name prefix."):* a
  #cmd("cd") to a prefix that is not cataloged works. FTPD does not check the
  prefix. The first command that uses it gets the reply, here
  #cmd("550 No data sets found.") for #cmd("ls").

== A Command Line That Is Too Long <ug-errors-line>

#idx("command line", "too long")#idx("500", "command line too long")
FTPD reads one command line at a time. A line holds at most 510 bytes, the
command word and the blank included. FTPD does not run a longer line. It
throws the whole line away and answers it with one
#cmd("500 Command line too long"). The session stays open, and the next
command works. This is the same before and after the login.

The session sends the longest line that FTPD takes, and then two lines that are
one byte too long. #cmd("quote") sends the text after it as one line
(@ug-site-case). #cmd("NOOP") does nothing. In the listing, a bracket such as
#cmd("[505 x]") stands for that many letters #cmd("x")\; the script that typed
the session wrote them out.

#screen(raw(read("../ex/ug-errors/e-longline.txt"), block: true))

The first line is #cmd("NOOP") and a blank and 505 letters, 510 bytes, and
FTPD takes it with #cmd("200 OK"). The second line has 511 bytes and gets the
#cmd("500"). The third line also has 511 bytes before its last four letters,
which are the command #cmd("QUIT"). FTPD does not run them: the connection
stays open, and #cmd("pwd") works. FTPD 1.3.4 and earlier cut a long line at
511 bytes and read the rest as the next command, so this line would have ended
the session.

A client that builds its command lines from a long name or a long pattern
meets the limit. Shorten the name or work in the directory above it. A data
set name has 44 characters at most (@ug-errors-names).

== Errors by Task <ug-errors-table>

The tables name the reply, the cause, and what the reader does about it. The
last column is the section with the session.

#tab(caption: [Errors when logging in])[
  #table(columns: (1.8in, 1fr, 1.5in),
    [Reply], [Cause and remedy], [Section],
    [#cmd("530 Login incorrect.")],
      [The user ID or the password is wrong. The reply is the same for an
      unknown user ID. Type #cmd("user") again. The third failed attempt ends
      the connection.], [@ug-first-fail],
    [#cmd("530 Not authorized for FTP access.")],
      [The password is right, but the user ID may not use FTP. Ask the
      administrator.], [@ug-first-fail],
    [#cmd("530 Login not possible: the security check of this server is not working. Ask the administrator to check the FTPD004E console message.")],
      [Not your user ID or password. The security check of the server at its
      start failed, and nobody can log in. The administrator has to correct
      the security tables and restart FTPD.], [@ug-security-check],
    [#cmd("530 Not logged in.")],
      [The command needs a login. Log in first.], [@ug-first-fail],
    [#cmd("421 Idle timeout, closing connection")],
      [The client sent nothing for the idle time (300 seconds by default).
      Connect again.], [@ug-first-leave],
    [#cmd("421 Service not available ...")],
      [FTPD is shutting down, or has no storage for the session. Try again
      later or ask the operator.], [@ug-ops-ses],
  )
]

#tab(caption: [Errors when reading and listing data sets])[
  #table(columns: (1.8in, 1fr, 1.5in),
    [Reply], [Cause and remedy], [Section],
    [#cmd("550 Data set NAME not found")],
      [The data set is not cataloged under that name. Check the working
      directory and the quotes. The reply also comes when the volume of the
      user catalog is not mounted.], [@ug-errors-names, @ug-data-usercat],
    [No reply, and the console shows #cmd("IEF238D FTPD")],
      [The volume of a user catalog is not mounted. Ask the operator to answer
      the request.], [@ug-data-usercat],
    [#cmd("550 Request nonexistent member NAME(MEMBER) to be sent.")],
      [The partitioned data set has no such member. List it first.],
      [@ug-data-pds],
    [#cmd("550 No data sets found.")],
      [No data set fits the name or the pattern, or you may read none of those
      that fit, or nothing is cataloged below
      the working directory, or the partitioned data set has no member that
      fits. The members of a partitioned data set on a volume that is not
      mounted get this reply too. There is no empty list behind it: FTPD answers
      before it opens the data connection.],
      [@ug-data-list-none, @ug-data-list-filter, @ug-data-volume],
    [#cmd("550 NAME is on a volume that is not mounted.")],
      [The data set is cataloged on a volume that is not mounted or whose device
      is offline. Ask the operator to mount the volume, then send the command
      again. The same reply answers #cmd("put"), #cmd("append"),
      #cmd("delete"), #cmd("rmdir") and #cmd("rename").], [@ug-data-volume],
    [#cmd("501 ** must be preceded and followed by a period or blank")],
      [A #cmd("**") of the pattern is not a qualifier of its own, as in
      #cmd("**ASM") or #cmd("SYS2.A**"), or three or more #cmd("*") stand in
      a row. Put the #cmd("**") between periods.], [@ug-data-list-none],
    [#cmd("451 Insufficient storage to list ...")],
      [The started task is out of storage. Ask the operator to raise the
      region.], [@ug-data-list],
    [#cmd("451 Cannot read the catalog for ...")],
      [FTPD cannot read the catalog of the level, for example because the user
      catalog cannot be opened. The level is not empty. Tell the administrator:
      the log of FTPD (#cmd("STDOUT")) shows the return code.],
      [@ug-data-list-catalog],
    [#cmd("451 Transfer aborted: FTPD is shutting down.")],
      [FTPD was stopped while it searched the catalog, before it had sent
      anything of the list. Ask again after the restart.],
      [@ug-data-list-catalog],
    [#cmd("426 Transfer aborted: data connection lost ...")],
      [The connection broke during the transfer, or FTPD was stopped
      (#cmd("FTPD is shutting down")). What the client has is incomplete. Start
      again.], [@ug-data-retr],
  )
]

#tab(caption: [Errors when writing data sets])[
  #table(columns: (1.8in, 1fr, 1.5in),
    [Reply], [Cause and remedy], [Section],
    [#cmd("426 Transfer aborted, ... was not kept.") or #cmd("... is incomplete.")],
      [The upload did not arrive whole: the data connection failed, the client
      sent nothing for 60 seconds, or FTPD was stopped. Send the file again.],
      [@ug-data-cut],
    [#cmd("450 NAME is being changed by another request ...")],
      [Another upload is writing the data set, and it did not end within 10
      seconds. Nothing was changed. Send the command again when the other upload
      has ended.], [@ug-data-busy],
    [#cmd("450 FTPD is stopping, nothing was changed in NAME.")],
      [The command waited for the data set when FTPD was stopped. Send it again
      after the restart.], [@ug-data-busy],
    [#cmd("451 Cannot lock NAME ...") or
      #cmd("451 Cannot tell which data set NAME is ...")],
      [FTPD could not take the data set for this command. Nothing was changed.
      Tell the administrator: the log of FTPD (#cmd("STDOUT")) shows the
      reason.], [_FTPD Reference_, "One Writer for a Data Set"],
    [#cmd("425 Cannot open data connection")],
      [FTPD could not open the data connection, and nothing was written. In
      passive mode the client has to reach the port that FTPD named, in active
      mode FTPD has to reach the client. A firewall or NAT between them is a
      common cause.], [_FTPD Reference_, "The 425 Reply"],
    [#cmd("552 Requested file action aborted: out of space ...")],
      [The allocation was too small. Allocate more with #cmd("site primary"),
      #cmd("site secondary") and #cmd("site cylinders"). A retry with the same
      allocation fails again.], [@ug-data-space],
    [#cmd("552 ... the directory of the PDS is most likely full ...")],
      [The partitioned data set has no room for another member. Create a new
      one with more directory blocks and copy the members.],
      [@ug-data-dirfull],
    [#cmd("451 File transfer failed. File contains records that are longer than the LRECL ...")],
      [A text line is longer than the record length of the data set. Change the
      record length with #cmd("site lrecl"), or let FTPD cut the lines with
      #cmd("site truncate").], [@ug-data-long],
    [#cmd("451 Write error on data set after N bytes received ...")],
      [Any other write error. The data set is incomplete.], [@ug-data-space],
    [#cmd("550 Access denied to NAME")],
      [RAKF does not allow the access. To write into a data set that exists
      needs UPDATE. To create one needs ALTER. A name that no profile covers is
      refused when you create it, and, for a data set that is RACF indicated,
      when FTPD has to open it, unless its first qualifier is your user ID.],
      [@ug-security-dsn],
    [#cmd("550 Cannot allocate dataset NAME") or #cmd("550 Cannot create NAME")],
      [MVS did not create the data set. One cause: the first qualifier has no
      alias, and you have no UPDATE on the master catalog. The console then
      shows #cmd("RAKF000A") with that catalog. Ask the administrator for an
      alias for the qualifier. For #cmd("put") and #cmd("append") the reply
      follows the #cmd("125").], [@ug-security-dsn, @ug-data-stor],
    [#cmd("550 NAME is retained until DATE ... and is not opened for writing before then.")],
      [The data set has not reached its expiration date and is not written into.
      Delete the data set as a whole, or store under another name.],
      [@ug-data-retained],
    [#cmd("550 APPE needs a sequential data set or a new member")],
      [#cmd("append") to a partitioned data set without a member. Name the
      member.], [@ug-data-manage],
    [#cmd("550 APPE cannot append to the existing member ...")],
      [A member cannot be extended. Fetch it, join the parts, and #cmd("put")
      the whole.], [@ug-data-manage],
    [#cmd("550 DELE fails: NAME does not exist.")],
      [There is no data set of that name below the working directory. Quote the
      full name.], [@ug-data-manage],
  )
]

#tab(caption: [Errors when renaming and deleting data sets])[
  #table(columns: (1.8in, 1fr, 1.5in),
    [Reply], [Cause and remedy], [Section],
    [#cmd("450 NAME is being changed by another request ...")],
      [#cmd("delete") or #cmd("rename") of a member while an upload writes the
      partitioned data set. Send the command again when the upload has ended.],
      [@ug-data-busy],
    [#cmd("550 ... could not be allocated ... in use.")],
      [#cmd("delete"), #cmd("rmdir") or #cmd("rename") of a data set that
      another job holds, as a rule. Try again when it is free.],
      [@ug-data-manage],
    [#cmd("550 NAME is retained until DATE ... and is not opened for writing before then.")],
      [#cmd("delete") or #cmd("rename") of a member in a partitioned data set
      whose expiration date has not come. The member is unchanged. Wait for the
      date, or delete the data set as a whole if its members are not needed.], [@ug-data-retained],
    [#cmd("550 Rename fails: NAME does not exist.")],
      [The data set is no longer cataloged, for example because it was deleted
      after the client named it. Check the name with #cmd("dir").],
      [@ug-data-rename],
    [#cmd("550 Rename fails: NAME is a VSAM data set.")],
      [A VSAM data set cannot be renamed.], [@ug-data-rename],
    [#cmd("550 Rename fails: NAME is a generation of a generation data group.")],
      [A generation cannot be renamed.], [@ug-data-rename],
    [#cmd("550 Rename fails: NEW would be a generation of a generation data group.")],
      [The new name has the form of a generation, and the group exists. Choose
      another name.], [@ug-data-rename],
    [#cmd("550 Rename fails: cannot tell whether NEW would be a generation.")],
      [FTPD could not find out whether the group exists. Choose a name of
      another form.], [@ug-data-rename],
    [#cmd("550 Rename fails: NAME is on too many volumes.")],
      [The data set is on more than 20 volumes. FTPD does not rename such a
      data set.], [_FTPD Reference_, "Renaming a Data Set"],
    [#cmd("550 Rename fails: the catalog entry of NAME cannot be listed.")],
      [FTPD could not read the catalog entry, and nothing is renamed. Try
      again. If the reply comes back, tell the administrator: the log of FTPD
      (#cmd("STDOUT")) shows the return code of #cmd("LISTCAT").],
      [_FTPD Reference_, "Renaming a Data Set"],
    [#cmd("550 Rename fails: NEW cannot be cataloged.")],
      [The new name has the form of a generation and there is no such group, or
      it belongs into the master catalog and you have no UPDATE on that
      catalog, or the catalog refused it for another reason.],
      [@ug-data-rename],
    [#cmd("550 Rename fails: NAME is not a data set on volume VOL.")],
      [The catalog names a volume that does not hold a data set of this name, or
      the name is a catalog alias. #cmd("delete") removes the entry, or the
      alias. To rename the data set of an alias, give its own name.],
      [@ug-data-rename],
    [#cmd("550 Rename fails: NEW already exists on volume VOL.")],
      [The volume holds a data set of the new name that is not cataloged.
      Choose another name.], [@ug-data-rename],
    [#cmd("550 Rename fails: NAME is a catalog alias.")],
      [Rename the data set, not its alias.], [@ug-data-rename],
    [#cmd("550 Rename fails: NAME has more than 32 aliases.")],
      [FTPD does not rename such a data set.], [@ug-data-rename],
    [#cmd("550 Rename of OLD to NEW failed on volume VOL.")],
      [The rename on the volume failed, and the data set keeps its old name. Tell
      the administrator: the log of FTPD shows the return code, and
      #cmd("FTPD083W") on the console means that a catalog entry of the new
      name is left.], [_FTPD Reference_, "Renaming a Data Set"],
    [#cmd("550 Rename of OLD to NEW failed part way; both names are cataloged.")],
      [The data set has volumes under both names. Tell the operator
      (#cmd("FTPD078W")).], [_FTPD Reference_, "Renaming a Data Set"],
    [#cmd("250 OLD renamed to NEW; OLD is still cataloged.")],
      [The rename worked, but the old catalog entry is left. Ask the
      administrator to remove it (#cmd("FTPD079W")).],
      [_FTPD Reference_, "Renaming a Data Set"],
    [#cmd("250 OLD renamed to NEW; not every alias of it was kept.")],
      [The rename worked. Ask the administrator to define the aliases again; the
      console names them (#cmd("FTPD084W")).], [@ug-data-rename],
  )
]

#tab(caption: [Errors in the JES and UFS views])[
  #table(columns: (1.8in, 1fr, 1.5in),
    [Reply], [Cause and remedy], [Section],
    [#cmd("501 Invalid job ID")],
      [#cmd("get") or #cmd("delete") with an ID that is not #cmd("JOB"),
      #cmd("STC") or #cmd("TSU") and five digits. A pattern such as
      #cmd("JOB*") is one case, and so is an ID with a point after
      #cmd("delete"). Type the ID as #cmd("dir") shows it.], [@ug-jes-badid],
    [#cmd("550 Jobid JOBnnnnn not found for JESJOBNAME=..., JESSTATUS=..., JESOWNER=...")],
      [The ID has the right form, but JES2 does not know the job, the filter
      #cmd("JESSTATUS") excludes it, or the job belongs to another user and no
      profile of the class #cmd("JESSPOOL") lets you see it. #cmd("dir") with a
      pattern gets it too. The reply does not say which. Check the ID with
      #cmd("dir") and set the status back to #cmd("all").],
      [@ug-jes-output, @ug-jes-others],
    [#cmd("550 No JOB statement found; job not submitted")],
      [The file you stored in the JES view has no card that JES2 takes for a
      JOB statement: it is empty, holds only comment or control cards, has no
      JOB statement, or is ASCII JCL sent in binary mode. No job starts.
      Correct the file and send it as text.], [@ug-jes-nojob],
    [#cmd("550 JOB statement cannot be continued with the credentials; job not submitted")],
      [The JOB statement of the job you stored has no room for the comma that
      binds #cmd("USER=") and #cmd("PASSWORD="): the card runs to column 71, a
      card ends in a comma and no continuation follows, the stream ends inside
      the statement, a card ends inside a quoted string, a parenthesis is still
      open at the end of the operand field, or the statement has more than 16
      cards. No job starts.
      Shorten the card or continue the operand field on the next card.],
      [@ug-jes-credentials],
    [#cmd("550 Access denied - cannot cancel JOBnnnnn")],
      [#cmd("delete") of a job of another user that you may read but not
      update. Ask the administrator for the right.], [@ug-jes-others],
    [#cmd("200-User X is not authorized to filter on JESOWNER, JESOWNER remains X")],
      [#cmd("site jesowner") named another user or #cmd("*") without the right to
      read their jobs. The reply ends with #cmd("200 SITE command was accepted"),
      so a client goes on. The value is not repeated, and the filter stays as
      it was: the user sees the own jobs.], [@ug-jes-list, @ug-jes-others],
    [#cmd("501 JESOWNER is not permitted")],
      [The value of #cmd("site jesowner") is a pattern, longer than eight
      characters or has a character that is not allowed. The value is not
      repeated, and the filter stays as it was.], [@ug-jes-list],
    [#cmd("550 Spool file n not found for Jobid ...")],
      [The number after the point is past the output files of the job. The reply
      says how many there are.], [@ug-jes-output],
    [#cmd("426 Transfer aborted, ... the job being received ...") or
      #cmd("... nothing of it was submitted.")],
      [The #cmd("put") of a job was cut off, also because the client sent nothing
      for 60 seconds. Unless the text says that the job
      may run, the half job does not start. Look at the list of jobs, then send
      the file again.], [@ug-jes-submit],
    [#cmd("451 Unable to open JES checkpoint")],
      [FTPD cannot read the JES2 checkpoint. Ask the operator.],
      [@ug-jes],
    [#cmd("550 UFS service not available")],
      [UFSD does not answer: it is stopped, or of another release. Ask the
      operator.], [@ug-ufs, @ug-ufs-refused],
    [#cmd("550 UFS access refused ...")],
      [UFSD would not give the UFS session the user ID of the user. The text
      after the colon says why. Ask the administrator of UFSD.],
      [@ug-ufs-refused],
    [#cmd("550 Permission denied") (UFS view)],
      [UFSD does not permit the command for your user ID: the owner of the mount
      or the permissions of the directory or file. Ask the administrator of
      UFSD. For #cmd("put") the reply follows the #cmd("150").], [@ug-ufs-perm],
    [#cmd("450 File is locked")],
      [Another open file holds a lock on the UFS file. Try again later.],
      [@ug-ufs-errors],
    [#cmd("550 File or directory not found")],
      [The UFS path does not exist.], [@ug-ufs-manage],
    [#cmd("502 Rename not supported for UFS")],
      [A file cannot be renamed in UFS. Copy it and delete the old one.],
      [@ug-ufs-manage],
    [#cmd("552 No inodes available")],
      [The UFS file system has no free inode. A retry gets the same answer. Ask the
      administrator.], [@ug-ufs-errors],
    [#cmd("451 Read error on the server after N bytes: transfer is incomplete.")],
      [#cmd("get") of a UFS file stopped: the read failed. The local file is
      incomplete. Fetch it again.], [@ug-ufs-read-errors],
    [#cmd("426 Transfer aborted: data connection lost after N bytes.")],
      [#cmd("get") of a UFS file stopped: the data connection broke, or FTPD was
      stopped. The local file is incomplete. Fetch it again.],
      [@ug-ufs-read-errors],
  )
]

#tab(caption: [Errors with SITE and the client])[
  #table(columns: (1.8in, 1fr, 1.5in),
    [Reply or symptom], [Cause and remedy], [Section],
    [#cmd("200-...; keeping the current value")],
      [A value of #cmd("site") is wrong. The reply is a #cmd("200") whose first
      line names the problem. The other values of the same command are
      applied.], [@ug-site-form],
    [#cmd("501 ...")],
      [The server refuses the value of #cmd("site"), for example a retention
      period above #cmd("MAXRETPD"), #cmd("rdw"), a #cmd("DCBDSN") that is not
      cataloged. The first line says which value and why, except for a
      #cmd("jesowner") that is no owner: its text is always
      #cmd("JESOWNER is not permitted").],
      [@ug-site-form],
    [#cmd("500 Command line too long")],
      [The command line has more than 510 bytes. FTPD ran nothing of it. Send a
      shorter line.], [@ug-errors-line],
    [#cmd("?Invalid command.")],
      [Not a reply of FTPD. In #cmd("tnftp") the command is #cmd("site") in lower
      case.], [@ug-site-case],
    [Login works, then the transfer hangs or fails],
      [The client cannot reach the passive port that FTPD named. A firewall
      has to let the ports of #cmd("PASVPORTS") through.], [@ug-first-client],
  )
]
