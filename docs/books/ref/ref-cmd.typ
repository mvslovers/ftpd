#import "../bookmaster/bookmaster.typ": *

= FTP Commands <ref-cmd>

#idx("commands", "FTP")
This chapter lists every FTP command that FTPD (ftpd) knows, with the replies
that the command sends. The reply codes are in @ref-reply. The
chapter says in which view a command works: the MVS view (data sets), the UFS
view (files) or the JES view (jobs). The _FTPD User's Guide_ explains the
views.

A command word is not case sensitive. FTPD answers a word it does not know
with #cmd("500 unknown command WORD"), where WORD is the word as it was sent.
That includes commands that other servers have, for example #cmd("REST"),
#cmd("STOU") and #cmd("ALLO").

== The Command Line <ref-cmd-line>

#idx("command line", "length")#idx("500", "command line too long")
FTPD reads the control connection one line at a time and applies the same rules
before and after the login:

- A line ends with LF. FTPD drops a CR wherever it stands, so a line that ends
  with CR LF and a line that ends with LF alone are the same line, and the CR
  does not count.
- A line holds at most 510 bytes: the command word, the blank, and the
  parameter. FTPD counts every byte as one character.
- A longer line is discarded as a whole. FTPD reads on to its LF without
  keeping a byte of it, runs no command, and sends one
  #cmd("500 Command line too long") for the line, however long it is. The
  session goes on, the idle time starts again, and the next line is read as a
  new command.

FTPD 1.3.4 and earlier cut a line at 511 bytes, ran the front as a command,
and read the rest as the next command. FTPD 1.4.0 runs nothing of such a line.
The _FTPD User's Guide_ shows a session in "A Command Line That Is Too Long".

== Before and After the Login <ref-cmd-auth>

Until a user is logged in, FTPD accepts only these commands: #cmd("USER"),
#cmd("PASS"), #cmd("QUIT"), #cmd("SYST"), #cmd("FEAT"), #cmd("HELP"),
#cmd("NOOP"), #cmd("STAT") and #cmd("AUTH"). With #cmd("SSLPROXY=YES") also
#cmd("PBSZ") and #cmd("PROT"). All others get #cmd("530 Not logged in.").
After the login, #cmd("USER") and #cmd("PASS") are not commands any more, and
FTPD answers them with the #cmd("500") reply. A client that wants to change
the user opens a new connection.

== Command Summary <ref-cmd-sum>

#tab(caption: [FTP commands])[
  #table(columns: (1.15in, 1fr),
    [Command], [Reply],
    [#cmd("USER name")], [#cmd("331 Send password please."). The user ID is
      kept as it is; the check comes with #cmd("PASS").],
    [#cmd("PASS word")], [#cmd("230") on success; #cmd("530") otherwise
      (@ref-reply-530). Three failures close the connection.],
    [#cmd("QUIT")], [#cmd("221 Quit command received. Goodbye.") and the
      connection closes.],
    [#cmd("SYST")], [#cmd("215 MVS is the operating system of this server. FTP Server is running on MVS."). In the UFS view: #cmd("215 UNIX is the operating system of this server. FTP Server is running on MVS.").],
    [#cmd("FEAT")], [#cmd("211-Features supported"), then the lines
      #cmd("EPSV"), #cmd("SIZE"), #cmd("MDTM"), #cmd("SITE FILETYPE"),
      #cmd("SITE JES"), #cmd("UTF8"), and #cmd("PBSZ") and #cmd("PROT") with
      #cmd("SSLPROXY=YES"), then #cmd("211 End"). The list names #cmd("SIZE")
      and #cmd("MDTM"), although the MVS view answers both with #cmd("502").],
    [#cmd("HELP")], [#cmd("214-The following commands are recognized:")
      and #cmd("214 HELP command successful."). The reply has no list of
      commands between the two lines.],
    [#cmd("NOOP")], [#cmd("200 OK").],
    [#cmd("STAT")], [#cmd("211") and the product name and the version of the
      build, such as #cmd("211 MVS 3.8j FTPD Server 1.4.0"). There is no form of
      the command with a path.],
    [#cmd("AUTH mech")], [#cmd("504 Security mechanism not implemented.")
      FTPD has no TLS.],
    [#cmd("PBSZ n")], [#cmd("200 PBSZ=0"), with #cmd("SSLPROXY=YES") only.
      Otherwise #cmd("500").],
    [#cmd("PROT level")], [With #cmd("SSLPROXY=YES"): #cmd("P") or #cmd("C")
      gives #cmd("200 Data channel protection level set to P") (or
      #cmd("C")); another level gives #cmd("504 Protection level X not supported")\; no level gives #cmd("501 PROT requires a protection level").
      Otherwise #cmd("500"). FTPD sends nothing encrypted.],
    [#cmd("OPTS ...")], [#cmd("202 UTF8 mode is always enabled.") for any
      argument.],
    [#cmd("TYPE t")], [@ref-cmd-type.],
    [#cmd("STRU s")], [@ref-cmd-type.],
    [#cmd("MODE m")], [#cmd("MODE S") gives #cmd("200 Data transfer mode is Stream"). Another mode gives #cmd("504 Only stream mode supported").],
    [#cmd("PWD"), #cmd("XPWD")], [#cmd("257"). The text depends on the view:
      @ref-cmd-cwd.],
    [#cmd("CWD path"), #cmd("XCWD path")], [@ref-cmd-cwd.],
    [#cmd("CDUP"), #cmd("XCUP")], [One level up, in the view that is active.],
    [#cmd("PORT") #cmd("h1,h2,h3,") \ #cmd("h4,p1,p2")], [#cmd("200 PORT command successful") or
      #cmd("501 Syntax error in PORT parameters"). After #cmd("EPSV ALL"):
      #cmd("501 PORT not allowed after EPSV ALL").],
    [#cmd("PASV")], [#cmd("227 Entering Passive Mode (h1,h2,h3,h4,p1,p2)"), or
      #cmd("425 Cannot open passive connection"). After #cmd("EPSV ALL"):
      #cmd("501 PASV not allowed after EPSV ALL"). The port is taken from
      #cmd("PASVPORTS") (@ref-prm).],
    [#cmd("EPSV")], [#cmd("229 Entering Extended Passive Mode (|||port|)"), or
      #cmd("425 Cannot open passive connection").],
    [#cmd("EPSV ALL")], [#cmd("200 EPSV ALL command successful."). From then on
      the session refuses #cmd("PORT") and #cmd("PASV").],
    [#cmd("EPRT")], [#cmd("522 Network protocol not supported, use (1)").
      FTPD has no IPv6.],
    [#cmd("ABOR")], [Closes the data connection of the session and sends
      #cmd("226 Abort successful").],
    [#cmd("LIST [arg]"), #cmd("NLST [arg]")], [@ref-cmd-list.],
    [#cmd("RETR name")], [@ref-cmd-xfer.],
    [#cmd("STOR name")], [@ref-cmd-xfer.],
    [#cmd("APPE name")], [@ref-cmd-xfer.],
    [#cmd("DELE name")], [@ref-cmd-file.],
    [#cmd("MKD name"), #cmd("XMKD name")], [@ref-cmd-file.],
    [#cmd("RMD name"), #cmd("XRMD name")], [@ref-cmd-file.],
    [#cmd("RNFR name"), #cmd("RNTO name")], [@ref-cmd-file.],
    [#cmd("SIZE name")], [UFS view: #cmd("213") and the size in bytes. MVS
      view: #cmd("502 SIZE not implemented for MVS data sets").],
    [#cmd("MDTM name")], [UFS view: #cmd("213") and the time as
      #cmd("YYYYMMDDHHMMSS"). MVS view: #cmd("502 MDTM not implemented for MVS").],
    [#cmd("SITE ...")], [@ref-site.],
  )
]

== Client Commands and Protocol Commands <ref-cmd-client>

#idx("client commands")#idx("tnftp")
A user types a command of the client, and the client sends one or several
protocol commands to FTPD. The table lists the commands of #cmd("tnftp")
(version 20230507) and what it sent for each, as a run with the client option
#cmd("-d") showed against FTPD 1.3.0. The replies are those of the MVS view.
Another client may send other commands for the same input. The _FTPD User's
Guide_ shows each command in a session.

#tab(caption: [Client commands of tnftp and the protocol commands they send])[
  #table(columns: (1.5in, 1.5in, 1fr),
    [You type], [FTPD receives], [Remarks],
    [#cmd("open host port"), #cmd("user")], [#cmd("USER"), #cmd("PASS"),
      then #cmd("SYST") and #cmd("FEAT") by the client itself],
      [The client prints #cmd("Remote system type is MVS.") from the reply
      to #cmd("SYST").],
    [#cmd("pwd")], [#cmd("PWD")],
      [#cmd("257 \"'IBMUSER.'\" is working directory."). The client prints
      #cmd("Remote directory: 'IBMUSER.'").],
    [#cmd("cd name")], [#cmd("CWD name")],
      [#cmd("250 \"SYS1.\" is the working directory name prefix.") A name
      with a leading slash chooses the UFS view.],
    [#cmd("cdup")], [#cmd("CDUP")],
      [In the MVS view the reply is the same as for #cmd("CWD").],
    [#cmd("put local remote")], [#cmd("EPSV"), then
      #cmd("STOR remote")], [#cmd("125 Storing data set NAME"), the data,
      #cmd("250 Transfer completed successfully.")],
    [#cmd("get remote local")], [#cmd("SIZE remote"), #cmd("EPSV"),
      #cmd("RETR remote"), then #cmd("MDTM remote")],
      [#cmd("SIZE") and #cmd("MDTM") get #cmd("502") in the MVS view. The
      client goes on, and the transfer is not affected.],
    [#cmd("append local remote")], [#cmd("EPSV"), #cmd("APPE remote")],
      [#cmd("125 Appending to data set NAME")],
    [#cmd("ls pattern")], [#cmd("EPSV"), #cmd("LIST pattern")],
      [In #cmd("tnftp") #cmd("ls") sends #cmd("LIST"), not #cmd("NLST").],
    [#cmd("dir pattern")], [#cmd("EPSV"), #cmd("LIST pattern")],
      [The long list: volume, unit, date, extents, used tracks, #cmd("RECFM"),
      #cmd("LRECL"), block size, #cmd("DSORG") and name.],
    [#cmd("nlist pattern")], [#cmd("EPSV"), #cmd("NLST pattern")],
      [Names only.],
    [#cmd("rename old new")], [#cmd("RNFR old"), #cmd("RNTO new")],
      [#cmd("350 RNFR accepted. Please supply new name for RNTO."), then
      #cmd("250 IBMUSER.OLD renamed to IBMUSER.NEW").],
    [#cmd("delete name")], [#cmd("DELE name")], [#cmd("250 NAME deleted.")],
    [#cmd("mkdir name")], [#cmd("MKD name")],
      [Creates a partitioned data set: #cmd("257 'IBMUSER.NAME' created.")],
    [#cmd("rmdir name")], [#cmd("RMD name")],
      [Deletes a partitioned data set: #cmd("250 NAME deleted.")],
    [#cmd("size name")], [#cmd("SIZE name")],
      [#cmd("502 SIZE not implemented for MVS data sets"). In the UFS view
      #cmd("213").],
    [#cmd("modtime name")], [#cmd("MDTM name")],
      [#cmd("502 MDTM not implemented for MVS"). In the UFS view #cmd("213").],
    [#cmd("mput a b")], [#cmd("EPSV"), #cmd("STOR a"), #cmd("EPSV"),
      #cmd("STOR b")],
      [One #cmd("STOR") for each file. The client asks before each file unless
      #cmd("prompt") has switched the question off.],
    [#cmd("mget a b")], [for each pattern #cmd("EPSV") and #cmd("NLST pattern"),
      then for each name what #cmd("get") sends],
      [FTPD sees a list and one #cmd("RETR") per name.],
    [#cmd("mdelete a b")], [#cmd("EPSV"), #cmd("NLST pattern"), then
      #cmd("DELE") for each name], [],
    [#cmd("ascii"), #cmd("binary")], [#cmd("TYPE A"), #cmd("TYPE I")],
      [#cmd("200 Representation type is Ascii NonPrint") and
      #cmd("200 Representation type is Image").],
    [#cmd("site keyword=value")], [#cmd("SITE keyword=value")],
      [The client sends the text as typed, and #cmd("site") has to be lower
      case in #cmd("tnftp").],
    [#cmd("quote line")], [the line as typed],
      [For example #cmd("quote noop") sends #cmd("noop") and gets
      #cmd("200 OK").],
    [#cmd("system")], [#cmd("SYST")],
      [#cmd("215 MVS is the operating system of this server. ...")],
    [#cmd("rhelp")], [#cmd("HELP")],
      [#cmd("214-The following commands are recognized:") and
      #cmd("214 HELP command successful.")],
    [#cmd("passive")], [nothing],
      [The client changes its own setting. The session in this run used
      #cmd("EPSV").],
    [#cmd("quit")], [#cmd("QUIT")], [#cmd("221 Quit command received. Goodbye.")],
  )
]

== TYPE and STRU <ref-cmd-type>

#idx("TYPE")#idx("STRU")
#tab(caption: [Replies to TYPE and STRU])[
  #table(columns: (1.5in, 1fr),
    [Command], [Reply],
    [#cmd("TYPE A")], [#cmd("200 Representation type is Ascii NonPrint").],
    [#cmd("TYPE I")], [#cmd("200 Representation type is Image").],
    [#cmd("TYPE E"), #cmd("TYPE E N")], [#cmd("200 Representation type is Ebcdic NonPrint").],
    [#cmd("TYPE E x")], [For x other than #cmd("N"): #cmd("504-TYPE has unsupported format x") and #cmd("504 Type remains ..."), where the type
      is the one that was set before.],
    [#cmd("TYPE L 8")], [#cmd("200 Local byte 8, representation type is Image"). The type is binary.],
    [#cmd("TYPE L n"), other types], [#cmd("501-unknown type  ...") and
      #cmd("501 Type remains ...").],
    [#cmd("TYPE")], [#cmd("501-missing type parameter") and
      #cmd("501 Type remains ...").],
    [#cmd("STRU F")], [#cmd("250 Data structure is File").],
    [#cmd("STRU R")], [#cmd("250 Data structure is Record").],
    [#cmd("STRU P")], [#cmd("504-Page structure not implemented") and
      #cmd("504 Data structure remains ...").],
    [other], [#cmd("504-Unknown structure x") and #cmd("504 Data structure remains ...").],
  )
]

A session starts with #cmd("TYPE A") and #cmd("STRU F"). The type decides how
FTPD translates the data and cuts it into records. FTPD stores the structure and no
transfer reads it, so #cmd("STRU R") changes nothing.

== The Working Directory <ref-cmd-cwd>

#idx("CWD")#idx("PWD")
#tab(caption: [Replies to CWD and PWD])[
  #table(columns: (1.5in, 1fr),
    [Command and view], [Reply],
    [#cmd("PWD"), MVS view], [#cmd("257 \"'IBMUSER.'\" is working directory.")
      The name is in single quotes inside the double quotes.],
    [#cmd("PWD"), in a PDS], [#cmd("257 \"'SYS1.MACLIB'\" partitioned data set is working directory.")],
    [#cmd("PWD"), UFS view], [#cmd("257 \"/u/ibmuser\" is the HFS working directory.")],
    [#cmd("CWD /path")], [Switches to the UFS view, or stays in the view
      the session had if UFSD does not answer (#cmd("550 UFS service not available")) or refuses the session (@ref-reply-ufs). The reply is #cmd("250 HFS directory /path is the current working directory").],
    [#cmd("CWD 'NAME'") in UFS], [Switches back to the MVS view.],
    [#cmd("CWD name") in MVS], [@ref-cmd-cwd-mvs.],
    [#cmd("CWD name") in UFS], [Relative to the UFS directory. The path is
      cleaned of #cmd("."), #cmd(".."), and double slashes. #cmd("..") at the
      root stays at the root. A path that is too long gets #cmd("550 Invalid path").],
  )
]

=== In the MVS View <ref-cmd-cwd-mvs>

The working directory is a data set name prefix. #cmd("CWD") sets or changes
it. The replies are:

- #cmd("250 \"IBMUSER.TEST.\" is the working directory name prefix.") for a
  name that is not a partitioned data set.
- #cmd("250 The working directory \"SYS1.MACLIB\" is a partitioned data set")
  for a partitioned data set.
- #cmd("501") for a name that is not valid (@ref-reply-501).
- #cmd("501 Invalid data set name ...") for a name with a parenthesis, such as
  #cmd("CWD 'DSN(MEMBER)'") and #cmd("CWD 'DSN(MEM'"). #cmd("CWD") sets a
  prefix and takes no member. The working directory stays as it was. Inside a
  partitioned data set, an unquoted #cmd("CWD name") is the member form
  #cmd("DSN(NAME)") and gets the same reply, and #cmd("CWD 'DSN'") with quotes
  and #cmd("CWD ..") work as before. FTPD 1.3.1 and earlier answered these
  names with #cmd("250"), and the parenthesis stayed in the prefix.

The rules for names are in the _FTPD User's Guide_, "Working with Data Sets".

== LIST and NLST <ref-cmd-list>

#idx("LIST")#idx("NLST")
#tab(caption: [LIST and NLST by view])[
  #table(columns: (1.1in, 1fr),
    [View], [Behaviour],
    [MVS], [One line for each data set, or for each member inside a partitioned
      data set. The argument is a filter. #cmd("*"), #cmd("**") and
      #cmd("%") are wildcards. A #cmd("**") is a qualifier of its own: it
      stands at the start of the name or behind a period, and at the end of the
      name or in front of a period. FTPD matches a pattern against one name in
      at most 10000 steps and counts a name that needs more as not fitting; a
      #cmd("**") between literals can use them up. A name in quotes is read at its own catalog
      level, whatever the working directory is: the qualifiers in front of the
      first qualifier with a wildcard, or the parent level of a name without
      a wildcard. A name whose first qualifier is a wildcard is read at the
      working directory. Reply: #cmd("226 List completed successfully.")\;
      #cmd("550 No data sets found."), without #cmd("150") and without a data
      connection, when no data set is shown: no name fits the filter, the user
      may read none of the data sets that fit, a name
      without a wildcard is not a data set and has none below it, or nothing is
      cataloged below the working directory (also when the level itself is
      cataloged); #cmd("501 ** must be preceded and followed by a period or blank")
      before the catalog is read, when a #cmd("**") is not a qualifier of its
      own or three or more #cmd("*") stand in a row (@ref-reply-501);
      #cmd("451 Insufficient storage to list NAME.")\;
      #cmd("451 Cannot read the catalog for LEVEL."), when the catalog search
      fails or, for #cmd("LIST"), the look-up of a data set, also after
      #cmd("150")\; #cmd("451 Transfer aborted: FTPD is shutting down."), when
      FTPD is stopped before it has sent anything of the list
      (@ref-reply-451). The list holds every data set of the level that fits and
      that the user may read (class #cmd("DATASET"), access READ; a name that no
      profile covers counts as readable). With #cmd("LISTFILTER=NO")
      (@ref-prm) it holds every data set that fits, as it did before FTPD
      1.4.0.
      FTPD 1.3.4 and earlier read at most 1453 catalog entries of a level, of
      all types, and answered a larger level with a short list and
      #cmd("226"). FTPD 1.3.1 and earlier
      answered a data set listing that showed nothing with #cmd("150"), an
      empty list and #cmd("226") when the level held data sets or was a data
      set itself, took #cmd("**") inside a name as a wider #cmd("*"), and had no
      limit on the steps of a match.
      #cmd("NLST") sends the names only.],
    [MVS, #cmd("DSN(pattern)")], [The members of the partitioned data set
      #cmd("DSN") that fit the pattern, from any working directory. With quotes,
      #cmd("'DSN(pattern)'"), the name is the full name, and the closing quote
      may be left out. Without quotes the name is relative to the working
      directory, as for every other command. FTPD folds the name and the
      pattern to upper case and cuts the pattern to 8 characters. No pattern,
      #cmd("DSN()") and #cmd("DSN(*)") list every member, and a #cmd("*") at the
      end of the pattern stands for the rest of the member name:
      #cmd("DSN(AL*)"). The list is the one that #cmd("LIST") gives inside the
      data set after #cmd("CWD"), and #cmd("NLST") sends the member names
      only. The user needs READ access to the data set, as for that list
      (_FTPD User's Guide_, "Controlling Access to Data Sets"). Reply:
      #cmd("226 List completed successfully.")\; #cmd("550 No data sets found.")
      when the data set does not exist, is not a partitioned data set, or has no
      member that fits the pattern; #cmd("501") when the name part has a
      wildcard, a character that a data set name cannot have, or more than 44
      characters (@ref-reply-501). An argument with a parenthesis that is not
      of the form #cmd("DSN(pattern)"), such as #cmd("DSN(x"),
      #cmd("DSN(x)(y)") and #cmd("DSN(x)z"), gets #cmd("501") as well (the rule is in
      @ref-cmd-member). Inside a partitioned data
      set after #cmd("CWD") the argument is a member filter and FTPD reads no
      name in it, so these arguments find no member and get #cmd("550").
      Before FTPD 1.3.1 FTPD took the argument for a data set level, and the
      list had the header, no entry and #cmd("226"). The forms #cmd("LIST DSN") without parentheses, and
      #cmd("LIST pattern") inside a partitioned data set after #cmd("CWD"), are
      as before, except that a data set listing that shows nothing is
      #cmd("550") (see the MVS row above). The members of a partitioned data set
      on a volume that is not mounted get the same #cmd("550 No data sets found.")
      (@ref-cmd-volume).],
    [UFS], [#cmd("150 Opening data connection for file list") and
      #cmd("226 Transfer complete"). The lines are in the Unix long format.
      Owner and group are the numbers of the user and the group, as UFSD 2.0
      gives them.
      #cmd("NLST") sends the names only. The entries #cmd(".") and #cmd("..")
      are left out.],
    [JES], [The list of jobs, or with #cmd("JOBnnnnn") the list of the spool
      files of one job. #cmd("LIST") and #cmd("NLST") give the same list.
      @ref-cmd-jes.],
  )
]

== Transfer Commands <ref-cmd-xfer>

#idx("RETR")#idx("STOR")#idx("APPE")
#tab(caption: [Transfer commands by view])[
  #table(columns: (0.9in, 1fr),
    [Command], [Behaviour],
    [#cmd("RETR")], [MVS: #cmd("125 Sending data set NAME FIXrecfm 80") (the
      record format and length are those of the data set), the data, and
      #cmd("250 Transfer completed successfully."). In #cmd("TYPE A") one
      record is one line, also for the record formats #cmd("V"), #cmd("VB") and
      #cmd("VBA"). For record format #cmd("U") one block is one line
      (_FTPD User's Guide_, "Downloading a Data Set"). UFS: #cmd("150 Opening data connection for PATH") and #cmd("226 Transfer complete").
      A read that fails is answered with #cmd("451 Read error on the server after n bytes: transfer is incomplete."),
      and a send that fails with #cmd("426 Transfer aborted: data connection lost after n bytes.") (_FTPD User's Guide_, "When a File Cannot Be Read").
      JES: the output
      of a job (@ref-cmd-jes).],
    [#cmd("STOR")], [MVS: #cmd("125 Storing data set NAME"), the data, and
      #cmd("250 Transfer completed successfully."). One upload at a time writes
      a data set (@ref-cmd-lock). Creates the data set or
      replaces it. The user needs UPDATE for a data set that exists, or for a
      member of a partitioned data set that exists, and ALTER to create a data
      set (FTPD 1.4.0). Without the access the reply is
      #cmd("550 Access denied to NAME"), and nothing is created or changed
      (_FTPD User's Guide_, "Controlling Access to Data Sets"). A new data set
      gets the retention period of
      #cmd("SITE RETPD") (@ref-site-retpd). A data set whose retention period
      has not expired gets a #cmd("550") with the date
      (@ref-site-retained). A member that finds no room in the directory of its
      partitioned data set gets a #cmd("552") (@ref-reply-552). In #cmd("TYPE A")
      a line that is longer than the record gets a #cmd("451"), or with
      #cmd("SITE TRUNCATE") is cut and reported in the #cmd("250")
      (@ref-site-truncate). In #cmd("TYPE A") an empty line in a data set of
      a variable or undefined record format is stored as a record of one blank
      (_FTPD User's Guide_, "Uploading a Data Set"). In #cmd("TYPE I") and
      #cmd("TYPE E") the length of a record is in @ref-site-truncate, with the
      #cmd("550") for a data set into which nothing can be stored. Into a
      spanned data set (RECFM=VBS, or VB opened as spanned) every record is
      stored since FTPD 1.3.4 (LIBC/370 2.29.2); before, a text upload lost
      the end of a record that crossed a block boundary and was still answered
      with the #cmd("250") (_FTPD User's Guide_, "Uploading into a Spanned
      Data Set").
      UFS: #cmd("150 Opening data connection for PATH") and
      #cmd("226 Transfer complete"). A file that exists is replaced. JES:
      submits the data as a job. A transfer that is cut off gets #cmd("426")
      (@ref-reply-426). A #cmd("425") leaves the target unchanged, and a
      #cmd("550") can follow the #cmd("125") or #cmd("150")
      (@ref-reply-425).],
    [#cmd("APPE")], [MVS: appends to a sequential data set
      (#cmd("125 Appending to data set NAME")). It waits like #cmd("STOR")
      (@ref-cmd-lock). Creates a data set or a member
      that does not exist. The access is that of #cmd("STOR"): UPDATE, and ALTER
      to create a data set, otherwise #cmd("550 Access denied to NAME"). A
      member that exists, or a partitioned data set
      without a member, gets #cmd("550"), and so does a data set whose
      retention period has not expired (@ref-site-retained). A member that
      does not exist and finds no room in the directory of its partitioned
      data set gets a #cmd("552") (@ref-reply-552). UFS:
      #cmd("502 APPE not supported for UFS").],
  )
]

In the MVS view #cmd("RETR"), #cmd("STOR") and #cmd("APPE") of a data set or a
member on a volume that is not mounted get
#cmd("550 NAME is on a volume that is not mounted.") (@ref-cmd-volume).

The data goes over a data connection that the client opened with
#cmd("PORT"), #cmd("PASV") or #cmd("EPSV") before the transfer command. When it
has not, or FTPD cannot reach the client, the reply is #cmd("425"). The
failures that end a transfer are in @ref-reply.

#note[*APPE changed in FTPD 1.3.0.* A server of FTPD 1.2.0 or earlier answers
#cmd("APPE") like #cmd("STOR") and replaces the data set. See the _FTPD User's
Guide_, "Working with Data Sets", for the rules.]

=== A Silent Upload <ref-cmd-silent>

#idx("426", "silent upload")#idx("upload", "silent")
Since FTPD 1.4.0, an upload (#cmd("STOR"),
#cmd("APPE"), a job submission) that receives no byte for 60 seconds ends with
#cmd("426 Transfer aborted, no data for 60 seconds: ...") (@ref-reply-426).
The same applies to data sets, UFS files and JES. A new sequential data set is
not kept. An existing data set, member or file is left incomplete. A job is
purged. Every byte starts the 60 seconds again. The value is fixed and does not
depend on #cmd("IDLETIMEOUT"). #cmd("STDOUT") has the line
#cmd("[ERROR] ftpd_data_recv: no data for 60 seconds"). Up to FTPD 1.3.4 there
was no limit.

== One Writer for a Data Set <ref-cmd-lock>

#idx("lock", "data set")#idx("ENQ")#idx("MVSLDSW")#idx("450", "data set in use")
#idx("upload", "concurrent")#idx("alias", "upload")
Since FTPD 1.4.0, these commands of the MVS view run one at a time for each data
set: #cmd("STOR"), #cmd("APPE"), and #cmd("DELE") and #cmd("RNTO") of a member.
A command that finds the data set taken waits for up to 10 seconds. Then it is
answered #cmd("450"), and nothing is changed (@ref-reply-450).

- The data set is taken from the start of the command until the command has
  ended, also while FTPD waits for the data connection (in passive mode up to 30
  seconds).
- All members of a partitioned data set share one lock. A catalog alias and the
  real name are the same data set.
- #cmd("RETR"), the lists and commands for other data sets do not wait.
- #cmd("DELE"), #cmd("RMD") and #cmd("RNTO") of a whole data set take no lock.
  While an upload has the data set open, they are refused with #cmd("550").
  Before that, while the upload waits for its data connection, they succeed, and
  so does #cmd("MKD") of the name of a new data set that is being uploaded. The
  upload then ends with #cmd("550 Cannot open dataset NAME for writing") (or
  #cmd("for appending")) or #cmd("550 Cannot allocate dataset NAME").

*Other programs.* FTPD keeps no other program away from the data set, neither a
TSO editor nor a batch job. A program that is to take turns with FTPD uses the
same ENQ:

#tab(caption: [The ENQ of a data set that FTPD writes])[
  #table(columns: (1.2in, 1fr),
    [Part], [Value],
    [QNAME], [#cmd("MVSLDSW") followed by one blank, 8 characters],
    [RNAME], [The data set name (not an alias, no member) in upper case, padded
      with blanks to 44 characters],
    [Kind], [Exclusive, #cmd("SCOPE=SYSTEM")],
  )
]

FTPD asks for the ENQ with #cmd("RET=USE") only, every 100 milliseconds, and
never queues for it.

#idx("deq_lock")
*Messages in the log.* A request that is refused after 10 seconds has an
#cmd("[INFO ]") line in #cmd("STDOUT") with the data set name. A release of the
ENQ that fails is logged as
#cmd("[ERROR] deq_lock: DEQ for NAME rc=n, writers of it may be refused until FTPD is restarted").
This line is not expected in normal operation. When it appears, restart FTPD.

== DELE, MKD, RMD, RNFR and RNTO <ref-cmd-file>

#idx("DELE")#idx("MKD")#idx("RMD")#idx("RNFR")#idx("RNTO")
#tab(caption: [File management commands by view])[
  #table(columns: (0.9in, 1fr),
    [Command], [MVS view, UFS view, JES view],
    [#cmd("DELE")], [MVS: deletes a data set or a member (#cmd("250 NAME deleted.")). A
      member of a partitioned data set whose retention period has not expired is
      not deleted: #cmd("550") with the date (@ref-site-retained) (FTPD 1.4.0).
      The delete of a member waits for an upload into the data set
      (@ref-cmd-lock).
      UFS:
      #cmd("250 File deleted"). JES: cancels the job and removes its output
      (@ref-cmd-jes).],
    [#cmd("MKD")], [MVS: creates a partitioned data set (#cmd("257 'NAME' created.")\; #cmd("501") for a name with a member, @ref-cmd-member); #cmd("SITE DIRECTORY")
      sets the directory blocks, #cmd("DEFDIRECTORY") by default (10), and
      #cmd("SITE RETPD") the retention period (@ref-site-retpd). The user needs
      ALTER for the name. A name that no profile covers is refused, unless its
      first qualifier is the user ID. Without the access the reply is
      #cmd("550 Access denied to NAME"), and nothing is created (FTPD 1.4.0).
      UFS: #cmd("257 \"PATH\" directory created").],
    [#cmd("RMD")], [MVS: deletes a data set, never a member (#cmd("501") for a name with a member, @ref-cmd-member). UFS: #cmd("250 Directory removed")\; a directory that is not empty gets #cmd("550").],
    [#cmd("RNFR")], [MVS: #cmd("350 RNFR accepted. Please supply new name for RNTO."). UFS: #cmd("350 File exists, ready for destination").],
    [#cmd("RNTO")], [MVS: renames a data set or a member (#cmd("250 OLD renamed to NEW")). The command must
      follow #cmd("RNFR") at once. For a data set see @ref-cmd-rename. A member of
      a partitioned data set whose retention period has not expired is not
      renamed: #cmd("550") with the date (@ref-site-retained) (FTPD 1.4.0). The
      rename of a member waits for an upload into the data set (@ref-cmd-lock).
      UFS: #cmd("502 Rename not supported for UFS").],
  )
]

In the MVS view the replies to a delete that fails are:

#tab(caption: [Replies to a DELE or RMD that fails])[
  #table(columns: (3in, 1fr),
    [Reply], [When],
    [#cmd("550 DELE fails: NAME does not exist.")], [#cmd("DELE"), the name is
      not cataloged. #cmd("RMD") answers #cmd("550 \"NAME\" data set does not exist.").],
    [#cmd("550 NAME is on a volume that is not mounted.")], [@ref-cmd-volume.],
    [#cmd("450 NAME is being changed by another request, ...")],
      [#cmd("DELE") of a member while another request has the data set
      (@ref-cmd-lock).],
    [#cmd("550 DELE fails: NAME could not be allocated, it may be in use.")],
      [#cmd("DELE"), FTPD cannot allocate the data set, as a rule because
      another job holds it.],
    [#cmd("550 NAME is retained until YYYY-MM-DD (YYYY.DDD) and is not opened for writing before then.")],
      [#cmd("DELE") of a member, the retention period of the partitioned data
      set has not expired. For the other texts see @ref-site-retained.],
    [#cmd("550 Cannot remove NAME, it could not be allocated and may be in use.")],
      [The same for #cmd("RMD").],
    [#cmd("550 DELE fails: NAME could not be deleted -- reason (IDCAMS rc=n).")],
      [#cmd("DELE"), IDCAMS did not delete.],
    [#cmd("550 Cannot remove NAME -- reason (IDCAMS rc=n).")],
      [The same for #cmd("RMD").],
  )
]

#cmd("DELE") of a catalog entry whose data set is not on its volume removes the
entry.

== Access to Data Sets <ref-cmd-access>

#idx("data set", "access")#idx("RACF indicator")#idx("S913")#idx("550", "access denied")
In the MVS view FTPD asks RAKF for the logged-in user before a command reads or
changes a data set (class #cmd("DATASET")):

#tab(caption: [Access checked per command])[
  #table(columns: (3.4in, 1fr),
    [Command], [Access],
    [#cmd("RETR"), #cmd("LIST") and #cmd("NLST") of members], [READ],
    [#cmd("STOR"), #cmd("APPE") of a data set or a member of a data set that
      exists], [UPDATE],
    [#cmd("STOR"), #cmd("APPE") and #cmd("MKD") that create a data set], [ALTER],
    [#cmd("DELE"), #cmd("RMD"), #cmd("RNFR"), #cmd("RNTO")], [ALTER],
  )
]

A refusal is #cmd("550 Access denied to NAME"). When no profile covers the name,
the answer depends on the case:

#tab(caption: [A name that no profile covers])[
  #table(columns: (3.4in, 1fr),
    [Case], [FTPD],
    [The first qualifier is the user ID], [Allows: RAKF permits it.],
    [A data set that #cmd("STOR"), #cmd("APPE") or #cmd("MKD") would create],
      [Refuses with #cmd("550").],
    [A data set that is RACF indicated, and #cmd("RETR"), #cmd("STOR"),
      #cmd("APPE"), a member list, or #cmd("DELE"), #cmd("RNFR") or #cmd("RNTO")
      of a member], [Refuses with #cmd("550") (FTPD 1.4.0; before, abend S913,
      and #cmd("550") for #cmd("DELE") of a member).],
    [A data set without the RACF indicator], [Allows.],
    [#cmd("DELE"), #cmd("RMD"), #cmd("RNTO") of a whole data set], [Lets it
      pass. MVS applies its own check.],
  )
]

The RACF indicator is a flag in the VTOC entry of a data set. The data sets of a
standard system have it. For a catalog alias, FTPD asks about the name of the
data set that it opens when that data set has the indicator.

#idx("master catalog")
A new data set whose first qualifier has no alias is cataloged in the master
catalog, and also needs UPDATE on that catalog. Without it the reply is
#cmd("550 Cannot allocate dataset NAME") (#cmd("STOR"), #cmd("APPE")) or
#cmd("550 Cannot create NAME") (#cmd("MKD")). The normal remedy is an alias for
the first qualifier. The _FTPD User's Guide_, "Controlling Access to Data
Sets", describes it.

== Renaming a Data Set <ref-cmd-rename>

#idx("rename", "data set")#idx("RNTO", "data set")#idx("VSAM")
#idx("generation data group")#idx("alias")
#cmd("RNFR") of a data set checks ALTER and that the name is cataloged, and
answers #cmd("350"). #cmd("RNTO") does the rename: FTPD catalogs the new name,
renames the data set on each of its volumes and uncatalogs the old name. Every
volume has to be mounted. The new catalog entry carries the volumes and device
types; an owner or expiration date of the old entry is not carried over, and an
entry for the system residence volume gets the serial number of that volume.
The aliases of the data set are defined again for the new name, which is not
possible in another catalog. A new name that belongs into the master catalog
needs UPDATE on that catalog.

In the table, OLD is the name of #cmd("RNFR"), NEW the name of #cmd("RNTO") and
VOL a volume serial. With every #cmd("550") but the one for a rename that
failed part way, the data set keeps its old name.

#tab(caption: [Replies to RNTO for a data set])[
  #table(columns: (3in, 1fr),
    [Reply], [When],
    [#cmd("250 OLD renamed to NEW")], [The data set is renamed.],
    [#cmd("250 OLD renamed to NEW; OLD is still cataloged.")], [Renamed, but the
      old catalog entry could not be removed (#cmd("FTPD079W")).],
    [#cmd("250 OLD renamed to NEW; not every alias of it was kept.")], [Renamed,
      but an alias could not be defined for NEW (#cmd("FTPD084W")).],
    [#cmd("550 Rename fails: NEW already exists.")], [NEW is cataloged.],
    [#cmd("550 Access denied to NEW")], [No ALTER for NEW.],
    [#cmd("550 OLD is on a volume that is not mounted.")], [@ref-cmd-volume.],
    [#cmd("550 Rename fails: OLD could not be allocated, it may be in use.")],
      [Another job holds the data set, as a rule.],
    [#cmd("550 Rename fails: OLD does not exist.")], [OLD is no longer
      cataloged.],
    [#cmd("550 Rename fails: OLD is on too many volumes.")], [More than 20
      volumes.],
    [#cmd("550 Rename fails: OLD is not a data set on volume VOL.")], [The VTOC
      of a cataloged volume has no such data set. A catalog alias gets this
      reply too.],
    [#cmd("550 Rename fails: OLD is a VSAM data set.")], [VSAM data sets are
      not renamed.],
    [#cmd("550 Rename fails: the catalog entry of OLD cannot be listed.")],
      [FTPD could not read the entry.],
    [#cmd("550 Rename fails: OLD is a catalog alias.")], [OLD is an alias, and
      the volume holds a data set of the alias name.],
    [#cmd("550 Rename fails: OLD has more than 32 aliases.")], [Such a data set
      is not renamed.],
    [#cmd("550 Rename fails: OLD is a generation of a generation data group.")],
      [Generations are not renamed.],
    [#cmd("550 Rename fails: NEW would be a generation of a generation data group.")],
      [NEW has the form #cmd("group.GnnnnVnn") and the group exists.],
    [#cmd("550 Rename fails: cannot tell whether NEW would be a generation.")],
      [NEW has that form, and FTPD could not find out whether the group
      exists.],
    [#cmd("550 Rename fails: NEW cannot be cataloged.")], [The catalog refused
      the new entry: a name of the form #cmd("group.GnnnnVnn") without a group,
      no UPDATE on the master catalog, or another catalog error.],
    [#cmd("550 Rename fails: NEW already exists on volume VOL.")], [The volume
      holds a data set of the new name that is not cataloged.],
    [#cmd("550 Rename of OLD to NEW failed on volume VOL.")], [The rename on the
      volume failed. Volumes renamed before are renamed back. When the new
      catalog entry cannot be removed, the console shows #cmd("FTPD083W").],
    [#cmd("550 Rename of OLD to NEW failed part way; both names are cataloged.")],
      [A volume could not be renamed back (#cmd("FTPD078W")).],
  )
]

== Volumes That Are Not Mounted <ref-cmd-volume>

#idx("volume", "not mounted")#idx("550", "volume not mounted")
FTPD does not ask the operator to mount the volume of a data set. A volume that
a command needs
has to be mounted and its device online, every volume of a data set on several
volumes. The reply is #cmd("550 NAME is on a volume that is not mounted."),
with the name of the data set, also for a member. FTPD 1.3.4 and earlier let the
system ask for the mount (#cmd("IEF238D")) and sent no reply until the request
was answered. The volume of a user catalog is a different case
(@ref-cmd-usercat).

#tab(caption: [Commands on a volume that is not mounted])[
  #table(columns: (2.5in, 1fr),
    [Command], [Reply],
    [#cmd("RETR"), #cmd("STOR"), #cmd("APPE") (data set and member)],
      [the #cmd("550") above],
    [#cmd("DELE") (data set and member), #cmd("RMD")], [the #cmd("550") above],
    [#cmd("RNFR") of a member], [the #cmd("550") above],
    [#cmd("RNTO") of a member, when the volume is taken away after the
      #cmd("RNFR")], [the #cmd("550") above],
    [#cmd("RNFR") of a data set], [#cmd("350")\; the #cmd("RNTO") that follows
      gets the #cmd("550")],
    [#cmd("LIST"), #cmd("NLST") of the members, after a #cmd("CWD") into the
      data set made while the volume was mounted], [the #cmd("550") above],
    [#cmd("LIST"), #cmd("NLST") of #cmd("'DSN(pattern)'")],
      [#cmd("550 No data sets found.")],
    [#cmd("CWD")], [#cmd("250"), the name becomes a prefix],
    [#cmd("LIST"), #cmd("NLST") of data set names], [the names\; #cmd("LIST")
      shows the volume and no attributes],
  )
]

#cmd("SITE VOLUME") refuses a volume that is not mounted when it is given
(@ref-site).

=== A User Catalog on a Volume That Is Not Mounted <ref-cmd-usercat>

#idx("user catalog", "volume not mounted")#idx("IEF238D", "user catalog")
The high level qualifier of a name can be an alias of a user catalog on a volume
that is not mounted. For most commands the system then asks the operator
(#cmd("IEF238D FTPD - REPLY DEVICE NAME OR 'CANCEL'.")), and FTPD sends no reply
until the request is answered. Other sessions can be held up while the request
is open. #cmd("RETR") does not ask. The replies are those after the answer
#cmd("CANCEL").

#tab(caption: [Commands below the alias of a user catalog that is not mounted])[
  #table(columns: (1.7in, 0.8in, 1fr),
    [Command], [Requests], [Reply],
    [#cmd("LIST"), #cmd("NLST") of data set names], [one],
      [#cmd("451 Cannot read the catalog for LEVEL.")],
    [#cmd("LIST"), #cmd("NLST") of #cmd("'DSN(pattern)'")], [one],
      [#cmd("550 No data sets found.")],
    [#cmd("CWD"), name of two or more qualifiers without a period at the end],
      [one], [#cmd("250"), the name becomes a prefix],
    [#cmd("CWD"), the alias alone or a name with a period at the end], [none],
      [#cmd("250")],
    [#cmd("RETR") of a data set], [none], [#cmd("550 Data set NAME not found")],
    [#cmd("RETR") of a member], [none],
      [#cmd("550 Request nonexistent member NAME(MEMBER) to be sent.")],
    [#cmd("STOR"), #cmd("APPE") of a data set], [two],
      [#cmd("125") after the first request, then
      #cmd("550 Cannot allocate dataset NAME")],
    [#cmd("STOR") of a member], [one],
      [#cmd("550 NAME(MEMBER) requests a nonexistent partitioned data set. Use MKD command to create it.")],
    [#cmd("DELE") of a data set or member], [one],
      [#cmd("550 DELE fails: NAME does not exist.")],
    [#cmd("RNFR") of a data set or member], [one],
      [#cmd("550 RNFR fails: NAME does not exist.")],
    [#cmd("RNTO"), only the new name below the alias], [two],
      [#cmd("550 Rename fails: NEW cannot be cataloged.")],
    [#cmd("MKD")], [one], [#cmd("550 Cannot create NAME")],
    [#cmd("RMD")], [one], [#cmd("550 \"NAME\" data set does not exist.")],
    [#cmd("SIZE"), #cmd("MDTM")], [none],
      [#cmd("502"), as for every name of the MVS view],
  )
]

== Member Names <ref-cmd-member>

#idx("member", "name form")#idx("parenthesis")#idx("501", "member")
A command that takes a name reads the whole name, the member included. This
holds for #cmd("RETR"), #cmd("STOR"), #cmd("APPE"), #cmd("DELE"), #cmd("RNFR"),
#cmd("RNTO") and, in the forms of @ref-cmd-list, #cmd("LIST") and #cmd("NLST").
#cmd("CWD") (@ref-cmd-cwd-mvs), #cmd("MKD") and #cmd("RMD") act on a whole data
set or a prefix and take no member: a name with a parenthesis gets
#cmd("501 Invalid data set name ..."), before FTPD asks RACF, the catalog or
IDCAMS anything. A member is exactly
#cmd("(NAME)") at the end of the name. #cmd("NAME") is not empty and holds the
characters that a qualifier holds: the letters, the digits, #cmd("@"),
#cmd("#"), #cmd("$") and #cmd("-"). FTPD folds it to upper case and cuts it
to 8 characters. The character check is made for the commands that name one
member (#cmd("RETR"), #cmd("STOR"), #cmd("APPE"), #cmd("DELE"), #cmd("RNFR"),
#cmd("RNTO")). #cmd("LIST") and #cmd("NLST") check the form only: the text
between the parentheses is a filter, and a character that a member name cannot
hold finds no member (#cmd("550 No data sets found.")).

#tab(caption: [Member forms and the answer to them])[
  #table(columns: (1.9in, 1fr),
    [Form], [Answer],
    [#cmd("'DSN(NAME)'"), #cmd("DSN(NAME)")], [In a command that names one
      member: the member #cmd("NAME"). Without quotes the working directory is
      put in front of #cmd("DSN"). #cmd("CWD"), #cmd("MKD") and #cmd("RMD"):
      #cmd("501 Invalid data set name ..."), and the working directory, the
      data set and the member stay as they were.],
    [#cmd("'DSN(NAME.ext)'")], [In a command that names one member: the member
      #cmd("NAME"). FTPD cuts the extension off after it checked its
      characters.],
    [#cmd("'DSN(*)'"), #cmd("'DSN(AL%)'")], [In #cmd("LIST") and #cmd("NLST")
      the members that fit. Any other command: #cmd("501 A qualifier in ... contains an invalid character") (@ref-reply-501).],
    [#cmd("'DSN()'")], [In #cmd("LIST") and #cmd("NLST") every member. Any
      other command: #cmd("501 Invalid data set name ...").],
    [#cmd("'DSN(.ext)'")], [In a command that names one member:
      #cmd("501 Invalid data set name ..."). No member
      name is left once the extension is cut off. FTPD 1.3.1 and earlier took
      the name for the data set itself, and #cmd("DELE") deleted it.],
    [#cmd("'DSN(NAME'"), #cmd("'DSN(NAME)(OTHER)'"), #cmd("'DSN(NAME)x'")],
      [#cmd("501 Invalid data set name ..."), and nothing else happens.],
    [#cmd("'DSN(A_B)'"), a character that a qualifier cannot hold inside the
      parentheses], [In #cmd("RETR"), #cmd("STOR"), #cmd("APPE"), #cmd("DELE"),
      #cmd("RNFR") and #cmd("RNTO"): #cmd("501 Invalid data set name ..."), and
      nothing else happens. In #cmd("LIST") and #cmd("NLST") the text is a
      filter that no member fits: #cmd("550 No data sets found.").],
    [In a partitioned data set after #cmd("CWD"): #cmd("name"),
      #cmd("name.ext")], [The member #cmd("NAME"), built as
      #cmd("PDS(NAME)") from the partitioned data set. A character that a
      member name cannot hold, such as #cmd("_"), gets
      #cmd("501 Invalid data set name ...") with the name FTPD built. A name
      that is empty once the extension is cut off, such as #cmd(".x"), gets
      #cmd("501 Invalid dataset name"). #cmd("MKD name") and #cmd("RMD name")
      get #cmd("501 Invalid data set name ...") for a name that is a member
      form here, as does #cmd("CWD name").],
  )
]

The text of the reply is #cmd("501 Invalid data set name \"'NAME'\".  Use MVS Dsname conventions.")
with the resolved name in upper case. A member that FTPD accepts can still be
answered by the command with its own reply, such as #cmd("550") for a member
that does not exist. FTPD 1.3.1 and earlier read a name only up to the first
parenthesis. A character that a member name cannot hold reached the security
check and the system. On some systems #cmd("RMD 'DSN(MEMBER)'") deleted the
member and answered #cmd("250")\; on others it was answered with #cmd("550")
and deleted nothing. The _FTPD User's Guide_, "Working with
Data Sets", has a session.

== The JES View <ref-cmd-jes>

#idx("JES", "commands")
The JES view starts with #cmd("SITE FILETYPE=JES") and ends with
#cmd("SITE FILETYPE=SEQ"). In it, five commands go to JES2 and the others work
as before:

#tab(caption: [Commands in the JES view])[
  #table(columns: (1.25in, 1fr),
    table.header([Command], [Behaviour]),
    [#cmd("STOR any")], [Submits the data as a job. The file name is ignored.
      Reply: #cmd("125 Sending Job to JES internal reader FIXrecfm 80"), then
      #cmd("250-It is known to JES as JOBnnnnn") and
      #cmd("250 Transfer completed successfully."). FTPD adds #cmd("NOTIFY"),
      #cmd("USER") and #cmd("PASSWORD") to the JOB statement, with the comma
      that binds them directly behind its operand field.
      #cmd("550 JOB statement cannot be continued with the credentials; job not submitted")
      if the statement cannot take them, and then none of its cards reaches JES2
      (@ref-reply-550-job). Since FTPD 1.3.3. A stream without a JOB statement
      is answered #cmd("550 No JOB statement found; job not submitted")
      (@ref-reply-550-nojob), and a byte #cmd("X'00'") in a card reaches JES2
      as a blank, in #cmd("TYPE A") and #cmd("TYPE I") (both FTPD 1.4.0). A
      transfer that is cut off gets #cmd("426"), and the job does not start
      (@ref-reply-426).],
    [#cmd("LIST"), #cmd("NLST")], [The list of jobs, filtered by the owner,
      the job name and the status of #cmd("SITE"). At most 200 entries.],
    [#cmd("LIST JOBnnnnn")], [The spool files of one job in the z/OS layout:
      the job line, a line of dashes, a table with the ID of each file and the
      last line #cmd("N spool files"). The ID is the number of
      #cmd("RETR JOBnnnnn.n"). Only the files that #cmd("RETR") can send are
      listed, at most 999 (FTPD 1.3.3; before it the list had its own layout).
      The columns #cmd("STEPNAME") and #cmd("PROCSTEP") are the name of the
      #cmd("EXEC") statement in the job and the name of the step in its
      procedure, empty for a step outside a procedure (FTPD 1.3.4; before it
      #cmd("STEPNAME") was the step of the procedure and #cmd("PROCSTEP") the
      name of the procedure).
      #cmd("550 Jobid JOBnnnnn not found for JESJOBNAME=n, JESSTATUS=s, JESOWNER=o")
      if there is none, if the job is not in the status of
      #cmd("SITE JESSTATUS"), if the session may not see it, or if the ID has a
      #cmd("*") or a pattern. For an ID of the right form it is the reply of
      #cmd("RETR") and #cmd("DELE")\; they refuse a pattern with #cmd("501").],
    [#cmd("RETR JOBnnnnn")], [All output files of the job, each followed by
      the line #cmd(" !! END OF JES SPOOL FILE !!"). FTPD makes the argument
      upper case and checks its form before it asks JES2: #cmd("JOB"),
      #cmd("STC") or #cmd("TSU") and exactly five digits. Anything else is
      answered with #cmd("501 Invalid job ID"), and #cmd("501 Missing job ID")
      is the reply to no argument.],
    [#cmd("RETR JOBnnnnn.n")], [The output file number n, counted from 1. The
      input files of the job are not counted.],
    [#cmd("DELE JOBnnnnn")], [Cancels the job and removes its output:
      #cmd("250 Cancel successful"). The form of the argument is checked as for
      #cmd("RETR"), without the number of a spool file: a malformed ID, a
      pattern and an ID with a point get #cmd("501 Invalid job ID"), and
      #cmd("501 Missing job ID") is the reply to no argument.
      #cmd("550 Access denied - cannot cancel JOBnnnnn")
      when JES2 refuses, and for a job of another user that the session may
      read but not update.],
  )
]

#cmd("SITE JESSTATUS") (@ref-site-jesstatus) limits #cmd("LIST"),
#cmd("NLST"), #cmd("RETR") and #cmd("DELE") to the jobs in one status. A job
outside the filter is answered like an unknown job.

The commands act on the own jobs of the session. A job of another user is
listed, read and cancelled only when the RAKF class #cmd("JESSPOOL") gives the
session READ, and UPDATE for #cmd("DELE") (@ref-site-jesowner). A job that the
session may not see is answered like an unknown job, so the reply does not tell
whether it exists.

The replies to errors, the format of the lists and the rules for JCL are in
the _FTPD User's Guide_, "Submitting Jobs and Reading Their Output" and "Working with Files in UFS".
