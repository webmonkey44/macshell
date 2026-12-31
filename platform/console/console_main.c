/*
 * console_main.c -- console frontend, shared by Windows and Unix.
 *
 * Nothing here is platform-specific: the games only ever emit text and
 * consume whole lines, so plain stdio serves both. The same object
 * file builds under gcc/clang on Linux/BSD/macOS and under mingw-w64
 * for Windows XP and later.
 *
 * Compiled once per game (see textgame.h).
 */

#include "textgame.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>

void tg_out_puts(const char *s) { puts(s); }

void tg_out_printf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

/* Strips the trailing newline a console hands us. */
static void chomp(char *s) {
    size_t n = strlen(s);
    while (n && (s[n - 1] == '\n' || s[n - 1] == '\r')) s[--n] = '\0';
}

#ifdef TG_GAME_SHELL
#include "shell.h"
/* Mid-script `read`: on a console this really is just stdin.
 * (macshell builds for Unix and Classic Mac only -- not Windows.) */
static void console_clear(void) { fputs("\033[2J\033[H", stdout); fflush(stdout); }

static int sh_reader(char *buf, int cap) {
    if (!fgets(buf, cap, stdin)) return 0;
    buf[strcspn(buf, "\r\n")] = '\0';
    return 1;
}
#endif

int main(int argc, char **argv) {
    char line[256];
    int playing;

    (void)argc; (void)argv;
    srand((unsigned)time(NULL));

#ifdef TG_GAME_SHELL
    sh_set_reader(sh_reader);
    /* A real terminal understands the ANSI clear; this is the one
     * frontend where an escape sequence is the right answer. */
    sh_set_clear(console_clear);
#endif
    printf("%s\n", tg_game.name);
    for (;;) {
        tg_game.reset();
        playing = 1;

        while (playing) {
            /* The game's own prompt where it has one -- macshell's is
             * $PS1 and can carry colour. The x11 and win32 frontends
             * already did this; this one printed a hardcoded "> " and
             * so could never show a configured prompt at all. */
            printf("\n%s", tg_game.prompt ? tg_game.prompt() : "> ");
            fflush(stdout);
            if (!fgets(line, sizeof(line), stdin)) { playing = 0; break; }
            chomp(line);

            /* The console has no menu bar, so the Mac build's Game,
             * Campaign and Test menus are offered as commands. These
             * are frontend conveniences, not game verbs, which is why
             * they are handled here and not in the core. */
            if (strcmp(line, "menu") == 0 || strcmp(line, "help!") == 0) {
                printf("\nFrontend commands (not part of the game):\n");
                if (tg_supports_save())
                    printf("  save / restore   save or reload your game\n");
                if (tg_campaign_count() > 1)
                    printf("  campaigns        list the available worlds\n"
                           "  campaign <n>     switch to world n\n");
                if (tg_testing_enabled())
                    printf("  test             run the full test suite\n"
                           "  test campaigns   validate every campaign\n");
                printf("  menu             this list\n");
                continue;
            }
            if (tg_campaign_count() > 1 && strcmp(line, "campaigns") == 0) {
                int i;
                printf("\n");
                for (i = 0; i < tg_campaign_count(); i++)
                    printf("  %d%s %s%s\n", i + 1,
                           i == tg_campaign_current() ? " *" : "  ",
                           tg_campaign_name(i),
                           tg_campaign_available(i) ? "" : "   (data file missing)");
                printf("  (* = current;  use \"campaign <n>\" to switch)\n");
                continue;
            }
            if (tg_campaign_count() > 1 && strncmp(line, "campaign ", 9) == 0) {
                int which = atoi(line + 9) - 1;
                if (which < 0 || which >= tg_campaign_count()) {
                    printf("No such campaign.\n");
                } else if (tg_campaign_select(which)) {
                    printf("\nCampaign: %s\n", tg_campaign_name(which));
                } else {
                    printf("Could not start %s: %s\n", tg_campaign_name(which),
                           tg_campaign_error() ? tg_campaign_error()
                                               : "campaign data unavailable");
                }
                continue;
            }
            if (tg_testing_enabled() && strcmp(line, "test") == 0) {
                tg_run_all_tests(); continue;
            }
            if (tg_testing_enabled() && strcmp(line, "test campaigns") == 0) {
                tg_validate_all_campaigns(); continue;
            }

            /* Save/restore are frontend conveniences, not game verbs,
             * so they are handled here rather than in the core. */
            if (tg_supports_save() && strcmp(line, "save") == 0) {
                printf(tg_save(tg_game.saveFile) ? "Game saved.\n"
                                                 : "Could not save.\n");
                continue;
            }
            if (tg_supports_save() && strcmp(line, "restore") == 0) {
                printf(tg_restore(tg_game.saveFile) ? "Game restored.\n"
                                                    : "No saved game found.\n");
                continue;
            }

            playing = tg_game.feed(line);
        }

        printf("\nPlay again? (y/n) ");
        fflush(stdout);
        if (!fgets(line, sizeof(line), stdin)) break;
        if (line[0] == 'n' || line[0] == 'N') break;
    }
    return 0;
}
