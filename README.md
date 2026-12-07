# LSN (Lightweight Sticky Notes)



*LSN* is an ultra-lightweight desktop sticky note application built specifically for Windows. Designed for minimal resource usage and maximum convenience, it keeps your quick thoughts, reminders, and to-do lists right on your desktop where you need them.

## Overview

Unlike standard application windows that get hidden when you clear your workspace, LSN functions like true physical sticky notes. Your notes remain anchored directly to your desktop even when you minimize all open windows (such as using `Win + D`, `Win + M`, or the "Show Desktop" button).

Simply launch LSN, type your note, and save. Your workspace stays organized without cluttering your taskbar or slowing down your system.



## Key Features



* True Desktop Persistence: Notes stay pinned to your desktop layer and remain visible even after minimizing all windows.

* Markdown Support: Write using standard Markdown syntax and seamlessly switch between **Syntax Mode** (for editing raw Markdown) and **Formatted Mode** (for viewing cleanly rendered text, lists, and headers).

* Customizable Colors: Easily change the background color of individual sticky notes to color-code tasks, categorize ideas, or match your desktop aesthetic.

* Multi-Note Support: Open and manage multiple independent sticky notes simultaneously across your screen.

* Session \& Position Memory: Every note automatically saves its text, formatting, color, and exact screen coordinates. When you close and reopen LSN, all of your sticky notes are restored in the exact positions you left them.

## Usage & Shortcuts

Launch `LSN.exe` directly — no installer or external runtime required.

* **`+` / `Ctrl + N`**: Create a new sticky note (also available via `LSN.exe --new` or double-clicking the system tray icon).
* **Pin icon / `Ctrl + P`**: Pin or unpin a note to the desktop (pinned notes stay visible through `Win + D`, `Win + M`, Show Desktop, and taskbar/hidden-icons interactions).
* **`Aa` / `</>` / `Ctrl + E` / Double-click**: Seamlessly switch between **Syntax Mode** and **Formatted Mode**.
* **Color dot**: Open the color palette popup (8 curated presets including **Midnight Slate** dark mode, plus **Custom Color...** for any RGB color).
* **Interactive checkboxes**: Click `- [ ]` / `- [x]` items directly in **Formatted Mode** to check or uncheck tasks.
* **`Ctrl + B` / `Ctrl + I`**: Wrap selected text in `**bold**` or `*italic*` while in Syntax Mode.
* **`Ctrl + S`**: Force an immediate save (notes also auto-save automatically after edits, moves, resizes, or exits).
* **Right-click header / tray icon**: Switch between **Pin to Desktop**, **Always on Top**, or **Unpinned (Normal)**, toggle **Start with Windows**, open the notes folder, or exit cleanly.

## Supported Markdown

* Headings (`#`, `##`, `###`)
* **Bold** (`**text**`), *Italic* (`*text*`), ***Bold Italic*** (`***text***`), ~~Strikethrough~~ (`~~text~~`)
* Inline `` `code` `` and fenced code blocks (` ``` `)
* Unordered lists (`-`, `*`, `+`), nested lists, ordered lists (`1.`), and interactive task lists (`- [ ]`, `- [x]`)
* Blockquotes (`>`) and horizontal rules (`---`)
* Clickable `[links](https://example.com)`

## Storage & Portable Mode

By default, notes are saved atomically as human-readable UTF-8 JSON at `%APPDATA%\LSN\notes.json`.
To run in **Portable Mode**, place an empty file named `portable` (or an existing `notes.json`) in the same folder as `LSN.exe`.

## Building from Source

Requires MinGW-w64 (`gcc`, `windres`, `mingw32-make`):

```powershell
mingw32-make        # Builds LSN.exe (~60 KB, zero external DLLs)
mingw32-make test   # Builds and runs the automated test suite
mingw32-make clean  # Removes build artifacts
```


