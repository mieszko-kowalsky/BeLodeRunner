# BeLodeRunner (1.33)

Native Haiku port of **Lode Runner/2** written in C and C++ directly against BeAPI (`libbe`, `libtracker`, `libgame`, `libmedia`, `libtranslation`) with zero Qt or SDL dependencies.

## Features

- Native BeAPI UI (`BWindow`, `BView`, `BMenuBar`, `BFilePanel`, `BAlert`) with theme-aware HUD and dialogs.
- Low-latency RAM-backed WAV playback via `BSimpleGameSound`.
- Switchable guard pathfinding (`Options -> Guard AI`):
  - **Classic**: platform-scanning AI modeled after classic Lode Runner behavior.
  - **Modern**: full-grid BFS shortest-path pursuit.
- Built-in Level Editor (`Game -> Level Editor...`) with tile palette, ladder/rope character combining, custom `.bin` level packs, and `Save & Test Play`.
- Persistent settings, saves, high scores, and custom packs stored in `/boot/home/config/settings/BeLodeRunner/`.
- Native vector icon (`BEOS:ICON` / HVIF) embedded via `rc` and `xres`.

## Controls

| Key | Action |
| :--- | :--- |
| Arrow keys | Move / climb |
| `Z` / `X` | Dig left / right |
| `P` | Pause |
| `S` | Suicide (lose one life) |
| `R` | Reset game |
| `Esc` | Quit |

## Build and Package (Haiku)

```sh
make
make package
```

`make package` builds `BeLodeRunner-1.33-1-<arch>.hpkg`. To install it system-wide, copy the `.hpkg` file into `/boot/system/packages/`.

## Level Packs

- Global packs are loaded from `assets/levels/` (installed under `/boot/system/data/BeLodeRunner/assets/levels/`).
- User packs and overrides live in `/boot/home/config/settings/BeLodeRunner/` and take priority over global files with the same filename.

## Credits

- Original CP/M version (C) 1990 by S.A.Dolenko & A.A.Devyatov
- OS/2 version (C) 1999 by Max Alekseyev
- Haiku Native BeAPI Port by Mieszko Kowalsky <mieszko.kowalsky@gmail.com>

## License

MIT License — see [LICENSE](LICENSE).

## Screenshot

![BeLodeRunner](Screenshots/BeLodeRunner.jpg)
