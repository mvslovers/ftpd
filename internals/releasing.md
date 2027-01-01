# Releasing FTPD

Moved here from `CLAUDE.md`. The ecosystem-wide rules (id format, burned
ids, `DELETE`, the element-ownership wall, `LIST`) are in
`~/repos/mvs/.workspace/context/smp.md`; this file holds what is particular
to ftpd. Read both before cutting a release.

## Release acceptance: the package the CI builds

Board decision of 2026-11-08, after mvsMF 1.4.1 and FTPD 1.3.4 were
published with guides that described a different install job than the one
in the package.

**The release is accepted on the package the CI builds, never on one built
locally.** `release.yml` runs mbt's reusable `release3.yml`, which installs
the newest mbt 3 release at the time of the run, which then runs the one
`[toolchain] mbt` names. Since 1.4.0 the pin is one patch release, `"3.2.1"`.
Up to 1.3.4 it was `"3.0"`, which any 3.0.x satisfies, so an older local mbt
did not switch and built a package of its own. That is how it went wrong
twice: the candidates were packaged locally by an mbt whose install
job still ran the `ACCEPT`; the published packages (mbt 3.0.1,
mvslovers/mbt#328) have an install job that ends after the `APPLY` and a
separate accept job, `ftpd-<version>-accept.jcl` (job `FTPDACC`: `GUARD`,
`NOTAPPL`, `ACCEPT`, `CLEANUP`), and nobody had compared the guides with them.

- What is measured for the release (first install, upgrade, removal, the
  guides, the release page) is the artefact of the release run
  (`gh release download vX.Y.Z -R mvslovers/ftpd`, checksums against the
  assets) or a CI build of the same commit. A local `mbt package` is a
  development aid; its output is no evidence for a release, whichever mbt
  built it.
- The CI builds the package only in the release run today (`build3.yml`
  runs the build and the tests; mvslovers/mbt#369 asks for a package
  artifact). Until then the acceptance of the package happens after the
  tag, on the published assets, before the approved page text goes on the
  release page. Record on the release issue the mbt version from the log
  of the release run and the checksums of the files that were tested.
- Before anything is run, compare the package with the guides: the file
  list of the archive against the file tables of `docs/installation.md` (the package README), `docs/uninstall.md`, `ug-install.typ` and `ug-remove.typ`, and the steps of
  each job (the comment header of every `.jcl` lists them) against the step
  tables and the upgrade and removal instructions. A difference is a stop:
  the release goes back to the board, and the page is not published as it
  is. `tools/check-install-docs.sh ftpd-X.Y.Z-dist.tar.gz` (or `--release
  vX.Y.Z`) does the file-name half of this: it fails when a text names a file
  that is not in the archive, or the archive holds a file that
  `docs/installation.md` does not name. The steps stay a comparison by hand.
- A text that describes a job it was not measured with says so and names
  the package it was measured with.

## The SMP4 FMID

The id is the release: `T` + three product letters + the three version digits.
One id per release, **spent exactly once**, and each release's SYSMOD deletes
its predecessor:

```toml
[distribution.smp]
fmid   = "TFTP120"
delete = ["TFTP110"]
```

**No version component may ever exceed 9** — a 7-character id has no room for
a second digit. At patch 9 cut the next minor, at minor 9 the next major;
ftpd 1.2.10 cannot be expressed and must not be released.

Current: 1.3.0 (`TFTP130`, deleting `TFTP120`) and the patch releases 1.3.1
(`TFTP131`, deleting `TFTP130` only), 1.3.2 (`TFTP132`, deleting `TFTP131`
only), 1.3.3 (`TFTP133`, deleting `TFTP132`, `TFTP131` and `TFTP130`) and 1.3.4
(`TFTP134`, deleting `TFTP133`, `TFTP132`, `TFTP131` and `TFTP130`) are
released. 1.3.1 and 1.3.2 were cut on the branch `release-1.3.x`;
mbt derives the id from the minor version only, so `mbt.toml` carried an
explicit `fmid` and `delete` in `[smp]` on that branch. 1.3.3 and 1.3.4 were cut
from `main`: the branch `release-1.3.x` is contained in `main` and is not used
any more, and the tags `v1.3.0` to `v1.3.2` hold its history.
Not yet checked on any stand: `TFTP132`, `TFTP133`, `TFTP134` and `TFTP140`.
Because 1.3.2's `delete` named `TFTP131` only, a system that skipped 1.3.1
had to install 1.3.1 first. Since 1.3.3 that rule is gone: 1.3.3 names all three
earlier ids, and 1.3.4 and 1.4.0 name every earlier 1.3.x id.

`TFTP134` is spent: 1.3.4 was released under it on 2026-11-08 (tag `v1.3.4`).
`main` is 1.4.0. mbt derives `TFTP140` from the version, so `[smp]` carries no
`fmid`, and `delete = ["TFTP134", "TFTP133", "TFTP132", "TFTP131", "TFTP130"]`
is written out: the derivation would name `TFTP130` only. The multi-id delete
was measured on 2026-10-30 (ftpd#373) for 1.3.3, with three ids, on a system
carrying only 1.3.0, only 1.3.1 or only 1.3.2: all three install cleanly, the
APPLY ends RC 4 (`HMA2461`) and the ids stay as tombstones. The four-id form of
1.3.4 ran with the published package (first installation and upgrade from
1.3.3, `docs/installation.md`). The five-id form of 1.4.0 ran with packages
built locally: on 2026-12-27 from the ftpd#484 branch (cc370 1.6.5, libc370
2.30.0) and on 2027-01-01 from `d32b20f` (ftpd#572), with first installations and
upgrades from an accepted 1.3.4 and from 1.3.0. No CI-built or released package of
1.4.0 has run. A direct upgrade from 1.3.1, 1.3.2 or 1.3.3 was not run. The
multi-id delete does not lift the element-ownership wall: a system on `TFTP120`
or older still installs 1.3.0 first, and the install job of 1.4.0 must not run on
it before that (ftpd#575).

A package built from `main` carries `TFTP140`, the id of the release 1.4.0: do
not install it on a system that will take 1.4.0 (the rule below about test
installs). Older development builds carry `TFTP140` (packaged before `main`
became 1.3.3-dev), `TFTP133` (while it was 1.3.3-dev) or `TFTP134` (while it had
the explicit `fmid` of 1.3.4), see `docs/uninstall.md`. A system with a build
under `TFTP140` removes it first, then installs 1.4.0 (run on MVS/CE on
2027-01-01 with a build from `393ac60`, which installed through `LINKLIB`).

`TFTP111` was assigned to a 1.1.1 that was never cut (the libc370 2.0 port made
the next release 1.2.0) and is unspent and unassigned. Burned: `TFTP100`
(1.0.0–1.0.2), `TFTP110` (1.1.0, released 2026-09-14), `TFTP120` (1.2.0,
released 2026-10-13), `TFTP130` (1.3.0, released 2026-10-22), `TFTP131` (1.3.1,
released 2026-10-27), `TFTP132` (1.3.2, released 2026-10-28), `TFTP133`
(1.3.3, released 2026-10-31) and `TFTP134` (1.3.4, released 2026-11-08);
`TFTP120` and `TFTP130` were free on the maintainer's word, no `LIST` was run on any stand before they shipped.
`docs/uninstall.md` and `docs/books/guide/ug-remove.typ` name every spent id
and already `TFTP140`; add each later id to both.

Never re-spend an id, and never install a test package under the real one: a
test needs a throwaway id **and** throwaway module names, because SMP keys
element ownership on `MOD(name)`, not on the target library. See the root
`CLAUDE.md` for the full rule and the measurements behind it.

## The DD name of the target library

From 1.4.0, SMP installs `FTPD.LINKLIB` through the DD name `FTPLINK`
(`target_dd` in `[smp]`, ftpd#484). Up to 1.3.4 it was
`LINKLIB`, the name the SMP procedures give to `SYS1.LINKLIB`.

SMP records the DD name with each module and uses it to delete the module when a
later function names its SYSMOD in `DELETE`. So `[smp.predecessor]` maps
`LINKLIB` to `FTPD.LINKLIB`, and mbt writes an `//HMASMP.LINKLIB` statement
ahead of `//HMASMP.FTPLINK` in the `APPLYCHK`, `APPLY` and `ACCEPT` steps.
**The table stays as long as `delete` names a release that was installed through
`LINKLIB`, which is any 1.3.x release**, and goes once it names none. Without it
the upgrade ends with the same return codes and deletes from `SYS1.LINKLIB`
(measured with a test member there).

The removal jobs carry both statements and name `TFTP140`. A removal job
without `HMASMP.FTPLINK` on a 1.4.0 system ends the `APPLY` with `HMA2833` and
leaves the inventory damaged (`docs/uninstall.md`). A later change of this DD
name needs a second predecessor entry and a third statement in those jobs.

## Before every libc370 version raise

Before **every** raise of the libc370 version FTPD is built against, run
Test 18 case 1 (`test/test_ftpd.sh`) on MVS with an empty JESSPOOL class. An
RC 0 there is a blocker and is not fixed by adjusting the table.

Why: the JES spool authorization (#90) takes the SAF return code of
`racf_auth()` as it comes and reads RC 4 ("no profile") as "foreign jobs are
hidden". Measured: libc370 2.25.1 and 2.29.2 (case 1 passes with both: foreign
jobs hidden, own jobs listed). If a libc370 returned 0 for a class
without profiles, every job on the spool would be open to every user, and if
it returned 8, every foreign job would be shut; neither is a thing for the
table in `ftpd_jwn_level` to cover up.

Run it on a throwaway container whose RAKF level is one of `JW_LEVELS` in
`test/test_ftpd.sh` (see the header of Test 18 for the variables) with
`FTPD_GATE=1`, `FTPD_IMAGE` (image and digest) and, without a console,
`FTPD_LIBC370`. The output names the libc370 version, the RAKF level (detected,
not assumed) and the image with its digest, so the run belongs to a version. In
gate mode a RAKF level outside `JW_LEVELS`, an unknown image or libc370
version, and every FINDING make the run fail; cases that were SKIPPED go into
the release notes.

## The books

ML06-0001 (User's Guide) and ML06-0002 (Reference) live in `docs/books/` and
are built with typst and the `bookmaster` submodule. The document numbers are
registered in the README of `mvslovers/bookmaster`. A release attaches both
PDFs to its release page with their `SHA256SUMS` lines (the rule agreed for
all products in `~/repos/mvs/.workspace/context/books.md`).

The release workflow (`.github/workflows/release.yml`) has two jobs. The first
is mbt's `release3.yml`: it builds the SMP package and publishes the release
page at once (not as a draft), and it deletes an existing release of the same
tag first, with every asset on it. The second job, `books`, runs after it
(`needs: release`): in a clean checkout of the tagged commit with the
`bookmaster` submodule, it builds both PDFs with the pinned typst
(`.github/actions/install-typst`, the same pin as the `books` CI job), takes the
SMP files from the release as published, writes `SHA256SUMS` over those and the
PDFs, uploads PDFs and `SHA256SUMS`, and ends with
`tools/check-release-assets.sh --assets-only`, so a release that lacks any of
them makes the run fail. That mode does not compare the page text: while the
job runs, the page still has the generated notes of `release3.yml`, which name
no asset. The first real run of the job is the next release; whoever cuts it
watches that run to the end. The job needs no `SOURCE_DATE_EPOCH`: the Makefile fixes the PDF
creation date at 0 (below).

Before the tag:

1. The books' part of the release is ready: every behaviour change in the
   release has its section, and the table "What Is New in FTPD X.Y.Z" of that
   release has one row per change. Check it against the closed issues and merged PRs of the
   milestone, and against the source, not against the PR texts.
2. `make -C docs/books` builds both PDFs without errors and without warnings
   beyond the two known ones from the template (the experimental bundle
   export and the outline that does not converge). The `books` CI job builds
   with the pinned typst; use the same version.
3. The edition notice in `docs/books/ml06-0001.typ` and
   `docs/books/ml06-0002.typ` names the release, and the "Draft" paragraph is
   removed or kept on purpose. The heading line of the notice ("Draft Edition"
   or "First Edition") says the same as the edition digit (`-0` Draft, `-1`
   First Edition); a change to the digit changes the heading and renames the
   PDFs in `docs/books/Makefile`.
4. `docs/installation.md` and `docs/uninstall.md` agree with the books on the
   libc370 level and the FMID. `docs/uninstall.md` holds the FMID table, the
   `DELETE` list of the dummy function `TFTPDEL` and the `UCLIN` jobs: add the
   new id to the `DELETE` list, to both `UCLIN` jobs and to their `LIST`
   statements. When a new id makes the `++VER(Z038) DELETE(...)` control card exceed column 71, wrap the operand after a comma and continue it on the next card line (as in the development-build example in `docs/uninstall.md`); keep every line within column 71 in both `docs/uninstall.md` and `ug-remove.typ`. On the release candidate, run the removal job and confirm `RECEIVE` completes with RC 04, not RC 08, before proceeding to `UCLIN`. The book chapters `ug-install` and `ug-remove` repeat the same
   jobs: change them in the same commit, together with the FMID table, the
   file names (`ftpd-X.Y.Z-*`) and the captures under `docs/books/ex/ug-install/`
   and `docs/books/ex/ug-remove/`. The jobs and captures were last measured on
   a package of 1.4.0 built locally from `d32b20f` before the release (the edition
   notice says so); run them once
   on a throwaway container with the release candidate installed from the SMP
   package, replace the captures with that output, compare it with the text,
   and name the release they were measured with in the notice. Where a screen
   was not measured again, the text must say which release it comes from, unless
   it shows nothing specific to a release (the allocation wait, the member list,
   the PARMLIB and RAKF screens). The 1.4.0 run did not cover the LIST and NLST
   sessions (`docs/books/ex/ug-data/`) and the other data-transfer chapters; they
   are still from earlier releases. Re-run them when a release changes what they
   show. Do the same for the inline captures of `docs/uninstall.md` and
   `docs/installation.md`.

After the tag, the `books` job has attached the books. Wait for the whole
run to be green; a red `books` job means the release is incomplete, whatever
the page says. If the job failed for a reason outside the repository, re-run
it (it is safe to run again). Only when it cannot run, attach the files by
hand, from the tagged commit:

```sh
make -C docs/books
mkdir out
gh release download vX.Y.Z -R mvslovers/ftpd -p 'ftpd-*' -D out
cp docs/books/ml06-000[12]-*.pdf out/
(cd out && sha256sum * > ../SHA256SUMS)
gh release upload vX.Y.Z out/ml06-000[12]-*.pdf SHA256SUMS -R mvslovers/ftpd
```

A manual build is from the tagged commit, in a clean checkout with the
submodule initialised at the pinned commit. No environment variable is needed:
the Makefile passes `--creation-timestamp 0` to `typst compile`, so the PDF does
not carry the build time (`CreationDate`, `ModDate`, the XMP dates). The flag
takes precedence over `SOURCE_DATE_EPOCH`, so that variable has no effect on
these builds, and the date stamp in the PDF is 1970-01-01 by design. Two plain
`make -C docs/books` runs a few seconds apart gave byte-identical PDFs
(`sha256sum` equal) with typst 0.15.1. That holds for the same typst version
and the pinned bookmaster; it was not measured on another version or platform.
`SHA256SUMS` always describes the uploaded files. The PDFs attached to v1.3.0
and v1.3.1 carry their build time and cannot be reproduced bit for bit; a
rebuild of them has the same size and the same text, only the date stamps and
the instance id differ. The PDFs attached to v1.3.2 were built with a fixed
timestamp of 0, as this Makefile does now. The upload by the `books`
job is part of the release the maintainer approved with the tag. A manual
upload is a publication of its own: it needs the maintainer's go-ahead naming
the release and the files.

## Before the release page is published

The release page is live as soon as the tag has been pushed, with the SMP
package; the `books` job adds the books and `SHA256SUMS` a few minutes later.
The page text that the maintainer approved is put on it after the whole run is
green. Before that, and again afterwards, compare it with what the release
carries:

```sh
tools/check-release-assets.sh vX.Y.Z approved-page.md   # the approved text, before it is put on the page
tools/check-release-assets.sh vX.Y.Z                    # the page as published
```

`--assets-only` (before the version) skips the comparison with the text; the
`books` job uses it.

The script (read-only; needs `gh`) compares `gh release view --json assets`
with the file names in the page's asset tables: every name in the text must be
an asset, and every asset must be named in the text. It also requires the
three SMP files, one PDF of each book and `SHA256SUMS`, that `SHA256SUMS` lists
exactly the other assets, and that every sum matches the file as downloaded.
Any deviation is a stop: do not publish the page. Attach what is missing, or
send the release back (below); do not cut the page to make the check pass.

**A page the maintainer has approved is not shortened.** If something it
names cannot be delivered (a book that does not build, an asset that is not
there), the release goes back to the maintainer with what is missing. The
page is neither cut nor published as it is. v1.3.3 was published without its
books and `SHA256SUMS`, and nothing compared the page and the assets.
