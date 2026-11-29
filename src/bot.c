// bot.c
// our "hard" bot. it decides in this order:
//
//   1. if we can close a box right now, we do it (free points, and we
//      get to play again)
//   2. otherwise we play a "safe" line: one that doesnt give any box its
//      3rd side, so the other player cant take anything after us
//   3. if there are no safe lines left (late game, everything is chains),
//      we try every line and pick the one that gives away the FEWEST
//      boxes. for each line we simulate the other player grabbing
//      everything they can after it and count how much they get
//   4. endgame lookahead: once no safe lines are left, we play out the
//      whole rest of the game in our head for every possible line
//      (both sides using steps 1-3) and keep the line with the best
//      final score. this is what lets the bot do "double-dealing"
//
// in the report: L = number of lines (49), B = number of boxes (20)

#include <stdlib.h>
#include "bot.h"

#define MAX_MOVES (DOT_ROWS * BOX_COLS + BOX_ROWS * DOT_COLS)   // 25 + 24 = 49

// puts every line that isnt drawn yet into moves[], returns how many
// O(L), we just go over all 49 lines once
static int list_moves(const Board *b, Move moves[])
{
    int r, c, n = 0;

    for (r = 0; r < DOT_ROWS; r++)
        for (c = 0; c < BOX_COLS; c++)
            if (!b->hlines[r][c]) {
                moves[n].r1 = r; moves[n].c1 = c;
                moves[n].r2 = r; moves[n].c2 = c + 1;
                n++;
            }

    for (r = 0; r < BOX_ROWS; r++)
        for (c = 0; c < DOT_COLS; c++)
            if (!b->vlines[r][c]) {
                moves[n].r1 = r;     moves[n].c1 = c;
                moves[n].r2 = r + 1; moves[n].c2 = c;
                n++;
            }

    return n;
}

// how many boxes this line closes right away (0, 1 or 2)
// we draw it on a copy of the board so the real board doesnt change
static int boxes_closed_by(const Board *b, const Move *m)
{
    Board copy = *b;   // structs get copied by value in c, so this is a full copy
    int done = 0;
    board_draw_line(&copy, m->r1, m->c1, m->r2, m->c2, 'X', &done);
    return done;
}

// how many free boxes have exactly 3 sides (the other player could close them)
static int open_boxes(const Board *b)
{
    int r, c, count = 0;
    for (r = 0; r < BOX_ROWS; r++)
        for (c = 0; c < BOX_COLS; c++)
            if (b->boxes[r][c] == ' ' && board_box_sides(b, r, c) == 3)
                count++;
    return count;
}

// 1 if this line gives a box its 3rd side, meaning the other player can
// close it on their turn. we compare before and after the line, so a box
// that ALREADY had 3 sides (one the other player left for us) doesnt count,
// otherwise the bot thinks every line is dangerous and stops taking boxes
static int gives_away_box(const Board *b, const Move *m)
{
    Board copy = *b;
    int done;

    board_draw_line(&copy, m->r1, m->c1, m->r2, m->c2, 'X', &done);
    return open_boxes(&copy) > open_boxes(b);
}

// if we play this line, how many boxes does the other player get?
// we draw it, then let the other player keep closing boxes for as long
// as they can (thats what a good player would do) and count them
// O(B * L): they can close at most B boxes, and each time we look
// through up to L lines to find the next one
static int boxes_given_away(const Board *b, const Move *m)
{
    Board copy = *b;
    Move moves[MAX_MOVES];
    int done, total = 0, n, i, found;

    board_draw_line(&copy, m->r1, m->c1, m->r2, m->c2, 'X', &done);

    do {
        found = 0;
        n = list_moves(&copy, moves);
        for (i = 0; i < n; i++) {
            if (boxes_closed_by(&copy, &moves[i]) > 0) {
                board_draw_line(&copy, moves[i].r1, moves[i].c1,
                                moves[i].r2, moves[i].c2, 'Y', &done);
                total += done;
                found = 1;
                break;   // board changed, so we start looking again
            }
        }
    } while (found);

    return total;
}

// steps 1, 2 and 3 of the strategy (see the top of the file)
static void basic_move(const Board *b, Move *out)
{
    Move moves[MAX_MOVES];
    Move safe[MAX_MOVES];
    int n, i, nsafe = 0, best, best_given, given, closed, most_closed = 0;

    n = list_moves(b, moves);

    // step 1: close a box if we can. if one line closes 2 boxes, we prefer that
    best = -1;
    for (i = 0; i < n; i++) {
        closed = boxes_closed_by(b, &moves[i]);
        if (closed > most_closed) {
            most_closed = closed;
            best = i;
        }
    }
    if (best != -1) {
        *out = moves[best];
        return;
    }

    // step 2: collect all the safe lines and pick one at random,
    // random so the bot doesnt play the exact same game every time
    for (i = 0; i < n; i++)
        if (!gives_away_box(b, &moves[i]))
            safe[nsafe++] = moves[i];

    if (nsafe > 0) {
        *out = safe[rand() % nsafe];
        return;
    }

    // step 3: every line gives something away, so we give away as little
    // as possible. this is the expensive part: O(L) lines * O(B * L) each
    best = 0;
    best_given = boxes_given_away(b, &moves[0]);
    for (i = 1; i < n; i++) {
        given = boxes_given_away(b, &moves[i]);
        if (given < best_given) {
            best_given = given;
            best = i;
        }
    }
    *out = moves[best];
}

// 1 if theres at least one safe line left on the board
static int has_safe_move(const Board *b)
{
    Move moves[MAX_MOVES];
    int n = list_moves(b, moves), i;
    for (i = 0; i < n; i++)
        if (boxes_closed_by(b, &moves[i]) == 0 && !gives_away_box(b, &moves[i]))
            return 1;
    return 0;
}

// plays the rest of the game on a copy, both sides using basic_move,
// and gives back (our boxes - their boxes) at the end
static int play_out(Board copy, char me, char turn)
{
    char other = (me == 'A') ? 'B' : 'A';
    Move m;
    int done;

    while (!board_is_full(&copy)) {
        basic_move(&copy, &m);
        board_draw_line(&copy, m.r1, m.c1, m.r2, m.c2, turn, &done);
        if (done == 0)
            turn = (turn == 'A') ? 'B' : 'A';   // no box closed, so the turn passes
    }
    return board_count(&copy, me) - board_count(&copy, other);
}

void bot_choose_move(const Board *b, char me, Move *out)
{
    Move moves[MAX_MOVES];
    int n, i, done, score, best_score, best_done = 0;
    char other = (me == 'A') ? 'B' : 'A';
    Board copy;

    // early/middle game: the 3 steps above are enough
    if (has_safe_move(b)) {
        basic_move(b, out);
        return;
    }

    // endgame (step 4): no safe lines left, so every decision is about
    // which chain to give away or whether to take boxes or leave some.
    // we look ahead: for every possible line we play the whole rest of
    // the game in our head (both players using steps 1-3) and keep the
    // line that ends with the best score for us.
    // this is how the bot finds the "double-dealing" trick: sometimes it
    // leaves the last 2 boxes of a chain to the other player so that THEY
    // have to open the next (bigger) chain for us
    n = list_moves(b, moves);
    best_score = -1000;
    for (i = 0; i < n; i++) {
        copy = *b;
        board_draw_line(&copy, moves[i].r1, moves[i].c1, moves[i].r2, moves[i].c2, me, &done);
        score = play_out(copy, me, done > 0 ? me : other);
        // better score wins. on a tie we prefer a line that takes a box now,
        // a box in our pocket is worth more than one we hope to get later
        if (score > best_score || (score == best_score && done > best_done)) {
            best_score = score;
            best_done = done;
            *out = moves[i];
        }
    }
}