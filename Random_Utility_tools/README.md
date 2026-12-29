# Random Utility tools

Converters for FM instruments from the time of the first sound cards, and for the lists of patches that belong to them. They are for
people who write music for old sound chips, work on emulators and MIDI drivers, or keep old collections alive.

| Tool | From | To | Example |
|---|---|---|---|
| `bnk2mml` | AdLib bank `.BNK` | text for the music languages of VGMCK and SiON | `bnk2mml demo.bnk demo.txt --to sion-opm` |
| `bnk2opl` | the same | bank for OPL3 MIDI drivers of Windows, `.OP3`, or a C header | `bnk2opl demo.bnk demo.op3` |
| `bnk2sbi` | the same | one Sound Blaster file `.SBI` for each instrument | `bnk2sbi demo.bnk` |
| `ibk2mml` `ibk2opl` `ibk2sbi` | Creative bank `.IBK` | as above | `ibk2opl demo.ibk demo.h --header` |
| `csvtowjini` | table of patch names `.csv` | list of patches for a MIDI sequencer, in INI form | `csvtowjini demo.csv -o patches.ini` |
| `opndumper` | instruments cut out of a PC-98 sound driver | text for the synthesiser FMMIDI, and `.OPM` for the plug-in VOPM | `opndumper demo.bin --opm demo.opm` |
| `fmdemo` | | small examples, to try the others | `fmdemo bnk demo.bnk` |

An instrument sounds the same after the conversion as far as the target allows, and the tools say what they could not carry over. They
do not play anything.

## Build

You need CMake 3.16 and a compiler for C++17. The tools use nothing but the standard library. The tests need GoogleTest, which is
downloaded if it is not installed, and Python 3.9. On Ubuntu 24.04:

```sh
sudo apt install cmake g++ libgtest-dev python3
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
sudo cmake --install build
```

`-DBUILD_TESTING=OFF` leaves out the tests, and `-DSANITIZE=address,undefined` builds with the checks of GCC and Clang.

## A first look

`fmdemo` writes a bank with nine instruments, so you can try everything without old files:

```console
$ fmdemo bnk demo.bnk
$ bnk2mml demo.bnk --list
   No  Name       In use  Kind
    0  DEMO       yes     melodic
    1  FLUTE      yes     melodic
    2  BELL       yes     melodic
    3  ORGAN      yes     melodic
    4             no      melodic
    5  BASS       yes     melodic
    6  PLUCK      yes     melodic
    7  KICK       yes     bass drum
    8  SNARE      yes     snare
    9  HIHAT      yes     hi-hat
$ bnk2mml demo.bnk demo.txt --to sion-opm --melodic-only
bnk2mml: 3 instruments use waveforms that OPM does not have; sine is used (0 "DEMO", 5 "BASS", 6 "PLUCK")
bnk2mml: 1 instrument uses vibrato, which #OPM@ has no place for; it is lost (1 "FLUTE")
bnk2mml: 2 instruments get quieter with higher notes (KSL), which OPM cannot do; it is lost (2 "BELL", 6 "PLUCK")
```

The three lines are warnings. The file is written, and now you know which instruments to listen to.

## What all tools have in common

- `--help` shows all options. They may stand in front of and behind the file names, and `--` ends them.
- `-` is the standard input or output, where one file is read or written.
- `-q` turns off the warnings, `--strict` makes them an error, `-v` shows a summary.
- An output file appears complete or not at all. After an error or an interruption, an existing file is unchanged. `--no-clobber` does not
  replace existing files.
- A file of more than 64 MiB is refused.
- Exit status: 0 done, 1 a file is wrong or cannot be read or written, 2 wrong use, 3 only with `--strict`: something would be lost.

## Tools for banks

The three tools for `.BNK` and the three for `.IBK` choose the instruments in the same way:

| Option | |
|---|---|
| `--list` | show the instruments of the bank, nothing else |
| `--select LIST` | numbers, ranges and names, like `0-15,40,flute` |
| `--all` | also the records that a `.BNK` marks as free |
| `--melodic-only` | leave out percussive instruments |
| `--first NUMBER` | number of the first instrument in the output |

A `.BNK` often has free records, which hold no useful sound. They are left out unless you want them. Banks of some games have the
version 0.0 and use these marks in another way; all of their records are converted, and a line says so.

The numbers in the list count all records from 0, and so do the names of `.SBI` files. In a text or a C header the instruments are numbered
one after the other, from `--first` on.

### bnk2mml, ibk2mml

`bnk2mml BNK [TEXT [MODE]]`. The mode is a number or a word, also as `--to MODE`; without one it is 1.

| Mode | | |
|---|---|---|
| 1 | `vgmck-opl2` | VGMCK, chip YM3812 (OPL2) |
| 2 | `vgmck-opl3` | VGMCK, chip YMF262 (OPL3) |
| 3 | `sion-opl` | SiON, `#OPL@` |
| 4 | `sion-opn` | SiON, `#OPN@` |
| 5 | `sion-opm` | SiON, `#OPM@` |
| 6 | `sion-opx` | SiON, `#OPX@` |
| 7 | `sion-ma3` | SiON, `#MA@` |

```console
$ bnk2mml demo.bnk --select demo --to vgmck-opl3
#TITLE-E Patches from demo.bnk
#EX-OPL3 ABCDEFGHIJKLMNOPQR

@x0 = { ; DEMO
  $A1 $10 $F2 $37 $02
  $01 $00 $F2 $37 $00
  $05
}
$ bnk2mml demo.bnk --select flute --to sion-opl
bnk2mml: 1 instrument uses vibrato, which #OPL@ has no place for; it is lost (1 "FLUTE")
#TITLE{Patches from demo.bnk};

#OPL@0{0 2 // FLUTE
  00 06 04 06 01 02 30 00 00 02 00
  00 08 04 07 01 01 04 00 00 01 00
};
```

SiON numbers instruments from 0 to 255, and the tools use the same limit for VGMCK. If there are more, choose some with `--select`, or let
`--split` write several files: `song.txt` becomes `song-1.txt`, `song-2.txt` and so on.

For OPL2 and OPL3 all values are carried over as they are. The other chips work in a different way:

| | OPN, OPM, OPX | MA3 |
|---|---|---|
| attack, decay | times 2, because the scale is twice as long; attack 15 becomes 31 | the same |
| level that is not held | gets a sustain rate of twice the release rate | gets the release rate as its sustain rate |
| total level, sustain level, release | the same | the same |
| faster envelopes for higher notes (KSR) | rate scaling 2 | the same |
| quieter higher notes (KSL) | lost | the same |
| multiplier | 11 becomes 10, 13 becomes 12, 14 becomes 15, which is what an OPL chip plays | the same |
| waveform | OPN and OPM: only sine. OPX: the same | the same |
| tremolo | amplitude modulation 1 | amplitude modulation 1 |

Also lost: vibrato in all definitions for SiON, waveforms 4 to 7 for OPL2 (the two lower bits are used), and the transposition and the fixed
note of an `.IBK`. In SiON, tremolo is only heard where the music uses the command `ma`. Snare, tom, cymbal and hi-hat use one operator in
the rhythm mode of an OPL chip and have no real counterpart; they are written like melodic instruments, with a warning.

The name of an instrument stands in a comment. `{`, `}` and `;` in it become `_`, so that it cannot end the definition.

### bnk2opl, ibk2opl

`bnk2opl BNK OUTPUT` writes 28 bytes for each instrument: the registers of modulator and carrier, room for a second pair, and the register
for feedback and connection with both speakers on. With `--header` (or `-header`) the same data comes as C source with the
arrays `gbPercMap` and `glpPatch`. The program that includes it defines the types `BYTE`, `BCODE` and `patchStruct`.

```console
$ bnk2opl demo.bnk demo.op3 --select 0-3 -v
bnk2opl: 10 records, 9 in use, 4 converted, 6 skipped
$ wc -c < demo.op3
112
$ fmdemo ibk demo.ibk
$ ibk2opl demo.ibk demo.h --header --select demo,kick
$ sed -n '4,7p;24,32p' demo.h
BYTE BCODE gbPercMap[128][2] =
{
    {  0,  0}, {  1, 36}, {  2,  0}, {  3,  0}, {  4,  0}, {  5,  0}, {  6,  0}, {  7,  0},
    {  8,  0}, {  9,  0}, { 10,  0}, { 11,  0}, { 12,  0}, { 13,  0}, { 14,  0}, { 15,  0},
patchStruct glpPatch[] =
{
    /* 0 DEMO */
    { 0xa1, 0x10, 0xf2, 0x37, 0x02, 0x01, 0x00, 0xf2, 0x37, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x3a, 0x00, 0x02, 0x00 },
    /* 1 KICK */
    { 0x00, 0x06, 0xf8, 0x98, 0x00, 0x01, 0x00, 0xf6, 0xf8, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x3a, 0x00, 0x02, 0x00 }
};
```

Lost are the number of the percussion voice, the transposition, and in `.OP3` the fixed note. `.OP3` has no names either; there is no warning
about that, because it is the same for every bank.

### bnk2sbi, ibk2sbi

`bnk2sbi BNK [DIRECTORY]` writes the files next to the bank or into a directory that exists. `--by-name` gives them their names;
characters that Linux, macOS or Windows do not allow become `_`.

```console
$ bnk2sbi demo.bnk --select 0,5-9
$ ls demo.bnk_*
demo.bnk_0.sbi
demo.bnk_5.sbi
demo.bnk_6.sbi
demo.bnk_7.sbi
demo.bnk_8.sbi
demo.bnk_9.sbi
$ mkdir sounds
$ bnk2sbi demo.bnk sounds --by-name --melodic-only
$ ls sounds
000-DEMO.sbi
001-FLUTE.sbi
002-BELL.sbi
003-ORGAN.sbi
005-BASS.sbi
006-PLUCK.sbi
```

Each file has 52 bytes. A percussive instrument keeps its voice, transposition and fixed note. In a melodic one these places are zero, because
programs recognise percussion by them; so a transposition is lost there.

## csvtowjini

`csvtowjini CSV [-o FILE]` reads a table with the columns type, bank, number, name, MSB, LSB, PC, category:

```console
$ fmdemo csv demo.csv
$ cat demo.csv
Type,Bank,Number,Name,MSB,LSB,PC,Category
Keys,Room,1,Felt Piano,87,0,1,Piano
Keys,Room,2,"Clavi, muted",87,1,8,Clavi
Keys,Room,3,Glass Organ,87,0,17,Organ
Beats,Room,1,Small Kit,86,0,1,Kit
$ csvtowjini demo.csv -o patches.ini -v
csvtowjini: 4 lines used, 0 left out, 2 sets, 3 banks, 4 patches
$ sed -n '1,13p;20,23p' patches.ini

[List of Patch Sets]
NumSets=2
Set1=General MIDI Level 2 Keys:Room
Set2=General MIDI Level 2 Beats:Room

[General MIDI Level 2 Keys:Room]
Type=Banks
Method=CC32
Default=0/87
Bank0/87=Keys: Room Bank 0/87
Bank1/87=Keys: Room Bank 1/87

[Keys: Room Bank 0/87]
Type=Patches
1=Felt Piano
17=Glass Organ
```

- If the first line holds the names of the columns, their order is free and only Type, Bank, Name, MSB, LSB and PC are necessary.
  Without such a line there have to be all eight columns in the order above.
- Rows with the same type and bank belong together, wherever they are. The first bank of a set is its default. If a program number appears
  twice, the later name counts, with a warning.
- MSB and LSB go from 0 to 127, PC from 0 to 128, because some lists count from 1.
- A line that cannot be used is an error with its number; `--skip-bad` leaves such lines out. A quotation mark without an end is always an
  error, because nobody knows where its line ends.
- `--prefix TEXT` replaces the words "General MIDI Level 2".
- The table is UTF-8. `--encoding NAME` reads `utf-16`, `latin-1`, `windows-1252` and `cp437`, and on Linux also the other encodings
  that the system knows, like `shift_jis`.
- In the names of sets and banks `[`, `]` and `=` become `(`, `)` and `-`, and line breaks become blanks. If two names would be the same,
  also when capital letters do not count, the second one gets a number: `(2)`.

The columns number and category do not appear in the list.

## opndumper

The driver for OPN sound boards in Windows 95 and 98 for the PC-98 contains 128 instruments with 64 bytes each. They belong to the
manufacturer and are not included here. If you have the driver, cut the 8192 bytes out with a hex editor, or give the position of the first
instrument with `--offset`, for example `--offset 0x1A40`; `--count` sets how many there are.

```console
$ fmdemo pc98 demo.bin
$ opndumper demo.bin --fmmidi demo-fmmidi.txt --opm demo.opm -q
$ head -n 6 demo-fmmidi.txt
@0
4 5 0
31 11 3 6 2 28 0 1 3 0
31 8 5 7 3 0 0 1 0 0
31 12 4 6 4 36 0 7 7 0
31 9 5 7 3 4 0 1 0 0
$ tail -n 7 demo.opm
@:2 Instrument 2
LFO: 0 0 0 0 0
CH: 64 3 4 1 0 24 0
M1: 31 14 2 8 5 22 0 0 0 0 0
C1: 31 10 3 9 4 0 1 1 0 0 128
M2: 0 0 0 0 0 0 0 0 0 0 0
C2: 0 0 0 0 0 0 0 0 0 0 0
```

Without `--fmmidi`, `--opm` and `--list` the file `programs.txt` for FMMIDI is written into the current directory. `--list` prints a table
to read. `--crlf` ends the lines of the `.OPM` file like Windows does. `.OPM` holds 128 instruments.

Lost in the text for FMMIDI: all settings of the LFO except its waveform. An operator that is switched off gets the total level 127, because
there is no switch. Lost in `.OPM`: the delay of the LFO, and the different sensitivities of the operators for the amplitude, of which the
largest is used for all. Settings of the LFO above the ranges of the format get its largest value.

For the detune of an operator the lowest 3 bits of its byte are used, for the sensitivity for the amplitude the lowest 2, as in the registers of
the chip. No description of the driver says so; if other bits are set, there is a warning.

## Use it in a program

The instruments and the file formats are a library, `FmPatches`, which `cmake --install` installs, too:

```cmake
find_package(FmPatches 1.0 REQUIRED)
target_link_libraries(your_program PRIVATE FmPatches::fmpatches)
```

```cpp
#include <formats/banks.hpp>

fm::Report report; // collects the warnings
for (const fm::Instrument& instrument : fm::readBnk(bytes, report).instruments)
    if (instrument.used) std::cout << instrument.name << " is " << 0.75 * instrument.carrier.totalLevel << " dB below the maximum\n";
```

The complete program is in [tests/consumer](tests/consumer). The library also writes `.BNK` and `.IBK`.

## Formats and what has been checked

| Format | Description |
|---|---|
| `.BNK`, `.IBK`, `.SBI` | ModdingWiki: [AdLib bank](https://moddingwiki.shikadi.net/wiki/AdLib_Instrument_Bank_Format), [Creative bank](https://moddingwiki.shikadi.net/wiki/IBK_Format), [Sound Blaster instrument](https://moddingwiki.shikadi.net/wiki/SBI_Format), [registers of the OPL chips](https://moddingwiki.shikadi.net/wiki/OPL_chip) |
| VGMCK | [sound chip specifications](https://github.com/chiptunecafe/VGMCK_Arch/wiki/Sound-chip-specifications) in the wiki of its archive |
| SiON | [MML reference manual](https://keim.github.io/SiON/mmlref/sion_mml_reference_e.html) |
| FMMIDI | [the program](http://milkpot.sakura.ne.jp/fmmidi/) with its own `programs.txt` |
| VOPM | [VOPMex](http://picopicose.com/software.html), which continues it; there is no public description of `.OPM` that could be linked here |

- **Compared with these descriptions:** the layout of `.BNK`, `.IBK` and `.SBI`, the order of the values for VGMCK and SiON, and the
  arrangement of the lines and columns in `programs.txt`.
- **Not compared with an official description:** `.OP3`, the C header, `.OPM`, the list of patches, and the data of the PC-98 driver.
- **Not tried:** real banks from old programs, a real PC-98 driver, and loading the results into VGMCK, SiON, FMMIDI, VOPM, a sequencer or a
  Windows driver. If you do that, listen to a few instruments first.
- **Tested** on Ubuntu 24.04 with GCC 13 and Clang 18. The source has parts for Windows and macOS, which were not run there.

## Tests

`ctest` compares every value of every byte of an instrument with a second calculation, reads the results back, and feeds thousands of damaged and
random files to the readers. It also tries a full disk, missing permissions and long paths, compiles the C header, and runs all
commands of this page.

`tests/check_all.sh` does this with GCC and Clang, with and without optimisation, with AddressSanitizer, UndefinedBehaviorSanitizer and
MemorySanitizer, compares the results of all builds, and uses the installed library in a program of its own.

| Directory | Content |
|---|---|
| `src/model` | an instrument, warnings, encodings, the examples |
| `src/formats` | readers and writers |
| `src/tools` | command line and files |
