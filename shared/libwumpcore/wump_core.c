/*
 * wump_core.c -- core gameplay engine for Hunt the Wumpus.
 *
 * Original BSD wump by Dave Taylor / NetBSD; game logic unchanged
 * from the earlier Mac port, just reorganized: frontend-agnostic
 * (wu_puts()/wu_printf() instead of direct stdio) and the
 * arrow-shooting sub-dialogue turned into a resumable state machine
 * (wu_feed_line() consumes one line at a time) instead of blocking on
 * fgets() directly, so wump/ (console) and wumpNative/ (native
 * window) can share this one implementation.
 */

#include "wump_core.h"

#define plural(n) ((n) == 1 ? "" : "s")

int debugOn = 1;

struct room_t cave[MAX_ROOMS_IN_CAVE];
int player_room;
int wumpus_room;
int arrows_left;
int num_rooms  = ROOMS_IN_CAVE;
int difficulty = EASY;
int game_over;

/* ------------------------------------------------------------------ */
/* Cave generation                                                     */
/* ------------------------------------------------------------------ */
static void link_rooms(int a, int b) {
    dlog_write_chk(debugOn, "link_rooms %s", MAC_ARCH_STR);
    int i;
    for (i = 0; i < cave[a].exit_count; i++)
        if (cave[a].exits[i] == b) return;
    if (cave[a].exit_count < MAX_LINKS_IN_ROOM)
        cave[a].exits[cave[a].exit_count++] = b;
    if (cave[b].exit_count < MAX_LINKS_IN_ROOM)
        cave[b].exits[cave[b].exit_count++] = a;
}

static void build_cave(void) {
    dlog_write_chk(debugOn, "build_cave %s", MAC_ARCH_STR);
    int i;
    memset(cave, 0, sizeof(cave));

    /* Simple ring + random cross-links */
    for (i = 0; i < num_rooms; i++)
        link_rooms(i, (i + 1) % num_rooms);
    for (i = 0; i < num_rooms / 2; i++) {
        int a = rand() % num_rooms;
        int b = rand() % num_rooms;
        if (a != b) link_rooms(a, b);
    }
}

static int random_empty_room(void) {
    dlog_write_chk(debugOn, "random_empty_room %s", MAC_ARCH_STR);
    int r;
    do { r = rand() % num_rooms; }
    while (cave[r].has_wumpus || cave[r].has_bat ||
           cave[r].has_pit    || r == player_room);
    return r;
}

static void place_hazards(void) {
    dlog_write_chk(debugOn, "place_hazards %s", MAC_ARCH_STR);
    int i;
    wumpus_room = random_empty_room();
    cave[wumpus_room].has_wumpus = 1;
    for (i = 0; i < BAT_COUNT; i++)
        cave[random_empty_room()].has_bat = 1;
    for (i = 0; i < PIT_COUNT; i++)
        cave[random_empty_room()].has_pit = 1;
}

/* ------------------------------------------------------------------ */
/* Room description                                                    */
/* ------------------------------------------------------------------ */
static void describe_room(int r) {
    dlog_write_chk(debugOn, "describe_room %s", MAC_ARCH_STR);
    int i;
    wu_printf("\nYou are in room %d.\n", r + 1);
    wu_printf("Exits lead to: ");
    for (i = 0; i < cave[r].exit_count; i++)
        wu_printf("%d%s", cave[r].exits[i] + 1,
               i < cave[r].exit_count - 1 ? ", " : "\n");

    /* Sense adjacent hazards */
    for (i = 0; i < cave[r].exit_count; i++) {
        int adj = cave[r].exits[i];
        if (cave[adj].has_wumpus) wu_puts("I smell a wumpus!");
        if (cave[adj].has_bat)    wu_puts("Bats nearby!");
        if (cave[adj].has_pit)    wu_puts("I feel a draft.");
    }
    wu_printf("You have %d arrow%s.\n", arrows_left, plural(arrows_left));
}

/* ------------------------------------------------------------------ */
/* Movement                                                            */
/* ------------------------------------------------------------------ */
static void move_wumpus(void) {
    dlog_write_chk(debugOn, "move_wumpus %s", MAC_ARCH_STR);
    /* Wumpus moves to a random adjacent room occasionally */
    if (rand() % 4 == 0) {
        int idx = rand() % cave[wumpus_room].exit_count;
        cave[wumpus_room].has_wumpus = 0;
        wumpus_room = cave[wumpus_room].exits[idx];
        cave[wumpus_room].has_wumpus = 1;
    }
}

static void do_move(int dest) {
    dlog_write_chk(debugOn, "do_move %s", MAC_ARCH_STR);
    int i, valid = 0;
    for (i = 0; i < cave[player_room].exit_count; i++)
        if (cave[player_room].exits[i] == dest) { valid = 1; break; }

    if (!valid) { wu_puts("You can't go that way!"); return; }

    player_room = dest;

    if (cave[player_room].has_bat) {
        wu_puts("*SWOOOP* A bat carries you to a random room!");
        player_room = rand() % num_rooms;
    }
    if (cave[player_room].has_pit) {
        wu_puts("YYYIIIIEEEE... You fell into a pit!");
        game_over = -1; return;
    }
    if (cave[player_room].has_wumpus) {
        wu_puts("The wumpus got you!");
        game_over = -1; return;
    }
    move_wumpus();
    if (cave[player_room].has_wumpus) {
        wu_puts("The wumpus wandered into your room and ate you!");
        game_over = -1;
    }
}

/* ------------------------------------------------------------------ */
/* Shooting -- resumable state machine                                 */
/*                                                                      */
/* The original blocked on fgets() directly for the hop count and     */
/* then each room in the path. That can't work for an event-driven    */
/* native frontend, so this is now driven one line at a time by       */
/* wu_feed_line(): asking "how many rooms?" transitions into           */
/* WU_SHOOT_HOPS, asking for each room transitions into                */
/* WU_SHOOT_ROOM (tracking which hop we're on), and the shot only      */
/* actually resolves once every room has been supplied.                */
/* ------------------------------------------------------------------ */
typedef enum {
    WU_MAIN,
    WU_SHOOT_HOPS,
    WU_SHOOT_ROOM
} WumpInputState;

static WumpInputState wu_state = WU_MAIN;
static int shoot_hops;
static int shoot_current;
static int shoot_path[MAX_ARROW_SHOT_DISTANCE];

static void begin_shoot(void) {
    dlog_write_chk(debugOn, "begin_shoot %s", MAC_ARCH_STR);
    if (arrows_left <= 0) { wu_puts("You have no arrows!"); return; }
    wu_printf("How many rooms (1-%d)? ", MAX_ARROW_SHOT_DISTANCE - 1);
    wu_state = WU_SHOOT_HOPS;
}

static void resolve_shot(void) {
    dlog_write_chk(debugOn, "resolve_shot %s", MAC_ARCH_STR);
    int i, current = player_room;

    for (i = 0; i < shoot_hops; i++) {
        int j, found = 0;
        for (j = 0; j < cave[current].exit_count; j++) {
            if (cave[current].exits[j] == shoot_path[i]) {
                current = shoot_path[i]; found = 1; break;
            }
        }
        if (!found) {
            /* Arrow bounces to random adjacent room */
            current = cave[current].exits[rand() % cave[current].exit_count];
        }
        if (current == wumpus_room) {
            wu_puts("\n*THWOCK* You got the wumpus! You win!\n");
            game_over = 1; return;
        }
        if (current == player_room) {
            wu_puts("\nYou shot yourself!"); game_over = -1; return;
        }
    }
    wu_puts("Your arrow missed.");
    arrows_left--;
    if (arrows_left == 0) {
        wu_puts("You ran out of arrows. You lose.");
        game_over = -1; return;
    }
    move_wumpus();
    if (cave[player_room].has_wumpus) {
        wu_puts("The startled wumpus ran into your room!");
        game_over = -1;
    }
}

static void print_help(void) {
    dlog_write_chk(debugOn, "print_help %s", MAC_ARCH_STR);
    wu_puts("M <n>  move to room n");
    wu_puts("S      shoot an arrow");
    wu_puts("Q      quit");
}

/* ------------------------------------------------------------------ */
/* Entry points                                                        */
/* ------------------------------------------------------------------ */
void wu_reset_world(void) {
    dlog_write_chk(debugOn, "wu_reset_world %s", MAC_ARCH_STR);
    player_room = rand() % num_rooms;
    arrows_left = NUMBER_OF_ARROWS;
    game_over   = 0;
    wu_state    = WU_MAIN;
    build_cave();
    place_hazards();

    wu_puts("\n=== HUNT THE WUMPUS ===");
    wu_puts("Commands: M <room> to move, S to shoot, Q to quit\n");
    describe_room(player_room);
}

int wu_feed_line(const char *line_in) {
    dlog_write_chk(debugOn, "wu_feed_line %s", MAC_ARCH_STR);
    char buf[64];
    strncpy(buf, line_in, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    switch (wu_state) {
        case WU_MAIN:
            switch (buf[0] & ~0x20) { /* uppercase first char */
                case 'M': do_move(atoi(buf + 1) - 1); break;
                case 'S': begin_shoot(); break;
                case 'Q': game_over = 2; break;
                case '?': print_help(); break;
                default:  wu_puts("Unknown command. Try M, S, or Q.");
            }
            break;

        case WU_SHOOT_HOPS:
            shoot_hops = atoi(buf);
            if (shoot_hops < 1 || shoot_hops >= MAX_ARROW_SHOT_DISTANCE) {
                wu_puts("Invalid number of rooms.");
                wu_state = WU_MAIN;
                break;
            }
            shoot_current = 0;
            wu_state = WU_SHOOT_ROOM;
            wu_printf("Room %d: ", shoot_current + 1);
            break;

        case WU_SHOOT_ROOM:
            shoot_path[shoot_current] = atoi(buf) - 1;
            if (shoot_path[shoot_current] < 0 || shoot_path[shoot_current] >= num_rooms) {
                wu_puts("Invalid room.");
                wu_state = WU_MAIN;
                break;
            }
            shoot_current++;
            if (shoot_current < shoot_hops) {
                wu_printf("Room %d: ", shoot_current + 1);
                break;
            }
            wu_state = WU_MAIN;
            resolve_shot();
            break;
    }

    if (game_over) {
        if (game_over == 1)
            wu_puts("\nGame over - you win!\n");
        else if (game_over == -1)
            wu_puts("\nGame over - you lose!\n");
        /* game_over == 2 (player quit): no extra message here, the
         * frontend's "Play again?" prompt follows immediately. */
        return 0;
    }

    /* Only show the room again once we're back to waiting for a
     * top-level command -- not in the middle of the shoot dialogue,
     * where the next prompt has already been printed above. */
    if (wu_state == WU_MAIN)
        describe_room(player_room);

    return 1;
}
