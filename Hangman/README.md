# Hangman

The program thinks of a word and shows one blank for each letter and a hint. You guess letters. Every wrong letter
adds a part to the drawing of a gallows, and with the last part the round is lost.

The words come from a text file that everybody can write, so the game is also a way to practise vocabulary. A list of
195 English words with hints is built in.

![A round with three right and two wrong letters](doc/hangman.png)

## Build

The game is written in C++17 and needs CMake 3.16 or newer. The window and the sound use SFML 2.5 or 2.6; SFML 3 has a
different interface and is not supported. On Ubuntu 24.04:

```sh
sudo apt install g++ cmake libsfml-dev libgtest-dev
cmake -S . -B build
cmake --build build
./build/hangman
```

Without SFML everything except the window is built, and CMake says so. `libgtest-dev` is only needed for the tests.
Nothing is downloaded, and no files are needed at run time: letters, drawings, sounds and the word list are part of
the program.

`cmake --install build --prefix ~/.local` installs the program as `bin/hangman` and the word list, as a pattern for
your own, as `share/hangman/words.csv`.

## Keys

| Key | Effect |
|---|---|
| any letter | guess it; capitals and small letters are the same |
| Tab | type the whole word, Enter guesses it |
| F2 | show a hidden hint (`--no-hint`), costs one error |
| F3 | give up and see the word |
| Enter, Space | next word, after the end of a round |
| F4 | sound off and on |
| F11 | full screen on and off |
| F1 | help |
| Escape | leave; asks first if a round is running |

Letters and buttons can also be clicked. On the screen a right letter is a filled key, a wrong one is crossed out.

## Rules

- Blanks, hyphens, digits and other signs are visible from the beginning. In `T-shirt` there are six letters to guess.
- The base letter uncovers letters with accents: `i` is enough for the `ï` in `naïve`. With `--strict-accents` they
  have to be typed themselves. `ß æ ø đ ł` and similar letters are always letters of their own, and so are all
  Cyrillic letters.
- A letter or a whole word that was tried before costs nothing. A wrong word costs one error.
- For a guess of the whole word only the letters count: `tshirt` solves `T-shirt`.
- Six errors lose the round, or as many as `--errors` allows. A larger or smaller limit changes the drawing as well,
  so that it is always complete with the last error.
- A win gives 10 points for each different letter minus 5 for each error, but at least 10. `lantern` has six different
  letters, so with two errors it is worth 50 points.
- Every word of the list comes once before the first one is repeated. Words that you lost come early in the next
  pass, also after a new start of the program; `--no-repeat` switches this off.

## Options

The examples below call the installed program; without an installation it is `./build/hangman`.

| Option | Example | Meaning |
|---|---|---|
| `--words FILE` | `hangman --words kitchen.csv` | play with this list; `-` reads standard input |
| `--check FILE` | `hangman --check kitchen.csv` | check a list and stop |
| `--list-info` | `hangman --list-info` | describe the list that would be used and stop |
| `--category NAME` | `hangman --category animals` | only words of this category |
| `--min-length N` | `hangman --min-length 8` | only words with at least so many letters |
| `--max-length N` | `hangman --max-length 5` | only words with at most so many letters |
| `--errors N` | `hangman --errors 10` | allowed errors, 1 to 26, normally 6 |
| `--no-hint` | `hangman --no-hint` | hide the hint until F2 is pressed |
| `--strict-accents` | `hangman --strict-accents` | `é` and `e` are different letters |
| `--seed N` | `hangman --seed 42` | the same guesses meet the same words every time, on every computer |
| `--no-repeat` | `hangman --no-repeat` | do not bring lost words back early |
| `--terminal` | `hangman --terminal` | play with lines of text |
| `--auto-next SECONDS` | `hangman --auto-next 3` | start the next round without a key |
| `--mute` | `hangman --mute` | start without sound |
| `--no-save` | `hangman --no-save` | do not read or write statistics |
| `--help`, `--version` | `hangman --help` | |

`--words -` does not go together with `--terminal`, which reads the guesses from standard input. With `--seed` the words
that were lost in earlier games do not change the order.

Exit status: 0 for a normal end, 1 if there is no display or a file cannot be read or written, 2 for wrong use, 3 if
`--check` finds errors or a list has no usable word.

## In the terminal

`--terminal` follows the same rules with lines of text: one letter or the whole word per line, and the commands
`:hint`, `:giveup` and `:quit`. The input may also be a pipe:

```console
$ printf 'T-shirt,Light clothes\n' > shirt.csv
$ printf 't\ne\nshirt\ntshirt\n' | hangman --terminal --words shirt.csv --no-save
Hangman. Words: shirt.csv (1)
Type one letter or the whole word per line. Also: :hint, :giveup, :quit

Round 1, 6 letters
Hint:   Light clothes
Word:   _ - _ _ _ _ _
Errors: 0 of 6
"t" is in the word.
Word:   T - _ _ _ _ t
Errors: 0 of 6, letters: t
"e" is not in the word.
Word:   T - _ _ _ _ t
Errors: 1 of 6, letters: t e
"shirt" is not the word.
Word:   T - _ _ _ _ t
Errors: 2 of 6, letters: t e
"tshirt" is the word.
Word:   T - s h i r t
Errors: 2 of 6, letters: t e
You win! The word is "T-shirt": 40 points.

Round 2, 6 letters
Hint:   Light clothes
Word:   _ - _ _ _ _ _
Errors: 0 of 6

Rounds won: 1, lost: 0, best series: 1, points: 40
```

## Your own word list

A list is a text file in UTF-8 with one word per line. The part behind the first comma is the hint. This is a complete
list, `kitchen.csv`:

```
# kitchen words
Word,Hint,Category
kettle,Water gets hot in it,Things
Kettle,It whistles,Things
whisk,"For eggs, cream and patience",Things
1234,Not a word,Things
crème brûlée,A sweet dish with a hard crust,Dishes
spoon
```

- Empty lines and lines that begin with `#` are ignored.
- The heading `Word,Hint` may be left out. If it names a third column `Category`, the third field is the category, and
  a hint with a comma has to stand in quotation marks. Without that column a hint may contain commas as it is.
- In quotation marks, a doubled quotation mark stands for one.
- A word without a hint is allowed. Equal words are merged; if they have different hints, one of them is chosen each time.
- A word may have 40 characters, a hint 300.

`--check` tells what the program makes of it. Faulty lines are reported and skipped, here the one without a letter:

```console
$ hangman --check kitchen.csv
kitchen.csv:6: the word has no letter that can be guessed
List:         kitchen.csv
Words:        4
Categories:   2
  Things: 2
  Dishes: 1
Merged lines: 1
Faulty lines: 1
```

A list that you save as `~/.config/hangman/words.csv` (or `$XDG_CONFIG_HOME/hangman/words.csv`) is used instead of the
built-in one whenever `--words` is not given.

## Statistics

The number of won and lost rounds, the present and the best series of wins, the points, and the words that are still
to be learned are kept in `~/.local/share/hangman/statistics.txt`, or in `$XDG_DATA_HOME/hangman/`. The file is
replaced as a whole after every round. If it is damaged it is renamed, and counting starts again. Delete it to start
from zero.

## Tests

```sh
cd build
ctest --output-on-failure
```

The rules, the order of the words, the word lists, the statistics, the drawings, and the layout for several window
sizes are tested without a window. Other tests start the finished program with a pipe. One test plays two rounds in the
real window; it needs `xvfb` and `xdotool` and is skipped if they are missing.

## How it is made

`src/round.*` contains the rules of a round, `src/session.*` the sequence of rounds. `src/game_screen.*` decides what the
window shows and how it reacts to keys and clicks, `src/layout.*` calculates from measured text where everything stands,
and `src/canvas.*`, `src/letters.*` and `src/gallows.*` draw it into memory. `src/window_sfml.cpp` only passes events in
and pictures and sounds out, so everything else can be tested without a display.

## Limits

- Words can be guessed in alphabets with capitals and small letters: Latin, Greek, Cyrillic and others. Characters of
  other scripts are shown from the beginning like signs.
- Greek letters with the breathings of the old spelling, such as `ἀ`, are letters of their own, or signs if they have no
  capital; the base letter does not uncover them.
- The built-in letters cover Latin, Greek and Cyrillic. Any other character appears as a box.
- A list may have 100000 entries, 16 MB, and lines of 64 KB. What is beyond that is reported and ignored.
- Text is written from left to right only.
