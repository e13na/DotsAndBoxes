// main.c
// starting point of the program
// if we're running in a real terminal we open the full screen ncurses
// version (ui.c). if the input comes from a file (like our tests in
// tests/), ncurses cant work, so we use the plain text version instead.
// that way valgrind and the test files still work exactly like before

#define _POSIX_C_SOURCE 200809L   // for isatty
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include "game.h"
#include "ui.h"

// text version of the menu, asks 1 or 2 until we get a valid answer
// returns 0 for two players, 1 for against the bot, -1 if the input ended
static int ask_mode(void)
{
    char line[100];
    int choice;

    while (1) {
        printf("1) Two players\n");
        printf("2) Play against the bot\n");
        printf("Choose 1 or 2: ");
        fflush(stdout);

        if (fgets(line, sizeof(line), stdin) == NULL)
            return -1;
        if (sscanf(line, "%d", &choice) == 1 && (choice == 1 || choice == 2))
            return choice - 1;

        printf("Please type 1 or 2.\n\n");
    }
}

// the old way of playing, typing the 4 numbers
static int run_text_version(void)
{
    Game game;
    int mode;

    printf("=====================================\n");
    printf("           DOTS AND BOXES\n");
    printf("=====================================\n\n");

    mode = ask_mode();
    if (mode == -1)
        return 0;
    printf("\n");

    game_init(&game, mode);

    // game_run gives back 0 if the game actually finished
    if (game_run(&game) == 0) {
        // we wait for enter so the winner stays on the screen
        printf("\nPress Enter to start a new game...");
        fflush(stdout);
        getchar();
    }
    return 0;
}

int main(void)
{
    // seed the random numbers once, so the bot doesnt play the same game every time
    srand((unsigned)time(NULL));

    // isatty = "is this a real screen/keyboard?"
    if (isatty(STDIN_FILENO) && isatty(STDOUT_FILENO))
        return ui_run();

    return run_text_version();
}