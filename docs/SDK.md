# Writing apps for Tiglio OS in C

Semi is for learning. Bigger apps are written in C with the SDK in [`sdk/`](../sdk) and
compiled to `.tig` on Windows.

```powershell
python tools\tigc.py myapp.c -o myapp.tig
```

Needs Visual Studio with the C++ tools and Python 3.

## A first app

```c
#include "tiglio.h"

int main(void)
{
    for (;;) {
        int x, y, buttons;
        tg_mouse(&x, &y, &buttons);
        tg_clear(0x0f172a);
        tg_text(20, 20, "Hello", 0xffffff, TG_BIG);
        if (x >= 0) tg_circle(x, y, 8, 0x34d399);
        tg_present();
        tg_sleep(2);
    }
}
```

## What you get

- A 640x400 full colour screen (`tg_screen`), shown with `tg_present`
- Shapes and anti-aliased text in two sizes
- Keys (arrows too), mouse, time, random numbers, the system language
- Saving up to 2047 bytes (`tg_save`, `tg_load`)
- Up to 8 MB of memory; a `.tig` file up to 256 KB

The calls are listed in [`sdk/tiglio.h`](../sdk/tiglio.h). Examples: the sources in the
[store repository](https://github.com/lemon101-ctrl/tiglio-store/tree/main/src).

## Limits

There is no C standard library, no floating point library, no files, no network and no
threads. A program written for Windows, a phone or a browser does **not** convert by itself:
its logic can be reused, but drawing and input must use the calls above. Other languages are
not supported yet.

## Publishing

Only someone with write access to the store repository can publish:

```powershell
python tools\publish.py myapp.c --id myapp --name "La mia app|My app" --desc "Cosa fa|What it does" --category tool --push
```

It compiles the app, adds its size and SHA-256 to `catalog.txt`, commits and pushes. To
update an app, publish it again with a higher `--version`: installed copies update at the
next refresh of the Store. The store folder is expected next to this one
(`..\tiglio-store`, or `--store`). The maintainer is responsible for following the
[rules of the store](https://github.com/lemon101-ctrl/tiglio-store#rules-for-every-app).
