<p align="center">
  <img src="assets/banner.png" alt="DOTS & BOXES" width="100%">
</p>

<p align="center">
  <b>Dots and Boxes in C, with a hard-level bot and a full-screen console interface</b><br>
  CMPS 241 · Systems Programming · AUB · Fall 2026<br>
  Elena Neemtallah · Charbel Peter El Sebaaly
</p>

<p align="center">
  <img src="screenshots/sprint2/08_alpine_menu.png" alt="the menu on Alpine" width="49%">
  <img src="screenshots/sprint2/11_alpine_bot_wins.png" alt="a finished game against the bot on Alpine" width="49%">
</p>

## What it is

Two players (A and B) take turns drawing lines between dots on a 4x5 grid of boxes.
If your line closes a box, the box gets your letter and you play again.
When all 20 boxes are taken, whoever has more boxes wins (a 10-10 tie is possible).

- **Sprint 1:** the two player game, running on Alpine Linux and starting at boot.
- **Sprint 2:** a hard-level bot you can play against, a menu to pick the mode, and a full-screen console interface with colors.

It's still a console program, no GUI. The interface uses ncurses, which only draws characters and colors in the terminal, so it runs on Alpine's text console with no graphical system installed.

<p align="center">
  <img src="assets/colors.png" alt="colors: player A yellow, player B magenta, cursor blue, picked dot green, last move peach" width="100%">
</p>

## How to build and run

```
make
./dotsandboxes
```

You need ncurses: `sudo apt install libncurses-dev` on Ubuntu, `apk add ncurses-dev` on Alpine (macOS already has it).
`make clean` deletes the compiled files, `make install` copies the game to `/usr/local/bin`.

## How to play

Pick a mode in the menu with the arrow keys and Enter (or press 1 or 2):

1. **Two players** on the same keyboard
2. **Play against the bot** (you are A, the bot is B)

In the game:

| Key | What it does |
|---|---|
| Arrow keys | move the cursor over the dots |
| Enter | pick the first dot, then the second dot to draw the line |
| Backspace / Esc | cancel the first dot |
| q | quit |

The panel on the right shows both scores, whose turn it is, the last move (also drawn on the board as a thick peach line) and messages like "Box closed! Play again" or "Line is already drawn".

The game rejects dots that aren't on the board, dots that aren't next to each other (diagonals, same dot, too far) and lines that are already drawn.

**Text version.** When the input comes from a file instead of a keyboard, the game uses the plain text version from Sprint 1: first the mode (1 or 2), then one move per line as 4 numbers, like `0 3 0 4` for the line between dot (0,3) and dot (0,4). We use this for our tests, Valgrind and GDB.

<p align="center">
  <img src="screenshots/sprint2/02_ubuntu_game_vs_bot.png" alt="a game against the bot in the Ubuntu terminal" width="80%">
</p>

## The bot (Sprint 2)

The bot plays as B and picks every move in up to 4 steps. It only ever chooses from the lines that aren't drawn yet, so it can't play an invalid move or repeat one.

1. **Take free boxes.** If a line closes a box, take it (a line closing 2 boxes first).
2. **Play safe.** Otherwise pick a random line that doesn't give any box its 3rd side, so we can't take anything after it.
3. **Give away as little as possible.** When every line gives something away, try each line on a copy of the board, let the other player grab everything they can, and play the line that gives away the fewest boxes.
4. **Look ahead.** Once there are no safe lines left, play the rest of the game in its head for every possible line (both sides using steps 1-3) and keep the line with the best final score.

Step 4 is how it finds **double-dealing**: sometimes it takes 1 box and leaves the last 2 of a chain to us, so that *we* have to open the next, bigger chain for it.

The bot never touches the real board while thinking. It works on copies (`Board copy = *b;` copies the whole struct), so there's nothing to malloc or free.

## Complexity

L = 49 lines, B = 20 boxes, k = lines still free when the endgame starts.

| Operation | Cost | Why |
|---|---|---|
| Is a box complete? | **O(1)** | a line touches at most 2 boxes, each checked with 4 lookups |
| List the free lines | O(L) | one pass over the 49 lines |
| Steps 1 and 2 | O(L·(L+B)) | try each line on a copy of the board |
| Step 3 | O(B·L³) | for each line, the other player closes up to B boxes, each time searching L lines |
| Step 4 | O(B·k⁵) | k first moves × a game of up to k moves × step 3 |

Steps 3 and 4 only run late in the game when few lines are left, so the bot still answers instantly.

## Project structure

| File / folder | What it does |
|---|---|
| `src/main.c` | starts the game: the ncurses interface on a real screen, the text version when the input is a file |
| `src/ui.h`, `src/ui.c` | the full-screen interface: menu, board, score panel, keys, colors |
| `src/game.h`, `src/game.c` | one match: turns, scores, winner, and the Sprint 1 text version |
| `src/board.h`, `src/board.c` | the board: drawing lines, checking moves, the O(1) box check |
| `src/bot.h`, `src/bot.c` | the bot's strategy |
| `src/colors.h` | color codes for the text version |
| `tests/` | full games we feed to the program |
| `screenshots/sprint1`, `screenshots/sprint2` | proof of everything running |
| `Makefile` | builds each .c into a .o and links with ncurses, plus `make valgrind`, `make gdb`, `make install` |

## Testing

We play full games automatically by feeding a test file to the program:

```
./dotsandboxes < tests/tie.txt
./dotsandboxes < tests/a_wins.txt
./dotsandboxes < tests/b_wins.txt
./dotsandboxes < tests/vs_bot.txt
```

| Test | Mode | Expected ending |
|---|---|---|
| `tie.txt` | two players | 10-10, tie |
| `a_wins.txt` | two players | A wins (19-1) |
| `b_wins.txt` | two players | B wins (0-20) |
| `vs_bot.txt` | against the bot | the bot wins (0-20) |

`vs_bot.txt` lists all 49 lines in order. The bot plays some random safe moves, so if it already took a line, that line is rejected as "already drawn" and the next one is read. That way the game always finishes.

## Debugging

We compile with `-g` so GDB and Valgrind can show function names and line numbers.

**Valgrind** (memory errors and leaks):

```
valgrind --leak-check=full ./dotsandboxes < tests/tie.txt
valgrind --leak-check=full ./dotsandboxes < tests/vs_bot.txt
```

Both end with `All heap blocks were freed -- no leaks are possible` and `ERROR SUMMARY: 0 errors`.

**GDB** (watching the bot decide):

```
gdb ./dotsandboxes
(gdb) break bot_choose_move
(gdb) run < tests/vs_bot.txt
(gdb) bt
(gdb) print me
(gdb) next
```

`bt` shows main → run_text_version → game_run → bot_choose_move, `print me` shows the bot plays as `'B'`, and `next` steps into `has_safe_move` and `basic_move`.

In Sprint 1 we also used GDB on `board_draw_line` to check that a move like `0 0 0 1` gets stored as `hlines[0][0] = 1` and that the right boxes get checked.

<p align="center">
  <img src="screenshots/sprint2/05_valgrind_vs_bot.png" alt="Valgrind on the bot test" width="49%">
  <img src="screenshots/sprint2/07_gdb_bot_breakpoint.png" alt="GDB stopped in bot_choose_move" width="49%">
</p>

## Bugs we found and fixed

| Problem | Fix |
|---|---|
| Sprint 1: `scanf` waited forever if someone typed fewer than 4 numbers (like `9999`) | read the whole line with `fgets`, then `sscanf`, so wrong input gets an error right away |
| All colors disappeared in the macOS Terminal | older macOS ncurses mixes the `bkgd()` color into every character, so we paint the background ourselves |
| On Alpine the game came up gray at boot | at boot the console doesn't say it has colors, so the game sets the terminal type to `linux` itself |
| Ubuntu build: undefined reference to `board_box_sides` | the function in `board.c` was never committed, we committed it |
| `git pull` on Alpine failed with a TLS error | lowered the VM's network packet size: `ip link set eth0 mtu 1400` |

## Running on Alpine Linux (boots straight into the game)

1. Installed Alpine (aarch64, virtual) in a UTM virtual machine with `setup-alpine`.
2. Installed the tools and the game:

```
apk add build-base git ncurses-dev
git clone https://github.com/e13na/DotsAndBoxes.git
cd DotsAndBoxes
make
make install
```

3. Made the first console launch the game instead of the login prompt, in `/etc/inittab`:

```
tty1::respawn:/sbin/getty -n -l /usr/local/bin/dotsandboxes 38400 tty1
```

`-n` skips asking for a username, `-l` runs our game instead of the login program, and `respawn` starts a new game when one ends.

4. Rebooted, and the VM now opens directly on the game with no username or password.

To update it later: log in on the second console (Alt+F2), then `git pull`, `make`, `make install`, `reboot`.
