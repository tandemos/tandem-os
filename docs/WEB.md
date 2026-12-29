# Web

Web draws pages the way other browsers do, on the bare machine: there is no other system under it.

- **The look**: [Blitz](https://github.com/DioxusLabs/blitz) with [Stylo](https://github.com/servo/stylo), the style engine of Firefox; html5ever reads the page, Taffy places the boxes, Parley the text, and Vello's CPU renderer paints. `rust/web` turns it into a program of its own, with its own memory and stack, that Tandem loads when the first page is opened (`web_engine` in `kernel/efi/plat_efi.c`). A page that makes the engine give up is shown as text; the rest of Tandem goes on.
- **The network**: `/Programs/fetch`, a Go program, gets pages, styles, pictures and fonts, up to six at a time, and checks certificates.
- **JavaScript**: [goja](https://github.com/dop251/goja), in the same helper. The page is shown first, then again when its scripts are done. Scripts get 12 seconds and may only load data from the page's own site. Pages that are really programs (YouTube, for example) stay mostly empty.
- **Text** at the top right shows only the words, as before.

Not there yet: typing into pages (so no logins), video, tabs, printing.

## Building

`tools/webengine.sh` builds the engine for both processors and packs it with its fonts into `web/`. Without it, Web shows text.

## Licences

Stylo and a few packages around it are under the [MPL 2.0](https://www.mozilla.org/MPL/2.0/). One condition in one file is changed, by the script above, so that it builds without threads; everything else is as published on [crates.io](https://crates.io/crates/stylo). [WEB-LICENSES.txt](WEB-LICENSES.txt) lists every package, its licence and its source. The fonts Arimo, Tinos and Cousine are by Steve Matteson, from [Google Fonts](https://github.com/google/fonts), under the licences given there.
