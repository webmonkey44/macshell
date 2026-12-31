/*
 * man.c -- the manual, read from manpages.json beside the application.
 *
 * The pages used to be compiled in as string arrays: about 13 KB of
 * text permanently in the binary to answer a question asked
 * occasionally. They now live in a file that is opened when a page is
 * asked for, streamed a line at a time, and closed. Nothing is cached.
 *
 * WHICH PAGES EXIST IS ENTIRELY THE FILE'S BUSINESS. This code knows
 * no page names; `man` with no argument lists whatever the file
 * contains, and adding a page needs no rebuild. If the file is absent,
 * man says so and points at `help`, which is compiled in and always
 * works.
 *
 * The JSON is written one string per line so it can be scanned with
 * fgets and a little string handling instead of a parser holding a
 * tree in memory -- the same reasoning as machinedb.c. A real parser
 * would cost more RAM than the document it was reading.
 */

#include "commands.h"
#include "shell.h"
#include "shellfs.h"
#include "shcolor.h"
#include <stdio.h>
#include <string.h>

#define MAN_FILE "manpages.json"

static FILE *man_open(void) { return shfs_fopen(MAN_FILE, "r"); }

/* Copies a JSON string body into `out`, undoing the escapes the writer
 * produces. Returns 1 if a string was found on this line. */
/* `endOut`, when given, receives the position just past the closing
 * quote. Without it a caller has to search the line for the separator,
 * and a KEY CONTAINING A COLON then breaks the parse -- which is what
 * `man :` did: the alias line
 *     ":": "true",
 * has its first colon inside the key, so the value read back was
 * rubbish and the page could not be found. */
static int json_string_at(const char *line, char *out, int cap,
                          const char **endOut) {
    const char *p = strchr(line, '"');
    int n = 0;
    if (endOut) *endOut = line;
    if (!p) return 0;
    p++;
    while (*p && *p != '"' && n < cap - 1) {
        if (*p == '\\' && p[1]) {
            p++;
            switch (*p) {
                case 'n': out[n++] = '\n'; break;
                case 't': out[n++] = '\t'; break;
                default:  out[n++] = *p;   break;
            }
            p++;
            continue;
        }
        out[n++] = *p++;
    }
    out[n] = '\0';
    if (endOut) *endOut = (*p == '"') ? p + 1 : p;
    return 1;
}

static int json_string(const char *line, char *out, int cap) {
    return json_string_at(line, out, cap, 0);
}

/* Is this line a "key": value pair with the given key? */
static int json_field(const char *line, const char *key, char *out, int cap) {
    char pat[32];
    const char *p;
    sprintf(pat, "\"%s\"", key);
    p = strstr(line, pat);
    if (!p) return 0;
    p = strchr(p + strlen(pat), ':');
    if (!p) return 0;
    return json_string(p, out, cap);
}

/* Resolves an alias to its target, or copies the name unchanged. */
static void man_resolve(const char *name, char *out, int cap) {
    FILE *fp = man_open();
    char line[512], key[64], val[64];
    int inAliases = 0;

    strncpy(out, name, (size_t)cap - 1);
    out[cap - 1] = '\0';
    if (!fp) return;
    while (shfs_fgets(line, sizeof(line), fp)) {
        if (strstr(line, "\"aliases\"")) { inAliases = 1; continue; }
        if (!inAliases) continue;
        {   /* same rule for the end of the alias object */
            const char *q = line;
            while (*q == ' ' || *q == '\t') q++;
            if (*q == '}') break;
        }
        {
            /* The separator is looked for AFTER the key, not from the
             * start of the line, so a key that is itself a colon --
             * ":" is a real command -- parses correctly. */
            const char *afterKey = 0;
            const char *colon;
            if (!json_string_at(line, key, sizeof(key), &afterKey)) continue;
            colon = strchr(afterKey, ':');
            if (colon && json_string(colon, val, sizeof(val)) &&
                strcmp(key, name) == 0) {
                strncpy(out, val, (size_t)cap - 1);
                out[cap - 1] = '\0';
                break;
            }
        }
    }
    fclose(fp);
}

static int man_list(void) {
    FILE *fp = man_open();
    char line[512], name[64], summary[128];
    int shown = 0;

    if (!fp) {
        sh_outf("man: %s not found beside the application\n", MAN_FILE);
        sh_out("Copy it from the distribution, or use `help` for the");
        sh_out("built-in command summary.");
        return 1;
    }
    sh_out("Manual pages:");
    name[0] = summary[0] = '\0';
    while (shfs_fgets(line, sizeof(line), fp)) {
        if (json_field(line, "name", name, sizeof(name))) continue;
        if (json_field(line, "summary", summary, sizeof(summary))) {
            if (name[0]) {
                sh_outf("  %s%-12s%s %s\n", shc_seq(SHC_CYAN), name,
                        shc_seq(SHC_RESET), summary);
                shown++;
            }
            name[0] = '\0';
        }
    }
    fclose(fp);
    sh_out("");
    sh_out("Pages come from manpages.json; editing it needs no rebuild.");
    return shown ? 0 : 1;
}

int cmd_man(int argc, char **argv) {
    FILE *fp;
    char want[64], line[512], name[64], text[512];
    int inPage = 0, inBody = 0, found = 0;

    if (argc < 2) return man_list();

    man_resolve(argv[1], want, sizeof(want));
    fp = man_open();
    if (!fp) {
        sh_outf("man: %s not found beside the application\n", MAN_FILE);
        return 1;
    }

    while (shfs_fgets(line, sizeof(line), fp)) {
        if (!inPage) {
            if (json_field(line, "name", name, sizeof(name)) &&
                strcmp(name, want) == 0)
                inPage = 1;
            continue;
        }
        if (!inBody) {
            if (strstr(line, "\"body\"")) inBody = 1;
            continue;
        }
        /* End of the body array. Test STRUCTURALLY -- the closing
         * bracket is the first thing on its own line. Looking for any
         * ']' truncated every page whose text contained one, and the
         * first casualty was a synopsis line: "sed [-n] SCRIPT". */
        {
            const char *q = line;
            while (*q == ' ' || *q == '\t') q++;
            if (*q == ']') break;
        }
        if (!json_string(line, text, sizeof(text))) continue;
        found = 1;
        /* Section headings are unindented capitals; colour them so a
         * long page can be scanned. */
        if (text[0] >= 'A' && text[0] <= 'Z')
            sh_outf("%s%s%s\n", shc_seq(SHC_YELLOW), text, shc_seq(SHC_RESET));
        else
            sh_out(text);
    }
    fclose(fp);

    if (!found) {
        sh_outf("No manual entry for %s\n", argv[1]);
        sh_out("Try `man` for the list, or `help` for the command summary.");
        return 1;
    }
    return 0;
}
