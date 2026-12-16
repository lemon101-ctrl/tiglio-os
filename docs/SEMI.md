# Semi

Quick reference. The complete explanation, with examples and error messages, is the
[Tiglio Code manual](manual/en.md) ([italiano](manual/it.md)), also inside Tiglio Code with F12.

One command per line, `#` starts a comment. Variables are `a` to `z`, numbers are whole
numbers from 0 to 999999999, `'w'` is the code of a key. One operation per line. The
Italian words in the second column work the same.

| Command | Italian | What it does |
|---|---|---|
| `a = 5`, `a = b + 2` | | also `-` `*` `/` `%` |
| `print hello` | `scrivi` | text to the terminal |
| `show a` | `mostra` | number to the terminal |
| `if a < 3` ... `end` | `se` ... `fine` | compare with `<` `>` `=` `!=` |
| `repeat 5` ... `end` | `ripeti` | repeat |
| `forever` ... `end` | `sempre` | repeat until `quit` |
| `quit` | `esci` | end the program |
| `color 3` | `colore` | 1 white, 2 black, 3 red, 4 green, 5 blue, 6 yellow |
| `point x y` | `punto` | one dot |
| `rect x y w h` | `rettangolo` | filled rectangle |
| `clear` | `pulisci` | white screen |
| `number x y a` | `numero` | writes a number on the screen |
| `look c x y` | `guarda` | color of a dot into `c`, 0 outside the screen |
| `key k` | `tasto` | last key pressed into `k`, 0 if none |
| `wait 10` | `aspetta` | pause, in hundredths of a second |
| `random r 6` | `caso` | number from 0 to 5 into `r` |

The screen is 96 by 60 dots. What you draw appears at `wait`, `key` or the end of the
program. To go below zero write `u = 0 - 1`. A program file holds 2 KB.
