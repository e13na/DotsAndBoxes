// ui.h
// the full screen version of the game, made with ncurses
// you move around the dots with the arrow keys and press enter to pick
// the 2 dots of a line, instead of typing numbers

#ifndef UI_H
#define UI_H

// runs the menu and the games until the player quits with q
// returns 0 if everything went fine, 1 if the screen couldnt be set up
int ui_run(void);

#endif