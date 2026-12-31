# MacShell and friends

MacShell is a shell for Classic Mac OS (System 6 to Mac OS 9, 68k and
PowerPC). It is a Mac program first: it works with Mac volumes, paths,
Finder types and the Toolbox, and borrows Unix command names where
they fit. Nano, the GNU editor, comes with it as its own application.

**MacShell and Nano are the project. Everything else here (Adventure,
Wump, SpiRHunt, Tetris, the Native windowed games and the Windows and
Unix builds of the games) is purely experimental, made for fun. Expect
rough edges.** The game ports were really built as test programs: they
worked out the console, windows, menus, text view, file and memory
code that MacShell and Nano are built on.

## Programs

| Program | What it is |
|---|---|
| MacShell | the shell, in a console window (RetroConsole) |
| MacShellNative | the shell in its own window: fonts, colour, resizing |
| MacShell Server | MacShell with no window: an SSH server in the background |
| Nano | GNU nano 9.2, ported to the Mac Toolbox; MacShell's `nano` opens it |
| Adventure, AdventureNative | Colossal Cave (experimental) |
| Wump, WumpNative | Hunt the Wumpus (experimental) |
| SpiRHunt, SpiRHuntNative | BSD trek (experimental) |
| Tetris, TetrisNative | BSD tetris (experimental) |

Each builds for 68k (System 6 and later) and PowerPC (System 7.1.2 and
later, Code Fragment Manager). The games also build for Windows (XP and
later) and Unix (console and X11), see platform/README.md.

## MacShell

    help              list the commands
    man ls            a manual page; `man macshell` for the overview
    ls, cd, cp, mv, rm, cat, grep, sed, sort, find, ...
    ps, kill, free, df, uptime, fastfetch
    open FILE         open a document with its application
    nano FILE         edit in Nano
    sshd start        let ssh, sftp and scp in (see below)
    unbin, macbin     MacBinary in and out
    unbinhex, binhex  BinHex 4.0 in and out
    unsit FILE.sit    unpack a StuffIt 1.5-4.5 archive

69 commands and topics have manual pages (shared/libmacshell/
manpages.json, read beside the application). `macshellrc` beside the
application is the startup script; MacShell writes a default one on
first run. The build also writes
build/macshell-reference.pdf and build/nano-reference.pdf.

## SSH

MacShell has a small SSH server, so a modern machine can log in with
plain OpenSSH and get a shell, or copy files with sftp and scp. It
needs MacTCP or Open Transport.

- MacShell: `sshd start` in the shell, or `sshd autostart on`.
- MacShell Server: the same with no window; it starts the server at
  once and runs in the background.

The first start writes "MacShell SSH Settings" with a random password
beside the application (in the Preferences folder when that is a CD
or locked). Read it there, set your own with `sshd password`, or add a
key with `sshd key ssh-ed25519 AAAA...`. `sshd startup on` opens the
application at every boot (an alias in the Startup Items folder).
`man sshd` has the rest.

    ssh mac@my-mac                     a shell
    ssh mac@my-mac 'ls -l /Disk'       one command
    sftp mac@my-mac                    files; resource forks read as
                                       NAME/..namedfork/rsrc

What it speaks: ML-KEM768+X25519 (post-quantum, OpenSSH 10's default)
and curve25519 key exchange, an ed25519 host key, chacha20-poly1305 or
AES-CTR with HMAC-SHA256, strict key exchange (Terrapin), rekeying,
SFTP version 3. Tested with OpenSSH 10.6, PuTTY, Dropbear, libssh2,
paramiko, asyncssh and ssh-audit (shared/libsshd/test/interop.sh), and
on Mac OS 9.1. One client at a time. Memory: about 40 KB of fixed
buffers; files stream, so their size does not matter.

Old Macs have no memory protection and this code has not been
audited. Keep it on networks you trust.

To send a build to a Mac and unpack it in one step:

    tools/macpush.sh mac@my-mac /Disk/Apps build/ppc/*/*-ppc.bin

To copy many files off a Mac with both forks (MacBinary, in batches,
resumable), then into an HFS disk image any Mac emulator opens:

    tools/macpull.sh mac@my-mac files.txt out/
    tools/macpull-image.py out/ dirs.txt "/Disk/Folder" folder.hfs "Folder"

## Building

You need Retro68 (github.com/autc04/Retro68) with the patch in
tools/retro68/ applied; see tools/retro68/README.md. Apple's Universal
Interfaces 3.4 are optional (Retro68 can use the free Multiversal
interfaces); they are not part of this repository.

    export RETRO68=/path/to/Retro68-build
    ./build-all-archs.sh 68k ppc      # Classic Mac only
    ./build-all-archs.sh              # every target this machine can build

Output goes to build/: one disk image per program under build/68k and
build/ppc, plus build/BSD-Games-All.dsk (everything on one disk) and
build/MacShell.iso (the CD, see below).

Tested in Mini vMac (68k), QEMU mac99 with Mac OS 9.1 (PowerPC) and on
a Power Macintosh 7600 with Mac OS 9.0.

## CD image

MacShell.iso is a hybrid HFS / ISO 9660 CD with every program for 68k
and PowerPC. It is on the GitHub releases page; tools/make-cd-image.sh
makes it from a build.

    68k:            the applications for 68k Macs, System 6 and up
    PPC:            the applications for Power Macs, System 7.1.2 and up
    Data:           woods430.dat, MacShell's manual and model data
    Documentation:  macshell-reference.pdf, nano-reference.pdf
    Licences:       the licence texts and a list of which part has which
    Read Me.txt     how to use the disc

A Mac sees the HFS side, with resource forks, types and creators. Any
other system sees ISO 9660. Burn it as a single-session CD-R
(wodim -dao), or attach it as a CD in Basilisk II, SheepShaver or QEMU.
Copy the folder for your Mac to the hard disk before you use it.

The CD holds only what may be redistributed:

- no Apple system software, so it does not boot;
- only data files git tracks, so mcdonald551.dat and long751.dat never
  get on it (the script stops if they do);
- each licence that asks for it is on the disc: GPL-3 for nano (source
  in this repository), BSD notices for the games, the Woods notice,
  Monocypher, LGPL-2.1 for the StuffIt tables.

The disc's Read Me and licence list are tools/cd/. Text files on the
disc have Mac line ends (CR), so SimpleText shows them right.

## More adventures

Adventure always has the 350-point game built in (two revisions). The
Campaign menu also offers three bigger versions, played from data
files beside the application; choosing one whose file is missing says
"campaign data unavailable":

| File | Version | In this repository |
|---|---|---|
| woods430.dat | Woods 430-point (Adventure 2.5) | yes, notice in campaigns/woods430-COPYRIGHT.txt |
| mcdonald551.dat | McDonald 551-point | no, see below |
| long751.dat | Long 751-point | no, see below |

The last two are copyrighted and carry no permission to redistribute,
so they are not included. They are in the Quuxplusone/Advent
collection (github.com/Quuxplusone/Advent):

- mcdonald551.dat = MCDO0551/ADVDAT
- long751.dat = LONG0751/decompiled-advdat.txt

To add one, copy it under that name into campaigns/ before building
(the disk images then carry it), or onto the Mac into the folder that
holds Adventure. A file that does not fit on a floppy image goes on
BSD-Games-All.dsk. The CD never carries these two.

## Layout

    macshell/ macshellNative/   the shell frontends
    macshellServer/             MacShell with no window, for SSH
    nanoApp/                    Nano for the Mac
    shared/                     libraries: libmacshell (the shell),
                                libsshd (SSH), libcommon, libmacscreen, libmaccurses,
                                libnativeui, and the game cores
    adventure* wump* spirhunt* tetris*   game frontends
    platform/ desktop/          Windows and Unix frontends
    campaigns/                  Adventure data files
    cmake/ tools/               build helpers, generators, references

## Licences

- MacShell, Nano's Mac frontend and the shared libraries other than the
  game cores: original work for this project.
- Nano (tools/reference/editors/nano): GPL-3.0, see its COPYING. It is
  a separate application; it does not link the game code.
- Adventure, Wump, trek and tetris come from the BSD games and keep
  their BSD licences (tools/reference/README.md). Adventure's
  Gillogly sources are 4-clause BSD, which is not GPL compatible, so
  nothing GPL links against adventurecore.
- woods430.dat: (c) 1995 Donald R. Woods, may be freely redistributed
  if the notice is retained.
- shared/libsshd/monocypher.c, .h: Monocypher 4.0.2, BSD-2-Clause or
  CC0 (shared/libsshd/MONOCYPHER-LICENCE.md).
- shared/libmacshell/sit13tab.h: the preset code tables of StuffIt
  method 13, taken from XADMaster (The Unarchiver), LGPL-2.1. The
  decoder that uses them (macarc.c) is original work.
