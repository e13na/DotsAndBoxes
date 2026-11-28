// game.h
// keeps track of the actual match: the board, whose turn it is, and the scores

#ifndef GAME_H
#define GAME_H

#include "board.h"   // we need the Board type in here

typedef struct {
    Board board;
    char current;    // whose turn it is right now, 'A' or 'B'
    int score[2];    // score[0] is A, score[1] is B
    int vs_bot;      // 0 = two humans, 1 = human (A) against the bot (B)
} Game;

// fresh board, A starts, both scores at 0
// vs_bot says if player B is a person or the bot
void game_init(Game *g, int vs_bot);

// draws a line for whoever's turn it is, adds the boxes to their score
// and switches the turn if no box was closed. both the text version and
// the ncurses version use this, so the rules only live in one place
// *completed gets how many boxes the line closed (0, 1 or 2)
MoveResult game_apply_move(Game *g, int r1, int c1, int r2, int c2, int *completed);

// the plain text version of the game (we use it when the input comes
// from a file, like our tests), keeps going until all boxes are taken
// returns 0 if the game finished normally, 1 if the input ran out early
int game_run(Game *g);

#endif