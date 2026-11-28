// bot.h
// the computer player for sprint 2
// it only ever looks at the board and gives back a move, the game loop
// is the one that actually draws it (same as for a human player)

#ifndef BOT_H
#define BOT_H

#include "board.h"

// a move is just the 2 dots of a line
typedef struct {
    int r1, c1;
    int r2, c2;
} Move;

// picks the bot's next move for player `me` ('A' or 'B')
// the move it gives back is always a line that isnt drawn yet,
// so its always valid
void bot_choose_move(const Board *b, char me, Move *out);

#endif
