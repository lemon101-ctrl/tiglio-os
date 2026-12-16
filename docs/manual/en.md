# Tiglio Code manual

Tiglio Code is the development environment of Tiglio OS. This manual covers everything: how the app is laid out, the **Semi** language line by line, how your program becomes machine code, JavaScript, the errors and how to fix them. There are no levels or lessons: it is a reference to open when you need it, like the manual of any real language.

Use the index on the left to jump to a chapter. The mouse wheel scrolls the text. **F12** or the **Manual** button opens and closes this page.

## 1. The app at a glance

The Tiglio Code window has six parts.

- **Toolbar**, at the top: Run, Stop, Save, Open and Manual.
- **Explorer**, on the left: the folders and files of your project. It starts at the `Projects` folder. A click on a folder opens or closes it, a click on a file opens it in a tab.
- **Tabs**: every open file has one. The gold dot means there are changes not saved yet. The X closes the tab (and saves).
- **Editor**: the text with line numbers, syntax colours, the cursor line highlighted and completion.
- **Bottom panel**: OUTPUT (what the program writes), PROBLEMS (errors found while you type) and the 96 × 60 screen of Semi programs.
- **Status bar**, in purple: the file's language, the cursor's line and column, whether the file is saved and where it lives.

### Saving

Ctrl+S saves at once. Tiglio Code also saves by itself: a second and a half after you stop typing, when you run a program, when you close a tab or shut the computer down. Files live on the data disk, in the folder shown in the status bar: you also find them in Tiglio Files and in the Terminal (`ls Progetti`).

### Making files and folders

The **+** in the Explorer makes a new file, the folder icon makes a folder. The new item goes in the folder selected in the tree (or in `Projects`). The extension sets the language:

- `.semi` is a Semi program;
- `.js` is JavaScript;
- anything else (`.txt`, `.md`...) is plain text.

If you type a name without an extension, Tiglio Code adds `.semi`.

### Keyboard shortcuts

- **F9** runs the open file.
- **Esc** stops the running program, or closes the suggestions.
- **Ctrl+S** saves, **Ctrl+O** opens a file, **Ctrl+N** makes a file.
- **Ctrl+Space** shows suggestions even before you type.
- **Tab** or **Enter** accept the chosen suggestion, the up and down arrows choose.
- **Ctrl+Z** undoes, **Ctrl+A** selects everything.
- **Ctrl+C**, **Ctrl+X**, **Ctrl+V** copy, cut and paste. With nothing selected they copy the whole file.
- **Shift + arrows** select. Dragging with the mouse selects too.
- **Home** goes to the start of the line's text (pressed again, to the real start), **End** to the end.
- **Page Up** and **Page Down** scroll by one screen.
- **F12** opens the manual.

### Completion

As you type, Tiglio Code offers the words that can finish the one you are writing: the language's commands, each with a short explanation, and the words you already used in the file. The small coloured square tells where a suggestion comes from: purple for Semi, blue for JavaScript, grey for words from your file.

### Problems while you type

For `.semi` files, Tiglio Code quietly compiles the program whenever you pause. If there is an error, the line gets a red dot and an underline, and the PROBLEMS panel says what is wrong. A click on the problem moves the cursor to that line. You see errors before you even press Run.

## 2. Your first program

Make a file with the **+**, name it `hello.semi` and write:

    print Hello, world!

Press **F9**. `Hello, world!` appears in the OUTPUT. You have just written, compiled and run a real program: Tiglio Code turned that line into x86-64 instructions and the processor ran them in user mode, apart from the rest of the system.

Now try drawing:

    clear
    color 3
    rect 10 10 30 20

The screen at the bottom right shows a red rectangle. Lines run one after another, from top to bottom.

## 3. What a Semi program looks like

Semi is a small language meant to be read aloud. The rules are few and always the same.

- **One command per line.** The first word says what to do, the others are its values.
- **Words are separated by spaces.** One or more, it does not matter. Spaces at the start of a line do not count: they only make the program readable (see blocks).
- **A line that starts with `#` is a comment**: the computer skips it. Use it to explain what the program does.
- **Empty lines are fine.**
- **Every command has an English and an Italian name.** `repeat` and `ripeti` are the same command; you can even mix them. This manual uses English, with the Italian name in brackets.

An example with comments:

    # draws a flag
    clear
    color 4
    rect 10 10 20 30
    color 1
    rect 30 10 20 30
    color 3
    rect 50 10 20 30

Careful: a comment must be on a line of its own. After `print`, the rest of the line is written as it is, `#` included.

## 4. Numbers and variables

### Variables

Variables are the 26 lowercase letters, `a` to `z`. Each holds a whole number and starts at 0. There is nothing to declare: just use them.

    a = 5
    b = a
    show b

`show` (mostra) writes the number held by a variable to the OUTPUT, so `5` appears here.

### Operations

A calculation line always has this shape:

    variable = value
    variable = value operation value

A value is a number or a variable. The operations are:

- `+` addition: `a = b + 2`
- `-` subtraction: `a = a - 1`
- `*` multiplication: `c = a * b`
- `/` whole division: `7 / 2` is `3`, the fraction is dropped
- `%` remainder: `7 % 2` is `1`

There is **one operation per line**. To compute `a + b * 2` split it in two lines:

    t = b * 2
    a = a + t

The spaces around `=` and the operation are required: `a=1` does not work, `a = 1` does.

### Numbers

- Numbers are written with digits only, up to 9 digits: `0` to `999999999`.
- Calculations use 64-bit whole numbers, so results can grow much bigger.
- A negative number cannot be written directly. For -1 write `u = 0 - 1`. From then on `u` is -1 and works in every calculation and comparison.
- There are no decimal numbers. To work with decimals, multiply: for 2.5 use 25 and remember it is in tenths.
- Dividing by zero stops the program with a CPU error, shown in the OUTPUT.

### Key codes

A letter between single quotes, like `'w'`, gives the code of that key (119 for `w`). It is used with `key`:

    if k = 'w'
    y = y - 1
    end

## 5. Writing to the output

### print (scrivi)

    print Good morning everyone

`print` copies everything after it on the line to the OUTPUT, as it is, up to 60 characters. No quotes are needed: if you add them, they are printed too. A program can hold at most 24 `print` commands.

### show (mostra)

    show a

`show` writes the value of a variable or a number. To write text and a number use two lines:

    print Score:
    show p

## 6. Deciding: if ... end

An `if` (se) block runs the lines inside it **only when** the comparison is true. The block ends with `end` (fine).

    if a > 10
    print a is big
    end

The comparison is always `value sign value`, with spaces:

- `<` less than: `if a < b`
- `>` greater than: `if a > 3`
- `=` equal: `if k = 'q'`
- `!=` not equal: `if c != 1`

For "less than or equal" use the next number: `a <= 5` becomes `if a < 6`.

### Nesting blocks

Blocks can go inside blocks, up to 8 levels. Indenting lines with spaces helps reading (Tiglio Code does it for you when you press Enter after `if`, `repeat` and `forever`):

    if a > 0
        if b > 0
            print both positive
        end
    end

### What about "else"?

Semi has no `else`. Use two blocks with opposite comparisons:

    if v > 9
        print you won
    end
    if v < 10
        print try again
    end

Watch out if the first block changes the compared variable: then save the result in another variable first.

## 7. Repeating

### repeat (ripeti)

    repeat 5
        print hello
    end

Runs the block the given number of times. The number can be a variable: `repeat n`. If it is 0 or less, the block is skipped. The count is decided at the start: changing `n` inside the block does not change how many times it repeats.

Semi has no automatic counter variable: if you need one, use your own.

    i = 0
    repeat 10
        show i
        i = i + 1
    end

### forever (sempre)

    forever
        key k
        if k = 'q'
            quit
        end
    end

Repeats forever. You leave with `quit`, or by pressing **Esc**, which stops the program. `forever` is the heart of every game: read keys, move, draw, wait, start again.

### quit (esci)

Stops the program at once, wherever it is.

### Loops inside loops

    y = 0
    repeat 6
        x = 0
        repeat 8
            color 3
            rect x y 10 8
            x = x + 12
        end
        y = y + 10
    end

## 8. The screen

### Coordinates

The program screen is **96** dots wide and **60** tall. Dot `0 0` is at the top left; `x` grows to the right, `y` downwards. The last dot at the bottom right is `95 59`. Anything outside the screen is simply cut off: drawing outside is not an error.

### Colours

`color N` (colore) picks the colour for what you draw next:

- `1` white
- `2` black (the starting colour)
- `3` red
- `4` green
- `5` blue
- `6` yellow

### Drawing commands

- `clear` (pulisci) paints the whole screen white.
- `point x y` (punto) colours one dot.
- `rect x y width height` (rettangolo) draws a filled rectangle with its top left corner at `x y`.
- `number x y v` (numero) writes the number `v` in big digits on a white background.
- `look c x y` (guarda) puts the colour of dot `x y` in `c` (1 to 6), or 0 if the dot is outside the screen. Use it to find out whether you touched something.

### When the drawing appears

A program draws on a hidden screen. The visible screen is updated when the program runs `wait`, `key` or when it ends. This way drawings never flicker: in a game you draw everything, then `wait`, and the whole frame appears at once.

## 9. Keyboard, time and chance

### key (tasto)

    key k

Puts the code of the last key pressed in `k`, or 0 if no key was pressed since last time. Each press is read only once. While a program runs, keys go to it (except Esc, which stops it).

The up and down arrows arrive as `'w'` and `'s'`.

### wait (aspetta)

    wait 10

Pauses for a number of hundredths of a second: `wait 100` is one second. It also shows the drawing. A game running at about 20 frames per second uses `wait 5`.

### random (caso)

    random r 6

Puts a random number from 0 to 5 in `r` (from 0 to the number minus one). For a die from 1 to 6:

    random d 6
    d = d + 1

## 10. Complete programs

### A staircase of colours

    clear
    x = 4
    c = 2
    repeat 10
        color c
        y = x / 2
        rect x y 8 8
        x = x + 8
        c = c + 1
        if c > 6
            c = 2
        end
    end
    print Drawing ready

### A bouncing ball

    x = 10
    y = 10
    a = 1
    b = 1
    forever
        clear
        color 5
        rect x y 4 4
        x = x + a
        y = y + b
        if x > 91
            a = 0 - 1
        end
        if x < 1
            a = 1
        end
        if y > 55
            b = 0 - 1
        end
        if y < 1
            b = 1
        end
        wait 3
    end

### A square that moves with the keys

    x = 46
    y = 28
    forever
        key k
        if k = 'a'
            x = x - 2
        end
        if k = 'd'
            x = x + 2
        end
        if k = 'w'
            y = y - 2
        end
        if k = 's'
            y = y + 2
        end
        if k = 'q'
            quit
        end
        clear
        color 4
        rect x y 4 4
        wait 2
    end

### Counting

    p = 0
    repeat 20
        random r 10
        if r = 7
            p = p + 1
        end
    end
    print Times 7 came up:
    show p

### A reaction game

    clear
    print Press a key when it turns green
    random w 200
    w = w + 100
    wait w
    color 4
    rect 0 0 96 60
    t = 0
    forever
        key k
        if k != 0
            print Time in hundredths:
            show t
            quit
        end
        t = t + 1
        wait 1
    end

## 11. Errors

When the compiler finds an error it writes it like this: `Compiler, line 7: I don't understand`. In Tiglio Code you see it while you type, in the PROBLEMS panel. Here is what the messages mean.

- **I don't understand**: the first word of the line is not a command. Check its spelling. Remember variables are single letters: `foo = 1` does not work.
- **write: a = 1**: a line starting with a variable must go on with ` = ` and a value. The spaces or the value are missing.
- **missing value**: after the operation there is no valid number or variable.
- **unknown operator**: after the first value there is something that is not `+ - * / %`.
- **show what?**: the variable after `show` is missing.
- **how many times?**: the number after `repeat` is missing.
- **write: if a < 5**: the comparison after `if` is incomplete.
- **compare with < > = !=**: the comparison sign is not one of these.
- **extra end**: an `end` closes nothing.
- **missing end**: an `if`, `repeat` or `forever` block was not closed. The line number points at the end of the program: look for the open block.
- **too many nested blocks**: more than 8 blocks inside one another.
- **too many prints**: more than 24 `print` commands in one program.
- **missing variable**: `key`, `random` and `look` first need a letter to store the result in.
- **write: random r 6**, **write: look c x y**, **write: number x y v**, **write: point x y**, **rect x y w h**: the command is missing values.
- **color from 1 to 6**: the colour is missing.
- **program too big**: the machine code is larger than about 2 KB. Make the program shorter or split it.

### Errors while the program runs

Some problems only show up when running. **Stopped: CPU error** means the processor stopped the program: usually a division by zero. A program that never ends (a `forever` without `quit`) is stopped with **Esc** or the **Stop** button.

## 12. How it works inside

This part explains what happens when you press Run. You do not need it to program, but it is the beauty of a system written from scratch: you can see everything.

### From text to machine code

Semi is not interpreted: it is **compiled**. The compiler (`src/tig.c`) reads the program line by line and for each command writes x86-64 instructions directly, the bytes the processor runs.

- The 26 variables live in a memory page of the program; register `r15` points to its start, variable `a` is at `r15 + 0`, `b` at `r15 + 8` and so on.
- `a = b + 2` becomes: load `b` into `rax`, put 2 in `rcx`, `add rax, rcx`, store `rax` into `a`.
- `if a < 5` becomes a comparison (`cmp`) followed by a conditional jump past the `end` when the comparison is false.
- `repeat` uses a hidden counter for each block level: it decreases it on every turn and jumps back.
- Commands that talk to the system (writing, drawing, reading keys) become **system calls**: the program puts values in registers and uses the `int 0x80` instruction. The kernel does the work and returns to the program.

### The .tig file

The result is a `.tig` file: the 4 bytes `TIG1`, the code length and the code. From the Terminal you can make one with `build name.semi` and run it with `run name.tig`.

### Isolated from the system

The program runs in **ring 3**, the processor level with the fewest rights, with its own memory and stack. It cannot read or write kernel memory or your files: it can only ask the kernel for the few things the system calls allow. If it does something forbidden, the processor stops it and the rest of the system goes on. Before starting, every program also goes through **Tiglio Defender**.

## 13. JavaScript

`.js` files run on QuickJS, the same JavaScript engine as Tiglio's browser. It is modern JavaScript (ES2023): `let` and `const`, arrow functions, classes, `async`/`await`, arrays and objects, `JSON`, `Math` and the rest of the standard library.

    function factorial(n) {
        return n <= 1 ? 1 : n * factorial(n - 1);
    }
    for (let i = 1; i <= 5; i++) {
        console.log(i, factorial(i));
    }

- `console.log(...)` writes to the OUTPUT.
- The value of the file's last expression appears in yellow at the end.
- Errors (a `ReferenceError`, for example) appear in red.
- For safety every run has a time limit: an endless loop is interrupted and the system stays responsive.
- Tiglio Code's JavaScript cannot touch your files or the network: it is a safe place to experiment.

Completion knows the keywords and the most used functions (`console.log`, `Math.floor`, `JSON.stringify`, array methods...).

## 14. Semi quick reference

### Calculations

- `a = 5` puts a value in a variable.
- `a = b + c` with `+ - * / %`, one operation per line.
- `'x'` is the code of key x.

### Output

- `print text` (scrivi): the rest of the line, at most 60 characters.
- `show a` (mostra): the value of a variable.

### Blocks

- `if a < b` ... `end` (se ... fine) with `< > = !=`.
- `repeat n` ... `end` (ripeti ... fine).
- `forever` ... `end` (sempre ... fine).
- `quit` (esci).

### Screen 96 × 60

- `clear` (pulisci).
- `color n` (colore): 1 white, 2 black, 3 red, 4 green, 5 blue, 6 yellow.
- `point x y` (punto).
- `rect x y w h` (rettangolo).
- `number x y v` (numero).
- `look c x y` (guarda).

### Keyboard, time and chance

- `key k` (tasto): 0 if no key.
- `wait n` (aspetta): hundredths of a second, shows the drawing.
- `random r n` (caso): 0 to n - 1.

### Limits

- 26 whole 64-bit variables, `a` to `z`.
- Written numbers up to 9 digits; negatives with `0 - n`.
- 8 nested blocks, 24 `print`s, about 2 KB of machine code.

## 15. Frequently asked questions

### Where are my files?

In the `Projects` folder of the data disk, or wherever you made them. You see them in Tiglio Files, and from the Terminal with `ls Progetti`. If the computer has no data disk, files only live in memory until shutdown: the status bar and Tiglio Info say so.

### Can I use accented letters?

In comments and after `print`, yes. In command and variable names, no.

### Why only 26 variables?

Because Semi is made to be learned in an afternoon and turned into machine code in a direct, readable way. For bigger programs there is JavaScript.

### My game is jerky

Draw everything, then call `wait` once per turn. Do not `wait` between drawings of the same frame.
