# rjget

A tiny `wget` for the Amiga CLI: it fetches a file over HTTP and saves it to disk.
One executable of 7 KB, no installer, no extra libraries. By Ram Jam, 2026.

```
rjget http://server/dl/disk1.adf
rjget http://server/dl/disk1.adf TO RAM:disk1.adf
rjget http://server/dl/disk1.adf RESUME
rjget http://server/dl/disk1.adf QUIET
```

## What you need

- An Amiga: it is built for the 68000, so any model should do.
- Kickstart 2.04 or later.
- A TCP/IP stack that is running and provides `bsdsocket.library`: AmiTCP, Miami, Genesis,
  Roadshow...

Copy `rjget` to `C:` (or anywhere in your path). If the shell says the file is not
executable, which happens after a download with a browser, type `protect rjget +e`.

## Usage

```
rjget URL [TO file] [RESUME] [QUIET]
```

| Argument | What it does |
| --- | --- |
| `URL` | `http://host[:port]/path`. The `http://` can be left out. Put the URL in quotes if it has a `?` or a `=` in it, or the shell will take them for its own. |
| `TO file` | Where to save. Without it, the file gets the name it has in the URL and goes to the current directory. |
| `RESUME` | Go on from what is already saved, after a download that was interrupted. |
| `QUIET` | Print nothing unless something goes wrong. For scripts. |

`rjget`, `rjget help` or `rjget -h` print the help. `rjget ?` shows the argument template,
as every AmigaDOS command does.

While it downloads it shows the bytes received, the percentage and the speed. Ctrl-C stops
it and tells you how much was saved, so that `RESUME` can go on from there.

The file is written to disk as it arrives: its size does not matter, however little
memory you have.

### Return codes

| Code | Meaning |
| --- | --- |
| 0 | The file is complete. |
| 5 | Stopped with Ctrl-C. |
| 10 | The connection broke or the server stopped early: part of the file is saved. |
| 20 | Nothing was fetched: bad URL, host not found, no connection, an error from the server. |

## What it does not do

- **No HTTPS.** Plain HTTP only. A server that redirects everything to `https://` cannot be
  used.
- No FTP, no proxy, no passwords, no cookies.
- One file at a time.

It follows redirections (up to five) as long as they stay on HTTP.

## Building it

`rjget.c` is the whole program. It uses no C library, only `exec`, `dos` and `bsdsocket`.

It is built with `m68k-amiga-elf-gcc` and `elf2hunk`, the toolchain that comes with the
[amiga-debug](https://github.com/BartmanAbyss/vscode-amiga-debug) extension for Visual Studio
Code. On Windows, with the extension installed, run `build.cmd`.

## Tested on

An Amiga 4000/030 with AmiTCP, and WinUAE with its `bsdsocket.library` emulation.

## License

MIT: see [LICENSE](LICENSE). Copyright (c) 2026 RamJam.
