# Pong 

A polished Pong game written in C++17 with [raylib](https://www.raylib.com/). It has a sky blue, gold and white colour scheme, animated menus, and sound effects that the game generates itself when it starts, so no audio files are needed.

## Features

- Single player against an AI, with 4 difficulty levels
- Two player mode on one keyboard
- Adjustable ball speed (1 to 10) and a choice of how many points to play to
- Settings for volume, ball trail, particles, screen shake and an FPS counter
- Keyboard and mouse menu navigation

## Controls

| Action | Keys |
| --- | --- |
| Player 1 | W / S |
| Player 2 (two player mode) | Up / Down |
| Menus | Up / Down to move, Left / Right to adjust, Enter to select, Esc to go back |

## Build

You need a C++17 compiler and raylib 5.0 or newer.

**Windows (MSYS2 UCRT64):**

```
pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-raylib
g++ pong.cpp -o pong.exe -std=c++17 -O2 -lraylib -lopengl32 -lgdi32 -lwinmm
```

**Linux:**

```
g++ pong.cpp -o pong -std=c++17 -O2 $(pkg-config --cflags --libs raylib)
```

**macOS (Homebrew):**

```
brew install raylib
clang++ pong.cpp -o pong -std=c++17 -O2 $(pkg-config --cflags --libs raylib)
```

## Optional font

Put a `.ttf` file named `font.ttf` next to the executable to use it as the game's typeface.
