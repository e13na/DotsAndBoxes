// colors.h
// colors for the text version of the game using the 256 color codes
// "\033[38;5;Nm" means "print in color number N" out of 256
// RESET puts it back to normal
// (the names RED/BLUE/YELLOW are from sprint 1, we kept them so we dont
// have to change game.c and board.c, the comments say the real color)

#ifndef COLORS_H
#define COLORS_H

#define RESET   "\033[0m"
#define BOLD    "\033[1m"
#define RED     "\033[38;5;228m"   // yellow, player A
#define BLUE    "\033[38;5;163m"   // deep magenta, player B
#define GREEN   "\033[38;5;158m"   // mint, for the winner
#define YELLOW  "\033[38;5;218m"   // pastel pink, warnings
#define CYAN    "\033[38;5;183m"   // lavender, row and column numbers

// picks the right color for a player so we dont repeat this if everywhere
#define PLAYER_COLOR(p) ((p) == 'A' ? RED : BLUE)

#endif