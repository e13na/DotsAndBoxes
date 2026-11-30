<p align="center">
  <img src="assets/banner.png" alt="DOTS & BOXES" width="100%">
</p>

<p align="center">
  <b>Dots and Boxes in C, with a hard-level bot and network play</b><br>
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
- **Sprint 3:** network play: one computer hosts, the other joins with its IP, and the moves go over TCP. A second thread listens for the other player's moves and a mutex protects the queue they go into.

It's still a console program, no GUI. The interface uses ncurses, which only draws characters and colors in the terminal, so it runs on Alpine's text console with no graphical system installed.

The final report and presentation are in [`docs/`](docs).

<p align="center">
  <img src="assets/colors.png" alt="colors: player A yellow, player B magenta, cursor blue, picked dot green, last move peach" width="100%">
</p>

## How to build and run

```
make
./dotsandboxes
```

You need ncurses: `sudo apt install libncurses-dev` on Ubuntu, `apk add ncurses-dev` on Alpine (macOS already has it). pthread comes with the C library.
`make clean` deletes the compiled files, `make install` copies the game to `/usr/local/bin`.

## How to play

Pick a mode in the menu with the arrow keys and Enter (or press 1 to 4):

1. **Two players** on the same keyboard
2. **Play against the bot** (you are A, the bot is B)
3. **Host a network game** (you are A, the screen shows your IP)
4. **Join a network game** (you are B, type the host's IP)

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

## Network play (Sprint 3)

One player hosts and the other one joins. Both run the same program.

**Hosting (player A).** The game opens a TCP socket on port **5555** (`socket`, `bind`, `listen`) and shows your IP address. While it waits it uses `poll` with a 0.2 s limit before `accept`, so the screen doesn't freeze and `q` still cancels.

**Joining (player B).** Type the host's IP and press Enter. The socket is made non-blocking before `connect`, then we `poll` every 0.2 s, so `q` cancels and the game gives up after 10 seconds if nobody answers (for example a wrong IP).

**The protocol.** Every move is one line of text:

```
MOVE r1 c1 r2 c2
```

for example `MOVE 0 0 0 1`. We only send our move if it was legal, and we only accept the other player's move when it's their turn. Both sides apply it with the same `game_apply_move`, so the two boards always stay the same. If one player quits, the other one sees "The other player left".

**Threads and the mutex.** `recv` blocks until something arrives, so after connecting we start a second thread with `pthread_create`. `listen_thread` reads the socket one byte at a time until a full line, parses it with `sscanf` and adds the move to a small circular queue (64 moves). The main thread keeps drawing and reading keys (`timeout(100)`), and every 0.1 s takes moves out of the queue. Both threads touch the queue, so it's protected by a `pthread_mutex`:

```c
pthread_mutex_lock(&n->lock);
if ((n->tail + 1) % NET_QUEUE != n->head) {   // only if the queue isnt full
    n->queue[n->tail] = m;
    n->tail = (n->tail + 1) % NET_QUEUE;
}
pthread_mutex_unlock(&n->lock);
```

At the end, `net_stop` calls `shutdown` (which wakes the thread up if it's stuck in `recv`), `pthread_join`, then closes the socket and destroys the mutex. We ignore `SIGPIPE` so writing to a closed connection gives an error instead of killing the game.

**Trying it.** On the same computer, run the game in two terminals: one hosts, the other joins `127.0.0.1`. Between our Alpine VM and the Mac we used the UTM network: Alpine was `192.168.64.3`.

<p align="center">
  <img src="screenshots/sprint3/02_alpine_hosting_shows_ip.png" alt="Alpine hosting and showing its IP" width="49%">
  <img src="screenshots/sprint3/04_mac_join_types_alpine_ip.png" alt="the Mac joining with Alpine's IP" width="49%">
</p>
<p align="center">
  <img src="screenshots/sprint3/06_mac_gets_move_your_turn.png" alt="the Mac gets A's move and it's its turn" width="49%">
  <img src="screenshots/sprint3/08_alpine_gets_move.png" alt="Alpine gets B's move" width="49%">
</p>

## Complexity

L = 49 lines, B = 20 boxes, k = lines still free when the endgame starts.

| Operation | Cost | Why |
|---|---|---|
| Is a box complete? | **O(1)** | a line touches at most 2 boxes, each checked with 4 lookups |
| List the free lines | O(L) | one pass over the 49 lines |
| Steps 1 and 2 | O(L·(L+B)) | try each line on a copy of the board |
| Step 3 | O(B·L³) | for each line, the other player closes up to B boxes, each time searching L lines |
| Step 4 | O(B·k⁵) | k first moves × a game of up to k moves × step 3 |
| Network move | O(1) | one short text line, one queue push and pop |

Steps 3 and 4 only run late in the game when few lines are left. Over 200 games the slowest bot move took under 10 ms.

## Project structure

| File / folder | What it does |
|---|---|
| `src/main.c` | starts the game: the ncurses interface on a real screen, the text version when the input is a file |
| `src/ui.h`, `src/ui.c` | the full-screen interface: menu, board, score panel, keys, colors, host and join screens |
| `src/game.h`, `src/game.c` | one match: turns, scores, winner, and the Sprint 1 text version |
| `src/board.h`, `src/board.c` | the board: drawing lines, checking moves, the O(1) box check |
| `src/bot.h`, `src/bot.c` | the bot's strategy |
| `src/net.h`, `src/net.c` | sockets, the listening thread, the move queue and its mutex |
| `src/colors.h` | color codes for the text version |
| `tests/` | full games we feed to the program |
| `docs/` | the final report and presentation |
| `screenshots/sprint1`, `sprint2`, `sprint3` | proof of everything running |
| `Makefile` | builds each .c into a .o and links with ncurses and pthread, plus `make run`, `make valgrind`, `make gdb`, `make install` |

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

For the network we played full games Mac to Mac, Alpine to Mac and on Ubuntu, quit in the middle of a game on each side, tried joining a wrong IP, and tried hosting while the port was already taken.

## Debugging

We compile with `-g` so GDB and Valgrind can show function names and line numbers.

**Valgrind** (memory errors and leaks):

```
valgrind --leak-check=full ./dotsandboxes < tests/tie.txt
valgrind --leak-check=full ./dotsandboxes < tests/vs_bot.txt
```

Both end with `All heap blocks were freed -- no leaks are possible` and `ERROR SUMMARY: 0 errors`.

For the network we ran a full hosted game under Valgrind on Ubuntu (`make valgrind`, choose 3) with the other player on another machine. `definitely lost` and `indirectly lost` are both 0. The "possibly lost" blocks all come from ncurses' `initscr`, which keeps its memory until the program ends; searching the report for `net.c` finds nothing.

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

**GDB on the threads** (attached to a game that is hosting):

```
sudo gdb -q -p $(pgrep -o dotsandboxes)
(gdb) info threads
(gdb) break net.c:156
(gdb) continue
(gdb) print m
(gdb) next
```

`info threads` shows 2 threads, the main one and `listen_thread`. After a move from the other computer, thread 2 stops at `pthread_mutex_lock`, `print m` shows the move, and stepping shows it added to the queue (tail 2 → 3).

In Sprint 1 we also used GDB on `board_draw_line` to check that a move like `0 0 0 1` gets stored as `hlines[0][0] = 1` and that the right boxes get checked.

<p align="center">
  <img src="screenshots/sprint2/05_valgrind_vs_bot.png" alt="Valgrind on the bot test" width="49%">
  <img src="screenshots/sprint2/07_gdb_bot_breakpoint.png" alt="GDB stopped in bot_choose_move" width="49%">
</p>
<p align="center">
  <img src="screenshots/sprint3/15_ubuntu_build_and_valgrind_summary.png" alt="Valgrind after a network game" width="49%">
  <img src="screenshots/sprint3/18_gdb_listen_thread_mutex_queue.png" alt="GDB in listen_thread at the mutex" width="49%">
</p>

## Bugs we found and fixed

| Problem | Fix |
|---|---|
| Sprint 1: `scanf` waited forever if someone typed fewer than 4 numbers (like `9999`) | read the whole line with `fgets`, then `sscanf`, so wrong input gets an error right away |
| All colors disappeared in the macOS Terminal | older macOS ncurses mixes the `bkgd()` color into every character, so we paint the background ourselves |
| On Alpine the game came up gray at boot | at boot the console doesn't say it has colors, so the game sets the terminal type to `linux` itself |
| Ubuntu build: undefined reference to `board_box_sides` | the function in `board.c` was never committed, we committed it |
| `git pull` on Alpine failed with a TLS error | lowered the VM's network packet size: `ip link set eth0 mtu 1400` |
| The bot didn't take boxes we left open for it | `gives_away_box` counted 3-sided boxes that were already there; now it compares before and after the line (171 → 200 wins out of 200) |
| Joining a wrong IP froze the game, even `q` didn't work | `connect` blocks; now the socket is non-blocking, we `poll` every 0.2 s, `q` cancels, 10 s limit |
| "Could not open the port" when hosting | another copy of the game (an old Valgrind run) still held port 5555; found it with `ss -ltnp` and closed it |
| Port 5000 was busy on the Mac | AirPlay uses it, so we picked 5555 |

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

To play a network game from Alpine, choose **Host a network game** and type the IP it shows on the other computer (`ip addr` on the second console shows it too).

## Sprints

Each sprint's final version is tagged: `sprint2` and `sprint3` (`git checkout sprint3`).
