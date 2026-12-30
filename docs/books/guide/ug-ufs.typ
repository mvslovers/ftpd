#import "../bookmaster/bookmaster.typ": *

= Working with Files in UFS <ug-ufs>

#idx("UFS")#idx("UFSD")#idx("HFS")
UFS is the Unix-like file system of the UFSD (ufsd) address space. FTPD shows
it to a client as a tree of directories and files, as an FTP server on Unix
does. FTPD talks to UFSD for this. UFSD is optional: without it, FTPD works
with data sets and JES. FTPD 1.4.0 and later need UFSD 2.0.0 or later
(@ug-install-ufsd). When UFSD does not answer (it is stopped, or of another
release), the first UFS command of a session gets
#cmd("550 UFS service not available"), and the session stays in the data set
view.

#note[*A defect* (ftpd\#474): a session that is in the UFS view when UFSD stops
answers every UFS command with #cmd("451 UFS error"), also after UFSD has been
started again. The data set view goes on working in that session. Log in again
to reach UFS.]

The sessions in this chapter use the same client as the rest of the book
(@ug-first-read). The file #cmd("report.txt") is a text file of the local
directory.

== Switching to UFS and Back <ug-ufs-switch>

#idx("CWD", "UFS")
The working directory decides the view. #cmd("cd") (#cmd("CWD")) with a name
that starts with a slash switches to UFS, and a name in single quotes switches
back to the data set view (@ug-data-cwd). One session shows all the tasks of this
chapter. It switches, makes a directory, writes a file into it, lists the
directory, asks for the size and the time of the file, fetches the file and
compares it with the original, then tries to rename and to append, deletes the
file and the directory, asks for files that are not there, and returns to the
data set view:

#screen(raw(read("../ex/ug-ufs/f-ufs.txt"), block: true))

The first reply is #cmd("250 HFS directory /u/ibmuser is the current working directory"), and #cmd("pwd") then shows the path without quotes, which is the
sign of the UFS view. In the UFS view:

- A #cmd("cd") to a name without a leading slash moves relative to the current
  directory, and #cmd("cdup") (#cmd("CDUP")) goes to the parent. The path may
  contain #cmd(".") and #cmd(".."), and double slashes. FTPD resolves them. A
  path cannot go above the root: #cmd("..") at the root stays at the root. A
  path that is too long gets #cmd("550 Invalid path").
- A #cmd("cd") to a directory that does not exist gets
  #cmd("550 File or directory not found"), and the working directory stays.
- #cmd("cd 'IBMUSER.'") with the quotes returns to the data set view. The reply
  is the one of the data set view, and #cmd("pwd") shows the prefix again.

== Who May Read and Write <ug-ufs-perm>

#idx("permissions", "UFS")#idx("550 Permission denied")#idx("OWNER()")
#idx("/etc/passwd")#idx("nobody")#idx("uid")
FTPD tells UFSD the user ID and the group of the session once, before the first
UFS command. When UFSD refuses them, the session gets no UFS access
(@ug-ufs-refused). After that, UFSD decides on every command what the user may
do, and a refusal is #cmd("550 Permission denied"). With UFSD 2.0 and later two
rules apply:

- The #cmd("OWNER()") of a #cmd("MOUNT") statement of UFSD, when it has one,
  names the only user ID that may write to that disk.
- Each directory and file has an owner, a group and permission bits, as on
  Unix. UFSD takes the number of the user (the uid) from the line of the user ID
  in its file #cmd("/etc/passwd"). A user ID without a line there is the user
  #cmd("nobody").

#cmd("OWNER()") alone is therefore not enough to write. A disk that
#cmd("UFSFMT") formats has a root directory with the mode #cmd("rwxr-xr-x"),
and it belongs to the #cmd("UID") of the format job, or to the uid 0 when the
job names none. Only that user writes there. So a user who is to write into
such a disk needs both:

- a line in #cmd("/etc/passwd") of UFSD, and
- a root directory of the disk that belongs to the uid of that line.

The same holds for a directory that users share, such as #cmd("/tmp"): with the
mode #cmd("rwxr-xr-x") only its owner writes there.

In this session #cmd("MVSCE01") logs in. The disk at #cmd("/u/mvsce01") is
mounted with #cmd("OWNER(MVSCE01)"), but it was formatted with #cmd("UID 1000"),
and #cmd("MVSCE01") has no line in #cmd("/etc/passwd"). The user can change
into the directories and list them, and every write is refused:

#screen(raw(read("../ex/ug-ufs/f-perm.txt"), block: true))

Each #cmd("put") is refused after the #cmd("150"). FTPD opens the data
connection first and the file after it, so that a #cmd("put") that ends in
#cmd("425") leaves a file as it was (@ug-data-cut). #cmd("tnftp") then also
reports the bytes that it sent. None of them was stored: the #cmd("550") is the
result of the command.

The session of @ug-ufs-switch is the other case: #cmd("IBMUSER") has a line
with the uid 1000, and the disk at #cmd("/u/ibmuser") belongs to that number.

The users, the owners and the modes are those of UFSD. Its administrator sets
them up as the _UFSD User's Guide_ describes in "Permissions of Files and
Directories", "Setting Up the Users" and "Changing the Users on a Running
Server". A session that is open when the files change keeps what it was given.
Log in again after a change.

== When UFS Access Is Refused <ug-ufs-refused>

#idx("550", "UFS")#idx("UFS", "access refused")#idx("ufs_setuser")
#idx("user ID", "UFS session")
Before FTPD runs the first UFS command of a session, it asks UFSD to give the
UFS session the user ID and the group of the user who is logged in. UFSD
checks the owners and permissions of the file system against this user. When
this step fails, FTPD frees the UFS session, writes one line at the level WARN
to the log, and refuses the command. The reply says why:

#tab(caption: [Replies when the UFS session cannot be set up])[
  #table(columns: (1.6in, 1fr),
    [Reply], [Cause],
    [#cmd("550 UFS access refused: Operation not permitted")],
      [UFSD refused the user ID (return code 84). FTPD sends the same reply
      when the session has no ACEE of its user\; it does not ask UFSD then.],
    [#cmd("550 UFS access refused: Permission denied")],
      [UFSD answered with the code for a refused permission (return code 72).],
    [#cmd("550 UFS access refused")],
      [UFSD answered with any other return code.],
    [#cmd("550 UFS service not available")],
      [The call did not get through to UFSD: UFSD is stopped, or it is of
      another release. The reply does not say which.],
  )
]

The line in the log is
#cmd("[WARN ] ftpd_ufs_get: ufs_setuser for USER failed, rc=RC, UFS access refused").
#cmd("USER") is the user ID of the session. #cmd("RC") is the return code that
UFSD gave, or #cmd("-1") when the call did not get through. FTPD writes no
line when the session has no ACEE.

FTPD keeps no UFS session after a refusal. The next UFS command asks UFSD
again, and a #cmd("cd") to a path leaves the session in the view it was in.
Before FTPD 1.4.0 FTPD ignored a failed step and went on with the session.

== Listing, Reading and Writing Files <ug-ufs-files>

#idx("LIST", "UFS")
#cmd("dir") and #cmd("ls") (#cmd("LIST"), and #cmd("NLST") with #cmd("nlist"))
show the working directory. The first reply is
#cmd("150 Opening data connection for file list"). #cmd("LIST") sends every
entry as a line in the Unix long format, and #cmd("NLST") sends the names only.
The long format is: permissions, link count,
owner, group, size, date and name. Owner and group are numbers, the uid and the
gid (@ug-ufs-perm), not names. The date is always month, day and time, without a
year. The entries #cmd(".") and #cmd("..") are not listed. In the session the
directory #cmd("/u/ibmuser") holds one entry at the start, the directory
#cmd("etc"), which #cmd("UFSFMT") of UFSD 2.0 makes on every disk that it
formats. In #cmd("tnftp"), #cmd("ls")
and #cmd("dir") both send #cmd("LIST"), so both show the long format (see
"Client Commands and Protocol Commands" in the _FTPD Reference_).

#cmd("put") and #cmd("get") (#cmd("STOR") and #cmd("RETR")) answer
#cmd("150 Opening data connection for") and the path of the file, and
#cmd("226 Transfer complete") at the end. #cmd("put") replaces a file that
exists. The file that went up and the file that came back are the same in the
session, shown by the #cmd("diff") of the client. A #cmd("get") that cannot read
the file to the end does not get the #cmd("226")
(@ug-ufs-read-errors).

#cmd("size") and #cmd("modtime") (#cmd("SIZE") and #cmd("MDTM")) work in the UFS
view: the reply is #cmd("213") with the size in bytes or the time of the last
change. The client prints the time in its own form. In the data set view both
commands get #cmd("502") (@ug-data-manage).

#idx("TYPE", "UFS")
In text mode (#cmd("ascii")) FTPD converts the content between ASCII and
EBCDIC, as it does for data sets. For UFS files the EBCDIC code page is
IBM-1047. For data sets it is IBM-037 (@ug-data-retr). A few characters differ
between the two, for example the square brackets. Use binary mode
(#cmd("binary")) for a file that is not text. FTPD then sends the bytes as they
are.

== Making, Renaming and Deleting <ug-ufs-manage>

The second half of the session shows the commands that change the directory
tree:

- #cmd("mkdir") (#cmd("MKD")) answers #cmd("257 \"/u/ibmuser/work\" directory created") with the full path.
- #cmd("delete") (#cmd("DELE")) answers #cmd("250 File deleted"), and a second
  #cmd("delete") of the same file gets #cmd("550 File or directory not found").
- #cmd("rmdir") (#cmd("RMD")) answers #cmd("250 Directory removed"). It refuses
  a directory that is not empty.
- #cmd("rename") sends #cmd("RNFR") and #cmd("RNTO"). The first one answers
  #cmd("350 File exists, ready for destination"), and the second one answers
  #cmd("502 Rename not supported for UFS"). A file cannot be renamed in UFS with
  FTP. Copy it under the new name and delete the old one.
- #cmd("append") (#cmd("APPE")) answers #cmd("502 APPE not supported for UFS").
  Append works for data sets only (@ug-data-manage).

== When a File Cannot Be Written <ug-ufs-errors>

#idx("552", "UFS")#idx("inode")
The replies to a failed #cmd("put") depend on the cause:

#tab(caption: [Errors of STOR in the UFS view])[
  #table(columns: (1.6in, 1fr),
    table.header([Reply], [Cause]),
    [#cmd("552 No inodes available")],
      [The file system has no free inode and cannot create the file.
      #cmd("mkdir") gets the same reply. A retry gets the same answer. Before
      FTPD 1.3.0 the reply was #cmd("452"), which invites a client to try
      again.],
    [#cmd("552 Requested file action aborted: no space for the file. ...")],
      [The file system is full during the write, or the file has reached the
      largest size that UFS supports. The text ends with "The file on the
      server is incomplete."],
    [#cmd("452 No space left on device")],
      [UFSD reports a lack of space when the file is created or for a command
      other than #cmd("STOR"), for example #cmd("MKD"). A retry later can
      work. A lack of space during the write is the #cmd("552") above.],
    [#cmd("451 Write failed on the server after n bytes received: the file is incomplete.")],
      [The write failed and UFSD gave no reason, or the request never reached
      UFSD. Since FTPD 1.3.1 the second case is this reply; it is never a
      success.],
    [#cmd("426 Transfer aborted, data connection lost: PATH is incomplete.")],
      [The data connection broke. At a stop of FTPD the text says
      #cmd("FTPD is shutting down") instead (@ug-ops-stop).],
    [#cmd("426 Transfer aborted, no data for 60 seconds: PATH is incomplete.")],
      [The client sent nothing for 60 seconds (@ug-data-cut).],
    [#cmd("553 Path name too long")], [The name is longer than UFS allows.],
  )
]

With UFSD 2.0 a file in UFS can have at most 4 GB − 1 bytes. A disk is usually
much smaller, so the free space on the disk is the limit in practice. Up to FTPD
1.3.4, with UFSD 1.5, a file could have about 4 MB at most.

After a failed #cmd("put") the incomplete file stays in the directory. FTPD
cannot tell a file that the command has created from one that it has replaced,
and the replaced content is gone in both cases. Delete the file or send it
again.

Other errors of UFSD map to these replies: #cmd("550") for a missing file or
directory, a file that exists, a name that is not a directory or is one, a
directory that is not empty, a file system that is read-only, and a refused
permission. #cmd("451") is the reply for an I/O error and for any other code.

UFSD 2.0 adds return codes, and FTPD 1.4.0 answers each with its own text.
Before FTPD 1.4.0 all six got #cmd("451 UFS error"):

#tab(caption: [Replies for the return codes that UFSD 2.0 adds])[
  #table(columns: (1.6in, 1fr),
    [Reply], [Cause],
    [#cmd("550 Operation not permitted")],
      [UFSD does not permit the operation for this user.],
    [#cmd("550 Too many symbolic links")],
      [A path leads through too many symbolic links.],
    [#cmd("550 Not on the same file system")],
      [The operation needs both names on the same file system.],
    [#cmd("550 Too many links")], [The file has too many links.],
    [#cmd("550 Resource busy")],
      [The object is in use. A mount point is such an object.],
    [#cmd("450 File is locked")],
      [Another open file holds a lock on the file. A retry can work when that
      file is closed.],
  )
]

A retry of a #cmd("550") reply gets the same answer. In this table,
#cmd("450") is the one that invites a retry. The codes with their numbers are in the
_FTPD Reference_, "The UFS Replies for UFSD Return Codes".

== When a File Cannot Be Read <ug-ufs-read-errors>

#idx("451", "UFS")#idx("426", "UFS")#idx("RETR", "UFS")
FTPD sends #cmd("226 Transfer complete") for a #cmd("get") only when it has
sent the file to the end. Two things can stop a #cmd("get") after the data has
begun to flow. In both cases FTPD closes the data connection, and the reply
says how many bytes FTPD had sent:

#tab(caption: [Errors of RETR in the UFS view])[
  #table(columns: (1.6in, 1fr),
    [Reply], [Cause],
    [#cmd("451 Read error on the server after n bytes: transfer is incomplete.")],
      [FTPD could not read the file to the end. The read failed in UFSD, or
      the request never reached UFSD. The client holds the first #cmd("n")
      bytes of the file.],
    [#cmd("426 Transfer aborted: data connection lost after n bytes.")],
      [A send on the data connection failed, so the client did not receive the
      rest. When the read failed as well, this reply is the one FTPD sends. At
      a stop of FTPD the text says #cmd("FTPD is shutting down") instead
      (@ug-ops-stop).],
  )
]

Before FTPD 1.3.3 both cases were answered with #cmd("226 Transfer complete"),
and a client kept a part of the file as if it were the whole.
A client that checks the reply code sees the failure now.

A transfer that fails is not counted in the number of transfers that FTPD
writes to the log at the end of the session (@ug-ops-log). FTPD writes one
line at the level ERROR for the failure to the log, and none to the console:

- #cmd("[ERROR] RETR: read failed on PATH after N bytes sent (rc=RC)") goes
  with #cmd("451"). #cmd("RC") is the return code that UFSD gave for the
  failing request, or #cmd("-1") when the request never reached UFSD.
- #cmd("[ERROR] RETR: data connection lost on PATH after N bytes"), or
  #cmd("FTPD is shutting down") in place of the first words, goes with
  #cmd("426").

#cmd("PATH") is the path that FTPD resolved from the name that the client
sent. Fetch the file again after the cause is removed.
