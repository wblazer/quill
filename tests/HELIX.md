# Selection checks against Helix

Reference: stock Linux `hx 25.07.1` in tmux. Start a fresh file at the top left for each row. Compare the reversed terminal cell and the status line (one-based), and use `:pipe-to cat > selected.txt` on disposable text to inspect the exact bytes of a single range. `make check` runs the corresponding native regressions without requiring Helix. Spaces in the keys column separate commands; `Esc` means Escape.

| Source (escaped newlines) | Keys | Observed result |
| --- | --- | --- |
| `abcdef\nxy\nabcdef\n` | `2lv2l` | `cde`, block on `e` |
| same | `2lv2l Alt+;` | `cde`, block on `c` |
| same | `2lv2l Alt+; ll` then `l` | `e` then `ef`, crossing the fixed end |
| same | `2lv2l ; h` | `de`, block on `d`, still in Select |
| same | `2lv2l Esc h` | only `d` in Normal |
| same | `6l` then `l` | newline at 1:7, then `x` at 2:1 |
| same | `4ljj` | passes through 2:3, returns to column 5 on row 3 |
| `abcdef` | `6l` vs `v6l` | EOF at 1:7 vs a selection ending on `f` |
| `a👍🏽é🙂b\n` | `lv2l` | `👍🏽é🙂`, head on the last emoji |
| `a🙂b\nabcdef\n` | `2lj` | `d`, accounting for two cells of emoji |
| `ab\r\ncd\r\n` | `v2l` | `ab` and the line ending, head at 1:3 |
| `# **test**\n` | `4lv3l` | `test`, head at source column 8 |
| `red green blue\nnext` | `2w`, `2e`, `wwb` separately | `green `, ` green`, `green ` (last one reversed) |
| `abcdef\nxyzuvw\n` | `2lv2h Esc C` | two left-facing ranges; second primary |
| same | `2lv2l Esc C cZ Esc u U` | `abZf` and `xyZw`; undo restores both ranges, redo puts heads on `f` and `w` |
| same | `2lv2l Esc iZ Esc u` | `cde` points left on `c` before and after undo |
| same | `2lv2l Esc aZ Esc u` | `cdeZ` on `Z`, then `cdef` on `f` |

Previously the whole selection looked alike, horizontal movement stopped at line boundaries, short lines lost the preferred column, counted words spanned intervening words, Escape always stepped left, and history retained only the primary range. Quill now draws at the inclusive grapheme rather than the exclusive Qt cursor endpoint. Markdown preview may change glyph positions but does not edit the source.

Intentional differences: `ge` remains Quill's end-of-buffer shortcut (Helix goes to the start of the last content line); application shortcuts take priority, including Ctrl+F for the bottom search prompt. List continuation and rendered tasks are Quill features. Vertical movement uses the system character widths and four-cell tabs, not Helix's configurable language settings. Quill does not emulate the full Helix command set.
