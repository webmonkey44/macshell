# Current status (2026-12-31)

Newest first. The long log below it is older history.

Evening, 2026-12-31 (real use on a Power Mac 7600 at 192.168.55.157):
- Shell: the word arena wrapped instead of being freed per line, so
  about every 26th line ran with a word cut short (lost text). Now a
  stack freed after each line; a line too long once expanded is not
  run. Redirection targets honour quotes. Test: interop.sh, 400 long
  stdin lines.
- sshd: a long find/grep/ls -R/cp -r/rm -r stops when the client goes
  (sh_stop_check); before, the port stayed shut until it finished.
  UTF-8 input (stdin, exec, line editor) becomes MacRoman. Line state
  resets per session. sshd_poll cannot re-enter itself.
- sshd startup on|off|status: alias in the Startup Items folder.
- lock / unlock (the Finder's Locked box); rm says when a file is
  locked.
- tools/macpull.sh: fetch many files off a Mac as MacBinary, in
  batches, resumable, with retries. tools/macpull-image.py: put them
  into an HFS disk image (names from the MacBinary headers).
  tools/macpush.sh retries when the server is still closing.
- MacShell Server can be swapped over SSH: push to a new folder, open
  it, `sshd stop` the old one, `sshd startup off; sshd startup on`,
  delete the old folder. Check each step before the next. On Open
  Transport both servers listen on port 22 at once and the old one
  keeps getting the connections, so `ps` first: the `*` marks the
  server of this session, and `sshd stop` must land on the old one.
  Or `kill PID` the old one from the new one (both HL-aware, 2027-01-01
  and later).
- Known: `df` prints only dashes on the Mac. No pipes yet. find has
  only -name and -type.
- Rust on Retro68 now lives in github.com/webmonkey44/Retro68 (branch
  rust), with LLVM 23.1.7 and our m68k fixes.

Later on 2026-12-31:
- CD: tools/make-cd-image.sh makes build/MacShell.iso (was
  BSD-Games-All.iso): tracked data only, Read Me, Licences,
  Documentation (tools/cd/). Released on GitHub.
- Retro68 libretro open() used fsRdWrPerm for reads, so no file on a CD
  could be read. Fixed in tools/retro68/bsd2mac-fixes.patch; rebuild
  libretrocrt (see tools/retro68/README.md).
- cp copies the resource fork and Finder info (the man page said so;
  the code did not). wc counts CR, LF and CR LF lines. unbin takes a
  folder as OUT. The inited Finder flag was cleared in the wrong byte
  (macbin, macarc). shfs_fopen puts the default directory back, so
  rm -r of a folder just written into works.
- Known: the Unix console build asks "Play again?" after exit
  (platform/console/console_main.c).

Done, tested on Unix and on Mac OS 9.1 (QEMU), not yet on 68k:
- SSH server (shared/libsshd): MacShell `sshd`, MacShell Server app.
  Tests: shared/libsshd/test/interop.sh (41), crypto_test.sh.
- unbin/macbin, unbinhex/binhex, unsit (shared/libmacshell/macbin.c,
  macarc.c). Tests: shared/libmacshell/test/macarc_test.sh (41; give
  it a folder of real .hqx/.sit files to compare with unar).
- Command lines up to 1023 characters; longer ones are refused, never
  cut. Script lines stay at 255 (stack).
- Fixes: mv between folders (PBCatMove), rm -r skipping files, ls of
  a missing folder, sshd files on a CD (Preferences folder), echo
  over 600 bytes, alias skipped on long lines.

Open:
- 68k test of MacShell Server and the archive commands in Basilisk II
  (~/macdev/basilisk has the AppImage and a Quadra 650 ROM; no disk
  or prefs yet).
- StuffIt 5 archives and Arsenic (method 15) are not read.
- Rust on Retro68: see github.com/webmonkey44/Retro68 (branch rust).

# CONTINUATION MANIFEST
# ============================================================
# Format: human-readable prose + machine-parsable KEY: VALUE lines
# and YAML-ish blocks. Detectable by filename (CONTINUE_HERE.md)
# or by the marker line below.
#
# MACHINE_MARKER: BSD_GAMES_MAC_PORT_CONTINUATION_V1
# GENERATED: 2025 session -- transcript view rewrite
# ============================================================

STATUS: COMPLETE_AND_COMPILING
BUILD_VERIFIED: host-stub only (real Retro68 toolchain NOT available in
                the environment that produced this archive)
HARDWARE_VERIFIED: NO -- requires user test on Mini vMac / real hardware

## ============================================================
## WHAT THIS CHANGE DOES (the problem it fixes)
## ============================================================

PROBLEM_REPORTED: |
  In the native (non-console) frontends, once the transcript text box
  filled up, the scrollbar would "jiggle" and the app would STOP
  displaying new text -- while still accepting and processing input.
  Scrolling up then back down made even more text disappear
  permanently.

ROOT_CAUSE: |
  Classic TextEdit (TERec) is only reliable to roughly 32K characters.
  teLength is declared long, but internal bookkeeping (line-start
  table, selection offsets) is 16-bit. As a TE record approaches that
  ceiling its state degrades: TEInsert stops visibly appending and
  TEScroll's pixel-offset bookkeeping (destRect vs viewRect) drifts
  out of sync with the Control Manager scrollbar.

  A PREVIOUS ATTEMPTED FIX (trimming old text out of the TE record via
  TESetSelect+TEDelete) DID NOT WORK and has been REMOVED -- it only
  changed *when* corruption happened, not *whether*. The scroll-state
  drift is independent of length.

SOLUTION: |
  Stop using TextEdit for the read-only transcript entirely. Replaced
  with a purpose-built widget backed by a plain array of C strings:
  word-wrap via StringWidth, manual drawing via DrawString, scroll
  offset tracked in whole LINES (not pixels), ring-buffer trim of the
  oldest 20% when full. No hidden 16-bit state, so no ceiling a
  session can actually hit.

  TextEdit is STILL USED for the single-line INPUT box -- that never
  approaches its limits and works fine.

## ============================================================
## NEW SHARED LIBRARY (per explicit user request: put the buffer in
## the library, do NOT reimplement per-program)
## ============================================================

NEW_LIBRARY:
  name: nativeui
  path: shared/libnativeui/
  linkage: STATIC
  files:
    - shared/libnativeui/transcript_view.h
    - shared/libnativeui/transcript_view.c
    - shared/libnativeui/CMakeLists.txt
  linked_by:
    - adventureNative
    - wumpNative
    - spirhuntNative
  rationale: |
    One implementation shared by all three native frontends, so a bug
    fixed here is fixed everywhere at once -- same reasoning that put
    game logic into libadventurecore/libwumpcore/libspirhuntcore.

PUBLIC_API:
  - "void TV_Init(WindowPtr window, Rect transcriptRect, ControlHandle scrollBar)"
  - "void TV_Resize(Rect newTranscriptRect)"
  - "void TV_AppendText(const char *text)   # handles embedded \\n, auto-scrolls"
  - "void TV_HandleScrollbarClick(Point local)"
  - "void TV_Redraw(void)                   # call from updateEvt"
  - "void TV_Clear(void)"

TUNABLES:
  TV_MAX_LINES: 400       # in transcript_view.c
  TV_MAX_LINE_LEN: 128
  TV_TRIM_BATCH: 80       # = TV_MAX_LINES/5, oldest 20% dropped when full
  static_footprint: 51200 bytes (50KB)
  WARNING: raising these requires raising 'SIZE' in each native .r file

## ============================================================
## FILES CHANGED IN THIS ARCHIVE
## ============================================================

CHANGED_FILES:
  - path: shared/libnativeui/transcript_view.h
    change: NEW
  - path: shared/libnativeui/transcript_view.c
    change: NEW
  - path: shared/libnativeui/CMakeLists.txt
    change: NEW
  - path: CMakeLists.txt
    change: "added add_subdirectory(shared/libnativeui)"
  - path: adventureNative/CMakeLists.txt
    change: "added nativeui to target_link_libraries"
  - path: wumpNative/CMakeLists.txt
    change: "added nativeui to target_link_libraries"
  - path: spirhuntNative/CMakeLists.txt
    change: "added nativeui to target_link_libraries"
  - path: adventureNative/adventureNative.c
    change: "transcript TextEdit -> TV_* widget"
  - path: wumpNative/wumpNative.c
    change: "transcript TextEdit -> TV_* widget"
  - path: spirhuntNative/spirhuntNative.c
    change: "transcript TextEdit -> TV_* widget"

REMOVED_FROM_ALL_THREE_FRONTENDS:
  - gTranscriptTE            # the transcript TEHandle (verified: 0 refs remain)
  - TEAppendAndScroll()
  - TrimTranscriptIfNeeded() # the failed trim approach
  - HardRedrawTranscript()
  - UpdateScrollbarRange()   # moved into the widget
  - ScrollTranscriptToValue()
  - HandleScrollbarClick()   # -> TV_HandleScrollbarClick()

## ============================================================
## NEXT STEPS FOR THE USER (in order)
## ============================================================

NEXT_STEPS:
  - id: 1
    action: BUILD
    command: "./build-all-archs.sh"
    expect: "all targets build clean for both 68k and ppc"
    note: |
      This archive was verified only against a hand-written Mac Toolbox
      header stub, NOT the real Retro68 toolchain. Compile errors here
      are plausible and are the first thing to check.

  - id: 2
    action: TEST_THE_ACTUAL_BUG
    where: "any native app (AdventureNative / WumpNative / SpiRHuntNative)"
    how: |
      Play long enough to generate WELL MORE than a screenful of text
      -- previously the failure appeared once the box filled up.
      Several hundred lines is ideal.
    expect_pass: |
      - new text keeps appearing indefinitely, never stalls
      - scrollbar stays proportional and does not "jiggle"
      - scrolling up then back down loses NO text
      - after ~2000 lines the OLDEST lines start being discarded
        (this is intended -- it is a capped scrollback, not a leak)
    expect_fail_report: "note which app, and whether text stalls vs. scroll misbehaves"

  - id: 3
    action: TEST_RESIZE
    how: "switch View menu size profiles mid-session (Tiny..Huge, Fit to Screen)"
    expect: |
      window resizes, transcript still readable and scrollable.
      KNOWN LIMITATION (deliberate, see below): already-wrapped lines
      are NOT reflowed to the new width.

## ============================================================
## KNOWN LIMITATIONS / DELIBERATE SIMPLIFICATIONS
## ============================================================

KNOWN_LIMITATIONS:
  - id: no_reflow_on_resize
    severity: minor
    description: |
      TV_Resize() re-measures the view but does NOT re-wrap lines
      already in the buffer. After switching to a much narrower
      profile, old lines may extend past the right edge (they are
      clipped, not corrupted). New lines wrap correctly.
    fix_if_wanted: |
      Store the raw unwrapped text alongside the wrapped lines and
      re-run WrapAndAddSegment() over it in TV_Resize().

  - id: no_text_selection
    severity: minor
    description: |
      The old TextEdit transcript allowed click-dragging to select and
      copy text. The line-buffer widget does not implement selection.
      Clicks in the transcript area are now ignored.
    fix_if_wanted: "implement hit-testing + inverted-rect drawing in transcript_view.c"

  - id: no_live_scroll_tracking
    severity: cosmetic
    description: |
      Scrollbar arrows/page regions apply one step per click rather
      than auto-repeating while held (no ControlActionUPP callback,
      kept simple/portable).

## ============================================================
## VERIFICATION ALREADY PERFORMED (do not redo)
## ============================================================

VERIFIED:
  - check: "all 15 project .c files compile with 0 errors against Mac Toolbox stub"
    result: PASS
  - check: "stub deliberately OMITS Control Manager part codes (inThumb etc)
            to exercise the #ifndef fallbacks, matching the real toolchain
            gap hit in an earlier build"
    result: PASS
  - check: "zero gTranscriptTE references remain in any of the 3 frontends"
    result: PASS
  - check: "all TV_* symbols present in identical counts across all 3 frontends"
    result: PASS
  - check: "host logic test: word-wrap keeps every line within view width"
    result: PASS
  - check: "host logic test: embedded newlines split correctly"
    result: PASS
  - check: "host logic test: 20000 sequential appends -- buffer never stalls,
            never overflows, 45 clean trims, scrollTop always in range,
            newest line always present and visible"
    result: PASS
    note: "this is the direct regression test for the reported bug"

NOT_VERIFIED:
  - "compilation with the real Retro68 / Universal Interfaces toolchain"
  - "actual on-screen rendering, scrollbar feel, or font metrics"
  - "behavior on real 68k/PPC hardware or Mini vMac"


## ============================================================
## FOLLOW-UP ROUND (after first on-hardware test)
## ============================================================

FOLLOWUP_FIXES:
  - id: memory_footprint
    reported_as: "had to set RAM usage to minimum 1024K / max 2048K"
    was: "gLines[2000][256] = 500KB of static data compiled into the app"
    now: |
      gLines[400][128] = 50KB. 'SIZE' resource in all three native .r
      files set to 640K preferred / 384K minimum. The default partition
      should now be sufficient -- no manual RAM adjustment needed.

  - id: flicker
    reported_as: "when its generating text it flickers a bit too much"
    was: "TV_AppendText called TV_Redraw(), erasing + repainting the ENTIRE transcript every append"
    now: |
      Incremental drawing:
        - view didn't scroll  -> paint only the newly-added rows
        - view scrolled       -> ScrollRect() the existing pixels, then
                                 repaint only the newly-exposed bottom rows
        - jumped >1 screenful -> full repaint (cheapest and correct)
      Each row erases only its own rect, never the whole view.

  - id: crlf_line_merging
    reported_as: "visible in the submitted screenshot"
    was: |
      Frontends converted '\n' -> '\r' (a leftover from the TextEdit
      era) but TV_AppendText split only on '\n', so separate lines ran
      together: "End of RoadYou are standing..." and
      "brick building.Around you is a forest."
    now: |
      TV_AppendText splits on BOTH '\n' and '\r'. The now-redundant
      ConvertNewlinesInPlace() was removed from all three frontends.

  - id: input_frame_overdraw
    reported_as: "bottom text box needs a clean up so it doesnt get partially covered outline"
    was: "TENew() got the same rect as FrameRect(), so typed text and the caret painted onto the outline"
    now: |
      New gInputTextRect = gInputRect inset by (4,3). The TE record draws
      strictly inside the frame; FrameRect and hit-testing still use the
      full gInputRect.


## ============================================================
## COMPLIANCE / REGRESSION TEST SUITE (hidden Test menu)
## ============================================================

TEST_SUITE:
  location: shared/libadventurecore/adventure_test.{h,c}
  activation: |
    Place a file named exactly "testing" (no extension) in the same
    folder as the app. Contents are ignored -- only existence matters.
    Remove it to hide the menu again. A testing.SAMPLE file is included
    at the project root; rename it to "testing" to use it.
  mechanism: |
    MENU resource 131 ("Test") exists in adventure.r / adventureNative.r
    but is deliberately NOT listed in the 'MBAR'. At startup,
    setup_menus() calls adv_testing_enabled(); if the marker file is
    found it does GetMenu(131) + InsertMenu(). Ordinary users never see
    it.
  available_in: [adventure (console), adventureNative]
  items:
    1: "Run All Tests"
    3: "Canonical Only"
    4: "Regression Only"
    5: "Report Deviations"
  output: |
    Written through adv_puts()/adv_printf(), so results appear in the
    console window or the native transcript view automatically.
  side_effect: |
    Tests scribble over world state deliberately; each entry point
    calls reset_world() when finished, so start a new game afterward.
  host_run_result: "56 checks, 0 failures"

TEST_CATEGORIES:
  CANONICAL: |
    Rules that genuinely hold in the original game: XYZZY/PLUGH/PLOVER
    destinations, magic words inert elsewhere, grate locked without
    keys, bird uncatchable while holding the rod, bird drives off the
    snake, rod waves a crystal bridge, treasures score only once
    deposited, darkness warns once then kills.
    A FAILURE HERE IS A REAL FIDELITY BUG.
  REGRESSION: |
    Invariants of THIS port: fresh-game state, table sizes, DOWN
    following the stream, ENTER/EXIT the building, grate description
    tracking, fragile vase, dragon guarding the rug, bear feed-then-
    free, troll toll, death drops inventory, maze rooms share a
    description, parser basics.
    Says nothing about fidelity -- only that nothing regressed.
  DEVIATION: |
    Reported, never failed. Documents where the port differs from the
    original.

TEST_SUITE_IMPORTANT_LIMITATION: |
  This port's Adventure is a from-memory RECONSTRUCTION -- 63 rooms and
  13 treasures, against the original's ~140 rooms and 15 treasures,
  with prose rewritten rather than taken from advent.dat.

  A suite claiming to verify "every interaction matches the original"
  would therefore be circular: it would only prove the port matches
  itself. The CANONICAL category is limited to rules that are
  well-established independently of the data file, and all checks
  assert game STATE rather than message wording.

  TO GET TRUE COMPLIANCE TESTING: supply the original advent.dat (or
  the original Fortran/C source). Tests could then be generated from
  that file as ground truth, covering the full map, all 15 treasures,
  and exact message text.


## ============================================================
## GROUND TRUTH (real data file now present)
## ============================================================

REFERENCE_FILE: tools/reference/glorkz
PROVENANCE: |
  The data file from Jim Gillogly's BSD C port of the 1977 Crowther &
  Woods 350-point Adventure (shipped in bsd-games as adventure/glorkz).
  This is the same lineage this project ports, so it is the correct
  ground truth.

DO_NOT_USE_AS_GROUND_TRUTH: |
  ESR's Open Adventure (adventure.yaml) is tempting because it is
  cleanly machine-readable, but it is the later 430-point Adventure 2.5
  with 18 more years of changes. Using it would bake extra rooms,
  treasures and reworded messages in as "correct".

GENERATOR: tools/gen_compliance.py
  regenerate with: python3 tools/gen_compliance.py
  emits:
    - shared/libadventurecore/advent_truth.h   (constants for the test suite)
    - COMPLIANCE_REPORT.md                     (human-readable diff)

FACTS_VERIFIED_FROM_REAL_DATA:
  rooms: 140
  treasures: 15   # objects 50-64
  vocab_truncation: 5 characters
  XYZZY:  room 3 <-> 11    (building <-> debris room)
  PLUGH:  room 3 <-> 33    (building <-> Y2)
  PLOVER: room 33 <-> 100  (Y2 <-> Plover Room)
  note: |
    PLOVER is stored in the vocabulary as 'plove' because the original
    truncates every word to 5 characters. Searching the file for
    "plover" finds only the room name and the emerald description --
    the magic word is there, just truncated.

MEASURED_PORT_GAPS:
  rooms: 63 of 140
  treasures: 13 of 15
  missing_treasures: [chest, eggs]

NEXT_OPPORTUNITY: |
  The reference file also contains the real map (section 3 travel
  table), the real vocabulary (section 4) and all real message text
  (sections 1, 2, 5, 6, 12). Those could drive either
    (a) text-level compliance tests, or
    (b) expanding the port toward true 140-room / 15-treasure fidelity,
  generated from the file rather than written by hand.


## ============================================================
## WORLD NOW GENERATED FROM glorkz  (major change)
## ============================================================

WHAT CHANGED: |
  Adventure's hand-written 63-room / 13-treasure reconstruction has been
  DELETED (rooms.c, objects.c, verbs.c) and replaced by the real
  350-point world, generated from tools/reference/glorkz:

    140 rooms          real long + short descriptions
     53 objects        real names, start locations, property states
    741 travel entries the real map, with all condition types
    299 vocabulary     real words, 5-character truncated
    199 messages       the original text
      9 score classes  the original thresholds

  Movement, parsing, object handling and scoring are now table-driven
  rather than hand-coded.

GENERATOR: tools/gen_world.py
  regenerate with:
    python3 tools/gen_world.py && python3 tools/gen_compliance.py

MEMORY: |
  The world data is ~62K (48.8K strings + 12.9K tables). The 'SIZE'
  resource in adventure.r and adventureNative.r was raised to
  768K preferred / 512K minimum to accommodate it.

BUGS CAUGHT BY ACTUALLY RUNNING THE GENERATED GAME: |
  Worth recording, because each was a wrong assumption that testing
  exposed:

  1. Hardcoded action-word ids were wrong -- 'open' is 2004 not 2003,
     'kill' is 2012 not 2010, and 2028 is 'break' not help. These are
     now GENERATED from the real vocabulary so they cannot drift again.

  2. Multi-line object property text was being split into separate
     states, giving the dragon 4 states instead of 3. Continuation
     lines repeat the SAME key (the stone tablet's two lines are both
     '000') and are now joined.

  3. Travel condition >300 was decoded as "property must match" when it
     actually means "SKIP this entry while the property matches". This
     made the grate work inside-out -- you could descend only while it
     was locked. Caught by playing the game, not by reading the code.

  4. Several message numbers were guessed wrong (54 is "OK", not the
     vase shattering; 140 is "You can't get there from here", not the
     resurrection text). All are now looked up in the real table.

STILL NOT FROM THE DATA FILE: |
  glorkz has no game logic. Puzzle actions, the cave-closing endgame,
  dwarves/pirate, the six special travel destinations, and the full
  point schedule remain this project's own code, marked SPECIAL-CASE in
  adventure_core.c. Closing those gaps needs the original C source
  (bsd-games adventure/*.c), not the data file.


## ============================================================
## ORIGINAL SOURCE NOW AVAILABLE (tools/reference/adv350jg/)
## ============================================================

The complete Gillogly BSD C source is now in the project alongside
glorkz. glorkz is data only; THIS is the game logic, and it is the
ground truth for everything the data file could not supply.

ALREADY TRANSCRIBED FROM IT:
  - done.c score()
      Full treasure point schedule: 12 points normally, 14 for the
      chest, 16 for anything after it; 2 of those for finding the
      treasure and the remainder for banking it in room 3. Plus the
      life bonus, the not-gave-up bonus and the cave-entry bonus.
      The constants sum to exactly 350, which is the arithmetic proof
      the transcription is right. Replaces an invented scoring rule.
  - init.c
      Treasures start at prop -1 ("not yet found"). The engine used to
      initialise them to 0, silently handing the player the find
      points at the start of the game.
  - main.c room-listing loop
      Spotting a treasure in a lit room flips prop from -1 to 0 (to 1
      for the rug and chain). This is the mechanic that earns the 2
      find points, and it was missing entirely.
  - done.c die()
      Death messages 23 / 81 / 83 / 85, item scattering on death, and
      the detail that the lamp is left at End of Road rather than
      where you died.

STILL TO TRANSCRIBE (all now possible, all in this directory):
  - subr.c   the full action/verb table -- bird, snake, dragon, troll,
             bear, vase, plant, clam and the rest. This engine's
             versions are marked SPECIAL-CASE in adventure_core.c and
             were written from memory.
  - main.c   dwarf and pirate behaviour
  - main.c   the cave-closing endgame sequence
  - main.c   the six special travel destinations (301-500), e.g. the
             troll bridge collapse

VERIFIED: 59 checks, 0 failures, including the differentiated treasure
values (the chest is worth 14, not 12) and the exact opening score of
36.


## ============================================================
## ACTION LOGIC TRANSCRIBED FROM subr.c
## ============================================================

The SPECIAL-CASE block in adventure_core.c has been replaced with a
transcription of the original's action routines. Message numbers are
the originals throughout, so the game now prints the real text rather
than paraphrases.

TRANSCRIBED:
  trtake()   7-item carry limit (msg 92) -- was missing entirely;
             fixed[] checks; liquids carried via the bottle; the
             bird/rod/cage rules; bird and cage carried together
  trdrop()   bird routs the snake; coins buy batteries from the vending
             machine; the dragon eats the bird; the bear scares the
             troll off the bridge; vase/pillow; the cage releases the
             bird when dropped
  tropen()   clam/oyster + trident yields the pearl; the chain needs a
             tamed bear; the grate message computed arithmetically as
             34 + oldprop + 2*newprop, which yields all four states
             ("now unlocked" / "already unlocked" / "now locked" /
             "already locked")
  trkill()   per-creature messages; the dragon's yes/no question and
             the room merge that follows a successful kill
  trtoss()   a treasure buys off the troll; axe-throwing at the
             dragon, troll and bear
  trfeed()   bird/snake/dragon/troll/bear; feeding the bear also
             frees the axe
  main.c 20  inventory lists the bear separately (msg 141)

NEW RUNTIME STATE: obj_fixed[] and holding_count were added, since the
original's fixed[] and holdng are mutable during play (the vase,
chain, axe and bear all change whether they can be picked up).

STILL TO TRANSCRIBE:
  - fdwarf()             dwarf and pirate behaviour
  - closing()/caveclose() the endgame sequence
  - specials()/trbridge() special travel destinations 301-500
  - trfill()/drink/pour  the bottle and liquid verbs
  - checkhints()         the hint system

VERIFIED: 71 checks, 0 failures, including the carry limit, the
bird/snake rout, vase-with-and-without-pillow, the chain/bear
dependency, the axe release, the troll toll, and all four grate
message states.


## ============================================================
## REMAINING ROUTINES TRANSCRIBED -- Adventure is now complete
## ============================================================

TRANSCRIBED THIS ROUND:
  fdwarf()      The five dwarves and the pirate. dflag progression
                (0 -> armed at room 15+ -> loose at 5% per turn),
                wandering via the real travel table with the original's
                exclusions (never above 300, never below 15, never
                straight back, never a forced room, never a 100%
                condition), dseen/odloc tracking, knife odds of
                95*(dflag-2)/1000, and the pirate stealing carried
                treasure away to his chest at room 114.
  specials()    The Plover Room's narrow passage (you may carry nothing
                through it but the emerald) and the emerald hand-off.
  trbridge()    The troll bridge, including the bear collapsing it.
  closing()     The cave-closing clocks and caveclose()'s relocation to
                the repository.
  trfill()      The bottle, water and oil; watering the beanstalk with
                the original's (prop+2)%6 cycle; oiling the rusty door.

THREE BUGS THIS ROUND, ALL MINE, ALL FOUND BY TESTING:
  1. A dispatch insert silently failed on a whitespace mismatch, so
     fill/drink/pour existed but nothing called them. The game answered
     "I don't know that word" and the compiler was perfectly happy.
  2. Liquids never counted as carried, because the original tracks them
     by setting place[water] = -1 when the bottle is picked up. POUR
     therefore always refused.
  3. Two of my own TESTS were wrong, not the engine:
       - paying the troll leaves prop[troll] at 0, not 1; it is the
         FIRST crossing that sets it, and the SECOND that brings him
         back
       - the closing clock only ticks while you are deep in the cave,
         so a dwarf killing the player (which drops you at the well
         house) stops it

STILL NOT TRANSCRIBED (all deliberate):
  - checkhints()   the hint system
  - the 45 points of endgame bonus scoring inside the closed repository
  - save.c / wizard.c  save-games and maintenance mode, out of scope

VERIFIED: 87 checks, 0 failures. All 14 project source files compile
clean for the 68k target.


## ============================================================
## HINTS, ENDGAME BONUSES AND SAVE/RESTORE -- final round
## ============================================================

HINTS (subr.c checkhints):
  All six auto-offered hints, generated from section 11 of the data
  file rather than hand-typed: the grate (4 turns, 2 points), the bird
  (5, 2), the snake (8, 2), the maze (75, 4), the Plover/dark room
  (25, 5) and Witt's End (20, 3). A room offers hint N when bit N of
  its cond word is set; you must loiter for the threshold AND meet the
  hint's own trigger condition. Taking one costs its points at scoring
  time. The two-question exchange ("tired of wandering?" then "worth N
  points?") is carried across turns, since this engine is fed one line
  at a time.

ENDGAME BONUSES (main.c 9230 / done.c):
  BLAST now works once the cave has closed and you hold the second
  rod. bonus = 133 normally, 134 in room 115, 135 with the rod
  present, scoring 45 / 30 / 25 respectively, or 10 for reaching the
  closed cave without blasting at all. All four verified against the
  score function.

SAVE / RESTORE:
  Deliberately NOT the original's binary dump. save.c writes its
  globals raw, which cannot work here: this port builds for both 68k
  and PowerPC, where int width and byte order differ, so a save
  written by one build would be unreadable by the other. Instead
  adv_save_game()/adv_restore_game() use a plain "key value" text file
  through libcommon's textfile API -- portable across both builds and
  legible for debugging. Unknown keys are skipped on load so an older
  save still restores. Exposed as Game > Save Game / Restore Game in
  both Adventure frontends.

A REAL BUG THIS ROUND: "yes" and "no" are NOT vocabulary words. The
original's yes() compares the raw input line directly, so questions
must be answered before the parser is ever consulted. This engine was
routing the answer through parse_command(), which rejected it with
"I don't know the word 'yes'" -- silently breaking BOTH the hint
exchange and the dragon fight. Answering is now done on the raw line,
as the original does.

STILL NOT DONE (deliberate):
  - wizard.c, the maintenance/magic-word mode
  - hints 2 and 3 (the oyster and the wizard), which the original only
    offers in specific closed-cave situations

VERIFIED: 104 checks, 0 failures. All 14 project files compile clean
for 68k.


## ============================================================
## SECOND CAMPAIGN WITH SHARED ASSETS
## ============================================================

READ THIS FIRST -- WHAT THE SUPPLIED PACKAGE ACTUALLY IS:
  bsd-adventure-master is the SAME 350-point Adventure as campaign 1,
  not a different scenario. Measured, not assumed:
    - its glorkz differs from campaign 1's in EXACTLY 3 LINES, all
      cosmetic capitalisation of compass directions (e/w -> E/W,
      ne -> NE, ne -> NE)
    - the vocabularies are BYTE-IDENTICAL (299 entries each)
    - the travel tables are identical
    - the C sources differ only by reformatting: K&R -> ANSI
      declarations, KNF style, BSD licence 4-clause -> 3-clause, and a
      newer RCS tag. Zero behavioural change.
  So the two campaigns play the same game. A player sees three
  capitalised compass directions and the added keywords, nothing more.
  What has been delivered is the campaign INFRASTRUCTURE.

INFRASTRUCTURE:
  registry   shared/libadventurecore/advent_campaign.{h,c}
  generator  tools/gen_campaign2.py
  generated  shared/libadventurecore/advent_campaign2.{h,c}

  Campaign 1 owns the full generated tables (~62K). Campaign 2 is
  stored as a DELTA and shares everything identical BY POINTER:

    campaign 2 total cost .... 1238 bytes
    naive duplication ........ ~62000 bytes
    saving ................... ~98%

  This matters: the Mac builds run in a 768K partition, so duplicating
  world tables per campaign would be ruinous. A test asserts that an
  unchanged room resolves to the SAME POINTER in both campaigns, so the
  sharing cannot silently regress into duplication.

  Room text goes through adv_room_long()/adv_room_short() and
  vocabulary through adv_lookup_word(), so the engine never knows which
  campaign is active.

EXTRA KEYWORDS (campaign 2 only):
  grab, stash, exits, bash, mount, depar, wield
  These are synonyms for words the shared vocabulary already knows, and
  their ids are RESOLVED FROM THE DATA by the generator rather than
  typed by hand -- hand-writing them got several wrong (ne is 47, not
  43; 43 is east). Words that already exist are skipped automatically
  (toss was, for that reason).

SAVE/RESTORE: the save file records the campaign, and restoring selects
  it before applying any other field.

MENU: Game > Campaign 1 / Campaign 2 in both Adventure frontends.

A PRE-EXISTING BUG THIS EXPOSED:
  Trying campaign 2's new "exits" keyword revealed that LOOK never
  worked. LOOK is motion 57, and march() handles four motions BEFORE
  consulting the travel table -- NULL(21), BACK(8), LOOK(57) and
  CAVE(67). This engine sent all four to the travel table, which has no
  entries for them, so LOOK answered "there is no way to go that
  direction". All four are now implemented, including BACK retracing
  your last move.

VERIFIED: 123 checks, 0 failures. All 16 project source files compile
clean for the 68k target.


## ============================================================
## CAMPAIGN SELECTION MENU
## ============================================================

Campaigns now live in their own menu rather than being appended to
Game:

  MENU 132 "Campaign"  (in the MBAR of both Adventure frontends)
    1  Colossal Cave (350-point)
    2  Colossal Cave (NetBSD rev.)

  A checkmark marks the active campaign, the standard Mac convention
  for mutually exclusive choices. Selecting one resets the world (object
  and room state are campaign-specific) and redescribes the room.

BUG FIXED IN THE PROCESS:
  The previous revision appended the campaign entries to the Game menu.
  That insert produced a DOUBLE SEPARATOR, shifting every item after
  it: the campaigns ended up at items 7 and 8 while the code tested for
  8 and 9, and Quit moved to 10 while the code tested for 11. The
  practical result was that Campaign 1 did nothing, Campaign 2 selected
  campaign 1, and QUIT DID NOT WORK AT ALL.

  Giving campaigns their own menu removes the fragile numbering
  entirely. The Game menu is back to a stable 1/3/4/6 (New / Save /
  Restore / Quit), and a scripted cross-check now compares the item
  numbers in the .r files against the mit values the handlers test, so
  this class of mismatch is caught rather than shipped.

VERIFIED: 123 checks, 0 failures; all 16 project files compile clean
for 68k; menu numbering cross-checked against the handlers.


## ============================================================
## ADDITIONAL CAMPAIGNS -- runtime world loading
## ============================================================

THE CONSTRAINT THAT DECIDED THE DESIGN:
  Compiling every supplied variant into the app was measured, not
  guessed:

    Crowther original    78 rooms   ~34K
    Woods 350 (have)    140 rooms   ~62K
    Woods 430           184 rooms   ~81K
    Anonymous 501       240 rooms  ~106K
    McDonald 551        248 rooms  ~109K
    Long 751            304 rooms  ~134K
    ------------------------------------
    TOTAL                          ~514K

  The Adventure app's partition is 768K. 514K of static tables leaves
  nothing for code, stack, the Toolbox or the transcript buffer. So
  variants are shipped as DATA FILES and parsed at startup, with only
  the selected campaign resident. This is also what the original does
  -- setup.c/init.c read advent.dat rather than baking it in -- so it
  is the faithful arrangement as well as the affordable one.

WHAT WAS ADDED:
  shared/libadventurecore/advent_loader.{h,c}
      Parses the standard 12-section advent.dat format into malloc'd
      tables and repoints the engine at them. A failed load leaves the
      current world untouched and reports why.
  campaigns/woods430.dat
      Woods' 430-point Adventure 2.5: 184 rooms, 325 vocabulary words,
      878 travel entries. Verified playable.

  The advent_* tables became POINTERS (advent_rooms etc) aimed by
  default at the compiled-in builtin_* tables, so all 128 call sites in
  the engine kept working unchanged. ADV_ROOM_LIMIT (512) sizes the
  engine's per-room arrays for the largest loadable campaign;
  ADV_MAX_ROOM is now the ACTIVE campaign's room count.

CAMPAIGNS NOW AVAILABLE (Campaign menu):
  1. Woods 350-point (built in)
  2. Woods 350 (NetBSD revision)   -- delta, 1238 bytes
  3. Woods 430-point               -- loaded from campaigns/woods430.dat

VARIANTS EXAMINED AND NOT SHIPPED, WITH REASONS:
  McDonald 551, Long 751
      A DIFFERENT DIALECT. Their section 3 is the vocabulary and
      section 4 is the travel table, written with symbolic names
      (FORCD, ROAD, ENTER) rather than numbers. The classic parser
      cannot read them; supporting them needs a second parser keyed on
      detecting the dialect.
  Crowther original (CROW0005)
      Only has sections 1-6. No object placements (7), no room light
      bits (9), no scoring (10), no hints (11). It would load a world
      with nothing in it, so shipping it would be worse than not
      offering it.
  Anonymous 501
      Parses structurally but its vocabulary section came back empty.
  The remaining ~18 directories in Advent-master are C/Fortran source
  ports with no separable data file.

A BUG CAUGHT BY PLAYING THE LOADED WORLD:
  Multi-line room descriptions came out as
  "...brick building.\n1\nAround you is a forest." -- the loader was
  stitching continuation lines by overwriting the terminating NUL with
  a newline, which spliced the LINE ID into the text. Fixed by moving
  the continuation up against the newline; a test now asserts no
  description contains "\n1".

VERIFIED: 137 checks, 0 failures. All 17 project source files compile
clean for 68k. Campaign menu item count cross-checked against
ADV_CAMPAIGN_COUNT.


## ============================================================
## SYMBOLIC DIALECT -- McDonald 551 and Long 751 now load
## ============================================================

THE DIALECT, worked out from the files themselves:

  CLASSIC (Woods 350/430, Gillogly, NetBSD)
     section 3 = travel table, numeric:   from  dest  motion...
     section 4 = vocabulary:              id    WORD
     property keys are 3 digits           (000, 100, 200)

  SYMBOLIC (McDonald 551, Long 751)
     section 3 = vocabulary:              id    WORD
     section 4 = travel table, SYMBOLIC:  from  dest  WORD WORD...
     property keys are 4 digits           (0000, 1000, 2000)
     section 7 carries extra fields, the 4th being a weight where 0
     means the object is fixed in place

  The vocabulary id conventions are identical in both (<1000 motion,
  1000+ object, 2000+ action), so once the travel words are resolved
  the engine cannot tell the two apart.

  DETECTION: the second token of section 3's first data line. A number
  means classic (it is a destination); a word means symbolic (it is a
  vocabulary entry). The loader picks the layout automatically.

  Resolution works because the file lists vocabulary (section 3) before
  travel (section 4), so every word is known by the time it is needed.

RESULT -- five campaigns in the Campaign menu:
    1. Woods 350-point (built in)      140 rooms   classic
    2. Woods 350 (NetBSD revision)     140 rooms   delta, 1238 B
    3. Woods 430-point                 184 rooms   classic
    4. McDonald 551-point              248 rooms   symbolic
    5. Long 751-point                  304 rooms   symbolic

  Long 751 is visibly a different game -- there is a helicopter east of
  the road.

MEMORY: the partition is now sized for the WORST CASE, not the built-in
  world. Long 751 costs ~220K when loaded (191K of text plus ~33K of
  parsed tables); with the built-in world and transcript buffer that is
  ~330K of data before any code. SIZE raised to 1280K preferred /
  768K minimum in both Adventure frontends. Leaving it at the old
  512K minimum would have made selecting Long 751 fail at run time on a
  tight machine.

STILL NOT SHIPPED:
  Crowther original  only sections 1-6: no object placements, light
                     bits, scoring or hints -- would load an empty world
  Anonymous 501      parses structurally but its vocabulary is empty

VERIFIED: 152 checks, 0 failures, including that both symbolic worlds
load with the right room counts, resolve their symbolic motion words
into a usable travel table, and can actually be moved around in. All 17
project files compile clean for 68k. Campaign menu item count
cross-checked against ADV_CAMPAIGN_COUNT.


## ============================================================
## COMPLIANCE MODE NOW COVERS EVERY CAMPAIGN
## ============================================================

WHY THE OTHER CAMPAIGNS ARE CHECKED DIFFERENTLY:
  The canonical tests assert Woods 350 facts -- room 3 is the well
  house, XYZZY links rooms 3 and 11, there are 15 treasures. None of
  that is true of the 430-, 551- or 751-point worlds, and we do not
  hold independent ground truth for them the way we do for Woods 350
  (where glorkz and the Gillogly source let us verify against the
  original).

  So every campaign gets STRUCTURAL validation instead -- 19 checks
  asserting what CAN be asserted about a world we cannot
  independently verify:
    - the tables loaded coherently (rooms, travel, vocabulary, messages)
    - room 1 has text and at least one exit
    - every travel entry starts in a real room and, if it names an
      ordinary destination, points at a real room
    - no empty vocabulary entries
    - every object starts in a real room, or nowhere
    - no line ids spliced into descriptions (the loader bug from the
      previous round, now guarded in every world)
    - a fresh game starts in a real room and is not already over
    - the player can actually move out of the starting room
    - the score is within its own maximum
    - save and restore round-trip inside that campaign

  Woods 350 additionally keeps the full canonical suite.

MENU: Test > Validate All Campaigns  (item 7)
      Test > Validate This Campaign  (item 8)
  Item numbers cross-checked against the handler's case labels.

TWO THINGS IT TURNED UP IMMEDIATELY:
  1. Long 751 has three objects -- 16 (official document), 65
     (gleaming sword) and 81 (clear water) -- with NEGATIVE starting
     locations whose magnitudes are all valid rooms. The format's fixd
     convention is that a non-positive value marks an object fixed in
     place, so these are now read as "present at room |loc|,
     immovable". This is an INFERENCE: we have Long 751's data but not
     its source. If it is wrong, the object is merely fixed rather
     than portable -- a much smaller error than leaving it at a
     negative room where it could never be found.
  2. The validator's OWN first version flagged Woods 350's death rooms
     (20 and 21, "You are at the bottom of the pit with a broken
     neck") as corrupt, because their forced-move entries use
     destination 0 as a sentinel. That was the check being wrong, not
     the data, and it is now documented in the check itself.

VERIFIED: 247 checks, 0 failures across all five campaigns. All 17
project files compile clean for 68k.


## ============================================================
## DESKTOP FRONTENDS -- Windows and Unix
## ============================================================

See platform/README.md for the full write-up. Summary:

WHAT WAS ADDED
  platform/common/textgame.h + tg_adapter.c
      One abstraction over the three text games, so each platform
      needs ONE frontend rather than three. The cores already had the
      right shape -- output callbacks they do not implement, and a
      feed-one-line entry point -- so NO engine code changed.
  platform/console/console_main.c   Windows + Unix, one source
  platform/x11/x11_main.c           plain Xlib, no toolkit
  platform/win32/win32_main.c       plain Win32 API, no MFC/.NET
  desktop/CMakeLists.txt            desktop build (separate from Mac)
  cmake/mingw-w64-i686.cmake        Windows 32-bit toolchain
  cmake/mingw-w64-x86_64.cmake      Windows 64-bit toolchain
  Makefile.desktop                  verified fallback build
  build-all-archs.sh            builds every target in one run

WINDOWS: BOTH WORD SIZES, XP AND LATER
    32-bit  subsystem 5.1  _WIN32_WINNT 0x0501  Windows XP+
    64-bit  subsystem 5.2  _WIN32_WINNT 0x0502  Windows XP x64+

  The subsystem pin is the part that usually gets missed. Every API
  used dates from Windows 95/NT4, but mingw-w64 stamps a newer
  subsystem into the PE header by default and XP then refuses the
  binary outright with "not a valid Win32 application". The toolchain
  files pass --major/--minor-subsystem-version explicitly.

  64-bit uses 5.2 rather than 5.1 because XP Professional x64 Edition
  runs on the Server 2003 SP1 kernel and reports 5.2; pinning 5.1
  would produce a binary XP x64 rejects. 5.2 is also the lowest any
  64-bit Windows reports, so it covers XP x64 upward.

  The runtime is linked statically, so an .exe needs no DLLs with it.

VERIFICATION -- what was and was not actually tested:
  console   BUILT AND PLAYED. All three games, real gameplay through
            to save/restore.
  X11       BUILT, linked against real libX11, and RUN under Xvfb. It
            opened a real window and rendered the transcript; the
            screenshot was inspected.
  Win32     NOT COMPILE-VERIFIED. No mingw-w64 in the environment and
            no network to install it. It was syntax-checked in BOTH
            32- and 64-bit pointer models against a stub windows.h,
            which DID catch two int-to-handle casts that would have
            broken the 64-bit build -- but a stub is not an SDK.
            Treat the first mingw build as a debugging pass.
  CMake     NOT VERIFIED -- no cmake in the environment either.
            Makefile.desktop uses the exact commands that were run and
            verified, and is the safer path if CMake misbehaves.
  Mac       still compiles clean; nothing regressed.

WAYLAND: not implemented, deliberately.
  The X11 frontends run on Wayland via XWayland, which Mutter, KWin,
  Sway and Weston all ship and enable by default -- so those machines
  are covered. A NATIVE Wayland client is a separate backend: Wayland
  has no server-side text drawing, so it needs its own glyph
  rasterisation, plus wl_compositor and xdg-shell bindings generated
  by wayland-scanner, plus shm buffer management. The environment had
  neither the Wayland headers nor network access, so writing it would
  have meant shipping several hundred lines nobody had compiled.

TETRIS IS NOT INCLUDED.
  The other three games have their logic in frontend-agnostic core
  libraries. Tetris does not -- its board logic is still interleaved
  with Mac Toolbox drawing and event handling in tetris.c. It needs
  the same core/frontend split the others already have (extract
  board/shapes/collision/scoring into libtetriscore, leave drawing in
  the frontend) before it can build for desktop. That is the obvious
  next piece of work.


## ============================================================
## FIXES FROM REAL-WORLD PLAY REPORT
## ============================================================

1. DEATH BROKE THE CARRY COUNTER  (gameplay-breaking)
   Reported: died in the default campaign on Windows; INVENTORY showed
   nothing, yet the lamp could not be picked back up -- the game
   insisted something had to be dropped first.

   Cause: player_died() scattered the player's items by writing
   obj_place[] DIRECTLY instead of calling obj_move(). obj_move is what
   maintains holding_count, so the counter was never decremented. The
   two halves of the game then disagreed: INVENTORY reads obj_place and
   correctly showed an empty inventory, while TAKE checks holding_count
   and still believed seven items were being carried, so it refused
   everything with message 92.

   Fixed, with a regression test asserting holding_count reaches 0
   after death and that the lamp can be retaken. Audited every other
   direct obj_place write at the same time; the remaining ones (liquids
   following the bottle, reset_world) are symmetric and correct.

2. 64-BIT WINDOWS BINARIES NAMED "win32"
   desktop/CMakeLists.txt hardcoded ${game}-win32 regardless of word
   size. The suffix now comes from CMAKE_SIZEOF_VOID_P, so a 64-bit
   build produces -win64, and the console targets carry the suffix too.
   (Makefile.desktop was already separating them by directory.)

3. CAMPAIGN DATA NOW GOES ONTO THE MAC DISK IMAGES
   cmake/MacDiskImage.cmake adds a POST_BUILD step that uses Retro68's
   bundled hfsutils -- hmount, hcopy -r, humount -- to copy
   campaigns/*.dat onto the generated .dsk. Without this the Campaign
   menu on a Mac could only ever offer the two built-in worlds, since
   the others are loaded from disk at run time.

   If hfsutils is not on PATH the build still succeeds: the .dat files
   are copied beside the .dsk and a message explains they must be put
   on the image by hand. That is deliberate -- silently shipping a disk
   image with the campaigns missing is the worse failure.

   NOT VERIFIED HERE: this environment has neither Retro68 nor
   hfsutils, so the hcopy path has not been executed.

4. reference/ RESTORED
   tools/reference/ now holds glorkz, adv350jg (Gillogly's BSD
   source), adv-netbsd, and advent-family/ with all six variants that
   were examined -- including the two that were NOT shipped, so the
   reasons given for rejecting them can be checked. tools/reference/
   README.md documents provenance and licensing per directory.

   LONG0751.zip (26MB) was dropped as a duplicate of the sources
   extracted beside it; the tree is 2.6MB.

LICENSING is now documented in tools/reference/README.md: the Gillogly
port is 4-clause BSD, the NetBSD revision 3-clause, the advent-family
variants carry their own individual notices, and advent_data.c is
GENERATED from the BSD-licensed glorkz so carries its licence.

VERIFIED: 250 checks 0 failures; Mac core compiles clean; console and
X11 build; Win32 syntax-checks clean in both word sizes.


## ============================================================
## DESKTOP MENUS, AND TWO BUILD FIXES
## ============================================================

MENUS (the Windows build was missing what the Mac has)
  platform/common/textgame.h gained campaign and test hooks, so the
  frontends stay game-agnostic: Wump and SpiRHunt report a campaign
  count of 1 and testing disabled, and the menus simply do not appear.

  Win32   real native HMENU bar --
            Game      New Game, Save, Restore, Exit
            Campaign  one per world, ticked for the active one; a
                      campaign whose data file is missing is GREYED
                      rather than hidden, so it is clear it exists
            Test      only when a "testing" file sits beside the .exe
  X11     no menu bar (drawing one means writing a popup widget in raw
          Xlib), so the same actions are function keys, F1 lists them:
          F2 new, F3 save, F4 restore, F5 campaigns,
          Ctrl+1..9 switch campaign, F9 tests, Esc quit
  Console typed commands, listed by "menu": save, restore, campaigns,
          campaign <n>, test

BUILD FIX 1 -- I BROKE THE MAC BUILD LAST ROUND
  Symptom: "hmount: error opening medium (No such file or directory)",
  Adventure and AdventureNative failing outright.

  Cause: add_campaign_data_to_disk() hung its POST_BUILD off the
  EXECUTABLE target, but Retro68 generates the .dsk from a SEPARATE
  "<target>_APPL" target. hmount therefore ran before the disk image
  existed.

  Fixed by attaching to <target>_APPL, guarded with if(TARGET). While
  there, gave each target its own HCWD: hfsutils keeps the mounted
  volume in a shared ~/.hcwd, and a parallel make would have had the
  two Adventure targets trampling each other through it.

BUILD FIX 2 -- Retro68 path doubling
  "no toolchain file at .../Retro68-build/toolchain/toolchain/..." --
  RETRO68_ROOT was pointing at the toolchain directory while the
  script appended "toolchain/" unconditionally. It now tries both
  layouts and, when neither works, says which paths it tried.

VERIFIED: 250 checks 0 failures; Mac core clean; console and X11 build
all three games; Win32 syntax-checks clean in both word sizes for all
three. The hcopy path itself is still unverified -- no Retro68 or
hfsutils here.


## ============================================================
## ONE BUILD SCRIPT, AND THE FULL-DISK FIX
## ============================================================

build-all-platforms.sh IS GONE. Its targets are merged into
build-all-archs.sh, which now builds 68k, ppc, unix, win32 and win64:

    ./build-all-archs.sh              everything available
    ./build-all-archs.sh 68k ppc      only the named targets
    RETRO68=/path ./build-all-archs.sh

  Failures now print the last 25 lines of their REAL output on the
  spot and keep the full log in build-logs/. The previous "re-run
  without >/dev/null to see why" told you nothing and made you do the
  work twice.

  The PPC skip is also fixed: that toolchain file is named
  retroppc.toolchain.cmake, not retro68.toolchain.cmake. The original
  build-all-archs.sh knew this; the script I added later did not.

FULL-DISK FIX
  Symptom: "hcopy: volume full (No space left on device)" failing the
  Adventure build.

  Cause: the .dsk is a fixed 1.44MB floppy and the application fills
  most of it. Adventure -- the console build, with RetroConsole linked
  in -- leaves about 198K free, while the three campaign files come to
  about 395K. AdventureNative leaves about 514K, which is why only one
  of the two targets failed.

  Fix: the copying moved into cmake/copy_campaigns.cmake, run with
  cmake -P, and it NEVER fails the build. It copies smallest-first (so
  a tight disk still gets as many campaigns as it can hold), stops when
  the volume is full, and reports precisely which ones did not fit:

    Adventure-68k.dsk: added woods430.dat
    Adventure-68k.dsk: NOT ENOUGH ROOM for mcdonald551.dat, long751.dat
      -- the app plus its built-in world already fills most of the
      1.44MB image. Those campaigns are in campaigns/ and can be copied
      to the Mac by hand; the game runs fine without them.

  Failing a build because an optional extra did not fit would be the
  wrong call -- the game plays perfectly well on its two built-in
  worlds.


## ============================================================
## SECOND DISK IMAGE WITH EVERY CAMPAIGN
## ============================================================

The build now produces TWO images per Adventure app:

  <App>-68k.dsk        the standard 1.44MB Retro68 floppy. Campaigns
                       are copied smallest-first and whatever will not
                       fit is reported, not fatal.

  <App>-68k-full.dsk   NEW -- sized to hold the application plus EVERY
                       campaign, ignoring the floppy limit.

HOW THE FULL IMAGE IS BUILT (cmake/make_full_disk.cmake):
  - measures the app's .bin and all campaign files
  - sizes the volume at content + 50% + 512K, floor 2MB (HFS wants
    room for its own structures, and small volumes waste a lot in
    allocation blocks). For Adventure that works out at about 2.9MB
    against roughly 1.67MB of content.
  - creates the file with dd, formats it with hformat
  - copies the app with **hcopy -m** -- MacBinary. This matters: that
    is what carries the RESOURCE FORK across. A Classic Mac
    application copied as raw data loses its resources and will not
    launch.
  - copies every .dat with hcopy -r
  - never fails the build; it reports and moves on

MOUNTING: the full image is deliberately larger than 1.44MB, so it is
  NOT a floppy.
    Mini vMac                 drag it on; oversized images mount as a
                              hard disk automatically
    Basilisk II / SheepShaver add it as a HARD DISK volume in the
                              preferences, not as a floppy
  The build summary now prints the two kinds separately with this
  note, so it is not something to rediscover later.

VERIFIED HERE: the sizing arithmetic against the real campaign file
  sizes, and the dd image creation (exact byte count, and confirmed
  larger than a floppy).
NOT VERIFIED HERE: the hformat/hmount/hcopy sequence itself -- there is
  no hfsutils in this environment. The MacBinary flag on the app copy
  is the part most worth checking first: if the app will not launch
  from the full image, that is where to look.


## ============================================================
## THREE BUILD FIXES
## ============================================================

1. CMAKE LIST SPLIT INTO SEPARATE COMMAND ARGUMENTS (Mac builds)
   Symptom: "CMake Error: The source directory .../build-68k/adventure
   does not appear to contain CMakeLists.txt", followed by
   "/bin/sh: 1: .../campaigns/mcdonald551.dat: Permission denied".

   Cause: CAMPAIGN_FILES is a CMake LIST, i.e. semicolon-separated, and
   semicolons inside an add_custom_command COMMAND are ARGUMENT
   separators. So "-DFILES=${CAMPAIGN_FILES}" expanded to
   "-DFILES=/a" "/b" "/c" -- cmake ran with no -P script (hence the
   missing CMakeLists.txt complaint) and the remaining .dat paths were
   then EXECUTED as commands (hence Permission denied).

   Fix: join the list with '|' before passing it, split it again inside
   the receiving scripts. Worth recording that I wrote exactly this
   join two rounds ago and then deleted it as "unused" -- it was the
   fix, not dead code.

2. MAC COMPAT STUBS SHADOWED SYSTEM HEADERS (Unix build)
   Symptom: "error: unknown type name 'int32_t'" from inside
   /usr/include/stdlib.h.

   That reads like a C-standard or glibc-version problem, and it is
   not. shared/compat holds INTENTIONALLY EMPTY stub headers for the
   Classic Mac port -- among them sys/types.h. With shared/compat on
   the desktop include path, the system <stdlib.h> did
   #include <sys/types.h> and got OUR empty stub, so int32_t was never
   defined.

   Fix: shared/compat is no longer on the desktop include path. Those
   stubs are only ever needed under -DMAC_PORT, which desktop builds do
   not define. Desktop builds also moved to -std=gnu99, which is the
   more portable choice regardless.

3. POWERPC WAS BEING DETECTED AS 68K (noticed in the log, not reported)
   The PPC configure printed "Target architecture: 68k". The detection
   tested only CMAKE_SYSTEM_PROCESSOR, which Retro68's PowerPC
   toolchain does not set to "powerpc".

   This was not just cosmetic naming: the PPC build was compiled with
   -DTARGET_CPU_68K=1, so anything branching on the architecture was
   wrong on PPC. Detection now also matches the compiler path
   (powerpc-apple-macos). Expect the PPC .dsk files to be named -ppc
   from now on rather than -68k.

VERIFIED: desktop builds clean (all six binaries, campaigns listed and
switchable); Mac core compiles clean; 250 checks 0 failures.


## ============================================================
## PIPE CHARACTER, PPC FLAG, AND COLOURED OUTPUT
## ============================================================

1. THE '|' SEPARATOR WAS ITSELF A SHELL PIPE
   The previous round replaced CMake's semicolon list separator with
   '|' to stop the list being split into separate arguments. That made
   things worse in a way that produced an identical error message: the
   generated build rule runs through a SHELL, and '|' is a PIPE. So

       cmake -DFILES=/a|/b|/c -P script

   became a pipeline -- cmake ran on the first path with no -P script
   (hence "does not contain CMakeLists.txt") and /b and /c were
   EXECUTED as commands (hence "Permission denied" on a .dat file).

   Real fix: stop marshalling a list at all. The POST_BUILD passes
   -DCAMPAIGN_DIR and the receiving script does its own file(GLOB).
   One argument, no separator left to get wrong.

2. -malign-mac68k REJECTED BY THE PPC COMPILER
   powerpc-apple-macos-gcc: error: unrecognized argument in option
   '-malign-mac68k' (it offers only "natural" and "power").

   This was LATENT. The architecture detection used to misidentify PPC
   as 68k, so the PPC branch never ran; fixing that last round exposed
   a flag that had never actually been exercised. It is now probed with
   check_c_compiler_flag and only passed when supported -- otherwise
   the compiler default applies, which is the power alignment Classic
   Mac OS on PowerPC uses anyway.

3. COLOURED PROGRESS RESTORED
   run_build was redirecting straight to a log file, so nothing reached
   the terminal and CMake dropped colour on a non-tty. Output now
   STREAMS through tee: live coloured [ 42%] progress AND a full log.

     CLICOLOR_FORCE=1  keeps the colour through the pipe
     PIPESTATUS        recovers the build's real exit code; plain $?
                       would be tee's

   On failure the handler now extracts the real error lines rather than
   a blind tail -- and skips CMake's "will become a fatal error in
   future releases" deprecation notice, which a naive /error/ match
   otherwise buries the actual cause beneath. Checked against both of
   the real failure logs: the PPC one surfaces the -malign line first,
   the 68k one surfaces the Permission denied and CMake Error lines.


## ============================================================
## BUILD DIRECTORY LAYOUT
## ============================================================

All build output now lives under ONE directory:

    build/68k        build/ppc       Classic Mac
    build/unix       console + X11
    build/win32      build/win64     Windows
    build/desktop    Makefile.desktop output
    build/logs       one log per target

replacing the seven build-* siblings that used to litter the project
root (build-68k, build-ppc, build-unix, build-win32, build-win64,
build-logs, build-desktop).

  - "rm -rf build" is now the entire clean step, and that is what
    'make -f Makefile.desktop clean' does.
  - A .gitignore was added: build/ covers every generated artefact,
    alongside object files and the .log/.sav/.ini files the games
    write beside themselves at runtime.
  - build-all-archs.sh, Makefile.desktop, desktop/CMakeLists.txt,
    platform/README.md and CLAUDE.md were all updated to match.
    CONTINUE_HERE.md keeps its historical references, since those
    describe what happened at the time.

ALSO REMOVED: the directory literally named "{.vscode,cmake,shared" --
an empty leftover from a shell brace expansion that never expanded,
sitting in the project root since an early session. Checked empty
before deleting.

VERIFIED: root is clean of build-* siblings; a full desktop build lands
in build/desktop (6 binaries) and clean removes the tree in one go;
Mac core compiles clean; 250 checks 0 failures.


## ============================================================
## PER-CAMPAIGN VERB BINDING, AND A GUI STARTUP BANNER
## ============================================================

THE BUG: in Long 751, TAKE worked but GET did not, and LOOK/SEE did
nothing.

  It was not a missing-word problem -- the audit showed "get" and
  "look" ARE in Long 751's vocabulary. The action ids in advent_data.h
  come from the BUILT-IN Woods 350 vocabulary and are NOT universal:

      word      Woods 350/430   Long 751 / McDonald 551
      get       2001            2044
      unlock    2004            2050
      lock      2006            2049
      look      57 (a MOTION)   2052 (an ACTION)
      light     2007            1002  -- the lamp OBJECT, not a verb

  So the words parsed correctly and then fell straight through a
  dispatch written against the Woods numbering.

THE FIX: bind_vocabulary() resolves each semantic action against the
  ACTIVE campaign at world-load time, and ids are translated to
  canonical form before dispatch, leaving the rest of the engine
  untouched.

  It maps EVERY id a campaign uses for a semantic, not just the first.
  That detail mattered: Long 751 has both "carry" (2001) AND "get"
  (2044) meaning take, and an initial version that bound only the first
  match left "get" just as broken as before.

  Two safety rules, both aimed at "don't break intended interactions":
    - a candidate is accepted only if its id is in the right CLASS
      (2000-2999 for verbs). This is what stops "light" binding to the
      lamp OBJECT (1002) in Long 751.
    - the added synonyms are consulted ONLY when the word is not
      already in the campaign's own vocabulary, so a campaign that
      gives a word its own meaning always wins.

EXTRA SYNONYMS now working in every campaign: get/grab/pick/snatch,
  put/stash/release/place, see/l/examine/describe/survey, i/inv,
  kill/hit/fight/slay/stab, toss/hurl/chuck, smash/shatter, wait,
  quaff, douse and others.

  Verified by running 55 synonym pairs across all five campaigns and
  comparing outcomes: zero mismatches. A regression test now does the
  same on every suite run.

GUI STARTUP BANNER: tg_print_intro() in the shared adapter prints, at
  launch, the campaigns available (current one marked, missing data
  files flagged) plus the frontend keys and the command vocabulary.
  X11 shows it at startup and again on F1; Windows shows it once the
  window is up. Wump and SpiRHunt omit the campaign section
  automatically because they report a campaign count of 1.

VERIFIED: 252 checks 0 failures; X11 banner confirmed by screenshot;
Win32 syntax-clean in both word sizes; Mac core clean.


## ============================================================
## DEEP AUDIT OF THE CAMPAIGN DATA FILES
## ============================================================

tools/audit_campaigns.py parses every .dat independently in Python and
cross-checks what the C loader produces. Run it with:

    python3 tools/audit_campaigns.py

FIXED THIS ROUND:

1. READ WAS NEVER ACTUALLY MADE GENERIC
   The previous round's edit to generalise READ SILENTLY FAILED TO
   APPLY -- the replacement text did not match the file and I did not
   check that it landed. The Woods-only version was still in place,
   testing for the tablet and magazine by hard-coded object number, so
   READ BILLBOARD could not work no matter what else was fixed. This
   is why the earlier session ended without a working billboard.
   READ is now genuinely generic and the billboard reads correctly
   from both sides.

2. VOCABULARY LOOKUP WAS NOT CLASS-AWARE
   Five-character truncation makes collisions unavoidable and the
   original data DEPENDS on them: "steps" is both motion 34 and object
   1007; "rod"/"wand" name objects 1005 and 1006. The original's
   vocab() takes a class argument. Mine did not, so the motion always
   matched first and TAKE STEPS could never resolve the object.
   Lookup now prefers a verb in the verb slot and an object in the
   object slot.

3. LONG WORDS MERGED BY TRUNCATION
   Truncating the vocabulary at LOAD merged NORTHEAST and NORTHWEST
   into NORTH for the campaigns that store whole words. The word is
   now kept in full and matched exact-first, truncated-second, so Long
   751 distinguishes northeast (47) from north (45) while the classic
   campaigns behave exactly as the original.

4. PROPERTY KEYS COUNTED AS OBJECT NUMBERS
   Pass 1 sized the object table from section 5 without excluding
   zero-padded property-state keys, so a key like "800" set maxObj to
   800. Woods 430 reported 800 objects instead of 69 -- every loop
   over objects ran ten times too far and the count exceeded the
   engine's array bounds. Caught by the new data-integrity check
   rather than by reading the code.

REMAINING AUDIT FINDINGS ARE NOT DEFECTS:
   The only issues left are within-class vocabulary ambiguities, and
   they are inherent to the original design -- rod/wand name objects
   1005 AND 1006 (the rod and the second rod), plant 1024/1025 and
   troll 1033/1034 are the real/phony pairs the engine already handles
   specially. The engine picks the first match, exactly as the
   original does.

NEW PERMANENT CHECKS in the per-campaign validation, one per real bug:
   every placed object has a name; no empty names; property counts in
   range; no empty vocabulary entries; object and room counts fit the
   engine's arrays.

VERIFIED: 282 checks 0 failures across all five campaigns; Mac core
clean; desktop builds.


## ============================================================
## THE "?" COMMAND
## ============================================================

Typing "?" lists every action verb the ACTIVE campaign understands, in
alphabetical columns. It does not consume a turn.

    Actions this campaign understands (170):
      answer        attack        awake         bitch
      blast         blow          blowup        brand
      ...
    Directions are separate: N/S/E/W/NE/NW/SE/SW, UP, DOWN, IN, OUT.

VERBS ONLY, AND THAT IS DELIBERATE:
  - OBJECT words are excluded: listing them would enumerate every item
    in the game.
  - MOTION words are excluded: the magic words (XYZZY, PLUGH, PLOVER,
    and each campaign's own) are motion-class, so printing that class
    would hand over puzzle solutions.
  - FEE FIE FOE FUM is excluded even though it is filed as an ACTION.
    It is an incantation, the same kind of spoiler as XYZZY, and
    excluding motions for that reason while printing this would have
    been inconsistent.
  - Purely NUMERIC tokens are excluded. Long 751 really does define
    them as vocabulary ("1208 -> 7", "2053 -> 22"); they are puzzle
    inputs rather than verbs, and listing them would both confuse the
    reader and hint that particular numbers matter.

  A test asserts the list cannot leak magic words.

It also lists the engine's own convenience synonyms, but only where
they actually resolve in that campaign -- so the list is always true
for the world you are currently in. Counts differ accordingly:
Woods 350 114, Woods 430 118, McDonald 551 162, Long 751 170.

Entries that are the same word at different lengths are collapsed to
the fullest spelling, because the classic data files store vocabulary
already cut to five characters and the list would otherwise show both
"perus" and "peruse".

The X11 and Windows startup banners mention "?" alongside the campaign
list.

VERIFIED: 287 checks 0 failures; Mac core clean; desktop builds; Win32
syntax-clean in both word sizes.


## ============================================================
## X11 INPUT BOX NOT CLEARING
## ============================================================

REPORTED: the Unix build did not clear the text entry box after a
command was entered.

CAUSE: draw() rendered the input line as a C string --

    sprintf(shown, "> %s", gInput);

-- but gInput is a LENGTH-COUNTED buffer. Clearing it sets gInputLen to
0 and leaves the characters in place, and the buffer was only
NUL-terminated inside submit_line(). So after a command the previous
text was still sitting there, still terminated at its old length, and
%s drew it again. Backspace was wrong for the same reason: it
decremented the length without touching the buffer, so the deleted
character stayed on screen.

FIX: draw() now builds the string from gInputLen and passes that length
to XDrawString, so what is rendered cannot outlive the logical
contents. The buffer is additionally NUL-terminated at every point the
length changes, so any other reader sees a consistent string.

VERIFIED: the mechanism was reproduced in isolation -- the old
rendering produced "> take lamp" after a clear, the new one produces
"> " -- and a live X server capture confirms a clean prompt.

NOT AFFECTED: the Win32 frontend uses a real EDIT control cleared with
SetWindowTextA, and the console frontend uses fgets. Neither keeps a
length-counted buffer of its own, so neither had this bug.

## 2026-12-31: df, System 6 paths

- df is real now: PBXGetVolInfo (8.5+, >2 GB right) with a PBHGetVInfo
  fallback; -h; PATH args. PPC reaches PBXGetVolInfo through
  CallOSTrapUniversalProc (InterfaceLib lacks it before 8.5).
- Rule: when Mac OS has an old and a new call, support both. Use one
  only if every target (System 6 68k, 7.1.2 PPC) has it.
- mactrap: mac_has_fsspec/findfolder/procmgr/alias (Gestalt bits).
  Guarded: boot volume (SysEnvirons), app folder (PBGetFCBInfo on
  CurApRefNum), lsmod (System Folder on 6), ps/kill/activate,
  launch (old gestaltOSAttr test was wrong on 6.0.x), file info
  (HGetFInfo), sshd startup (says use Set Startup on 6).
- MacTCP only for the network: OT keeps .IPP, so one API is enough.
- Not yet run on a real System 6 machine.
- Test VM .32 runs /untitled/srv11. Real Mac .157 (off) still has server4.

## Fixed 2027-01-01: server dies after a long CPU hog

After a long non-yielding app (C Raytracer busy-waits on Button() when
done), the next connection got no data and timed out; after the close,
the passive open on the same stream failed at once with -23010
(connectionTerminated) and was retried forever: "connection refused"
for good, and a Finder Restart then hung waiting for the server.
Seen on srv9 (log 3881582769..2897), fixed in srv10 (log 3881584890:
"network: listen failed (-23010), new stream", next login fine).

sshnet_mactcp.c now:
- closes with an async TCPClose (5 s cap), then TCPAbort, and never
  reuses gSend while the driver holds it;
- on a failed passive open, or a stream that is not in listen state
  (checked every 30 s), drops the stream (TCPRelease) and makes a new
  one, with a log line;
sshd.c sends no binary DISCONNECT before the version lines and logs
"closing connection" before the close.

A hog still starves the server while it runs (cooperative MacOS);
that is not ours to fix.

## Fixed 2027-01-01: `kill` from the SSH server or the native shell

Both apps are now high-level-event aware (shared/libmacshell/macae.c:
'oapp' ok, 'odoc'/'pdoc' refused, 'quit' ends the main loop; the server
logs "quit Apple event" and stops sshd). AESend works from them, and
Shut Down / Restart quit them cleanly. kill prints the AESend error
number when it fails. Tested on the OS 9 VM: SimpleText and a second
server quit on `kill`.

## Fixed 2027-01-01: text tools on CR files

grep, sort, uniq, nl, diff, comm, man, scripts and rc files read lines
with fgets(), which split only at LF: a Mac (CR) file was one line, so
`grep -c "^x"` counted 1. shellfs.h shfs_fgets() ends a line at CR, LF
or CRLF and is used everywhere instead.
