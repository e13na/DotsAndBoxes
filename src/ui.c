// ui.c
// the ncurses interface. ncurses lets us draw anywhere on the terminal
// (not just line after line like printf), read the arrow keys, and use
// colors and background colors. it works in alpine's text console too,
// no gui needed
//
// how the screen is laid out:
//   - a big title at the top made of filled blocks, every letter
//     in a different color
//   - player A is yellow, player B is deep magenta
//   - the last move is drawn as a thick peach line so you see it right away
//   - the board in the middle left, the boxes get bigger when the
//     terminal window is bigger
//   - a side panel on the right with the scores, whose turn it is,
//     the last move and messages
//   - the score panel and the menu box are filled with a light lavender,
//     inside them the player names are little colored labels
//   - the controls at the bottom, and our names under them
//   - sprint 3: two more menu options to host or join a game over the
//     network (the sockets and the thread are in net.c)
// everything is centered, and we recompute the sizes every time we
// draw, so if you resize the window the game follows

#define _POSIX_C_SOURCE 200809L   // so we can use setenv
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <ncurses.h>
#include "ui.h"
#include "game.h"
#include "bot.h"
#include "net.h"

// our color pairs (text color + background color)
#define C_A      1   // player A
#define C_B      2   // player B
#define C_BOX_A  3   // inside a box owned by A
#define C_BOX_B  4   // inside a box owned by B
#define C_CURSOR 5   // the dot the cursor is on
#define C_PICKED 6   // the first dot after you press enter
#define C_TITLE  7
#define C_WARN   8
#define C_WIN    9
#define C_BG     10  // normal text on our dark background
#define C_DIM    11  // the small grey text (numbers, help)
#define C_LAST   12  // peach text for the last move in the panel
#define C_LAST_FILL 13   // the thick peach line of the last move
// the same text colors again but for inside the lavender panel/menu box,
// a pair N on the dark background becomes pair N + PANEL_SHIFT in the box
#define PANEL_SHIFT 20

#define PANEL_W  34   // how wide the side panel is
#define GAP      6    // space between the board and the panel

// the big title. every letter is 5x5, a '#' is a filled square and a
// '.' is empty. we only need the letters of "DOTS & BOXES"
typedef struct {
    char ch;
    const char *rows[5];
} Glyph;

static const Glyph glyphs[] = {
    { 'D', { "####.", "#...#", "#...#", "#...#", "####." } },
    { 'O', { ".###.", "#...#", "#...#", "#...#", ".###." } },
    { 'T', { "#####", "..#..", "..#..", "..#..", "..#.." } },
    { 'S', { ".####", "#....", ".###.", "....#", "####." } },
    { '&', { ".##..", "#..#.", ".##..", "#..##", ".##.#" } },
    { 'B', { "####.", "#...#", "####.", "#...#", "####." } },
    { 'X', { "#...#", ".#.#.", "..#..", ".#.#.", "#...#" } },
    { 'E', { "#####", "#....", "####.", "#....", "#####" } },
};
#define TITLE_TEXT "DOTS & BOXES"
#define BIG_H 5
// how wide the title is: 10 letters of 5 + 1 space between them,
// and the 2 spaces between the words count as 2 squares each.
// we draw every square 1 or 2 columns wide (2 looks more square)
#define BIG_W(sq) ((10 * 6 + 2 * 2 - 1) * (sq))

#define CREDITS "created by Elena and Charbel"

// the layout, filled in by layout() before every frame
static int TOP, LEFT;        // where dot (0,0) is
static int STEP_Y, STEP_X;   // distance between 2 dots
static int PANEL_X;          // where the panel starts
static int TITLE_Y;          // first row of the title
static int use_big;          // 1 if the big title fits
static int title_sq;         // how many columns one square of the title takes (1 or 2)
static int colors_ok;        // 1 if the terminal has colors
static int in_box;           // 1 while we draw inside the score panel or the menu box
static int net_mode;         // 1 during a network game
static char net_me;          // in a network game, which player we are ('A' or 'B')

// screen position of dot (r, c)
#define DOT_Y(r) (TOP + (r) * STEP_Y)
#define DOT_X(c) (LEFT + (c) * STEP_X)

// everything the screen needs to remember between key presses
typedef struct {
    Game game;
    int cur_r, cur_c;        // where the cursor is
    int picked;              // 1 if the first dot is already chosen
    int pick_r, pick_c;      // the first dot
    int last_r1, last_c1, last_r2, last_c2;   // last line drawn (-1 if none yet)
    char last_by;            // who drew it
    // who drew each line, so every line gets its players color
    char hby[DOT_ROWS][BOX_COLS];
    char vby[BOX_ROWS][DOT_COLS];
    const char *message;     // the message shown in the panel
    int message_is_warning;  // shown in pink if 1
    const char *over_text;   // "You win!" etc when the game is over, NULL before
} Screen;

// the panel needs at least 15 rows for everything we write in it,
// when the board is taller the panel grows to match it
#define PANEL_MIN_H 15
static int tallest(int board_h)
{
    return board_h < PANEL_MIN_H ? PANEL_MIN_H : board_h;
}

// how tall the panel is with the current box size
static int panel_height(void)
{
    return tallest(STEP_Y * BOX_ROWS + 1);
}

// picks the biggest boxes that still fit in the window, then centers
// everything. we try the big title first, and if theres no room we use
// the small boxed one
static void layout(void)
{
    // the box sizes we try, biggest first (columns, rows)
    static const int sizes[][2] = { {14, 7}, {12, 6}, {10, 5}, {8, 4}, {6, 3} };
    int n = sizeof(sizes) / sizeof(sizes[0]);
    int i, big, title_h = 3, w = 0, h = 0, top_y, left_x;

    // the title squares are 2 columns wide if the window is wide enough
    title_sq = (COLS >= BIG_W(2) + 2) ? 2 : 1;

    for (big = 1; big >= 0; big--) {
        if (big && COLS < BIG_W(1) + 2)
            continue;
        title_h = big ? BIG_H : 3;
        for (i = 0; i < n; i++) {
            // title, empty line, column numbers, board (or panel), empty line, help
            h = title_h + 3 + tallest(sizes[i][1] * BOX_ROWS + 1) + 2;
            // row numbers, board, gap, panel
            w = 4 + sizes[i][0] * BOX_COLS + 1 + GAP + PANEL_W;
            if (w <= COLS && h <= LINES)
                goto found;
        }
    }
    // tiny window, we just use the smallest and hope for the best
    i = n - 1;
    big = 0;
    title_h = 3;
    h = title_h + 3 + tallest(sizes[i][1] * BOX_ROWS + 1) + 2;
    w = 4 + sizes[i][0] * BOX_COLS + 1 + GAP + PANEL_W;

found:
    STEP_X = sizes[i][0];
    STEP_Y = sizes[i][1];
    use_big = big;
    top_y = (LINES - h) / 2;
    left_x = (COLS - w) / 2;
    if (top_y < 0) top_y = 0;
    if (left_x < 0) left_x = 0;
    TITLE_Y = top_y;
    TOP = top_y + title_h + 3;
    LEFT = left_x + 4;
    PANEL_X = LEFT + STEP_X * BOX_COLS + 1 + GAP;
}

// our palette: yellow for player A, deep magenta for player B,
// pastel blue for the cursor, pastel green for the picked dot and the
// winner, pastel pink for warnings, peach for the last move, all on a
// dark background so the colors stand out
static void setup_colors(void)
{
    short yellow, magenta, blue, green, pink, peach, bg, box, text, dim;
    short box_text, box_dim, box_warn, box_win;   // text colors inside the boxes

    colors_ok = 0;
    if (!has_colors())
        return;   // the game still works, just without colors
    start_color();
    colors_ok = 1;

    if (COLORS >= 256) {
        // mac terminal / ubuntu have 256 colors, so we just pick
        // the ones we want by their number
        yellow = 228;    // sunny yellow
        magenta = 163;   // deep magenta
        blue = 153; green = 157; pink = 218;
        peach = 215;     // soft orange, only for the last move
        bg = 235;     // very dark grey, softer than pure black
        text = 255;   // soft white
        dim = 245;    // grey
        // the boxes are light, so the text inside them has to be dark
        box = 189;        // light lavender for the panel and the menu
        box_text = 236;   // almost black
        box_dim = 240;    // dark grey
        box_warn = 161;   // dark pink
        box_win = 28;     // dark green
    } else if (can_change_color()) {
        // alpine's console only has 8 colors, but it lets us redefine them,
        // so we turn the basic colors into the ones we want.
        // init_color takes red, green, blue from 0 to 1000
        init_color(COLOR_YELLOW, 1000, 1000, 530);   // sunny yellow
        init_color(COLOR_MAGENTA, 840, 0, 690);      // deep magenta
        init_color(COLOR_CYAN, 700, 850, 1000);      // pastel blue
        init_color(COLOR_GREEN, 720, 960, 780);      // pastel green
        init_color(COLOR_RED, 1000, 720, 840);       // pastel pink
        init_color(COLOR_BLUE, 1000, 690, 370);      // peach (we dont use plain blue anyway)
        yellow = COLOR_YELLOW; magenta = COLOR_MAGENTA;
        blue = COLOR_CYAN; green = COLOR_GREEN; pink = COLOR_RED;
        peach = COLOR_BLUE;
        // all 8 colors are taken, so the boxes stay black here
        bg = COLOR_BLACK; text = COLOR_WHITE; dim = COLOR_WHITE;
        box = COLOR_BLACK; box_text = COLOR_WHITE; box_dim = COLOR_WHITE;
        box_warn = pink; box_win = green;
    } else {
        // only the 8 basic colors and we cant change them, use the closest ones
        yellow = COLOR_YELLOW; magenta = COLOR_MAGENTA;
        blue = COLOR_CYAN; green = COLOR_GREEN; pink = COLOR_RED;
        peach = COLOR_RED;
        bg = COLOR_BLACK; text = COLOR_WHITE; dim = COLOR_WHITE;
        box = COLOR_WHITE; box_text = COLOR_BLACK; box_dim = COLOR_BLACK;
        box_warn = COLOR_RED; box_win = COLOR_GREEN;
    }

    init_pair(C_BG, text, bg);
    init_pair(C_DIM, dim, bg);
    init_pair(C_A, yellow, bg);
    init_pair(C_B, magenta, bg);
    init_pair(C_BOX_A, COLOR_BLACK, yellow);    // dark letter on a yellow box
    init_pair(C_BOX_B, COLOR_WHITE, magenta);   // white letter on a magenta box, black was hard to read
    init_pair(C_CURSOR, COLOR_BLACK, blue);
    init_pair(C_PICKED, COLOR_BLACK, green);
    init_pair(C_TITLE, magenta, bg);
    init_pair(C_WARN, pink, bg);
    init_pair(C_WIN, green, bg);
    init_pair(C_LAST, peach, bg);
    init_pair(C_LAST_FILL, COLOR_BLACK, peach);

    // the versions for inside the lavender boxes. the players and the
    // last move become little filled labels so they pop on the light color
    init_pair(C_BG + PANEL_SHIFT, box_text, box);
    init_pair(C_DIM + PANEL_SHIFT, box_dim, box);
    init_pair(C_A + PANEL_SHIFT, COLOR_BLACK, yellow);     // yellow label
    init_pair(C_B + PANEL_SHIFT, COLOR_WHITE, magenta);    // magenta label
    init_pair(C_TITLE + PANEL_SHIFT, magenta, box);        // the frame
    init_pair(C_WARN + PANEL_SHIFT, box_warn, box);
    init_pair(C_WIN + PANEL_SHIFT, box_win, box);
    init_pair(C_LAST + PANEL_SHIFT, COLOR_BLACK, peach);   // peach label
    init_pair(C_LAST_FILL + PANEL_SHIFT, COLOR_BLACK, peach);
    init_pair(C_CURSOR + PANEL_SHIFT, COLOR_WHITE, magenta);   // the chosen menu option
    init_pair(C_PICKED + PANEL_SHIFT, COLOR_BLACK, green);
    init_pair(C_BOX_A + PANEL_SHIFT, COLOR_BLACK, yellow);
    init_pair(C_BOX_B + PANEL_SHIFT, COLOR_WHITE, magenta);
    // note: we dont use bkgd() on purpose. the old ncurses on the mac
    // mixes the bkgd color into every character and then all the colors
    // disappear. instead we paint the background ourselves in clear_screen
}

// turns on a color pair (+ bold if we want). without colors we use
// reverse video for the highlighted things so you can still see them
static void color(int pair, int bold)
{
    if (colors_ok)
        attrset(COLOR_PAIR(in_box ? pair + PANEL_SHIFT : pair) | (bold ? A_BOLD : 0));
    else if (pair == C_CURSOR || pair == C_PICKED || pair == C_BOX_A ||
             pair == C_BOX_B || pair == C_LAST_FILL)
        attrset(A_REVERSE | (bold ? A_BOLD : 0));
    else
        attrset(bold ? A_BOLD : A_NORMAL);
}

// back to normal text on the dark background
static void normal(void)
{
    color(C_BG, 0);
}

// wipes the screen and paints every cell with our background color
static void clear_screen(void)
{
    int y;
    erase();
    normal();
    for (y = 0; y < LINES; y++)
        mvhline(y, 0, ' ', COLS);
}

static int player_pair(char p)
{
    return p == 'A' ? C_A : C_B;
}

// prints text centered on the whole screen
static void center(int y, const char *text)
{
    int x = (COLS - (int)strlen(text)) / 2;
    mvprintw(y, x < 0 ? 0 : x, "%s", text);
}

// finds the 5x5 picture of a letter, NULL for a space
static const Glyph *find_glyph(char ch)
{
    int i;
    for (i = 0; i < (int)(sizeof(glyphs) / sizeof(glyphs[0])); i++)
        if (glyphs[i].ch == ch)
            return &glyphs[i];
    return NULL;
}

static void draw_title(void)
{
    // the filled pairs we cycle through, one per letter:
    // yellow, magenta, pastel blue, pastel green
    static const int fills[4] = { C_BOX_A, C_BOX_B, C_CURSOR, C_PICKED };
    const char *t = TITLE_TEXT;
    int x, i, row, col, n = 0;

    if (!use_big) {
        color(C_TITLE, 1);
        center(TITLE_Y,     "+-----------------------------------------+");
        center(TITLE_Y + 1, "|         D O T S   &   B O X E S         |");
        center(TITLE_Y + 2, "+-----------------------------------------+");
        normal();
        return;
    }

    x = (COLS - BIG_W(title_sq)) / 2;
    for (i = 0; t[i] != '\0'; i++) {
        const Glyph *g = find_glyph(t[i]);
        if (g == NULL) {           // a space between the words
            x += 2 * title_sq;
            continue;
        }
        color(fills[n % 4], 0);
        for (row = 0; row < BIG_H; row++)
            for (col = 0; col < 5; col++)
                if (g->rows[row][col] == '#')
                    mvhline(TITLE_Y + row, x + col * title_sq, ' ', title_sq);
        normal();
        n++;
        x += 6 * title_sq;         // 5 squares + 1 empty one
    }
}

// 1 if the line between these 2 dots is the last one that was played
static int is_last_line(const Screen *s, int r1, int c1, int r2, int c2)
{
    return s->last_r1 == r1 && s->last_c1 == c1 && s->last_r2 == r2 && s->last_c2 == c2;
}

static void draw_board(const Screen *s)
{
    const Board *b = &s->game.board;
    int r, c, y, x;

    // column and row numbers, same coordinates as the text version
    color(C_DIM, 0);
    for (c = 0; c < DOT_COLS; c++)
        mvprintw(TOP - 2, DOT_X(c), "%d", c);
    for (r = 0; r < DOT_ROWS; r++)
        mvprintw(DOT_Y(r), LEFT - 4, "%d", r);
    normal();

    // the owned boxes get filled with their player's color
    for (r = 0; r < BOX_ROWS; r++)
        for (c = 0; c < BOX_COLS; c++) {
            char owner = b->boxes[r][c];
            int pair, yy;
            if (owner == ' ')
                continue;
            pair = (owner == 'A') ? C_BOX_A : C_BOX_B;
            color(pair, 0);
            for (yy = DOT_Y(r) + 1; yy < DOT_Y(r + 1); yy++)
                mvhline(yy, DOT_X(c) + 1, ' ', STEP_X - 1);
            color(pair, 1);
            mvaddch(DOT_Y(r) + STEP_Y / 2, DOT_X(c) + STEP_X / 2, owner);
            normal();
        }

    // horizontal lines in the color of who drew them,
    // the last one played is a thick peach bar so you can spot it
    for (r = 0; r < DOT_ROWS; r++)
        for (c = 0; c < BOX_COLS; c++)
            if (b->hlines[r][c]) {
                if (is_last_line(s, r, c, r, c + 1)) {
                    // the last move is a thick filled peach bar
                    color(C_LAST_FILL, 0);
                    mvhline(DOT_Y(r), DOT_X(c) + 1, ' ', STEP_X - 1);
                } else {
                    color(player_pair(s->hby[r][c]), 0);
                    mvhline(DOT_Y(r), DOT_X(c) + 1, ACS_HLINE, STEP_X - 1);
                }
                normal();
            }

    // vertical lines, same idea
    for (r = 0; r < BOX_ROWS; r++)
        for (c = 0; c < DOT_COLS; c++)
            if (b->vlines[r][c]) {
                if (is_last_line(s, r, c, r + 1, c)) {
                    color(C_LAST_FILL, 0);
                    mvvline(DOT_Y(r) + 1, DOT_X(c), ' ', STEP_Y - 1);
                } else {
                    color(player_pair(s->vby[r][c]), 0);
                    mvvline(DOT_Y(r) + 1, DOT_X(c), ACS_VLINE, STEP_Y - 1);
                }
                normal();
            }

    // the dots go on top, with the cursor and the picked dot highlighted.
    // the highlighted dot is 3 wide (" o ") so its easy to see
    for (r = 0; r < DOT_ROWS; r++)
        for (c = 0; c < DOT_COLS; c++) {
            y = DOT_Y(r);
            x = DOT_X(c);
            if (s->picked && r == s->pick_r && c == s->pick_c) {
                color(C_PICKED, 1);
                mvprintw(y, x - 1, " o ");
            } else if (r == s->cur_r && c == s->cur_c) {
                color(C_CURSOR, 1);
                mvprintw(y, x - 1, " o ");
            } else {
                color(C_BG, 1);
                mvaddch(y, x, 'o');
            }
            normal();
        }
}

// a little frame around the panel and the menu, filled with lavender inside.
// after this we stay "in the box" so the text we write gets the lavender
// background too, call leave_box() when done
static void draw_frame(int y, int x, int h, int w, int pair)
{
    int yy;
    in_box = 1;
    normal();
    for (yy = y; yy < y + h; yy++)
        mvhline(yy, x, ' ', w);
    color(pair, 0);
    mvaddch(y, x, ACS_ULCORNER);
    mvaddch(y, x + w - 1, ACS_URCORNER);
    mvaddch(y + h - 1, x, ACS_LLCORNER);
    mvaddch(y + h - 1, x + w - 1, ACS_LRCORNER);
    mvhline(y, x + 1, ACS_HLINE, w - 2);
    mvhline(y + h - 1, x + 1, ACS_HLINE, w - 2);
    mvvline(y + 1, x, ACS_VLINE, h - 2);
    mvvline(y + 1, x + w - 1, ACS_VLINE, h - 2);
    normal();
}

static void leave_box(void)
{
    in_box = 0;
    normal();
}

// the name we show for a player, depends on the mode
static const char *player_name(const Game *g, char p)
{
    if (net_mode)
        return p == net_me ? (p == 'A' ? "You (A)" : "You (B)")
                           : (p == 'A' ? "Them (A)" : "Them (B)");
    if (g->vs_bot)
        return p == 'A' ? "You (A)" : "Bot (B)";
    return p == 'A' ? "Player A" : "Player B";
}

static void draw_panel(const Screen *s)
{
    const Game *g = &s->game;
    int x = PANEL_X + 3;
    int y = TOP + 1;

    draw_frame(TOP - 1, PANEL_X, panel_height() + 1, PANEL_W, C_TITLE);

    color(C_BG, 1);
    mvprintw(y++, x, "S C O R E");
    normal();
    y++;
    // each score is a colored label with a space around the text
    color(C_A, 1);
    mvprintw(y, x, " %-16s %5d ", player_name(g, 'A'), g->score[0]);
    y += 2;
    color(C_B, 1);
    mvprintw(y, x, " %-16s %5d ", player_name(g, 'B'), g->score[1]);
    normal();
    y += 2;

    // when the game is over the panel shows the result instead of the turn
    if (s->over_text) {
        color(C_WIN, 1);
        mvprintw(y, x, "*** GAME OVER ***");
        mvprintw(y + 1, x, "%s", s->over_text);
        normal();
        mvprintw(y + 3, x, net_mode ? "enter: back to menu" : "enter: play again");
        mvprintw(y + 4, x, "q: quit");
        leave_box();
        return;
    }

    if (!board_is_full(&g->board)) {
        mvprintw(y, x, "Turn:  ");
        color(player_pair(g->current), 1);
        printw(" %s ", player_name(g, g->current));
        normal();
    }
    y += 2;

    if (s->last_r1 != -1) {
        // a peach label, same color as the thick line on the board
        color(C_BG, 1);
        mvprintw(y++, x, "Last move:");
        color(C_LAST, 1);
        mvprintw(y++, x, " %c drew %d %d -> %d %d ", s->last_by,
                 s->last_r1, s->last_c1, s->last_r2, s->last_c2);
        normal();
    }
    y++;

    if (s->message) {
        color(s->message_is_warning ? C_WARN : C_WIN, 1);
        mvprintw(y, x, "%s", s->message);
        normal();
    }
    leave_box();
}

static void draw_help(void)
{
    color(C_DIM, 0);
    // under the board or the panel, whichever is taller
    center(TOP + panel_height() + 1,
           "arrows: move   enter: pick a dot   backspace: cancel   q: quit");
    // our names at the very bottom, only if theres an empty row for them
    if (TOP + panel_height() + 3 < LINES) {
        color(C_LAST, 0);
        center(TOP + panel_height() + 3, CREDITS);
    }
    normal();
}

static void draw_all(const Screen *s)
{
    layout();
    clear_screen();
    draw_title();
    draw_board(s);
    draw_panel(s);
    draw_help();
    refresh();
}

// turns a MoveResult into a message for the panel
static const char *move_error(MoveResult res)
{
    if (res == MOVE_NOT_ADJACENT)
        return "Dots aren't next to each other";
    if (res == MOVE_ALREADY_DRAWN)
        return "Line is already drawn";
    return "Can't draw that line";
}

// draws the line, remembers it as the last move and updates the message
// gives back 1 if the line was drawn, 0 if the move was not allowed
static int play_move(Screen *s, int r1, int c1, int r2, int c2)
{
    char who = s->game.current;
    int done;
    MoveResult res;

    // we always store the top/left dot first, like board_draw_line does,
    // so is_last_line can find it
    if (r2 < r1 || (r1 == r2 && c2 < c1)) {
        int t;
        t = r1; r1 = r2; r2 = t;
        t = c1; c1 = c2; c2 = t;
    }

    res = game_apply_move(&s->game, r1, c1, r2, c2, &done);
    if (res != MOVE_OK) {
        s->message = move_error(res);
        s->message_is_warning = 1;
        return 0;
    }

    // remember who drew it, for the line colors
    if (r1 == r2)
        s->hby[r1][c1] = who;
    else
        s->vby[r1][c1] = who;

    s->last_r1 = r1; s->last_c1 = c1;
    s->last_r2 = r2; s->last_c2 = c2;
    s->last_by = who;
    s->message_is_warning = 0;
    if (done > 0)
        s->message = (done == 2) ? "2 boxes closed! Play again" : "Box closed! Play again";
    else
        s->message = NULL;
    return 1;
}

// the menu with 4 options, you pick with up/down + enter (or 1 to 4)
// returns 0 two players, 1 the bot, 2 host a network game,
// 3 join a network game, -1 if q was pressed
#define MENU_ITEMS 4
static int menu(void)
{
    int choice = 0, key, i, y, x;
    const char *options[MENU_ITEMS] = { "Two players", "Play against the bot",
                                        "Host a network game", "Join a network game" };

    while (1) {
        layout();
        // the title + the menu box + the help line + our names are about 20 rows,
        // we center that whole block on the screen
        TITLE_Y = (LINES - ((use_big ? BIG_H : 3) + 2 + 13 + 4)) / 2;
        if (TITLE_Y < 0)
            TITLE_Y = 0;
        clear_screen();
        draw_title();

        // the menu box goes under the title
        y = TITLE_Y + (use_big ? BIG_H : 3) + 2;
        x = (COLS - 34) / 2;

        draw_frame(y, x, 13, 34, C_TITLE);
        color(C_BG, 1);
        mvprintw(y + 1, x + 10, "Choose a mode");   // dark text on the lavender
        normal();
        for (i = 0; i < MENU_ITEMS; i++) {
            color(i == choice ? C_CURSOR : C_BG, i == choice);
            mvprintw(y + 3 + i * 2, x + 3, "  %d)  %-22s", i + 1, options[i]);
            normal();
        }
        leave_box();
        color(C_DIM, 0);
        center(y + 14, "up/down: move   enter: start   q: quit");
        color(C_LAST, 0);
        center(y + 16 < LINES ? y + 16 : LINES - 1, CREDITS);
        normal();
        refresh();

        key = getch();
        if (key == KEY_UP)
            choice = (choice + MENU_ITEMS - 1) % MENU_ITEMS;   // wraps around to the bottom
        else if (key == KEY_DOWN)
            choice = (choice + 1) % MENU_ITEMS;
        else if (key >= '1' && key < '1' + MENU_ITEMS)
            return key - '1';
        else if (key == '\n' || key == KEY_ENTER)
            return choice;
        else if (key == 'q' || key == 'Q')
            return -1;
    }
}

// the end screen, returns 1 to play again or 0 to quit
static int game_over(Screen *s)
{
    const Game *g = &s->game;
    int key;
    const char *text;

    if (g->score[0] == g->score[1])
        text = "It's a tie!";
    else if (net_mode)   // over the network we say it from our side
        text = ((g->score[0] > g->score[1]) == (net_me == 'A')) ? "You win!" : "They win!";
    else if (g->score[0] > g->score[1])
        text = g->vs_bot ? "You win!" : "Player A wins!";
    else
        text = g->vs_bot ? "The bot wins!" : "Player B wins!";

    s->message = NULL;
    s->over_text = text;   // draw_panel shows it in the panel
    while (1) {
        draw_all(s);

        key = getch();
        if (key == '\n' || key == KEY_ENTER)
            return 1;
        if (key == 'q' || key == 'Q')
            return 0;
    }
}

// one whole game, returns 1 to play again, 0 to quit
static int play_game(int vs_bot)
{
    Screen s;
    int key;

    memset(&s, 0, sizeof(s));
    game_init(&s.game, vs_bot);
    s.cur_r = 0; s.cur_c = 0;
    s.picked = 0;
    s.last_r1 = -1;
    s.last_by = 'A';
    s.message = "Pick the first dot";
    s.message_is_warning = 0;

    while (!board_is_full(&s.game.board)) {

        // bots turn: show "thinking" for a moment so you can see what happens
        if (s.game.vs_bot && s.game.current == 'B') {
            Move m;
            s.message = "Bot is thinking...";
            s.message_is_warning = 0;
            draw_all(&s);
            napms(600);
            bot_choose_move(&s.game.board, 'B', &m);
            play_move(&s, m.r1, m.c1, m.r2, m.c2);
            if (s.game.current == 'A' && !s.message)
                s.message = "Your turn, pick the first dot";
            continue;
        }

        draw_all(&s);
        key = getch();

        if (key == KEY_UP && s.cur_r > 0) s.cur_r--;
        else if (key == KEY_DOWN && s.cur_r < DOT_ROWS - 1) s.cur_r++;
        else if (key == KEY_LEFT && s.cur_c > 0) s.cur_c--;
        else if (key == KEY_RIGHT && s.cur_c < DOT_COLS - 1) s.cur_c++;
        else if (key == 27 || key == KEY_BACKSPACE || key == 127) {   // esc or backspace
            s.picked = 0;
            s.message = "Pick the first dot";
            s.message_is_warning = 0;
        }
        else if (key == 'q' || key == 'Q')
            return 0;
        else if (key == '\n' || key == KEY_ENTER || key == ' ') {
            if (!s.picked) {
                // first dot
                s.picked = 1;
                s.pick_r = s.cur_r;
                s.pick_c = s.cur_c;
                s.message = "Now pick the second dot";
                s.message_is_warning = 0;
            } else if (s.pick_r == s.cur_r && s.pick_c == s.cur_c) {
                // same dot again = cancel
                s.picked = 0;
                s.message = "Pick the first dot";
                s.message_is_warning = 0;
            } else {
                // second dot, try to draw the line
                s.picked = 0;
                play_move(&s, s.pick_r, s.pick_c, s.cur_r, s.cur_c);
                if (!s.message)
                    s.message = "Pick the first dot";
            }
        }
    }

    return game_over(&s);
}

// ---------------- sprint 3: network game ----------------

// a simple screen with the title and a box of text lines in the middle,
// used while we wait for the other player. gives back the row under the
// last line, in case we want to type something there
static int info_screen(const char *lines[], int n, int *box_x)
{
    int i, y, x, w = 52;

    layout();
    TITLE_Y = (LINES - ((use_big ? BIG_H : 3) + 2 + n + 6)) / 2;
    if (TITLE_Y < 0)
        TITLE_Y = 0;
    clear_screen();
    draw_title();

    y = TITLE_Y + (use_big ? BIG_H : 3) + 2;
    x = (COLS - w) / 2;
    if (x < 0) x = 0;
    draw_frame(y, x, n + 5, w, C_TITLE);
    for (i = 0; i < n; i++) {
        color(C_BG, i == 0);   // the first line is the heading, in bold
        mvprintw(y + 1 + i + (i > 0), x + 3, "%s", lines[i]);
    }
    leave_box();
    *box_x = x + 3;
    return y + 2 + n;
}

// one network game. the main thread (this one) draws the screen and
// reads our keys, while the thread from net.c listens for the other
// player's moves. we check for their moves every 0.1 seconds
static int play_net_game(NetLink *link, char me)
{
    Screen s;
    Move m;
    int key, r, result;
    const char *waiting = "Waiting for their move...";
    const char *your_turn = "Your turn, pick the first dot";

    memset(&s, 0, sizeof(s));
    game_init(&s.game, 0);    // two human players, one on each computer
    s.last_r1 = -1;
    s.last_by = 'A';
    net_mode = 1;
    net_me = me;
    timeout(100);             // getch gives up after 0.1s so we can check the network

    while (!board_is_full(&s.game.board)) {

        // play every move the other player sent us
        while ((r = net_poll_move(link, &m)) == 1)
            if (s.game.current != me)   // only accept it if it really is their turn
                play_move(&s, m.r1, m.c1, m.r2, m.c2);

        if (r == -1) {   // they closed the game
            s.message = "The other player left";
            s.message_is_warning = 1;
            draw_all(&s);
            timeout(-1);
            getch();
            net_mode = 0;
            return 1;
        }

        // the message in the panel follows whose turn it is
        if (s.game.current != me) {
            s.message = waiting;
            s.message_is_warning = 0;
            s.picked = 0;
        } else if (s.message == waiting || s.message == NULL) {
            s.message = your_turn;
            s.message_is_warning = 0;
        }

        draw_all(&s);
        key = getch();
        if (key == ERR)
            continue;   // no key in the last 0.1s, go check the network again

        if (key == KEY_UP && s.cur_r > 0) s.cur_r--;
        else if (key == KEY_DOWN && s.cur_r < DOT_ROWS - 1) s.cur_r++;
        else if (key == KEY_LEFT && s.cur_c > 0) s.cur_c--;
        else if (key == KEY_RIGHT && s.cur_c < DOT_COLS - 1) s.cur_c++;
        else if (key == 'q' || key == 'Q') {
            net_mode = 0;
            timeout(-1);
            return 0;
        }
        else if (s.game.current != me)
            continue;   // not our turn, we can move the cursor but not play
        else if (key == 27 || key == KEY_BACKSPACE || key == 127) {
            s.picked = 0;
            s.message = your_turn;
        }
        else if (key == '\n' || key == KEY_ENTER || key == ' ') {
            if (!s.picked) {
                s.picked = 1;
                s.pick_r = s.cur_r;
                s.pick_c = s.cur_c;
                s.message = "Now pick the second dot";
                s.message_is_warning = 0;
            } else if (s.pick_r == s.cur_r && s.pick_c == s.cur_c) {
                s.picked = 0;
                s.message = your_turn;
            } else {
                s.picked = 0;
                m.r1 = s.pick_r; m.c1 = s.pick_c;
                m.r2 = s.cur_r;  m.c2 = s.cur_c;
                // we play it here first, and only send it if it was allowed
                if (play_move(&s, m.r1, m.c1, m.r2, m.c2))
                    net_send_move(link, &m);
            }
        }
    }

    timeout(-1);
    result = game_over(&s);
    net_mode = 0;
    return result;
}

// we wait for the other player to connect to us, then we play as A
static int host_game(void)
{
    char ip[128], ip_line[160], port_line[64];
    const char *lines[5];
    int listen_fd, fd = -1, key, bx, result;
    NetLink link;

    listen_fd = net_listen(NET_PORT);
    if (listen_fd < 0) {
        lines[0] = "Could not open the port";
        lines[1] = "Is another game already hosting?";
        lines[2] = "press any key";
        info_screen(lines, 3, &bx);
        refresh();
        getch();
        return 1;
    }

    net_my_ip(ip, sizeof(ip));
    snprintf(ip_line, sizeof(ip_line), "Your IP: %s", ip);
    snprintf(port_line, sizeof(port_line), "Port:    %d", NET_PORT);
    lines[0] = "Hosting a network game (you are A)";
    lines[1] = ip_line;
    lines[2] = port_line;
    lines[3] = "Waiting for the other player...";
    lines[4] = "q: cancel";

    while (fd < 0) {
        info_screen(lines, 5, &bx);
        refresh();
        fd = net_accept(listen_fd, 200);   // wait up to 0.2s for them
        timeout(0);                        // then check q without waiting
        key = getch();
        timeout(-1);
        if (fd < 0 && (key == 'q' || key == 'Q')) {
            close(listen_fd);
            return 1;
        }
    }
    close(listen_fd);   // we only want one player, so we stop listening

    if (net_start(&link, fd) != 0) {
        close(fd);
        return 1;
    }
    result = play_net_game(&link, 'A');
    net_stop(&link);
    return result;
}

// we type the host's ip, connect, and play as B
static int join_game(void)
{
    char ip[64] = "", msg[96];
    const char *lines[4];
    int fd, y, bx, result, tries, r = 0, key;
    NetLink link;

    lines[0] = "Join a network game (you are B)";
    lines[1] = "Type the host's IP and press enter";
    lines[2] = "(leave it empty to go back)";
    lines[3] = "IP: ";
    y = info_screen(lines, 4, &bx);

    // we show what the player types, inside the box
    in_box = 1;
    color(C_BG, 1);
    echo();
    curs_set(1);
    mvgetnstr(y - 1, bx + 4, ip, sizeof(ip) - 1);
    noecho();
    curs_set(0);
    leave_box();
    if (ip[0] == '\0')
        return 1;

    snprintf(msg, sizeof(msg), "Connecting to %s...", ip);
    lines[0] = msg;
    lines[1] = "q: cancel";

    // we try for up to 10 seconds, in steps of 0.2s so q still works
    fd = net_connect_start(ip, NET_PORT);
    for (tries = 0; fd >= 0 && tries < 50; tries++) {
        info_screen(lines, 2, &bx);
        refresh();
        r = net_connect_wait(fd, 200);
        if (r == 1)
            break;   // connected
        timeout(0);  // check q without waiting
        key = getch();
        timeout(-1);
        if (r == -1 || key == 'q' || key == 'Q') {
            close(fd);
            fd = -1;
            if (r != -1)
                return 1;   // they pressed q, back to the menu
        }
    }
    if (fd >= 0 && tries == 50) {   // 10 seconds and still nothing
        close(fd);
        fd = -1;
    }
    if (fd < 0) {
        snprintf(msg, sizeof(msg), "Could not connect to %s", ip);
        lines[0] = msg;
        lines[1] = "Is the other game hosting?";
        lines[2] = "press any key";
        info_screen(lines, 3, &bx);
        refresh();
        getch();
        return 1;
    }

    if (net_start(&link, fd) != 0) {
        close(fd);
        return 1;
    }
    result = play_net_game(&link, 'B');
    net_stop(&link);
    return result;
}

// makes sure ncurses knows our terminal can do colors
static void fix_term(void)
{
    const char *term = getenv("TERM");
    const char *prog = getenv("TERM_PROGRAM");   // set by the mac terminal, iterm, vs code
    const char *tty = ttyname(STDIN_FILENO);     // which screen we are running on

    // alpine's real text console is /dev/tty1, /dev/tty2... it can do colors,
    // but when alpine starts our game at boot it sometimes says "vt102" or
    // nothing at all, and then ncurses thinks there are no colors. so on
    // those screens we always say "linux", which is the right name for them
    if (!prog && tty != NULL && strncmp(tty, "/dev/tty", 8) == 0 &&
        isdigit((unsigned char)tty[8])) {
        setenv("TERM", "linux", 1);
        return;
    }

    // no TERM at all, we guess
    if (term == NULL || term[0] == '\0') {
        setenv("TERM", prog ? "xterm-256color" : "linux", 1);
        return;
    }
    // the mac terminal can be set to say "xterm" or "ansi" even tho it does 256 colors, so we tell ncurses the truth
    if (prog && (strcmp(term, "xterm") == 0 || strcmp(term, "xterm-color") == 0 ||
                 strcmp(term, "ansi") == 0 || strcmp(term, "vt100") == 0 ||
                 strcmp(term, "dumb") == 0))
        setenv("TERM", "xterm-256color", 1);
}

int ui_run(void)
{
    int mode, again = 1;

    fix_term();
    if (initscr() == NULL)
        return 1;
    cbreak();               // get keys right away, no need to press enter
    noecho();               // dont print the keys we press
    keypad(stdscr, TRUE);   // so the arrow keys come as KEY_UP etc
    curs_set(0);            // hide the blinking terminal cursor
    setup_colors();

    while (again) {
        mode = menu();
        if (mode == -1)
            break;
        if (mode == 2)
            again = host_game();
        else if (mode == 3)
            again = join_game();
        else
            again = play_game(mode);
    }

    endwin();               // give the terminal back to normal
    return 0;
}