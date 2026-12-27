<h1 align="center">GenXPassword</h1>

<p align="center">
  <img src="https://img.shields.io/badge/Windows-0078d7?style=for-the-badge&logo=windows&logoColor=ffffff" alt="Windows">
  <img src="https://img.shields.io/badge/mac%20OS-313131?style=for-the-badge&logo=macos&logoColor=d7d7d7" alt="macOS">
  <img src="https://img.shields.io/badge/Linux-ffffff?style=for-the-badge&logo=linux&logoColor=000000" alt="Linux">
  <br>
</p>

<p align="center"><i>Shuffled random and customizable password generator.</i></p>


<div align="center">
  
  <img alt="light" width="350" src="./screenshots/1.png"> <img alt="dark" width="350" src="./screenshots/2.png">
</div>

 
## Features
* A graphical program (`GenXPassword`) and a command line program (`genxpass`) on top of the same library.
* Uses the cryptographic random generator of the operating system, without the bias of `random % n`.
* Generates passwords of variable length, from 1 to 512 characters, with at least one character of every selected kind.
* Generates passphrases from a built-in list of 2048 words or, on the command line, from your own list.
* Support for custom characters (any Unicode text) and for leaving out look-alikes such as `0` and `O`.
* Shows the exact entropy instead of guessing the strength from the look of a password.
* Takes a copied password out of the clipboard again after 10, 30 or 60 seconds, unless something else has been copied.
* Support for languages: Arabic, English, French, Japanese, Spanish. Languages and themes change without a restart.
* TrayIcon Available
* Modular source code
* Cross-Platform
  - Windows, MacOS and Linux. See [Limits](#limits) for what has been tested.

<div  align="center" >
  <img alt="languages" width="250" src="./screenshots/languages.png">
</div>

## Requirements
* A C++17 compiler and CMake 3.16 or qmake
* Qt 6 or Qt 5.15 for the graphical program, with its SVG plugin for the icons. The command line program needs no Qt.

On Debian and Ubuntu: `apt install g++ cmake qt6-base-dev libqt6svg6`, and `libgtest-dev` for the tests. CMake
downloads GoogleTest if it is not installed.

## Usage & build

```bash
cmake -S . -B build
cmake --build build
./build/bin/GenXPassword
./build/bin/genxpass
```

Without Qt, CMake says so and only builds `genxpass`. `-DGENX_BUILD_GUI=OFF`, `-DGENX_BUILD_CLI=OFF` and
`-DBUILD_TESTING=OFF` leave parts out. If both Qt versions are installed, Qt 6 is used, unless
`-DCMAKE_DISABLE_FIND_PACKAGE_Qt6=ON` is given. On macOS the graphical program is `build/bin/GenXPassword.app`.

The graphical program can still be built with qmake. On Debian and Ubuntu, the qmake of Qt 6 is called `qmake6`:

```bash
qmake
make
./build/bin/GenXPassword
```

## Command line

```console
$ genxpass
_-bUZcg%NFw9:cdi/0`T[KA63z-{6X+|
$ genxpass --length 20 --count 3 --entropy
entropy: 130.9 bits (very strong), 20 characters out of 94
J=`hqkC[1&=54hT"w{1?
d|:6dhN9*.?JxE@"}C73
2/0/x'!8{W+i`LNrS3e=
$ genxpass --digits --length 6
060432
$ genxpass --no-symbols --no-ambiguous --length 16
fnLscTKz73YbU4Xb
$ genxpass --lower --add äöüß --remove xyz --length 24
äcqgicükrpßümmvläümharha
$ genxpass --words 7 --entropy
entropy: 77.0 bits (strong), 7 words out of 2048
railway-perfume-gravy-caribou-voice-always-scroll
$ genxpass --words 4 --separator .
shark.pebble.comet.sesame
$ genxpass --length 3
genxpass: 3 characters cannot hold one of each of the 4 selected kinds
```

Only passwords go to standard output, one per line. The entropy, notes and errors go to standard error. The exit status
is 0 for success, 1 if there is no randomness or a file cannot be read or written, and 2 for wrong usage or an
impossible request. `genxpass --help` lists all options.

`--digits`, `--symbols`, `--lower` and `--upper` select only the kinds named, `--no-digits` and so on leave a kind out.
Characters in `--add` are used even with `--no-ambiguous`, and `--remove` wins over everything else.

`--wordlist FILE` takes a UTF-8 file with one word per line or with dice numbers in front, such as `11111 abacus`.
Repeated words count once. A word with an invisible character, such as a soft
hyphen, is refused, because it looks like the word without it. `--separator` refuses the same characters as `--add`, so
that the passphrase can be typed the way it looks.

## Graphical program

| Shortcut | |
| --- | --- |
| Ctrl+N | New password |
| Ctrl+C | Copy it |
| Ctrl+X | Copy it and empty the field |
| Ctrl+Q | Quit |

In a text field with selected text, Ctrl+C and Ctrl+X take that text, as everywhere.

If the desktop has a system tray, closing the window only hides it, and the menu of the tray icon has
"New+Copy Password". Should the tray go away, the window comes back.

The password can only be copied as a whole, with the button, the shortcuts or the menus. Selecting it with the mouse is
switched off, because Linux desktops copy selected text to a second clipboard, and nothing would clear that one.

"Clear Clipboard After" in the menu sets the delay. Quitting the program clears the clipboard as well, if the password is
still there. With "Never", the program does neither.

The settings are kept in `Settings.ini` in the configuration folder of the user
(`~/.config/ibra-kdbra/GenXPassword` on Linux). The password is never saved. For portable use, copy
[config/Settings.ini](config/Settings.ini) into a folder `config` next to the program, and it keeps its settings there.
If you edit the file by hand, save it as UTF-8.

## How it works

**Randomness.** `core/random.cpp` asks `getrandom()` on Linux, `arc4random_buf()` on macOS and the BSDs and
`BCryptGenRandom()` on Windows. If that fails, there is an error and no password. There is no fallback to something
weaker.

**No modulo bias.** `random byte % 94` makes 68 of the 94 characters come up 3 times in 256 and the other 26 only twice.
Instead, a number is drawn with just as many bits as needed and drawn again if it is too big.

**One of every kind.** Putting in one digit, one symbol and so on, filling up and shuffling makes some passwords more
likely than others. Take the letter `a` and the digits `0` and `1` with four characters: `0aaa` then comes up 3 times
for every 4 times of `01aa`. Here, the number of ways to finish the password is counted first, for every number of
characters left and every set of kinds still missing. Each step then chooses "one of the missing kinds" or "any other
character" in proportion to these numbers. That way every password that meets the conditions is exactly as likely as any
other. `core/password.h` has the formula.

**Entropy.** The same count gives the exact number of possible passwords, and the entropy is its base 2 logarithm. The
guarantee costs a little of it, mostly in short passwords:

| Command | Entropy | With `--no-guarantee` |
| --- | --- | --- |
| `genxpass --length 4` | 22.3 bits | 26.2 bits |
| `genxpass --length 8` | 51.3 bits | 52.4 bits |
| `genxpass --length 32` | 209.7 bits | 209.7 bits |
| `genxpass --words 6` | 77.5 bits | |

A passphrase has words × log2(size of the list) bits. If words can run into each other, as "in" + "put" and "input"
with an empty separator, that is only an upper limit, and the program says so.

Below 50 bits the strength is called weak, below 75 fair, below 100 strong, and very strong from there on. With 10^12
guesses per second, trying everything takes 19 minutes for 50 bits, 1200 years for 75 bits and 4 × 10^10 years for 100
bits.

**Memory.** The library keeps passwords and random bytes in buffers that are overwritten before they are released.

## Installation
Build the program first, then run the script for your operating system. It can be started from any folder. `uninstall`
as argument removes the program again.

### Unix like systems

On Arch Linux and its relatives:
```bash
sudo ./install_scripts/install.sh
```
On Debian, Ubuntu and their relatives:
```bash
sudo ./install_scripts/install_debian.sh
```
Both install to `/opt/GenXPassword`, with links in `/usr/local/bin`, a menu entry and icons, and add the SVG plugin of
Qt if it is missing. Elsewhere, or for packages, use `cmake --install build --prefix /usr/local`.

### Windows

```bat
windeployqt win_build\bin\GenXPassword.exe
makensis install_scripts\installer_win.nsi
```
This makes `install_scripts\GenXPasswordInstaller.exe` with [NSIS](https://nsis.sourceforge.io). The paths are those of
a qmake build. After a build with CMake, use its folder in the first command and add
`-DAPP_FILES=<full path of the folder>` to the second, in front of the script.

### MacOS

```bash
./install_scripts/install_macos.sh
```

## Tests

```bash
ctest --test-dir build --output-on-failure
```

With CMake older than 3.20, run `ctest --output-on-failure` in the folder `build` instead.

They use a reproducible source of bytes, so that they give the same result every time, and cover among other things:

* every value of one and two random bytes, to show that choices are exactly uniform for many ranges, and a chi-square
  test that `random % n` fails;
* all ways to generate short passwords, adding up exact fractions: every allowed password has the same probability, and
  their number is the one the entropy is made from;
* `genxpass` as a process: output, exit status, a full disk and a `getrandom()` that fails;
* the graphical program without a screen: options, shortcuts, clipboard, settings and complete translations;
* the installation scripts for Linux, in an empty folder.

## Translations

The texts are in `i18n/*.ts`. After changing them or the program, run these two tools of Qt (package
`qttools5-dev-tools` on Debian and Ubuntu):

```bash
lupdate -locations none GenXPassword.pro
lrelease GenXPassword.pro
```

## Limits
* Tested on Ubuntu 24.04 with GCC 13, Clang 18, Qt 6.4 and Qt 5.15, under X11 and not under Wayland. For Windows, only
  `genxpass`, its tests and the installer were tried, with Wine. The graphical program was not tried on Windows, and
  nothing was tried on macOS. The installation script for macOS only ran with stand-ins for the tools of macOS.
* Qt makes copies of the text it shows and copies, and they cannot be overwritten. The same goes for the clipboard, the
  terminal and memory that the system swaps out.
* Programs that record the clipboard are asked to skip passwords, but only some of them listen. On macOS they are not
  asked.
* The entropy only says how many passwords are possible. It is not valid for a password that was changed or picked by
  hand from several.
* A character is one Unicode code point. Those that merge with the one before them, such as combining accents and the
  vowel signs of Arabic and Hindi, are refused, so letters that need them cannot be added.
* A word list may spell the same word in two ways that look alike, for example with "é" as one character and as "e" plus
  an accent. These count as two words.
* If letters of a script that is written from right to left are added, the characters are not shown in the order in which
  they have to be typed. Copying the password works.

## Changes from version 2.0.0
* Every selected kind now appears in every password, so the length has to be at least the number of kinds.
* The settings moved from the folder of the program to the one of the user. `config/Settings.ini` next to the program is
  still used where it exists and can be written.
* The first start has all four kinds switched on, with 32 characters.
* Passphrases are made of 7 words from a new list of 2048 words, 77 bits together.

## Icons
`python3 icons/draw_icons.py` draws the icons and the logo as SVG files.
