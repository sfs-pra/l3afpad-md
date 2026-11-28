# Changelog

Changes of this branch (`syntax-highlight`) since l3afpad-bud commit `e4aff97` (2026-09-14,
"file: fallback to wider charset when save conversion fails"). The older history is in
`ChangeLog`. Русская версия: [CHANGELOG.ru.md](CHANGELOG.ru.md).

## Unreleased

### Added

- Syntax highlighting by file extension or `#!` line (also detected while typing) for sh,
  C/C++, Python, JavaScript/TypeScript, JSON, YAML, INI/.conf/.desktop, Markdown, diff/patch
  and Makefiles; colors follow a light or dark GTK theme. View -> Syntax Highlight turns it
  off. A language menu at the right of the menu bar shows and changes the language.
- View -> Midnight Commander Colors: the text area and the Markdown preview in mcedit's colors
  (default skin: blue, or darkfar: black), whatever the GTK theme.
- View -> Status Bar (on by default): line, column, words, character set.
- Edit -> Toggle Comment (Ctrl+/: `#` or `//` by the language, `<!-- -->` in Markdown),
  Duplicate Line (Ctrl+D), Move Line Up/Down (Alt+Up/Down), on the cursor's or the selected
  lines.
- Options -> Trim Trailing Spaces on Save (off by default; diffs and Markdown line breaks are
  left alone).
- If another program changes the open file, a bar offers to reload it.
- The cursor's place in each file is kept (`~/.config/l3afpad/positions`, 200 files) and
  restored on opening; `--jump` still wins.
- Recent files go to GTK's recent files list.
- Edit -> Insert Emoji (Ctrl+. or Ctrl+;): an own emoji chooser that works with any emoji font:
  search (also by English names and keywords), Recent, skin tones (a right click, or the hand
  button for all), zoom (Ctrl+wheel or the buttons), Ω for symbols that are not emoji (arrows,
  math, Greek, currencies, typography, box drawing...), keyboard control, a pin to keep it open
  and put in several, a tooltip naming the font that draws the character. It opens under (or
  over) the line being typed. Also built as the separate `emoji-picker` program.
- Help -> Quick Help (F1): Keys and Tips tabs; the window is not modal, the editor can be used
  while it is open.
- Markdown (.md files, or Markdown picked in the language menu), with a Markdown menu and a
  toolbar:
  - Formatting: bold, italic, strikethrough, code, link (Ctrl+B, Ctrl+I, Ctrl+`, Ctrl+K), image
    (Shift+Ctrl+I), headings (Ctrl+1..6), lists, tasks, quotes, note blocks (`> [!NOTE]`, TIP,
    WARNING), code blocks, rules. `* _ ` ~ [ ( " <` typed over a selection wrap it; an address
    pasted over a selection makes `[text](address)`.
  - Smart lists: Enter continues an item (an empty one ends the list), Tab/Shift+Tab nest it,
    Ctrl+Enter ticks a task; numbered lists are renumbered.
  - Tables: Tab/Shift+Tab go from cell to cell and line the table up, Ctrl+Enter adds a row;
    Markdown -> Table: insert, add or delete a row or column, move a column
    (Shift+Alt+Left/Right), align (Shift+Ctrl+T).
  - View: Outline (Shift+Ctrl+O, a side panel of the headings); Formatted Editing
    (Shift+Ctrl+L, on by default: the text formatted in the editor, markup shown on the
    cursor's line only, in a proportional Markdown font); Preview (Shift+Ctrl+M, instead of the
    editor); Split View (Shift+Ctrl+D, the preview beside or below the editor, following the
    cursor and marking its block). The preview is rendered with md4c (MIT, bundled); a click
    puts the editor's cursor there, `#heading` links go there, the pointer is a hand over links,
    HTML comments are not shown.
  - Search -> Go to Heading (Shift+Ctrl+J).
  - Insert Table of Contents: links to the headings after the title, between `<!-- toc -->`
    marks, brought up to date when used again; Remove Table of Contents. The menu and the
    toolbar show whichever applies.
  - Edit -> Paste as Markdown (Shift+Ctrl+V): what a browser, LibreOffice, Word or Google Docs
    copied (its HTML) comes in as Markdown: headings, bold, italic, links, pictures, lists,
    quotes, code, tables. Converted with libxml2 (`src/html2md.c`).
  - A pasted screenshot is saved as `images/<document>-N.png` and inserted; image files dropped
    on the text are inserted.
  - File -> Export to HTML (Shift+Ctrl+E) and Open in Browser (Shift+Ctrl+B) in GitHub's style,
    code blocks highlighted as in the editor; also without a window:
    `l3afpad --html FROM.md [TO.html]`.
  - Shell sessions (a block without a language that starts with a `$ ` prompt): commands
    highlighted, output plain, in the editor and in HTML.
- `make check`: tests of `--html` and of the Markdown editing tools (the latter needs xvfb-run
  and xdotool).
- Russian translation of everything above.

### Changed

- The text keeps a 10 px margin from the left, top and bottom edges.
- Toolbar icons are the theme's monochrome `-symbolic` ones (Adwaita as a fallback, else short
  text).
- Cyrillic files: among the single-byte Cyrillic charsets (CP1251, KOI8-R, MacCyrillic, IBM866,
  ISO-8859-5) the one in which the text reads best is taken, not uchardet's guess alone.
- New dependency: libxml2 (already pulled in by GTK's dependencies).

### Fixed

- Auto save on lost focus saved when the "Save changes?" dialog took the focus, so "No" still
  kept the changes.
- The auto save dialogs showed "_OK" literally.
- A UTF-8 file of mostly ASCII text with an emoji opened as WINDOWS-1252 (uchardet's guess), the
  emoji garbled; valid UTF-8 now opens as UTF-8.
