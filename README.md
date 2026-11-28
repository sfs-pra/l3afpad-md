# l3afpad-md

https://github.com/sfs-pra/l3afpad-md

This fork of l3afpad ([macpczone/l3afpad](https://github.com/macpczone/l3afpad)) adds Markdown
editing (formatted editing, preview, split view, HTML export, Paste as Markdown), syntax
highlighting, an emoji chooser and more; see [CHANGELOG.md](CHANGELOG.md) (in Russian:
[CHANGELOG.ru.md](CHANGELOG.ru.md)). The program is still called `l3afpad`.

Форк l3afpad с Markdown (оформленная правка, просмотр, экспорт в HTML, вставка как Markdown),
подсветкой синтаксиса, выбором эмодзи и другим; изменения: [CHANGELOG.ru.md](CHANGELOG.ru.md).

Arch Linux: AUR package `l3afpad-md-git`.

Formatted editing beside the preview (Shift+Ctrl+D):

![Formatted editing and Split View](screenshots/split-view.png)

The emoji chooser (Ctrl+.):

![Emoji chooser](screenshots/emoji-chooser.png)

---

## L3afpad - GTK+ based simple text editor

### Description

L3afpad is a simple GTK+ text editor that emphasizes simplicity. As development
focuses on keeping weight down to a minimum, only the most essential features
are implemented in the editor. L3afpad is simple to use, is easily compiled,
requires few libraries, and starts up quickly.

L3afpad differs from it's ancestor [leafpad](http://tarot.freeshell.org/leafpad/),
in that it uses GTK3 (while leafpad uses GTK2).

This program is released under the GNU General Public License (GPL) version 2,
see the file [COPYING](COPYING) for more information.

### Auto-save

This branch contains extra auto-save functionality.

If activated ("Options" -> "Auto Save"), it saves the current buffers content 10 seconds after
the last change happened, or after 150 character changes have been applied to the buffer.

Unnamed buffers are stored to `~/.cache/l3afpad/buffers/<some-number>.txt`

Named buffers are stored to either `~/.cache/l3afpad/buffers/<some-number>_<filename>` or
`<filedir>/.<some-number>_<filename>`, depending on the state of "Options" -> "Auto Save Same Dir".

Once a file was manually saved, the auto-save file is deleted.

### Features

- Codeset option (Some OpenI18N registered)
- Auto codeset detection (UTF-8 and some codesets)
- Unlimitted Undo/Redo
- Auto/Multi-line Indent
- Display line numbers
- Drag and Drop
- Printing
- Syntax highlighting by file extension (or `#!` line) for sh, C/C++, Python,
  JavaScript/TypeScript, JSON, YAML, INI/.conf/.desktop, Markdown, diff/patch and Makefiles;
  colors follow a light or dark GTK theme; the language menu at the right of the menu bar shows
  and changes the language; View -> Syntax Highlight turns it off
- View -> Status Bar: line, column, words, character set
- Edit -> Toggle Comment (Ctrl+/: `#` or `//` by the language, `<!-- -->` in Markdown),
  Duplicate Line (Ctrl+D), Move Line Up/Down (Alt+Up/Down)
- Options -> Trim Trailing Spaces on Save (off by default; not in diffs, nor Markdown line breaks)
- View -> Midnight Commander Colors: the text area and the Markdown preview in mcedit's colors
  (default skin: blue, or darkfar: black; mc syntax colors), whatever the GTK theme
- Recent files, kept in GTK's recent files list
- Markdown (.md files), with a toolbar:
  - View: Outline (Shift+Ctrl+O: a side panel of the headings), Formatted Editing
    (Shift+Ctrl+L, on by default: the text formatted in the editor, markup shown on the cursor's
    line only), Preview (Shift+Ctrl+M: the preview instead of the editor, at the editor's
    place), Split View (Shift+Ctrl+D: a preview rendered by md4c beside or below the editor,
    following it and marking the cursor's block; tables and pictures fitted to it), Markdown Font
  - Edit: Insert Emoji (Ctrl+.), with any emoji font; a right click shows its skin tones, the
    hand by the search sets one for all, the pin keeps it open to put in several; Ctrl+wheel
    zooms; Ω: arrows, math, Greek, currencies, typography, box drawing and other symbols;
    search also in English (`src/emojipicker.c` and `emojisymbols.h`, also the separate
    emoji-picker program)
  - File: Export to HTML (Shift+Ctrl+E) and Open in Browser (Shift+Ctrl+B) in GitHub's style;
    also without a window: `l3afpad --html FROM.md [TO.html]`
  - Markdown menu (shown for .md files only): bold, italic, strikethrough, code, link (Ctrl+B,
    Ctrl+I, Ctrl+\`, Ctrl+K), image (Shift+Ctrl+I), headings (Ctrl+1..6), lists, tasks, quotes,
    note blocks (`> [!NOTE]`, TIP, WARNING), code blocks, rules, tables (Tab/Shift+Tab go from
    cell to cell and line the table up, Tab after the last cell or Ctrl+Enter adds a row, Add
    Table Column, Shift+Ctrl+T aligns); smart lists (Enter continues an item, Tab/Shift+Tab
    nest it, Ctrl+Enter ticks a task)
  - preview: links to `#heading` go there; a click puts the editor's cursor at the place clicked
  - a pasted screenshot is saved as `images/<document>-N.png`, image files dropped on the text
    are inserted
  - Search -> Go to Heading (Shift+Ctrl+J)
  - Markdown -> Insert Table of Contents: links to the headings after the title, between
    `<!-- toc -->` marks; again, it is brought up to date; Remove Table of Contents takes it out
  - Edit -> Paste as Markdown (Shift+Ctrl+V): what a browser, LibreOffice, Word or Google Docs
    copied (its HTML) as Markdown: headings, bold, italic, links, pictures, lists, quotes, code,
    tables (`src/html2md.c`, with libxml2)
  - `` * _ ` ~ [ ( " < `` typed over selected text wrap it; an address pasted over selected text
    makes a link `[text](address)`
  - code blocks highlighted in the HTML export, Open in Browser and `--html`, as in the editor
    (light and dark); a block without a language that starts with a `$ ` prompt is a shell
    session: the commands highlighted, their output plain
- Help -> Quick Help (F1): Keys and Tips tabs (getting a PDF, the language menu, fonts...); not
  modal, it can stay open beside the editor

### Installation

L3afpad requires:

- GTK+-3.x.x libraries
- ncurses library
- uchardet library (libuchardet-dev)
- libxml2 (Edit -> Paste as Markdown)

and for building also:

- automake
- intltool

Simple install procedure:

```sh
tar xzvf l3afpad-x.x.x.tar.gz       # unpack the sources
cd l3afpad-x.x.x                    # change to the toplevel directory
./autogen.sh                        # generate the `configure' script
./configure                         # run the `configure' script
make                                # build L3afpad
make check                          # tests (the editing test needs xvfb-run, xdotool)
# as root if necessary:
make install-strip                  # install L3afpad
```

### Keybindings

| Keys | Action |
|---|---|
| Ctrl-N | New |
| Ctrl-O | Open |
| Ctrl-S | Save |
| Shift-Ctrl-S | Save As |
| Ctrl-W | Close |
| Ctrl-P | Print |
| Ctrl-Q | Quit |
| Ctrl-Z | Undo |
| Shift-Ctrl-Z (Ctrl-Y) | Redo |
| Ctrl-X | Cut |
| Ctrl-C | Copy |
| Ctrl-V | Paste |
| Ctrl-A | Select All |
| Ctrl-F | Find |
| Ctrl-G (F3) | Find Next |
| Shift-Ctrl-G (Shift-F3) | Find Previous |
| Ctrl-H (Ctrl-R) | Replace |
| Ctrl-J | Jump To |
| Ctrl-T | Always on Top |
| Ctrl-Tab | toggle tab width |
| Tab with selection bound | multi-line indent |
| Shift-Tab with selection bound | multi-line unindent |

All the keys, also the Markdown ones: Help -> Quick Help (F1).
