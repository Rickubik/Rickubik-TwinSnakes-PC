/* EXIT / SAIR, a sixth item under SPECIAL / EXTRAS in the main menu.
 *
 * The original main menu (PAL REL actor, update 7F1A0864, 0xE4 bytes, list
 * level 6) has five items and wraps: DOWN on
 * SPECIAL (selection 4) goes to NEW GAME, UP on NEW GAME goes to SPECIAL
 * (input handler 7F1A0490, edge bits from the pad). Nothing in the guest
 * changes. The host adds the sixth item around it:
 *
 *   - the renderer draws EXIT under SPECIAL, as a copy of SPECIAL's own quad
 *     one row lower, so it slides and fades
 *     with the menu;
 *   - this state machine owns the input around it, once per VI on the guest
 *     thread, before the pad word reaches the SI:
 *       SPECIAL + DOWN  -> EXIT (the DOWN never reaches the game);
 *       EXIT    + UP    -> SPECIAL (never reaches the game);
 *       EXIT    + DOWN  -> the DOWN goes to the game, which wraps 4 -> 0 to
 *                          NEW GAME with its own sound and animation;
 *       NEW GAME + UP   -> the UP goes to the game (0 -> 4, sound, animation)
 *                          and EXIT takes the highlight when it lands;
 *       EXIT + A/START  -> the exit confirmation (exit_ui);
 *       EXIT + B        -> the game's own B (back to the title).
 *     While EXIT has the highlight the game is still on SPECIAL, so UP, DOWN,
 *     A and START are kept from it; a button the host acted on stays masked
 *     until it is released, so the game never sees it arrive late.
 *   - the renderer is told (flags) to show SPECIAL unselected while EXIT is
 *     highlighted, and to move SPECIAL's highlight glow onto EXIT.
 *
 * Inputs only act while the menu is idle (state 0, GUI not busy), as the
 * original handler does. Pure: no guest access, no SDL; tests drive it. */
#ifndef MGS_MENU_EXIT_H
#define MGS_MENU_EXIT_H
#include <stdint.h>
#include <string.h>

#define MGS_MENU_EXIT_PAD_DOWN 0x0004u
#define MGS_MENU_EXIT_PAD_UP 0x0008u
#define MGS_MENU_EXIT_PAD_A 0x0100u
#define MGS_MENU_EXIT_PAD_START 0x1000u
/* Main stick Y on the wire: 0x80 centre, up is larger. A press needs 48 from
 * the centre, a release comes back within 32 (the SDK's own dead zone is
 * smaller than either, so the game would have seen the same press). */
#define MGS_MENU_EXIT_STICK_PRESS 48
#define MGS_MENU_EXIT_STICK_RELEASE 32

/* Renderer flags (the exit menu renderer uses the same layout). */
#define MGS_MENU_EXIT_ACTIVE 1u   /* the main menu actor is up */
#define MGS_MENU_EXIT_FOCUS 2u   /* EXIT has the highlight */
#define MGS_MENU_EXIT_MUTE 4u   /* SPECIAL shown unselected, its glow hidden */

typedef struct MgsMenuExitObs {
    int present;           /* main actor found */
    uint32_t sel, state, busy;   /* +0xDC, +0x44, +0x34 */
} MgsMenuExitObs;

typedef struct MgsMenuExit {
    int focus, mute, enter_up, leave_down;
    uint32_t latch;        /* pad bits kept from the game until released */
    int latch_stick;       /* stick Y kept centred until back in the dead zone */
    int up_was, down_was, a_was, start_was;
    uint32_t sel, prev;    /* prev: the selection before the last change, 15 = none */
    int have_sel;
    unsigned dialogs, entered, left;
} MgsMenuExit;

static inline void mgs_menu_exit_reset(MgsMenuExit* s) {
    unsigned d = s->dialogs, e = s->entered, l = s->left;
    memset(s, 0, sizeof *s);
    s->prev = 15u;
    s->dialogs = d;
    s->entered = e;
    s->left = l;
}

static inline int mgs_menu_exit_stick(int y, int was_up, int was_down, int* up, int* down) {
    int d = y - 0x80;
    *up = was_up ? d > MGS_MENU_EXIT_STICK_RELEASE : d >= MGS_MENU_EXIT_STICK_PRESS;
    *down = was_down ? -d > MGS_MENU_EXIT_STICK_RELEASE : -d >= MGS_MENU_EXIT_STICK_PRESS;
    return d;
}

/* One VI. pad: the word about to go to the SI (buttons in bits 0-15, main
 * stick y in bits 24-31). Returns the word the game gets; *open_dialog = 1
 * asks for the exit confirmation. */
static inline uint64_t mgs_menu_exit_step(MgsMenuExit* s, const MgsMenuExitObs* o, uint64_t pad,
                                               int* open_dialog) {
    uint32_t buttons = (uint32_t)(pad & 0xFFFFu);
    int stick_y = (int)((pad >> 24) & 0xFFu), su, sd;
    int up, down, a, start, up_edge, down_edge, a_edge, start_edge, menu, idle;
    uint32_t mask;
    *open_dialog = 0;
    menu = o->present && (o->state == 0u || o->state == 0x10u) && o->sel <= 4u;
    if (!menu) {
        if (s->have_sel || s->focus || s->latch || s->latch_stick) mgs_menu_exit_reset(s);
        return pad;
    }
    if (!s->have_sel) {
        s->have_sel = 1;
        s->sel = o->sel;
        s->prev = 15u;
    } else if (o->sel != s->sel) {
        s->prev = s->sel;
        s->sel = o->sel;
    }

    /* Drop synthetic EXIT focus if the native selection moved elsewhere. */
    if (s->focus && o->sel != 4u) {
        s->focus = 0;
        s->mute = 0;
    }

    mgs_menu_exit_stick(stick_y, s->up_was & 2, s->down_was & 2, &su, &sd);
    up = (buttons & MGS_MENU_EXIT_PAD_UP) ? 1 : 0;
    down = (buttons & MGS_MENU_EXIT_PAD_DOWN) ? 1 : 0;
    a = (buttons & MGS_MENU_EXIT_PAD_A) ? 1 : 0;
    start = (buttons & MGS_MENU_EXIT_PAD_START) ? 1 : 0;
    up_edge = (up || su) && !s->up_was;
    down_edge = (down || sd) && !s->down_was;
    a_edge = a && !s->a_was;
    start_edge = start && !s->start_was;
    idle = o->state == 0u && !o->busy;

    if (o->state == 0u) {
        if (s->enter_up) {
            if (o->sel == 4u) {         /* the game took the UP: EXIT, not SPECIAL */
                s->enter_up = 0;
                s->focus = 1;
                ++s->entered;
                s->latch |= MGS_MENU_EXIT_PAD_UP;
                s->latch_stick = 1;
            } else if (!(up || su) && o->sel == 0u && idle) {
                s->enter_up = 0;        /* released before the game moved */
            }
        }
        if (s->leave_down) {
            if (o->sel != 4u) {         /* the game took the DOWN */
                s->leave_down = 0;
                ++s->left;
                s->latch |= MGS_MENU_EXIT_PAD_DOWN;
                s->latch_stick = 1;
            } else if (!(down || sd) && idle) {
                s->leave_down = 0;
                s->mute = 0;
                s->focus = 1;   /* never moved: still EXIT */
            }
        }
        /* SPECIAL fades out under its own animation after a DOWN from EXIT;
         * keep it looking unselected until that animation is over. */
        if (s->mute && !s->leave_down && o->sel != 4u && !o->busy) s->mute = 0;
        if (!s->focus && !s->enter_up && !s->leave_down && idle) {
            if (o->sel == 4u && down_edge) {
                s->focus = 1;
                ++s->entered;
                s->latch |= MGS_MENU_EXIT_PAD_DOWN;
                s->latch_stick = 1;
            } else if (o->sel == 0u && up_edge) {
                s->enter_up = 1;        /* this UP goes to the game */
            }
        } else if (s->focus && idle && !s->leave_down) {
            if (up_edge) {
                s->focus = 0;
                ++s->left;
                s->latch |= MGS_MENU_EXIT_PAD_UP;
                s->latch_stick = 1;
            } else if (down_edge) {
                s->focus = 0;
                s->mute = 1;
                s->leave_down = 1;   /* this DOWN goes to the game */
            } else if (a_edge || start_edge) {
                *open_dialog = 1;
                ++s->dialogs;
                s->latch |= (a ? MGS_MENU_EXIT_PAD_A : 0u) | (start ? MGS_MENU_EXIT_PAD_START : 0u);
            }
        }
    }

    mask = s->latch;
    if (s->focus)
        mask |= MGS_MENU_EXIT_PAD_UP | MGS_MENU_EXIT_PAD_DOWN | MGS_MENU_EXIT_PAD_A |
                MGS_MENU_EXIT_PAD_START;
    pad &= ~(uint64_t)mask;
    if (s->focus || s->latch_stick) pad = (pad & ~((uint64_t)0xFFu << 24)) | ((uint64_t)0x80u << 24);

    /* Latches end when the physical input is up. */
    if ((s->latch & MGS_MENU_EXIT_PAD_UP) && !up) s->latch &= ~MGS_MENU_EXIT_PAD_UP;
    if ((s->latch & MGS_MENU_EXIT_PAD_DOWN) && !down) s->latch &= ~MGS_MENU_EXIT_PAD_DOWN;
    if ((s->latch & MGS_MENU_EXIT_PAD_A) && !a) s->latch &= ~MGS_MENU_EXIT_PAD_A;
    if ((s->latch & MGS_MENU_EXIT_PAD_START) && !start) s->latch &= ~MGS_MENU_EXIT_PAD_START;
    if (s->latch_stick && !su && !sd) s->latch_stick = 0;
    s->up_was = (up || su) | (su ? 2 : 0);
    s->down_was = (down || sd) | (sd ? 2 : 0);
    s->a_was = a;
    s->start_was = start;
    return pad;
}

/* Flags for the renderer: bit 0 active, 1 EXIT highlighted, 2 SPECIAL muted,
 * bits 4-7 the game's selection, bits 8-11 the one before it (15 = none). */
static inline unsigned mgs_menu_exit_flags(const MgsMenuExit* s, const MgsMenuExitObs* o) {
    unsigned f;
    if (!o->present || (o->state != 0u && o->state != 0x10u) || o->sel > 4u) return 0u;
    f = MGS_MENU_EXIT_ACTIVE;
    if (o->sel == 4u && (s->focus || s->enter_up)) f |= MGS_MENU_EXIT_FOCUS;
    if (o->sel == 4u && s->mute) f |= MGS_MENU_EXIT_MUTE;
    f |= (o->sel & 15u) << 4;
    f |= (s->prev & 15u) << 8;
    return f;
}
#endif
