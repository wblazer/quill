# Editing in Quill

Quill uses Helix’s selection-first editing model. A cursor acts on one grapheme. Move or select first, then type the edit. For example, `miw` selects a word, `c` changes it, and `Esc` returns to Normal. Use `v` to extend selections instead of replacing them. Most movements accept a count, as in `3w`.

The application’s configured shortcuts take precedence over modal bindings. Use `Ctrl+O` to open or create a note, `Ctrl+K` for commands, and `Ctrl+,` for settings.

## Navigation

| Keys | Action |
| --- | --- |
| `h j k l`, arrows | Left, down, up, right |
| `w b e` / `W B E` | Next word start, previous start, next end; capitals treat punctuation as part of words |
| `f` / `F` + character | Select through the next / previous occurrence |
| `t` / `T` + character | Stop just short of the occurrence |
| `Alt+.` | Repeat a find, bracket match or heading motion |
| `gg` / `ge` | Document start / end |
| `12G` or `12gg` | Line 12 |
| `gh gs gl` | Line start, first nonblank, last character |
| `gj gk` | Down / up a logical line (plain `j k` follow wrapping) |
| `Ctrl+D` / `Ctrl+U` | Half page down / up |
| `Ctrl+F` / `Ctrl+B` | Full page down / up, unless bound by the app |
| `{` / `}` | Previous / next paragraph |
| `[h` / `]h` | Previous / next Markdown heading |
| `mm` | Matching bracket |
| `/`, `n`, `N` | Search by regex, next match, previous match |

## Selections

The steady block marks the moving end, even when the selection points left. The rest of the selection stays shaded. `Alt+;` swaps ends without changing the selected text. Only Insert uses a thin caret.

| Keys | Action |
| --- | --- |
| `v`, `Esc` | Toggle Select, return to Normal |
| `x`, `X` | Select line and extend on repeats, expand to line bounds |
| `%`, `_`, `;` | Select all, trim selection, collapse to cursor |
| `Alt+;`, `Alt+:` | Flip selection direction, ensure forward |
| `mi` / `ma` + `w W p` | Inside / around a word, long word or paragraph |
| `mi` / `ma` + delimiter | Inside / around brackets or paired quotes |
| `s`, `S` | Select regex matches inside selections, split on regex |
| `Alt+S` | Split selections at newlines |
| `C`, `Alt+Shift+C` | Add a selection below / above |
| `(`, `)` | Make the previous / next selection primary |
| `,`, `Alt+,` | Keep only primary, remove primary |
| `Alt+-` | Merge selections |

Try `%` then `s`, enter a word and press Return. Type `c`, enter replacement text, then `Esc` and `,` to return to one selection.

`/` or `Ctrl+F` searches the whole note. `s` searches only within the existing selections. The footer previews the current match and total as you type. `Up`/`Down` step through matches, `Esc` cancels, and `Enter` keeps the current match (`/`) or all matches (`s`). After `/`, use `n` and `N` to repeat forward and backward.

Select mode and multiple selections show the selected word count; the brighter block is primary. `Ctrl+K` → **Selection word count** works on demand. Use **Hide contextual counts** / **Show contextual counts** or `showStats=false` under `[editor]` to control automatic counts. Search still works without them.

## Changes

| Keys | Action |
| --- | --- |
| `i a I A` | Insert before / after selection, first nonblank / line end |
| `o O` | Open an indented line below / above |
| `d c` | Delete / change, saving selected text |
| `Alt+D`, `Alt+C` | Delete / change without yanking |
| `y p P R` | Yank, paste after, paste before, replace with yank |
| `"` + character | Choose a register for the next command. For example `"ay` then `"ap` |
| `Space y`, `Space Y` | Copy all selections / primary selection to system clipboard |
| `Space p`, `Space P` | Paste after / before |
| `r` + character | Replace selected graphemes |
| `ms` / `md` + delimiter | Surround / remove surrounding delimiters |
| `` ` ``, `` Alt+` ``, `~` | Lowercase, uppercase, toggle case |
| `>` / `<`, `J` | Indent / unindent, join lines |
| `.` | Repeat the last insertion, including its entry command |
| `u`, `U` | Undo, redo |
| `Alt+U`, `Alt+Shift+U` | Earlier / later in chronological history |
| `Ctrl+Shift+L` | Cycle list style: plain → bullet → numbered → task → plain |
| `Ctrl+Shift+Enter` | Toggle checked tasks |

List commands work on the current line or each selected line, skipping fenced code. In Insert, Enter continues the marker and indentation, increments numbers and starts new tasks unchecked. Enter on an empty item ends the list. Click a rendered checkbox to toggle it; move onto its line to edit the Markdown.

Both commands are available in `Ctrl+K`. Override `cycleList` and `toggleTask` under `[keys]` in `config.ini` (use `Return` for Enter).

## Note commands

| Keys | Action |
| --- | --- |
| `Space Space`, `Space o`, `Space f`, `Space b` | Open or create |
| `Space :`, `Space ?` | Commands |
| `Space w` | Save |
| `:` | Command prompt, including `w`, `q`, `wq`, `undo`, `redo`, `earlier`, `later` |

This is a Helix-inspired subset, not an embedded Helix instance. There are no shell filters, macros, language servers, syntax-tree commands or window splits. In Normal and Select, unbound Ctrl+A and Ctrl+X do not select all or cut; numeric increment and decrement are not implemented. Native app clipboard shortcuts and input-method operations use the primary cursor; repeat records typed keys, not clipboard contents or input-method commits.
