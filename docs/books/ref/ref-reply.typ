#import "../bookmaster/bookmaster.typ": *

= Reply Codes <ref-reply>

#idx("reply codes")
Every FTP reply starts with a three-digit code. The first digit says whether
the command worked (2), needs more (1 or 3), failed for now (4) or failed for
good (5). A reply of several lines has a hyphen after the code in all lines but
the last, as in #cmd("250-It is known to JES as JOB00042") followed by
#cmd("250 Transfer completed successfully."). A client must read to the last
line.
A reply line holds at most 509 characters, the three digits of the code
included\; FTPD cuts a longer line there and ends it with CR LF like any other.

The text of a reply is meant for people. A client should act on the code. The
texts that this book quotes are the ones of FTPD 1.4.0.

== Codes That FTPD Sends <ref-reply-list>

#tab(caption: [Reply codes of FTPD])[
  #table(columns: (0.55in, 1fr),
    [Code], [Meaning and where it occurs],
    [#cmd("125")], [The transfer is announced: the start of #cmd("RETR"),
      #cmd("STOR") and #cmd("APPE") for data sets, of job submission, and of job
      lists and spool output. FTPD opens the data connection after it, so a
      #cmd("425") can still follow, and on #cmd("STOR") and #cmd("APPE") a
      #cmd("550") too.],
    [#cmd("150")], [The transfer is announced, in the UFS view and for a
      listing of data sets or members. FTPD opens the data connection after
      it, so a #cmd("425") can
      still follow, and on #cmd("STOR") in UFS an error of the file
      (@ref-reply-ufs).],
    [#cmd("200")], [The command is accepted. #cmd("SITE") also uses it with a
      second line to name a problem with a word of the command
      (@ref-site-reply).],
    [#cmd("202")], [Nothing to do: bare #cmd("SITE"), and #cmd("OPTS").],
    [#cmd("211")], [The reply to #cmd("STAT") and #cmd("FEAT").],
    [#cmd("213")], [The size or the time of a UFS file.],
    [#cmd("214")], [The reply to #cmd("HELP").],
    [#cmd("215")], [The reply to #cmd("SYST").],
    [#cmd("220")], [The connection is ready. The text is the parameter
      #cmd("BANNER").],
    [#cmd("221")], [The reply to #cmd("QUIT").],
    [#cmd("226")], [The transfer is complete (a #cmd("RETR") from UFS that
      failed to read or to send gets #cmd("451") or #cmd("426") instead), or #cmd("ABOR") has closed the
      data connection.],
    [#cmd("227"), #cmd("229")], [The address and the port for passive mode
      (#cmd("PASV"), #cmd("EPSV")).],
    [#cmd("230")], [The user is logged in.],
    [#cmd("250")], [The command is done: #cmd("CWD"), #cmd("DELE"),
      #cmd("RMD"), #cmd("STRU"), a transfer of a data set, the end of a job
      list.],
    [#cmd("257")], [The reply to #cmd("PWD") and #cmd("MKD").],
    [#cmd("331")], [The user ID is accepted; send the password.],
    [#cmd("350")], [#cmd("RNFR"): the name is accepted.],
    [#cmd("421")], [FTPD closes the connection. Either the session was idle
      for #cmd("IDLETIMEOUT") seconds: #cmd("421 Idle timeout, closing connection"),
      or the worker pool refused the new session: #cmd("421 Service not available, closing control connection").],
    [#cmd("425")], [FTPD cannot open the data connection (@ref-reply-425).],
    [#cmd("426")], [A transfer was cut off: the data connection failed, an
      upload sent nothing for 60 seconds, or FTPD is shutting down. See
      @ref-reply-426.],
    [#cmd("450")], [The data set or the file is in use, and a retry may work
      (@ref-reply-450).],
    [#cmd("451")], [Local error. FTPD could not do the work, and a retry may
      work. See @ref-reply-451.],
    [#cmd("452")], [UFS only: no space on the device for a command other than
      the write of a file. A retry later may work.],
    [#cmd("500")], [The command is unknown, or not available in the current
      state of the session (@ref-cmd). #cmd("500 Command line too long") is the
      reply to a line of more than 510 bytes (@ref-cmd-line).],
    [#cmd("501")], [A parameter is missing or wrong (@ref-reply-501).],
    [#cmd("502")], [The command does not exist for this view: #cmd("SIZE") and
      #cmd("MDTM") for data sets, #cmd("APPE") and #cmd("RNTO") for UFS.],
    [#cmd("503")], [#cmd("RNTO") without a #cmd("RNFR") just before, in the MVS
      view: #cmd("503 RNFR not received.")],
    [#cmd("504")], [A parameter is not supported: #cmd("AUTH"),
      #cmd("MODE"), #cmd("STRU"), #cmd("TYPE E"), #cmd("PROT").],
    [#cmd("522")], [#cmd("EPRT") is not supported.],
    [#cmd("530")], [Not logged in, or the login failed (@ref-reply-530).],
    [#cmd("550")], [The action did not happen: the name does not exist, access
      is denied (in UFS also: the session got no UFS access, @ref-reply-ufs), the name exists already, the data set is under retention
      (@ref-site-retained), a data set listing shows nothing
      (#cmd("550 No data sets found.")), the volume of a data set is not mounted
      (@ref-cmd-volume), a rename is refused (@ref-cmd-rename), a binary or
      EBCDIC upload can store nothing (@ref-site-truncate), or the view does
      not fit. A JOB statement
      that cannot take the credentials gets its own reply: @ref-reply-550-job.
      So does a job stream without a JOB statement: @ref-reply-550-nojob.],
    [#cmd("552")], [The storage or the directory is used up and a retry gives the same answer:
      @ref-reply-552.],
    [#cmd("553")], [UFS only: the path name is too long.],
  )
]

A login failure is always #cmd("530").

== The 450 Reply <ref-reply-450>

#idx("450")#idx("lock", "data set")#idx("upload", "concurrent")
#cmd("450") says that the command did nothing and that the same command may work
later. #cmd("RNTO") needs one step more: FTPD forgets the old name with the
#cmd("450"), so send #cmd("RNFR") again before you repeat #cmd("RNTO"). An
#cmd("RNTO") without it is answered #cmd("503 RNFR not received.")

#tab(caption: [Texts of the 450 reply])[
  #table(columns: (2.8in, 1fr),
    table.header([Text], [Command and cause]),
    [#cmd("NAME is being changed by another request, try again later; nothing was changed.")],
      [MVS view: #cmd("STOR") or #cmd("APPE"), or #cmd("DELE") or #cmd("RNTO")
      of a member. Another request had the data set for 10 seconds
      (@ref-cmd-lock). FTPD 1.4.0.],
    [#cmd("FTPD is stopping, nothing was changed in NAME.")],
      [The same commands, when FTPD is stopped before they get the data set.
      FTPD 1.4.0.],
    [#cmd("File is locked")],
      [UFS view: another open file holds a lock on the file (@ref-reply-ufs).],
  )
]

== The 425 Reply <ref-reply-425>

#cmd("425 Cannot open data connection") says that FTPD could not open the
data connection for a transfer. After #cmd("PASV") or #cmd("EPSV") FTPD waits
30 seconds for the client to connect to the port. After #cmd("PORT") FTPD
connects to the client, and the connection can be refused. A data connection
serves one transfer: the client sends a new #cmd("PORT"), #cmd("PASV") or
#cmd("EPSV") for the next one.

#idx("425", "target unchanged")
A #cmd("STOR") or #cmd("APPE") that gets this reply has changed nothing (FTPD
1.4.0): FTPD opens the data connection before it creates a data set or opens a
data set, a member or a UFS file for writing. What existed keeps its content,
and what did not exist is not there. So a new data set that MVS would not
create, or a UFS file that could not be opened, is answered with #cmd("425")
when the data connection fails as well. Up to FTPD 1.3.4 the target was opened
first, and the #cmd("425") left an existing member, data set or UFS file empty
after a #cmd("STOR").

The other order has one effect on #cmd("550"): for a new data set that MVS does
not create it follows the #cmd("125"), and for a UFS file that cannot be opened
it follows the #cmd("150"). The refusals of a data set that exists (access,
retention period, volume not mounted) come before the #cmd("125"). The
#cmd("550") for an upload in #cmd("TYPE I") or #cmd("TYPE E") that can store
nothing follows the #cmd("125") as well (@ref-site-truncate).

#cmd("425 Cannot open passive connection") is the reply of #cmd("PASV") and
#cmd("EPSV") when FTPD cannot set up the listening port. The causes are that
no port in #cmd("PASVPORTS") is free, that #cmd("PASVBIND") is not an address of
the host, and a failure of the socket calls. The log in #cmd("STDOUT") says
which.

Two sessions that ask for a passive port at the same moment can be handed the
same port by the host. FTPD then goes on with the next port of
#cmd("PASVPORTS") for the second session. FTPD 1.3.2 and earlier answered
#cmd("425 Cannot open passive connection") although the range had free ports;
FTPD 1.3.3 answers it when the range is used up.

== The 426 Reply <ref-reply-426>

#idx("426")#idx("transfer", "cut off")#idx("shutdown", "during a transfer")
#cmd("426") says that a transfer did not go to its end. There are three reasons,
and each text names one of them. #cmd("data connection lost") means that the
data connection failed with an error. A send also fails when the client takes no
data for ten seconds. #cmd("no data for 60 seconds") means that the client of an
upload sent nothing for that long (FTPD 1.4.0, @ref-cmd-silent). #cmd("FTPD is
shutting down") means that FTPD was stopped during the transfer, and then FTPD
closes the session. The table shows the texts with the first reason. An upload
that went silent has the same texts with #cmd("no data for 60 seconds") in place
of #cmd("data connection lost").

#tab(caption: [Texts of the 426 reply])[
  #table(columns: (2.6in, 1fr),
    [Text], [Command and state],
    [#cmd("Transfer aborted: data connection lost after N bytes.")],
      [#cmd("RETR") of a data set or a UFS file. The client holds a part of
      it.],
    [#cmd("Transfer aborted, data connection lost: 'NAME' was not kept.")],
      [#cmd("STOR") or #cmd("APPE") that had created the data set. FTPD has
      deleted it (#cmd("FTPD074I")).],
    [#cmd("Transfer aborted, data connection lost: 'NAME' is incomplete.")],
      [#cmd("STOR") or #cmd("APPE") into a data set that existed, or into a
      member, also a new one. It stays, with what had arrived. Also a new data
      set that FTPD could not delete (#cmd("FTPD073W")).],
    [#cmd("Transfer aborted, data connection lost: PATH is incomplete.")],
      [#cmd("STOR") in UFS. The file stays.],
    [#cmd("Transfer aborted, data connection lost: the job being received was purged.")],
      [A job submission. JES2 has discarded the job.],
    [#cmd("Transfer aborted, data connection lost: nothing of it was submitted.")],
      [A job submission that was cut before a card reached JES2.],
    [#cmd("Transfer aborted, data connection lost: the job being received could not be purged and may run.")],
      [A job submission. Look at the list of jobs.],
    [#cmd("Transfer aborted: data connection lost.")], [#cmd("LIST") and
      #cmd("NLST"), and #cmd("RETR") of job output.],
  )
]

In stream mode the end of the data connection is the end of the file. A client
that closes the connection in the normal way during an upload is answered as
after a complete file.

Up to FTPD 1.3.4, #cmd("STOR") of a data set and a job submission took a failed
data connection for the end of the file and answered #cmd("250"), and a cut
listing of data sets or UFS files was answered #cmd("226"). The texts of the
#cmd("426") replies for UFS files and for JES were different.

== The 451 Reply <ref-reply-451>

#cmd("451") is the reply for a problem on the server that is not a refusal. The
causes are:

#tab(caption: [Causes of the 451 reply])[
  #table(columns: (2.3in, 1fr),
    [Text (beginning)], [Cause],
    [#cmd("Requested action aborted: local error in processing.")],
      [The command ended with an ABEND that is not about space or about a full directory. FTPD caught it
      (message #cmd("FTPD070E")); the session goes on.],
    [#cmd("Cannot lock NAME, nothing was changed.")],
      [#cmd("STOR"), #cmd("APPE"), or #cmd("DELE") or #cmd("RNTO") of a member:
      FTPD could not take the data set (@ref-cmd-lock). #cmd("STDOUT") has the
      reason. FTPD 1.4.0.],
    [#cmd("Cannot tell which data set NAME is, nothing was changed.")],
      [The same commands: the name is cataloged, but FTPD could not find out
      which data set it stands for. FTPD 1.4.0.],
    [#cmd("Insufficient storage to list NAME.")],
      [The started task ran out of storage while it built a list of data sets.],
    [#cmd("Cannot read the catalog for LEVEL.")],
      [#cmd("LIST") or #cmd("NLST") of data sets: the catalog search failed, or,
      for #cmd("LIST"), the catalog look-up of a data set. #cmd("STDOUT") has
      the return code. The reply comes without #cmd("150"), or after it when a
      part of the list has been sent. Before FTPD 1.4.0, a catalog that could
      not be read was answered #cmd("550 No data sets found.").],
    [#cmd("Transfer aborted: FTPD is shutting down.")],
      [FTPD was stopped while it searched the catalog for a list of data sets,
      and had sent nothing of it. After #cmd("150") the reply is #cmd("426")
      (@ref-reply-426).],
    [#cmd("Read error on data set after N bytes: transfer is incomplete.")],
      [#cmd("RETR") of a data set could not read to the end.],
    [#cmd("Read error on the server after N bytes: transfer is incomplete.")],
      [#cmd("RETR") in UFS could not read the file to the end. Before FTPD 1.3.3
      the reply was #cmd("226").],
    [#cmd("Write error on data set after N bytes received: the data set is incomplete.")], [#cmd("STOR") or #cmd("APPE") could not write.],
    [#cmd("Write failed on the server after N bytes received: the file is incomplete.")], [#cmd("STOR") in UFS failed and UFSD gave no reason.],
    [#cmd("Unable to open JES checkpoint")],
      [The job list could not read JES2. FTPD finds the checkpoint itself, so a cause is a
      #cmd("HASPCKPT") or #cmd("HASPACE1") DD in the procedure of the started
      task that names the wrong data set or volume, or a checkpoint that is
      neither cataloged nor on an online volume ("The Procedure and JES" in the
      _FTPD User's Guide_).],
    [#cmd("Unable to open JES internal reader"), #cmd("Failed to submit JCL to internal reader"), #cmd("Failed to close internal reader")],
      [Submission of a job failed.],
    [#cmd("Error reading spool data set for JOBnnnnn.")],
      [#cmd("RETR") of job output could not read the spool.],
    [the text of UFSD (#cmd("I/O error"), #cmd("Bad file descriptor"), #cmd("UFS error"))], [UFSD reported an error that has no code of its own.],
  )
]

== The UFS Replies for UFSD Return Codes <ref-reply-ufs>

#idx("UFSD", "return codes")#idx("reply codes", "UFS")#idx("ufs_setuser")
#cmd("STOR") opens the file after the data connection, so an error of this open
follows the #cmd("150").

FTPD 1.4.0 and later maps a return code of UFSD to a reply as follows. The
number is the return code. It is the value that the log shows after
#cmd("rc="). The text is the text after the reply code.

#tab(caption: [UFSD return codes and the replies of FTPD])[
  #table(columns: (0.5in, 1.7in, 0.5in, 1fr),
    [RC], [Name], [Reply], [Text],
    [28], [#cmd("UFSD_RC_NOFILE")], [#cmd("550")], [File or directory not found],
    [32], [#cmd("UFSD_RC_EXIST")], [#cmd("550")], [File or directory already exists],
    [36], [#cmd("UFSD_RC_NOTDIR")], [#cmd("550")], [Not a directory],
    [40], [#cmd("UFSD_RC_ISDIR")], [#cmd("550")], [Is a directory],
    [44], [#cmd("UFSD_RC_NOSPACE")], [#cmd("452")], [No space left on device],
    [48], [#cmd("UFSD_RC_NOINODES")], [#cmd("552")], [No inodes available],
    [52], [#cmd("UFSD_RC_IO")], [#cmd("451")], [I/O error],
    [56], [#cmd("UFSD_RC_BADFD")], [#cmd("451")], [Bad file descriptor],
    [60], [#cmd("UFSD_RC_NOTEMPTY")], [#cmd("550")], [Directory not empty],
    [64], [#cmd("UFSD_RC_NAMETOOLONG")], [#cmd("553")], [Path name too long],
    [68], [#cmd("UFSD_RC_ROFS")], [#cmd("550")], [Read-only file system],
    [72], [#cmd("UFSD_RC_EACCES")], [#cmd("550")], [Permission denied],
    [76], [#cmd("UFSD_RC_LOOP")], [#cmd("550")], [Too many symbolic links],
    [80], [#cmd("UFSD_RC_XDEV")], [#cmd("550")], [Not on the same file system],
    [84], [#cmd("UFSD_RC_PERM")], [#cmd("550")], [Operation not permitted],
    [88], [#cmd("UFSD_RC_MLINK")], [#cmd("550")], [Too many links],
    [92], [#cmd("UFSD_RC_BUSY")], [#cmd("550")], [Resource busy],
    [96], [#cmd("UFSD_RC_WOULDBLOCK")], [#cmd("450")], [File is locked],
    [other], [], [#cmd("451")], [UFS error],
  )
]

The codes 76 to 96 come with UFSD 2.0. Before FTPD 1.4.0 they were answered
with #cmd("451 UFS error"). Of the replies in this table, #cmd("450") is the only
one that a retry can help with. #cmd("452") is a lack of space that can pass,
and #cmd("552") is a lack of inodes or of space that does not. Where a
transfer has a text of its own for the failure, that text is the reply
(see "When a File Cannot Be Written" and "When a File Cannot Be Read" in the
_FTPD User's Guide_).

When FTPD cannot give the UFS session the user ID of the user, the command is
refused with one of these replies instead of the table above:

#tab(caption: [Replies when the UFS session cannot be set up])[
  #table(columns: (2.6in, 1fr),
    [Reply], [When],
    [#cmd("550 UFS access refused: Operation not permitted")],
      [UFSD answered with return code 84, or the session has no ACEE of its
      user.],
    [#cmd("550 UFS access refused: Permission denied")],
      [UFSD answered with return code 72.],
    [#cmd("550 UFS access refused")], [UFSD answered with any other return
      code.],
    [#cmd("550 UFS service not available")],
      [The call did not get through to UFSD: it is stopped, or of another
      release. The reply does not say which.],
  )
]

FTPD frees the UFS session and writes one line at the level WARN to the log.
See "When UFS Access Is Refused" in the _FTPD User's Guide_.

== The 501 Reply <ref-reply-501>

#cmd("501") means that a parameter is missing or wrong. These are the forms:

- #cmd("501 Invalid dataset name"): the name is longer than 44 characters.
- #cmd("501 Invalid data set name \"NAME\".  Use MVS Dsname conventions."): the
  name holds a character that a data set name cannot hold, or a member in
  parentheses that is not exactly #cmd("(NAME)") at the end of the name
  (@ref-cmd-member), or #cmd("CWD"), #cmd("MKD") or #cmd("RMD") got a name with a parenthesis
  (@ref-cmd-cwd-mvs, @ref-cmd-file).
- #cmd("501 A qualifier in \"NAME\" contains an invalid character"): a wildcard
  in a command that does not take one.
- #cmd("501 ** must be preceded and followed by a period or blank"): in a
  data set listing (#cmd("LIST"), #cmd("NLST")), a #cmd("**") of the pattern is
  not a qualifier of its own. A #cmd("**") stands at the start of the name or
  behind a period, and at the end of the name or in front of a period.
  #cmd("**ASM"), #cmd("OLD**"), #cmd("SYS2.A**") and #cmd("SYS2.**LIB") are
  refused, and so is a run of three or more #cmd("*"), as in #cmd("***").
  #cmd("**"), #cmd("**.ASM"), #cmd("SYS2.**.ASM"), #cmd("SYS2.**") and
  #cmd("**.**") pass. FTPD reads no catalog for a refused pattern. FTPD 1.3.1
  and earlier did not refuse it.
- #cmd("501 Missing job ID"): in the JES view, #cmd("RETR") or #cmd("DELE")
  without an argument.
- #cmd("501 Invalid job ID"): in the JES view, #cmd("RETR") or #cmd("DELE")
  with an argument that is not #cmd("JOB"), #cmd("STC") or #cmd("TSU") followed
  by exactly five digits, after the letters are made upper case. A pattern such
  as #cmd("JOB*") is one case. For #cmd("RETR") the number of a spool file may
  follow a point (#cmd("JOB00042.3")); for #cmd("DELE") a point makes the ID
  invalid. FTPD does not ask JES2. Since FTPD 1.3.0.
- #cmd("501 JESOWNER is not permitted"): #cmd("SITE JESOWNER") with a value
  that is no owner: a pattern, more than eight characters or a character that
  is not allowed. With more words on the line the reply is
  #cmd("501-JESOWNER is not permitted")
  and #cmd("501 Other parameters on this command were applied.")
  (@ref-site-jesowner). A user ID or #cmd("*") that the session may not read
  gets no 501 but #cmd("200-User X is not authorized to filter on JESOWNER, JESOWNER remains X") and #cmd("200 SITE command was accepted").
- #cmd("501 PORT not allowed after EPSV ALL"), #cmd("501 PASV not allowed after EPSV ALL"), #cmd("501 Syntax error in PORT parameters"): see @ref-cmd.
- #cmd("501-missing type parameter"), #cmd("501-unknown type ..."): see
  @ref-cmd-type.
- #cmd("501 PROT requires a protection level") with #cmd("SSLPROXY=YES").
- #cmd("501 RETPD=n exceeds the server limit of N days; keeping the current value"):
  #cmd("SITE RETPD") asks for more days than #cmd("MAXRETPD"). With more than
  one word on the line the reply is #cmd("501-") with this text and the last
  line #cmd("501 Other parameters on this command were applied."). See
  @ref-site-retpd-limit.

== The 530 Reply <ref-reply-530>

#idx("530")
#tab(caption: [Forms of the 530 reply])[
  #table(columns: (2.5in, 1fr),
    [Text], [Cause],
    [#cmd("530 Not logged in.")], [A command that needs a login came first.],
    [#cmd("530 Login not possible: FTPD is not APF authorized. Ask the administrator to check the FTPD003W console message.")], [The reply to every
      #cmd("PASS") when FTPD has no authorization (#cmd("FTPD003W") at the
      start, @ref-stc-apf). It does not count as a failed attempt, and the
      session stays open. Since FTPD 1.3.0.],
    [#cmd("530 Login not possible: the security check of this server is not working. Ask the administrator to check the FTPD004E console message.")], [The reply to every
      #cmd("PASS") when the check of the security system at the start
      (@ref-stc-check) found that it does not verify the user ID and the
      password (#cmd("FTPD004E") at the start). It does not count as a failed
      attempt, and the session stays open. Since FTPD 1.3.3.],
    [#cmd("530 Login incorrect.")], [RAKF refused the user ID or the
      password, or the security environment that RAKF returned does not belong
      to the user ID of the login (@ref-stc-check). The client may try again.],
    [#cmd("530 Login incorrect. Too many attempts, disconnecting.")],
      [The third failed attempt. FTPD closes the connection.],
    [#cmd("530 Not authorized for FTP access.")], [The password is right, but
      the user has no READ access to #cmd("FTPAUTH") in the class
      #cmd("FACILITY"). It counts as a failed attempt.],
    [#cmd("530 Not authorized for FTP access. Disconnecting.")],
      [The same, at the third attempt.],
  )
]

== The 550 Reply for a JOB Statement <ref-reply-550-job>

#idx("JOB statement", "550 reply")
#cmd("550 JOB statement cannot be continued with the credentials; job not submitted") is the reply of #cmd("STOR") in the JES view. FTPD adds the cards
#cmd("USER=") and #cmd("PASSWORD=") to the JOB statement of the stream. It can
do so only when the statement ends in a card that has room for a comma. The
reply says that it has not: the operand field of a card ends in column 71 or
later\; a card ends with a comma and the next card is no continuation card (it
does not start with #cmd("// "), or its operand starts after column 16)\; the
stream ends inside the statement\; the statement has more than 16 cards,
comment cards between its lines included\; a card ends inside a quoted string
(an apostrophe is still open at the end of the card), because JES2 does not
continue a string over two cards of a JOB statement and the cards of the
credentials would be statements of their own\; or a parenthesis stays open at
the end of the operand field. A string that is closed on the card is fine, with
blanks or commas in it, and so is a doubled apostrophe. The operand field ends at the first blank outside a
quoted string. A comma in the comment field behind it does not continue the
statement.

FTPD holds the cards of the JOB statement back until it knows the end. On this
reply it has put none of them to the internal reader, so no job starts and
nothing of the statement is in the spool. Cards before the statement, such as
comment cards, are with the reader and go to JES2 when FTPD closes it. Since
FTPD 1.3.3.

== The 550 Reply for a Stream Without a JOB Statement <ref-reply-550-nojob>

#idx("JOB statement", "missing")#idx("internal reader", "stream without a job")
#cmd("550 No JOB statement found; job not submitted") is a reply of #cmd("STOR")
in the JES view (FTPD 1.4.0). FTPD has given JES2 no JOB statement, and no job
starts. The internal reader hands back the number of an earlier job for such a
stream, so FTPD decides from the cards. Up to FTPD 1.3.4 the reply was
#cmd("250") with that number.

The reply is also sent for an empty stream and for ASCII JCL sent in
#cmd("TYPE I"). Cards that FTPD has put to the reader go to JES2 when FTPD
closes it, so JES2 still reads a command card (#cmd("/*$")) of such a stream.

For this reply, a card is a JOB statement when all of these are true:

- It starts with #cmd("//"), and column 3 is not #cmd("*").
- The #cmd("//") is followed by a name field or by a blank. The form of the
  name is not checked. The blank behind the name field stands in column 68 at
  the latest.
- #cmd("JOB") is the operation: it follows one or more blanks, a blank or the
  end of the card follows it, and it starts in column 70 at the latest.

A #cmd("DD DATA") card before the JOB statement makes data of the cards behind
it, up to the next card that starts with #cmd("/*"). A #cmd("/*SCAN") card does
not end the data. FTPD follows this only for #cmd("DATA") without a parameter,
when the word ends in column 71 at the latest and column 72 is blank. With a
parameter, as in #cmd("DD DATA,DLM=ZZ"), a JOB card inside the data counts. If
no JOB statement follows such data, the reply is still #cmd("250") with the
number of an earlier job.

The test for this reply is wider than the one for the statement that gets
#cmd("USER=") and #cmd("PASSWORD=") (_FTPD User's Guide_, "Submitting a Job").
A JOB card whose name is not one to eight letters, digits or national
characters gets no credentials, and the reply is #cmd("250") with the number of
its own job.

== The 552 Reply <ref-reply-552>

#idx("552")
A #cmd("552") says that the target is full and that the same command fails
again unless something changes. FTPD sends it in these cases:

#tab(caption: [Causes of the 552 reply])[
  #table(columns: (2.2in, 1fr),
    [Text (beginning)], [Cause],
    [#cmd("Requested file action aborted: out of space on the data set. Allocate more space with SITE PRIMARY/SECONDARY and CYLINDERS, or ask the administrator to raise DEFPRIMARY.")],
      [A write to a data set ended with no space left. With an abend code
      (#cmd("(ABEND SB37)")) when the system ended the write with B37, D37 or
      E37. A partitioned data set whose space is used up gets this text, not
      the one for the directory, even if its directory is full as well: the
      write fails before the entry of the member is made. Measured with a PDS
      of five tracks and one directory block, which holds 20 entries, and
      members of 3760 bytes (47 records of 80): on a 3350 20 members were
      stored and the 21st got this text. On a 3390 the 21st
      member got the text for the directory.],
    [#cmd("Requested file action aborted: the directory of the PDS is most likely full (ABEND SB14). It cannot be extended; create the PDS with more directory blocks (SITE DIRECTORY=n, then MKD) and copy the members.")],
      [A member #cmd("STOR") or #cmd("APPE") ended with the ABEND SB14. FTPD
      takes it for a full directory of the partitioned data set, as the system
      found no room for the entry of the member. "Most likely" because FTPD does
      not get the reason code, which is in message #cmd("IEC217I")
      (#cmd("B14-0C")). The directory cannot be extended: create a new data set
      with #cmd("SITE DIRECTORY=n") and #cmd("MKD"), under another name or
      under the old name after a rename of the full one, and
      copy the members with #cmd("RETR") and #cmd("STOR"). The member that
      failed is not in the data set. See "When the Directory Is Full" in the
      _FTPD User's Guide_.],
    [#cmd("Requested file action aborted: no space for the file. ...")],
      [A write to a UFS file found the file system full, or the file at its
      largest size.],
    [#cmd("No inodes available")], [UFS has no free inode for a new file or
      directory. Before FTPD 1.3.0 the code was #cmd("452").],
  )
]
