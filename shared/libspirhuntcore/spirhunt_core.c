/*
 * spirhunt_core.c -- core gameplay engine for SpiRHunt (BSD Trek).
 *
 * Original BSD trek by Eric Allman (1976); game logic unchanged from
 * the earlier Mac port, just reorganized: frontend-agnostic
 * (sh_puts()/sh_printf() instead of direct stdio) and every
 * multi-step command (Phasers, Torpedoes, Warp, Shields) split into a
 * "begin" step (prints the prompt, changes state) and a "resolve"
 * step (does the actual work once the answer(s) arrive), driven one
 * line at a time by sh_feed_line() instead of blocking on
 * getintpar()/fgets() directly -- so spirhunt/ (console) and
 * spirhuntNative/ (native window) can share this one implementation.
 */

#include "spirhunt_core.h"

int debugOn = 1;

Quadrant galaxy[QUAD_SIZE][QUAD_SIZE];
Klingon  klingons[MAX_KLINGONS];
int      n_klingons;

int  ship_qr, ship_qc;
int  ship_sr, ship_sc;
int  energy, torpedoes, shields;
int  stardate, end_stardate;
int  game_over;
int  total_klingons;
char sector[SECT_SIZE][SECT_SIZE];

/* ---- Utility ---- */
static double sector_dist(int r1, int c1, int r2, int c2) {
    dlog_write_chk(debugOn, "sector_dist %s", MAC_ARCH_STR);
    double dr = r1 - r2, dc = c1 - c2;
    return sqrt(dr*dr + dc*dc);
}

/* ---- Galaxy setup ---- */
static void place_in_quadrant(int qr, int qc, char sym) {
    dlog_write_chk(debugOn, "place_in_quadrant %s", MAC_ARCH_STR);
    (void)qr; (void)qc;
    int r, c;
    do { r = rand() % SECT_SIZE; c = rand() % SECT_SIZE; }
    while (sector[r][c] != SYM_EMPTY);
    sector[r][c] = sym;
}

static void build_galaxy(void) {
    dlog_write_chk(debugOn, "build_galaxy %s", MAC_ARCH_STR);
    int i, qr, qc;
    int k_left, b_left, s_left;

    memset(galaxy, 0, sizeof(galaxy));
    n_klingons   = 0;
    total_klingons = 0;

    k_left = 15 + rand() % 10;
    b_left = 2  + rand() % 4;
    s_left = 50 + rand() % 50;
    (void)s_left;
    total_klingons = k_left;

    for (qr = 0; qr < QUAD_SIZE; qr++) {
        for (qc = 0; qc < QUAD_SIZE; qc++) {
            int k = 0, b = 0, s;
            if (k_left > 0 && rand() % 4 == 0) {
                k = 1 + rand() % 3;
                if (k > k_left) k = k_left;
                k_left -= k;
            }
            if (b_left > 0 && rand() % 8 == 0) {
                b = 1; b_left--;
            }
            s = 1 + rand() % 8;
            galaxy[qr][qc].klingons  = k;
            galaxy[qr][qc].starbases = b;
            galaxy[qr][qc].stars     = s;
        }
    }
    /* Ensure at least one starbase */
    if (b_left == 2) {
        galaxy[rand()%QUAD_SIZE][rand()%QUAD_SIZE].starbases = 1;
    }
    /* Spawn klingon records */
    for (qr = 0; qr < QUAD_SIZE; qr++) {
        for (qc = 0; qc < QUAD_SIZE; qc++) {
            for (i = 0; i < galaxy[qr][qc].klingons && n_klingons < MAX_KLINGONS; i++) {
                klingons[n_klingons].qrow   = qr;
                klingons[n_klingons].qcol   = qc;
                klingons[n_klingons].srow   = rand() % SECT_SIZE;
                klingons[n_klingons].scol   = rand() % SECT_SIZE;
                klingons[n_klingons].energy = 200 + rand() % 200;
                klingons[n_klingons].alive  = 1;
                n_klingons++;
            }
        }
    }
}

/* ---- Sector map ---- */
static void build_sector(void) {
    dlog_write_chk(debugOn, "build_sector %s", MAC_ARCH_STR);
    int i;
    memset(sector, SYM_EMPTY, sizeof(sector));

    for (i = 0; i < galaxy[ship_qr][ship_qc].stars; i++)
        place_in_quadrant(ship_qr, ship_qc, SYM_STAR);

    for (i = 0; i < galaxy[ship_qr][ship_qc].starbases; i++)
        place_in_quadrant(ship_qr, ship_qc, SYM_BASE);

    for (i = 0; i < n_klingons; i++) {
        if (klingons[i].alive &&
            klingons[i].qrow == ship_qr && klingons[i].qcol == ship_qc) {
            int r, c;
            do { r = rand() % SECT_SIZE; c = rand() % SECT_SIZE; }
            while (sector[r][c] != SYM_EMPTY);
            klingons[i].srow = r;
            klingons[i].scol = c;
            sector[r][c] = SYM_KLINGON;
        }
    }

    if (sector[ship_sr][ship_sc] != SYM_EMPTY) {
        int r, c;
        do { r = rand() % SECT_SIZE; c = rand() % SECT_SIZE; }
        while (sector[r][c] != SYM_EMPTY);
        ship_sr = r; ship_sc = c;
    }
    sector[ship_sr][ship_sc] = SYM_SHIP;
}

static void print_sector(void) {
    dlog_write_chk(debugOn, "print_sector %s", MAC_ARCH_STR);
    int r, c;
    sh_printf("\n  QUADRANT %d-%d   STARDATE %d\n", ship_qr+1, ship_qc+1, stardate);
    sh_printf("  Klingons: %-3d  Energy: %-5d  Torps: %-2d  Shields: %d\n\n",
           galaxy[ship_qr][ship_qc].klingons, energy, torpedoes, shields);
    sh_puts("    12345678");
    for (r = 0; r < SECT_SIZE; r++) {
        sh_printf("  %d ", r + 1);
        for (c = 0; c < SECT_SIZE; c++)
            sh_printf("%c", sector[r][c]);
        sh_printf("\n");
    }
    sh_printf("\n");
}

/* ---- Long range scan ---- */
static void long_range_scan(void) {
    dlog_write_chk(debugOn, "long_range_scan %s", MAC_ARCH_STR);
    int r, c;
    sh_puts("\nLong range scan:");
    sh_puts("     1   2   3   4   5   6   7   8");
    for (r = 0; r < QUAD_SIZE; r++) {
        sh_printf("  %d ", r + 1);
        for (c = 0; c < QUAD_SIZE; c++) {
            if (abs(r - ship_qr) <= 1 && abs(c - ship_qc) <= 1) {
                sh_printf("[%d%d%d]",
                    galaxy[r][c].klingons,
                    galaxy[r][c].starbases,
                    galaxy[r][c].stars > 9 ? 9 : galaxy[r][c].stars);
                galaxy[r][c].scanned = 1;
            } else {
                sh_printf("---");
            }
        }
        sh_printf("\n");
    }
}

/* ---- Klingons fire ---- */
static void klingons_fire(void) {
    dlog_write_chk(debugOn, "klingons_fire %s", MAC_ARCH_STR);
    int i, hit;
    for (i = 0; i < n_klingons; i++) {
        if (!klingons[i].alive) continue;
        if (klingons[i].qrow != ship_qr || klingons[i].qcol != ship_qc) continue;
        double dist = sector_dist(klingons[i].srow, klingons[i].scol,
                                  ship_sr, ship_sc);
        hit = (int)(klingons[i].energy * 0.3 / (dist + 1.0));
        hit -= shields;
        if (hit < 0) hit = 0;
        if (hit > 0) {
            energy -= hit;
            sh_printf("Klingon at %d-%d fires! Hit: %d  Energy remaining: %d\n",
                   klingons[i].srow+1, klingons[i].scol+1, hit, energy);
        }
        if (energy <= 0) { sh_puts("Ship destroyed by Klingon fire!"); game_over = -1; return; }
    }
}

/* ------------------------------------------------------------------ */
/* Commands -- multi-step ones split into begin_*()/resolve_*() pairs, */
/* driven by the state machine in sh_feed_line() below.                */
/* ------------------------------------------------------------------ */
enum {
    SH_MAIN            = 0,
    SH_PHASERS_ENERGY  = 1,
    SH_TORP_COURSE     = 2,
    SH_WARP_ROW        = 3,
    SH_WARP_COL        = 4,
    SH_SHIELDS_ENERGY  = 5
};
static int sh_state = SH_MAIN;

static void resolve_phasers(int total) {
    dlog_write_chk(debugOn, "resolve_phasers %s", MAC_ARCH_STR);
    int i, k_here = 0;

    if (total <= 0 || total > energy) { sh_puts("Invalid energy."); return; }

    for (i = 0; i < n_klingons; i++) {
        if (klingons[i].alive &&
            klingons[i].qrow == ship_qr && klingons[i].qcol == ship_qc)
            k_here++;
    }
    if (k_here == 0) { sh_puts("No Klingons in this quadrant."); return; }

    energy -= total;
    int per = total / k_here;

    for (i = 0; i < n_klingons; i++) {
        if (!klingons[i].alive) continue;
        if (klingons[i].qrow != ship_qr || klingons[i].qcol != ship_qc) continue;
        double dist = sector_dist(klingons[i].srow, klingons[i].scol, ship_sr, ship_sc);
        int hit = (int)(per / (dist + 1.0));
        klingons[i].energy -= hit;
        sh_printf("Klingon at %d-%d: hit %d", klingons[i].srow+1, klingons[i].scol+1, hit);
        if (klingons[i].energy <= 0) {
            sh_printf("  ** DESTROYED **");
            klingons[i].alive = 0;
            sector[klingons[i].srow][klingons[i].scol] = SYM_EMPTY;
            galaxy[ship_qr][ship_qc].klingons--;
            total_klingons--;
        }
        sh_printf("\n");
    }
    if (total_klingons <= 0) {
        sh_puts("\n*** Federation victorious! All Klingons destroyed! ***\n");
        game_over = 1;
        return;
    }
    klingons_fire();
}

static void begin_phasers(void) {
    dlog_write_chk(debugOn, "begin_phasers %s", MAC_ARCH_STR);
    sh_printf("Phaser energy? ");
    sh_state = SH_PHASERS_ENERGY;
}

static void resolve_torpedoes(int course) {
    dlog_write_chk(debugOn, "resolve_torpedoes %s", MAC_ARCH_STR);
    int r, c, dr, dc;

    if (course < 1 || course > 9 || course == 5) { sh_puts("Invalid course."); return; }

    int dcmap[9][2] = {
        {-1,-1},{-1,0},{-1,1},
        { 0,-1},{ 0,0},{ 0,1},
        { 1,-1},{ 1,0},{ 1,1}
    };
    dr = dcmap[course-1][0];
    dc = dcmap[course-1][1];
    torpedoes--;
    energy -= 2;

    r = ship_sr; c = ship_sc;
    sh_puts("Torpedo track:");
    for (;;) {
        r += dr; c += dc;
        if (r < 0 || r >= SECT_SIZE || c < 0 || c >= SECT_SIZE) {
            sh_puts("  ...missed (left quadrant)"); return;
        }
        sh_printf("  %d-%d\n", r+1, c+1);
        if (sector[r][c] == SYM_STAR) { sh_puts("  Torpedo hit a star!"); return; }
        if (sector[r][c] == SYM_BASE) { sh_puts("  Torpedo destroyed starbase!"); return; }
        if (sector[r][c] == SYM_KLINGON) {
            int i;
            for (i = 0; i < n_klingons; i++) {
                if (klingons[i].alive &&
                    klingons[i].qrow == ship_qr && klingons[i].qcol == ship_qc &&
                    klingons[i].srow == r && klingons[i].scol == c) {
                    klingons[i].alive = 0;
                    sector[r][c] = SYM_EMPTY;
                    galaxy[ship_qr][ship_qc].klingons--;
                    total_klingons--;
                    sh_printf("  *** Klingon at %d-%d destroyed! ***\n", r+1, c+1);
                    if (total_klingons <= 0) {
                        sh_puts("\n*** Federation victorious! ***\n");
                        game_over = 1;
                    }
                    return;
                }
            }
        }
    }
}

static void begin_torpedoes(void) {
    dlog_write_chk(debugOn, "begin_torpedoes %s", MAC_ARCH_STR);
    if (torpedoes <= 0) { sh_puts("No torpedoes."); return; }
    sh_printf("Course (1-9, 5=hold)? ");
    sh_state = SH_TORP_COURSE;
}

static void resolve_warp(int nqr, int nqc) {
    dlog_write_chk(debugOn, "resolve_warp %s", MAC_ARCH_STR);
    if (nqr < 0 || nqr >= QUAD_SIZE || nqc < 0 || nqc >= QUAD_SIZE) {
        sh_puts("Invalid quadrant."); return;
    }
    double dist = sector_dist(ship_qr, ship_qc, nqr, nqc) * SECT_SIZE;
    int cost = (int)(dist * 10);
    if (cost > energy) { sh_puts("Insufficient energy."); return; }
    energy -= cost;
    stardate++;
    sector[ship_sr][ship_sc] = SYM_EMPTY;
    ship_qr = nqr; ship_qc = nqc;
    ship_sr = rand() % SECT_SIZE;
    ship_sc = rand() % SECT_SIZE;
    build_sector();
    sh_printf("Warped to quadrant %d-%d (cost %d energy)\n", nqr+1, nqc+1, cost);
    klingons_fire();
    if (stardate > end_stardate && !game_over) {
        sh_puts("Out of time! The Federation has fallen.");
        game_over = -1;
    }
}

static int warp_row_pending;

static void begin_warp(void) {
    dlog_write_chk(debugOn, "begin_warp %s", MAC_ARCH_STR);
    sh_printf("Quadrant row (1-8)? ");
    sh_state = SH_WARP_ROW;
}

static void resolve_shields(int s) {
    dlog_write_chk(debugOn, "resolve_shields %s", MAC_ARCH_STR);
    if (s < 0 || s > energy) { sh_puts("Invalid."); return; }
    energy -= s - shields;
    shields = s;
    sh_printf("Shields set to %d.\n", shields);
}

static void begin_shields(void) {
    dlog_write_chk(debugOn, "begin_shields %s", MAC_ARCH_STR);
    sh_printf("Shield energy? ");
    sh_state = SH_SHIELDS_ENERGY;
}

static void print_help(void) {
    dlog_write_chk(debugOn, "print_help %s", MAC_ARCH_STR);
    sh_puts("\nCommands:");
    sh_puts("  P  - Phasers");
    sh_puts("  T  - Torpedoes");
    sh_puts("  W  - Warp (move quadrant)");
    sh_puts("  S  - Shields");
    sh_puts("  L  - Long range scan");
    sh_puts("  R  - Sector map (redraw)");
    sh_puts("  Q  - Quit");
    sh_puts("  ?  - This help\n");
}

/* ------------------------------------------------------------------ */
/* Turn-processing state machine                                       */
/* ------------------------------------------------------------------ */
void sh_reset_world(void) {
    dlog_write_chk(debugOn, "sh_reset_world %s", MAC_ARCH_STR);
    build_galaxy();

    ship_qr = rand() % QUAD_SIZE;
    ship_qc = rand() % QUAD_SIZE;
    ship_sr = rand() % SECT_SIZE;
    ship_sc = rand() % SECT_SIZE;
    energy       = INITIAL_ENERGY;
    torpedoes    = INITIAL_TORPS;
    shields      = INITIAL_SHIELDS;
    stardate     = 2200 + rand() % 20;
    end_stardate = stardate + 25 + rand() % 10;
    game_over    = 0;
    sh_state     = SH_MAIN;

    sh_printf("\n=== SPIRHUNT: BSD STAR TREK ===\n");
    sh_printf("Destroy %d Klingons before stardate %d!\n\n",
           total_klingons, end_stardate);
    print_help();
    build_sector();
    print_sector();
}

int sh_feed_line(const char *line_in) {
    dlog_write_chk(debugOn, "sh_feed_line %s", MAC_ARCH_STR);
    char buf[64];
    strncpy(buf, line_in, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    switch (sh_state) {
        case SH_MAIN:
            switch (buf[0] & ~0x20) {
                case 'P': begin_phasers();     break;
                case 'T': begin_torpedoes();   break;
                case 'W': begin_warp();        break;
                case 'S': begin_shields();     break;
                case 'L': long_range_scan();   break;
                case 'R': print_sector();      break;
                case 'Q': game_over = 2;       break;
                case '?': print_help();        break;
                default:  sh_puts("Unknown command. Try ?"); break;
            }
            break;

        case SH_PHASERS_ENERGY:
            resolve_phasers(atoi(buf));
            sh_state = SH_MAIN;
            break;

        case SH_TORP_COURSE:
            resolve_torpedoes(atoi(buf));
            sh_state = SH_MAIN;
            break;

        case SH_WARP_ROW:
            warp_row_pending = atoi(buf) - 1;
            sh_printf("Quadrant col (1-8)? ");
            sh_state = SH_WARP_COL;
            break;

        case SH_WARP_COL:
            resolve_warp(warp_row_pending, atoi(buf) - 1);
            sh_state = SH_MAIN;
            break;

        case SH_SHIELDS_ENERGY:
            resolve_shields(atoi(buf));
            sh_state = SH_MAIN;
            break;
    }

    if (game_over) {
        if (game_over == 1)
            sh_puts("\nVictory!\n");
        else if (game_over == -1)
            sh_puts("\nYou have been defeated.\n");
        /* game_over == 2 (player quit): no extra message here, the
         * frontend's "Play again?" prompt follows immediately. */
        return 0;
    }
    return 1;
}
