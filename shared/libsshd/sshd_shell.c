/*
 * sshd_shell.c -- connects the SSH server to MacShell: settings and
 * host key files, the log, the "sshd" command, and the sshd_app_*
 * hooks that run remote lines through the shell.
 *
 * Files, in the application's folder, or in the Preferences folder
 * when the application's folder is read-only:
 *
 *   MacShell SSH Settings   port, password, authorized keys, autostart
 *   MacShell SSH Host Key   the host key seed (keep it private)
 *   MacShell SSH Log        connections and logins, last 16 KB or so
 *
 * A remote session has its own working folder: it is swapped in for
 * each remote line and swapped out again, so the person at the Mac
 * and the one logged in do not move each other around.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sshd.h"
#include "sshd_shell.h"
#include "sshcrypto.h"
#include "shell.h"
#include "commands.h"
#include "shellfs.h"
#include "shcolor.h"

#define SETTINGS "MacShell SSH Settings"
#define HOSTKEY  "MacShell SSH Host Key"
#define LOGFILE  "MacShell SSH Log"
#define LOGMAX   16384L

static SshdConfig gCfg;
static char gPassword[64];
static int gAutostart, gRunning, gLogEcho, gStopPending, gRestart;
static unsigned long gStopAt;
static char gRemoteCwd[SH_PATH_MAX + 1];
static char gLocalCwd[SH_PATH_MAX + 1];
static ShReadFn gOldReader;
static int gRemoteColor;            /* colour for the remote side: off without a pty */

/* Mac line ends in the settings and the log (see read_line). */
#ifdef MAC_PORT
#define EOL "\r"
#else
#define EOL "\n"
#endif

int sshd_read_line(char *buf, int cap);

/* The folder for our files: the application's own, unless it is
 * read-only (a CD, a locked disk) and holds none of them yet; then the
 * Preferences folder. Picked once. Without this a server started from
 * a CD would make a new host key and a password nobody can read each
 * time. */
static char gDir[SH_PATH_MAX + 1];
static int gDirSet;

static void join(const char *dir, const char *name, char *out, int cap)
{
    snprintf(out, cap, "%.200s/%.50s", strcmp(dir, "/") ? dir : "", name);
}

static int file_there(const char *dir, const char *name, const char *mode)
{
    char p[SH_PATH_MAX + 1];
    FILE *f;
    join(dir, name, p, sizeof p);
    f = shfs_fopen(p, mode);
    if (!f) return 0;
    fclose(f);
    return 1;
}

static void pick_dir(void)
{
    char prefs[SH_PATH_MAX + 1];
    if (gDirSet) return;
    gDirSet = 1;
    if (shfs_app_folder(gDir, sizeof gDir)) { gDir[0] = 0; return; }
    if (file_there(gDir, SETTINGS, "r") || file_there(gDir, HOSTKEY, "r") ||
        file_there(gDir, LOGFILE, "a"))
        return;
    if (shfs_prefs_folder(prefs, sizeof prefs) == 0)
        snprintf(gDir, sizeof gDir, "%s", prefs);
}

static void app_path(const char *name, char *out, int cap)
{
    pick_dir();
    if (gDir[0]) join(gDir, name, out, cap);
    else snprintf(out, cap, "%s", name);
}

static FILE *app_fopen(const char *name, const char *mode)
{
    char p[SH_PATH_MAX + 1];
    app_path(name, p, sizeof p);
    return shfs_fopen(p, mode);
}

void sshd_app_log(const char *msg)
{
    FILE *f = app_fopen(LOGFILE, "a");
    if (f) {
        long size;
        fseek(f, 0, SEEK_END);
        size = ftell(f);
        if (size > LOGMAX) {             /* start again rather than grow */
            fclose(f);
            f = app_fopen(LOGFILE, "w");
        }
    }
    if (f) {
        fprintf(f, "%lu %s" EOL, sshd_seconds(), msg);
        fclose(f);
    }
    if (gLogEcho) {
        if (sshd_capturing()) return;
        sh_outf("sshd: %s\n", msg);
    }
}

/* ---- settings ---- */

/* The settings and the log are text people open in SimpleText: Mac line
 * ends there. Reading takes CR, LF or CR LF, whatever the editor wrote. */

static int read_line(FILE *f, char *buf, int cap)
{
    int c, n = 0;
    while ((c = getc(f)) != EOF) {
        if (c == '\r' || c == '\n') {
            if (n) break;               /* skip the LF of CR LF, blank lines */
            continue;
        }
        if (n < cap - 1) buf[n++] = (char)c;
    }
    buf[n] = 0;
    return n > 0 || c != EOF;
}

static void random_password(char *out, int n)
{
    static const char set[] = "abcdefghjkmnpqrstuvwxyz23456789";
    unsigned char r[32];
    int i;
    sshd_random(r, sizeof r);
    for (i = 0; i < n && i < 32; i++)
        out[i] = set[r[i] % (sizeof set - 1)];
    out[i] = 0;
}

static void write_settings(void)
{
    FILE *f = app_fopen(SETTINGS, "w");
    int i;
    if (!f) return;
    fprintf(f, "# MacShell SSH server settings. Lines:" EOL);
    fprintf(f, "#   autostart on|off   start with MacShell (MacShell Server always does)" EOL);
    fprintf(f, "#   port N             TCP port (22)" EOL);
    fprintf(f, "#   password TEXT      login password; leave out for keys only" EOL);
    fprintf(f, "#   key ssh-ed25519 AAAA... comment    a key that may log in" EOL);
    fprintf(f, "autostart %s" EOL, gAutostart ? "on" : "off");
    fprintf(f, "port %u" EOL, gCfg.port);
    if (gPassword[0]) fprintf(f, "password %s" EOL, gPassword);
    for (i = 0; i < gCfg.nkeys; i++) {
        char line[200];
        static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        unsigned char blob[51];
        int j, o = 0;
        blob[0] = blob[1] = blob[2] = 0; blob[3] = 11;
        memcpy(blob + 4, "ssh-ed25519", 11);
        blob[15] = blob[16] = blob[17] = 0; blob[18] = 32;
        memcpy(blob + 19, gCfg.keys[i], 32);
        for (j = 0; j < 51; j += 3) {
            unsigned long v = (unsigned long)blob[j] << 16 |
                              (j + 1 < 51 ? (unsigned long)blob[j+1] << 8 : 0) |
                              (j + 2 < 51 ? blob[j+2] : 0);
            line[o++] = b64[v >> 18 & 63];
            line[o++] = b64[v >> 12 & 63];
            line[o++] = j + 1 < 51 ? b64[v >> 6 & 63] : '=';
            line[o++] = j + 2 < 51 ? b64[v & 63] : '=';
        }
        line[o] = 0;
        fprintf(f, "key ssh-ed25519 %s" EOL, line);
    }
    fclose(f);
}

static void load_settings_(int create)
{
    FILE *f;
    char line[300];

    gCfg.port = 22;
    gCfg.nkeys = 0;
    gPassword[0] = 0;
    gAutostart = 0;
    f = app_fopen(SETTINGS, "r");
    if (!f) {                           /* first start: a random password */
        if (create) {
            random_password(gPassword, 10);
            write_settings();
        }
        return;
    }
    while (read_line(f, line, sizeof line)) {
        char *v;
        v = strchr(line, ' ');
        if (line[0] == '#' || !v) continue;
        *v++ = 0;
        while (*v == ' ') v++;
        if (!strcmp(line, "port")) gCfg.port = (unsigned short)atoi(v);
        else if (!strcmp(line, "password")) snprintf(gPassword, sizeof gPassword, "%s", v);
        else if (!strcmp(line, "autostart")) gAutostart = !strcmp(v, "on");
        else if (!strcmp(line, "key") && gCfg.nkeys < SSHD_MAX_KEYS &&
                 !sshd_parse_key(v, gCfg.keys[gCfg.nkeys]))
            gCfg.nkeys++;
    }
    fclose(f);
}

static void load_settings(void) { load_settings_(1); }

static int b64val(int ch)
{
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const char *p = ch ? strchr(b64, ch) : NULL;
    return p ? (int)(p - b64) : -1;
}

static void load_hostkey(void)
{
    FILE *f = app_fopen(HOSTKEY, "r");
    char line[80];
    int ok = 0;

    if (f) {
        if (fgets(line, sizeof line, f)) {
            unsigned long v = 0;
            int bits = 0, o = 0, i;
            for (i = 0; line[i] && o < 32; i++) {
                int x = b64val(line[i]);
                if (x < 0) break;
                v = v << 6 | (unsigned long)x;
                bits += 6;
                if (bits >= 8) { bits -= 8; gCfg.hostkey[o++] = (unsigned char)(v >> bits); }
            }
            ok = o == 32;
        }
        fclose(f);
    }
    if (ok) return;
    sshd_random(gCfg.hostkey, 32);
    f = app_fopen(HOSTKEY, "w");
    if (f) {
        static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        int j;
        for (j = 0; j < 32; j += 3) {
            unsigned long v = (unsigned long)gCfg.hostkey[j] << 16 |
                              (j + 1 < 32 ? (unsigned long)gCfg.hostkey[j+1] << 8 : 0) |
                              (j + 2 < 32 ? gCfg.hostkey[j+2] : 0);
            fputc(b64[v >> 18 & 63], f);
            fputc(b64[v >> 12 & 63], f);
            fputc(j + 1 < 32 ? b64[v >> 6 & 63] : '=', f);
            fputc(j + 2 < 32 ? b64[v & 63] : '=', f);
        }
        fputc('\n', f);
        fclose(f);
    }
    sshd_app_log("made a new host key");
}

/* ---- start, stop, the command ---- */

static int start(void)
{
    if (gRunning) return 0;
    load_settings();
    load_hostkey();
    gCfg.password = gPassword;
#ifdef MAC_PORT
    gCfg.macroman = 1;
#endif
    if (!gPassword[0] && !gCfg.nkeys) {
        sshd_app_log("no password or key in the settings: not starting");
        return -1;
    }
    if (sshd_start(&gCfg)) return -1;
    gRunning = 1;
    return 0;
}

static void show_status(void)
{
    char line[160];
    sh_outf("sshd: %s", gRunning ? "running" : "stopped");
    if (gRunning) sh_outf(", port %u%s", gCfg.port, sshd_connected() ? ", a client is logged in" : "");
    sh_outf("\n");
    load_hostkey();
    sshd_hostkey_line(gCfg.hostkey, line, sizeof line);
    sh_outf("host key: %s\n", line);
    {
        char p[SH_PATH_MAX + 1];
        app_path(SETTINGS, p, sizeof p);
        sh_outf("settings: %s\n", p);
    }
}

/* "sshd startup on|off": a Finder alias to this program in the Startup
 * Items folder, so the Mac opens it at startup. The alias is named like
 * the program; "off" removes only an alias of that name. */
#ifdef MAC_PORT
#include "mactrap.h"
#include <Aliases.h>
#include <Folders.h>
#include <Processes.h>
#include <Resources.h>
#include <Finder.h>
#include <Script.h>

static OSErr startup_specs(FSSpec *app, FSSpec *alias)
{
    ProcessSerialNumber psn;
    ProcessInfoRec pi;
    short vref;
    long dir;
    OSErr e;

    if ((e = GetCurrentProcess(&psn)) != noErr) return e;
    memset(&pi, 0, sizeof pi);
    pi.processInfoLength = sizeof pi;
    pi.processAppSpec = app;
    if ((e = GetProcessInformation(&psn, &pi)) != noErr) return e;
    if ((e = FindFolder(kOnSystemDisk, kStartupFolderType, kCreateFolder,
                        &vref, &dir)) != noErr) return e;
    e = FSMakeFSSpec(vref, dir, app->name, alias);
    return e == fnfErr ? noErr : e;
}

static int startup_there(const FSSpec *alias)
{
    FInfo fi;
    return FSpGetFInfo(alias, &fi) == noErr && (fi.fdFlags & kIsAlias);
}

static int cmd_startup(const char *op)
{
    FSSpec app, alias;
    FInfo ai, fi;
    AliasHandle h = NULL;
    short ref;
    OSErr e;
    char name[64];

    if (!mac_has_procmgr() || !mac_has_findfolder() ||
        !mac_has_fsspec() || !mac_has_alias()) {
        /* System 6 has no Startup Items folder. */
        sh_outf("sshd: startup needs System 7; on System 6 use Set Startup in the Finder\n");
        return 1;
    }
    if ((e = startup_specs(&app, &alias)) != noErr) {
        sh_outf("sshd: cannot find the Startup Items folder (error %d)\n", e);
        return 1;
    }
    memcpy(name, app.name + 1, app.name[0]);
    name[app.name[0]] = 0;
    if (!strcmp(op, "status")) {
        sh_outf("sshd: startup %s (%s)\n", startup_there(&alias) ? "on" : "off", name);
        return 0;
    }
    if (!strcmp(op, "off")) {
        if (!startup_there(&alias)) { sh_outf("sshd: startup already off (%s)\n", name); return 0; }
        if ((e = FSpDelete(&alias)) != noErr) {
            sh_outf("sshd: cannot remove the alias (error %d)\n", e);
            return 1;
        }
        FlushVol(NULL, alias.vRefNum);
        sh_outf("sshd: startup off; %s no longer opens at startup\n", name);
        return 0;
    }
    if (FSpGetFInfo(&alias, &fi) == noErr) {
        if (fi.fdFlags & kIsAlias) { sh_outf("sshd: startup already on (%s)\n", name); return 0; }
        sh_outf("sshd: Startup Items already holds a file named %s\n", name);
        return 1;
    }
    if ((e = FSpGetFInfo(&app, &ai)) != noErr) ai.fdCreator = 0x3F3F3F3FL;   /* '????' */
    e = NewAlias(NULL, &app, &h);
    if (e == noErr) {
        FSpCreateResFile(&alias, ai.fdCreator, 'adrp', smSystemScript);
        e = ResError();
    }
    if (e == noErr) {
        ref = FSpOpenResFile(&alias, fsRdWrPerm);
        e = ResError();
        if (e == noErr) {
            AddResource((Handle)h, 'alis', 0, "\p");
            e = ResError();
            if (e == noErr) h = NULL;   /* the resource file owns it now */
            CloseResFile(ref);
        }
        if (e == noErr && (e = FSpGetFInfo(&alias, &fi)) == noErr) {
            fi.fdFlags = (fi.fdFlags | kIsAlias) & ~kHasBeenInited;
            e = FSpSetFInfo(&alias, &fi);
        }
        if (e != noErr) FSpDelete(&alias);
    }
    if (h) DisposeHandle((Handle)h);
    if (e != noErr) { sh_outf("sshd: cannot make the alias (error %d)\n", e); return 1; }
    FlushVol(NULL, alias.vRefNum);      /* on disk now, not at shutdown */
    sh_outf("sshd: startup on; %s opens at startup\n", name);
    return 0;
}
#else
static int cmd_startup(const char *op)
{
    (void)op;
    sh_out("sshd: startup is for the Mac (Startup Items folder)");
    return 1;
}
#endif

static int cmd_sshd(int argc, char **argv)
{
    const char *op = argc > 1 ? argv[1] : "status";

    if (!strcmp(op, "start")) {
        if (start()) { sh_out("sshd: did not start (see MacShell SSH Log)"); return 1; }
        show_status();
        return 0;
    }
    if (!strcmp(op, "stop")) {
        if (sshd_capturing()) {         /* after this line, from the top level */
            gStopPending = 1;
            gStopAt = sshd_seconds();
            sh_out("sshd: stopping; this session ends now");
            return 0;
        }
        sshd_stop();
        gRunning = 0;
        sh_out("sshd: stopped");
        return 0;
    }
    if (!strcmp(op, "restart")) {       /* stop, read the settings again, start */
        if (!gRunning) {
            if (start()) { sh_out("sshd: did not start (see MacShell SSH Log)"); return 1; }
            show_status();
            return 0;
        }
        if (sshd_capturing()) {         /* after this line, from the top level */
            gStopPending = gRestart = 1;
            gStopAt = sshd_seconds();
            sh_out("sshd: restarting; this session ends now, connect again");
            return 0;
        }
        sshd_stop();
        gRunning = 0;
        if (start()) { sh_out("sshd: stopped, did not start again (see MacShell SSH Log)"); return 1; }
        show_status();
        return 0;
    }
    if (!strcmp(op, "status")) { show_status(); return 0; }
    if (!strcmp(op, "password") && argc > 2) {
        load_settings();
        snprintf(gPassword, sizeof gPassword, "%s", argv[2]);
        write_settings();
        /* gCfg.password points at gPassword: a server running in this
         * program uses it from the next login on */
        sh_out(gRunning ? "sshd: password set; new logins use it now"
                        : "sshd: password set (a MacShell Server already running reads it at its next start)");
        return 0;
    }
    if (!strcmp(op, "nopassword")) {
        load_settings();
        gPassword[0] = 0;
        write_settings();
        sh_out("sshd: password login off (keys only)");
        return 0;
    }
    if (!strcmp(op, "key") && argc > 3) {
        char line[300];
        unsigned char pub[32];
        snprintf(line, sizeof line, "%s %s", argv[2], argv[3]);
        load_settings();
        if (sshd_parse_key(line, pub) || gCfg.nkeys >= SSHD_MAX_KEYS) {
            sh_out("sshd: need an ssh-ed25519 public key line");
            return 1;
        }
        memcpy(gCfg.keys[gCfg.nkeys++], pub, 32);
        write_settings();
        sh_out("sshd: key added (takes effect at the next start)");
        return 0;
    }
    if (!strcmp(op, "autostart") && argc > 2) {
        load_settings();
        gAutostart = !strcmp(argv[2], "on");
        write_settings();
        sh_outf("sshd: autostart %s\n", gAutostart ? "on" : "off");
        return 0;
    }
    if (!strcmp(op, "startup"))
        return cmd_startup(argc > 2 ? argv[2] : "status");
    sh_out("usage: sshd [status|start|stop|restart|password TEXT|nopassword|");
    sh_out("             key ssh-ed25519 AAAA...|autostart on|off|");
    sh_out("             startup on|off|status]");
    return 2;
}

static int extra_command(int argc, char **argv)
{
    if (!strcmp(argv[0], "sshd")) return cmd_sshd(argc, argv);
    return -1;
}

void sshd_shell_init(int always, int echo_log)
{
    sh_extra_command = extra_command;
    sh_stop_check = sshd_should_stop;
    gLogEcho = echo_log;
    load_settings_(always);
    if (always || gAutostart) start();
}

void sshd_shell_poll(void)
{
    if (gRunning) sshd_poll();
    if (gStopPending && !sshd_capturing()) {
        /* Let the client leave first; force it after a few seconds. */
        if (sshd_connected() && sshd_seconds() - gStopAt < 4) {
            sshd_end_session();
            return;
        }
        gStopPending = 0;
        sshd_stop();
        gRunning = 0;
        sshd_app_log("stopped");
        if (gRestart) {
            gRestart = 0;
            if (start() == 0) sshd_app_log("started again");
        }
    }
}

int sshd_shell_running(void) { return gRunning; }

/* ---- the hooks sshd.c calls ---- */

void sshd_app_begin(int interactive)
{
    if (!gRemoteCwd[0]) snprintf(gRemoteCwd, sizeof gRemoteCwd, "%s", sh_cwd());
    gRemoteColor = interactive ? shc_enabled() : 0;
    if (interactive) {
        sh_out("MacShell -- a shell for Classic Mac OS, over SSH.");
        sh_out("Type 'help' for commands, 'exit' to log out.");
    }
}

void sshd_app_end(void)
{
    gRemoteCwd[0] = 0;
}

int sshd_app_run(const char *line)
{
    int out, color = shc_enabled();
    snprintf(gLocalCwd, sizeof gLocalCwd, "%s", sh_cwd());
    sh_set_cwd(gRemoteCwd[0] ? gRemoteCwd : gLocalCwd);
    shc_set_enabled(gRemoteColor);
    sh_set_reader(sshd_read_line);
    out = sh_run_line(line);
    sh_set_reader(gOldReader);
    snprintf(gRemoteCwd, sizeof gRemoteCwd, "%s", sh_cwd());
    gRemoteColor = shc_enabled();
    shc_set_enabled(color);
    sh_set_cwd(gLocalCwd);
    return out;
}

const char *sshd_app_prompt(void)
{
    static char p[SH_PATH_MAX + 64];
    snprintf(gLocalCwd, sizeof gLocalCwd, "%s", sh_cwd());
    sh_set_cwd(gRemoteCwd[0] ? gRemoteCwd : gLocalCwd);
    snprintf(p, sizeof p, "%s", sh_prompt());
    sh_set_cwd(gLocalCwd);
    return p;
}

const char *sshd_app_history(int offset) { return sh_history_recall(offset); }
int sshd_app_status(void) { return sh_last_status(); }

void sshd_shell_set_reader(ShReadFn fn) { gOldReader = fn; }

/* Names for SFTP: MacRoman here, UTF-8 on the wire (sshd.c converts). */
