# Quill

A keyboard-first Markdown editor for Linux on Wayland. A file title and a column of text, with no tabs, sidebar, vault database or account.

Headings, lists, quotes, emphasis, links and code render in place. Move onto a heading or list line, into an inline span or anywhere inside a fenced block to reveal its Markdown. Selections reveal the syntax they touch. The file stays plain Markdown.

```sh
nix run github:wblazer/quill
nix run github:wblazer/quill -- ~/notes
```

**Ctrl+O** finds a note by name or creates one. Enter opens the best match; Shift+Enter creates a different name even when there are matches. Use `/` in a name to create a subfolder. **Ctrl+K** opens commands, including **Choose folder**. The starting folder is `~/notes`; Quill remembers the last folder, file and position. An existing `.md` file can also be passed directly.

New notes start in Insert. Existing notes open in Normal. Press `i` to write and `Esc` to return to Normal. **[Editing reference](KEYS.md)** covers selections, counts, registers, motions, text objects, multiple cursors and repeat.

| Shortcut | Action |
| --- | --- |
| Ctrl+, | Writing settings |
| Ctrl+Shift+O | Heading outline and approximate word count |
| Ctrl+F | Regex search |
| Ctrl+V | Paste text or an image |
| Ctrl+Shift+C | Copy the entire note as rich text |
| Ctrl+S | Save now |
| `u` / `U` | Undo / redo |
| Alt+U / Alt+Shift+U | Earlier / later, including other undo branches |

## Files and history

Quill scans visible `.md` files recursively and skips symlinks. It reads UTF-8 and remembers a BOM and the file's newline style. Saves use a sibling temporary file, a flush to disk and atomic replacement after checking the original. Autosave runs silently after 450 ms of idle time and on focus loss, note changes and close. An abrupt exit can lose pending edits.

An external change reloads a clean note. With local edits, Quill refuses a conflicting save and blocks closing or switching. Use **Save a copy** to keep your version under a new name. Avoid simultaneous writers: an uncooperative writer can still race the final rename.

**Undo history** lets you return to a specific change. Editing after undo creates another branch rather than erasing the old one. History is in memory, not a backup. It resets on external reload or restart; there's a bounded cache for switching notes and a per-document history limit.

## Images and clipboard

Pasted images become PNG files alongside the note with relative Markdown links. They render below the source. Undo removes the reference, not the PNG. Local images must resolve within the note's directory tree. No remote images are fetched.

**Copy note for Google Docs** offers HTML with embedded PNGs and a plain-text fallback. Rich paste depends on the receiving editor: some strip data URLs or formatting. Keep Quill running until you paste. There's no Google account integration.

## Configuration

Place this in `$XDG_CONFIG_HOME/quill/config.ini` (usually `~/.config/quill/config.ini`), or generate it with Home Manager's `xdg.configFile."quill/config.ini".text`. **Reload settings** rereads the file. **Restore Defaults** in writing settings clears local overrides. Session state and overrides live separately in `quill/state.ini`.

```ini
[editor]
font=Sans Serif
uiFont=Sans Serif
size=20
width=720
spacing=8
margin=42
opacity=0.95

[colors]
background=#181818
surface=#262625
text=#d9d5cb
muted=#99968f
selection=#41403b
accent=#c4a67c
heading=#d9d5cb

[keys]
open=Ctrl+O
commands=Ctrl+K
settings="Ctrl+,"
copyAll=Ctrl+Shift+C
outline=Ctrl+Shift+O
cycleList=Ctrl+Shift+L
toggleTask=Ctrl+Shift+Return
```

Dimensions are logical pixels. `spacing` adds space between lines. `width` limits column width; margins apply on narrower displays. For blur, configure your compositor to match app ID `io.github.quill.Editor`. Key values use Qt single-chord notation. Additional IDs include `save`, `copy`, `paste`, `undo`, `redo`, `earlier`, `later`, `history`, `folder`, `search`, `next`, `previous`, `duplicate` and `close`.

## Build

The x86-64 Linux flake pins the [Blood](https://github.com/anomalyco/blood) compiler and standard library for the modal state machine and [Rune](https://github.com/anomalyco/rune)'s `rune-markdown` parser for the outline. Qt 6 hosts Wayland, text shaping, custom Markdown layout, input and clipboard. This is not an embedded Helix or a Rune GPU renderer.

```sh
nix build
nix develop -c make -j4 check
```

Tests use disposable directories and Qt's offscreen platform, including for clipboard operations.
