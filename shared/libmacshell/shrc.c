/*
 * shrc.c -- macshellrc, the startup script.
 *
 * Read from beside the application every time the shell starts, and
 * WRITTEN THERE on the first run if it is not already present. A
 * settings file that only appears once you have changed something is a
 * settings file nobody discovers, so the defaults are made visible by
 * being written down rather than merely assumed.
 *
 * It is an ordinary shell script -- the same one `sh` would run -- so
 * anything the shell can do, the startup file can do. Nothing here
 * parses it.
 *
 * WHY $PATH HAS TO BE GENERATED. Every Macintosh calls its disk
 * something different, so a default naming real folders can only be
 * written on the machine it will run on. "/Macintosh HD/Applications"
 * is right on exactly one machine; asking the Folder Manager where the
 * System Folder is, and taking the volume from that, is right on all
 * of them.
 */

#include <stdio.h>
#include <string.h>

#include "shellfs.h"
#include "shrc.h"

#define RC_NAME "macshellrc"

/* THE FULL PATH, not a bare relative name, and that distinction is the
 * whole reason this function exists.
 *
 * A bare "macshellrc" reaches shfs_fopen, falls through to the File
 * Manager's default directory -- the application's folder -- and works.
 * But script_run() calls sh_resolve() first, and at startup the working
 * directory is still "/", the synthetic list of mounted volumes. That
 * turns the name into "/macshellrc", which shfs_fopen REJECTS outright,
 * because nothing lives directly in the volume list.
 *
 * The first version used the bare name for both. The file was therefore
 * created, existed, read back correctly -- and could never be sourced,
 * so $PATH came out empty while the file on disk looked perfect. The
 * desktop builds could not show it: shellfs_posix.c has no synthetic
 * root, so "/macshellrc" is an ordinary path there and the test passed.
 */
static char gPath[SH_PATH_MAX + 1];

const char *shrc_name(void) {
    char dir[SH_PATH_MAX + 1];
    if (gPath[0]) return gPath;
    if (shfs_app_folder(dir, sizeof(dir)) == 0)
        snprintf(gPath, sizeof(gPath), "%s/%s", dir, RC_NAME);
    else
        snprintf(gPath, sizeof(gPath), "%s", RC_NAME);   /* desktop builds */
    return gPath;
}

/* HFS compares filenames without regard to case, so a path comparison
 * here has to as well: "/Macintosh HD" and "/macintosh hd" name the
 * same folder and must not both be written onto $PATH. */
static int same_path(const char *a, const char *b) {
    while (*a && *b) {
        char ca = *a++, cb = *b++;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return 0;
    }
    return *a == *b;
}

static FILE *rc_open(const char *mode) {
    return shfs_fopen(shrc_name(), mode);
}

int shrc_exists(void) {
    FILE *fp = rc_open("r");
    if (!fp) return 0;
    fclose(fp);
    return 1;
}

/* THE PATH SEPARATOR IS ';', AND THE VALUE MUST BE QUOTED.
 *
 * ':' cannot be the separator: this shell's paths already give it a
 * meaning. HFS separates folders with ':' and permits '/' inside a
 * name, so the two are swapped on the way through -- "/disk/a:b" names
 * the file "a/b" -- and a ':' between entries would be ambiguous with
 * a ':' inside one.
 *
 * ';' has no such second meaning in a PATH, but it IS this shell's
 * statement separator, which the first version of this file walked
 * straight into: an unquoted
 *     export PATH=.;/disk/Applications
 * parsed as three commands and left PATH set to ".", with two
 * "command not found" complaints on the way past. The value is
 * therefore written in double quotes, which the parser honours. */
int shrc_create_default(void) {
    char boot[SH_PATH_MAX + 1];
    FILE *fp;

    if (shfs_boot_volume(boot, sizeof(boot)) != 0)
        strcpy(boot, "");

    /* A root of "/" would compose into "//Applications". Only the
     * desktop builds answer that way, but the join has to be right
     * wherever it runs. */
    {
        int n = (int)strlen(boot);
        while (n > 1 && boot[n - 1] == '/') boot[--n] = '\0';
        if (n == 1 && boot[0] == '/') boot[0] = '\0';
    }

    fp = rc_open("w");
    if (!fp) return -1;

    fprintf(fp, "# macshellrc -- read by macshell each time it starts.\n");
    fprintf(fp, "#\n");
    fprintf(fp, "# Written automatically on the first run. Edit freely;\n");
    fprintf(fp, "# it is an ordinary shell script and is never rewritten\n");
    fprintf(fp, "# once it exists. Delete it to get these defaults back.\n");
    fprintf(fp, "\n");
    fprintf(fp, "# Where the shell looks for applications to launch, in\n");
    fprintf(fp, "# order. Entries are separated by ';' rather than ':',\n");
    fprintf(fp, "# because ':' already means a literal '/' inside a\n");
    fprintf(fp, "# Macintosh filename here. The value is quoted because\n");
    fprintf(fp, "# ';' is also how you put two commands on one line.\n");
    fprintf(fp, "#\n");
    fprintf(fp, "# '.' is the folder you are currently in.\n");

    if (boot[0]) {
        /* THE APPLICATION'S OWN FOLDER IS ON THE PATH.
         *
         * Without it the shell could not find the programs shipped
         * beside it -- nano lives next to macshell, and the default
         * $SEARCHALL is "PATH", so the built-in folder list that would
         * otherwise have found it is not consulted. `nano` therefore
         * worked only while standing in that very folder, which is not
         * what putting them side by side was for.
         *
         * "." is the folder you are IN; this is the folder macshell was
         * INSTALLED in, and they are usually different. */
        char app[SH_PATH_MAX + 1];
        int haveApp = (shfs_app_folder(app, sizeof(app)) == 0 && app[0]);

        /* Skipped when it would only repeat an entry already there --
         * an application installed at the top of the disk is covered by
         * the volume entry below. HFS compares names without regard to
         * case, so this does too. */
        if (haveApp && (same_path(app, boot) || same_path(app, ".")))
            haveApp = 0;

        fprintf(fp, "export PATH=\".");
        if (haveApp) fprintf(fp, ";%s", app);
        fprintf(fp, ";%s/Applications;%s/Apple Extras;%s\"\n",
                boot, boot, boot);
        fprintf(fp, "\n");
        if (haveApp) {
            fprintf(fp, "# The folder macshell itself is installed in --\n");
            fprintf(fp, "# on $PATH above, so the programs shipped beside\n");
            fprintf(fp, "# it are found from anywhere rather than only\n");
            fprintf(fp, "# from inside it.\n");
            fprintf(fp, "#\n");
            fprintf(fp, "# Named APPDIR rather than HOME: `env` reports a\n");
            fprintf(fp, "# fixed HOME=/ of its own, and two answers to one\n");
            fprintf(fp, "# name is how settings come to disagree.\n");
            fprintf(fp, "export APPDIR=\"%s\"\n", app);
            fprintf(fp, "\n");
        }
        fprintf(fp, "# The startup disk, found by asking where the System\n");
        fprintf(fp, "# Folder is rather than by guessing a name.\n");
        /* Quoted: a Macintosh disk is very often called something
         * with a space in it, and "Macintosh HD" unquoted would
         * set BOOT to "/Macintosh" and pass "HD" as an argument. */
        fprintf(fp, "export BOOT=\"%s\"\n", boot);
    } else {
        /* No boot volume answer. Say so in the file rather than write
         * a PATH of invented folder names that will silently match
         * nothing. */
        fprintf(fp, "#\n");
        fprintf(fp, "# The startup disk could not be identified when this\n");
        fprintf(fp, "# file was written, so PATH lists only the current\n");
        fprintf(fp, "# folder. Add your disk's folders by hand, like:\n");
        fprintf(fp, "#   export PATH=\".;/Macintosh HD/Applications\"\n");
        fprintf(fp, "export PATH=\".\"\n");
    }

    fprintf(fp, "\n");
    fprintf(fp, "# How far the shell may look for an application.\n");
    fprintf(fp, "#\n");
    fprintf(fp, "#   PATH  only the folders in $PATH, above. This is the\n");
    fprintf(fp, "#         default, and applies even when the program is\n");
    fprintf(fp, "#         missing -- nothing is found by rummaging.\n");
    fprintf(fp, "#   ALL   also the folder you are in, the folder holding\n");
    fprintf(fp, "#         macshell, that folder's parent, the startup\n");
    fprintf(fp, "#         disk and its Applications and Apple Extras --\n");
    fprintf(fp, "#         and the Desktop Database, which can name any\n");
    fprintf(fp, "#         application on any mounted disk.\n");
    fprintf(fp, "export SEARCHALL=\"PATH\"\n");
    fprintf(fp, "\n");
    fprintf(fp, "# The prompt. \\w is the folder, \\W just its name,\n");
    fprintf(fp, "# \\u the user, \\h the machine, \\$ a literal $, and\n");
    fprintf(fp, "# \\e an escape -- so colour is ordinary ANSI:\n");
    fprintf(fp, "#   white on black:  \"\\e[37m\\e[40m\\w $ \\e[0m\"\n");
    fprintf(fp, "#   black on white:  \"\\e[30m\\e[47m\\w $ \\e[0m\"\n");
    fprintf(fp, "# The View menu sets this for you.\n");
    fprintf(fp, "export PS1=\"\\\\w $ \"\n");
    fprintf(fp, "\n");
    fprintf(fp, "\n");
    fprintf(fp, "# The WINDOW black/white polarity -- a different\n");
    fprintf(fp, "# setting from the prompt colours above, and kept\n");
    fprintf(fp, "# apart on purpose: $PS1 colours the prompt, while\n");
    fprintf(fp, "# $SCREEN decides what the whole window is drawn on.\n");
    fprintf(fp, "#   black-on-white   or   white-on-black\n");
    fprintf(fp, "# The View menu sets this for you.\n");
    fprintf(fp, "# export SCREEN=\"black-on-white\"\n");
    fprintf(fp, "\n");
    fprintf(fp, "\n");
    fprintf(fp, "# The window size, WIDTHxHEIGHT. Left out, the\n");
    fprintf(fp, "# largest size that fits this screen is chosen --\n");
    fprintf(fp, "# which is usually what you want, and is why this\n");
    fprintf(fp, "# is commented out rather than set.\n");
    fprintf(fp, "#\n");
    fprintf(fp, "# A size too large for the screen is reduced to fit\n");
    fprintf(fp, "# rather than refused, so one file can be carried\n");
    fprintf(fp, "# between a Plus and a bigger machine. $WINDOW then\n");
    fprintf(fp, "# reports what was actually used.\n");
    fprintf(fp, "# The Window menu sets this for you.\n");
    fprintf(fp, "# export WINDOW=\"640x400\"\n");
    fprintf(fp, "\n");
    fprintf(fp, "# The transcript font. The Font and View menus set\n");
    fprintf(fp, "# these, and setting them here changes the window.\n");
    fprintf(fp, "# export FONT=\"Monaco\"\n");
    fprintf(fp, "# export FONTSIZE=\"9\"\n");
    fprintf(fp, "\n");
    fprintf(fp, "# Whether rm moves files to the Trash instead of\n");
    fprintf(fp, "# deleting them. The default is to DELETE, because\n");
    fprintf(fp, "# that is what rm means everywhere else.\n");
    fprintf(fp, "#\n");
    fprintf(fp, "# The shell says which it is doing when it starts,\n");
    fprintf(fp, "# so this is never a surprise. Either way `rm -t`\n");
    fprintf(fp, "# and `rm --now` ask for the other behaviour once.\n");
    fprintf(fp, "# export RMTRASH=\"yes\"\n");
    fprintf(fp, "\n");
    fprintf(fp, "# Your own commands.\n");
    fprintf(fp, "# alias ll=\"ls -la\"\n");
    fprintf(fp, "# alias e=\"nano\"\n");
    fprintf(fp, "\n");
    fprintf(fp, "# A greeting, to show this file was read.\n");
    fprintf(fp, "# echo Welcome to macshell.\n");

    fclose(fp);
    return 0;
}

/* ---- editing the file in place -------------------------------------- */

/* Streamed through a temporary rather than read into memory: the file
 * is small, but "small" is a guess about someone else's startup script
 * and a fixed buffer would silently truncate the parts it could not
 * hold. Line at a time cannot. */
/* Writes `export NAME="value"` with every backslash DOUBLED.
 *
 * The file is sourced as a shell script, and the tokeniser consumes one
 * level of backslash inside double quotes -- so a prompt saved as
 * "[\u@\h]" comes back as "[u@h]", with the escapes eaten and the
 * prompt silently ruined. Round-tripping a saved prompt is what
 * exposed it: it applied correctly, then was wrong after a restart.
 * Doubling on the way out means one level survives being read back. */
static void write_export(FILE *fp, const char *name, const char *value) {
    const char *p;
    fprintf(fp, "export %s=\"", name);
    for (p = value; *p; p++) {
        if (*p == '\\' || *p == '"') fputc('\\', fp);
        fputc(*p, fp);
    }
    fprintf(fp, "\"\n");
}

int shrc_set_export(const char *name, const char *value) {
    char tmpPath[SH_PATH_MAX + 1];
    char line[512];
    char prefix[64];
    FILE *src, *dst;
    int replaced = 0;
    const char *rc = shrc_name();
    int n;

    if (!name || !*name) return -1;
    sprintf(prefix, "export %s=", name);
    n = (int)strlen(prefix);

    /* Beside the real file, so the rename below cannot cross volumes. */
    {
        const char *slash = strrchr(rc, '/');
        int dirLen = slash ? (int)(slash - rc) + 1 : 0;
        if (dirLen + 12 > (int)sizeof(tmpPath)) return -1;
        memcpy(tmpPath, rc, (size_t)dirLen);
        strcpy(tmpPath + dirLen, "shrc.tmp");
    }

    dst = shfs_fopen(tmpPath, "w");
    if (!dst) return -1;

    src = shfs_fopen(rc, "r");
    if (src) {
        while (shfs_fgets(line, (int)sizeof(line), src)) {
            if (!replaced && strncmp(line, prefix, (size_t)n) == 0) {
                write_export(dst, name, value);
                replaced = 1;
                continue;
            }
            fputs(line, dst);
        }
        fclose(src);
    }
    if (!replaced)
        write_export(dst, name, value);
    fclose(dst);

    /* Replace the original. On failure the temporary is removed rather
     * than the startup file destroyed -- losing someone's edited rc to
     * a prompt change would be a poor trade. */
    if (shfs_unlink(rc) != 0) { shfs_unlink(tmpPath); return -1; }
    return shfs_rename(tmpPath, rc);
}
