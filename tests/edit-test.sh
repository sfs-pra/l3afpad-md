#!/bin/sh
# make check: drives the Markdown tools with xdotool in Xvfb and compares the saved files;
# skipped (77) without xvfb-run and xdotool. The user's settings are not touched.
B=${L3AFPAD:-src/l3afpad}
E=${srcdir:-.}/tests/edit-expected.md
if [ -z "$EDIT_TEST_INNER" ]; then
	command -v xvfb-run >/dev/null && command -v xdotool >/dev/null || { echo "SKIP: no xvfb-run or xdotool"; exit 77; }
	T=$(mktemp -d)
	EDIT_TEST_INNER=$T XDG_CONFIG_HOME=$T/config XDG_DATA_HOME=$T/data XDG_CACHE_HOME=$T/cache LANG=C.UTF-8 \
		xvfb-run -a -s "-screen 0 800x600x24" sh "$0"
	status=$?
	rm -rf "$T"
	exit $status
fi
T=$EDIT_TEST_INNER
k() { xdotool key --delay 60 "$@"; sleep 0.25; }
t() { xdotool type --delay 40 -- "$1"; sleep 0.25; }
# Markdown menu item n (Bold = 1, ... Strikethrough = 3, Bulleted List = 8, Quote = 11, Code Block = 13, Rule = 14, Insert or Remove Table of Contents = 15, Table submenu = 16, its first item Insert Table)
fmt() { k F10 Right Right Right Right; i=0; while [ $i -lt "$1" ]; do k Down; i=$((i + 1)); done; k Return; }
line() { k Home shift+End; }

: > "$T/t.md"
"$B" "$T/t.md" 2>/dev/null &
sleep 2.5
# inline: bold, bold again removes it, italic; a level 2 heading
t "hello world"; k ctrl+shift+Left; k ctrl+b; k ctrl+b; k ctrl+i
k ctrl+2
# smart bullet list: Enter continues, Enter on an empty item ends the list
k End; k Return; k Return; t "- one"; k Return; t "two"; k Return; k Return
# numbered list: next number, Tab nests the item as 1.
k Return; t "1. a"; k Return; t "b"; k Tab; k Return; k Return
# task: Ctrl+Enter ticks it
k Return; t "- [ ] task"; k ctrl+Return; k End; k Return; k Return
# table: align, undo the alignment, align again
k Return; t "| a | bb |"; k Return; t "|-|-|"; k Return; t "| ccc | d |"
k ctrl+shift+t; k ctrl+z; k ctrl+shift+t
k ctrl+End; k Return; k Return
# menu: bulleted list on and off, quote, strikethrough, code, link, code block, rule
t "x y"; line; fmt 8; line; fmt 8; k End; k Return
t "said"; line; fmt 11; k End; k Return
t "old new"; k ctrl+shift+Left; fmt 3; k End; k Return
t "cmd"; k ctrl+shift+Left; k ctrl+grave; k End; k Return
t "site"; k ctrl+shift+Left; k ctrl+k; t "https://e.org"; k End; k Return
t "echo hi"; line; fmt 13; k ctrl+End; k Return
t "end"; fmt 14
# insert table: 3 columns x 2 rows by default
k ctrl+End; k Return; k Return; fmt 16; k Return; sleep 0.5; k Return; sleep 0.5
k ctrl+s; sleep 0.5; k ctrl+q; sleep 0.5

# the Markdown shortcuts change nothing in another kind of file
printf 'x = 1\n' > "$T/t.py"
"$B" "$T/t.py" 2>/dev/null &
sleep 2
k ctrl+a; k ctrl+b; k ctrl+2; k ctrl+s; sleep 0.5; k ctrl+q; sleep 0.5

cmp -s "$T/t.md" "$E" || { echo "FAIL: t.md differs:"; diff "$E" "$T/t.md"; exit 1; }
[ "$(cat "$T/t.py")" = "x = 1" ] || { echo "FAIL: t.py changed"; exit 1; }
echo PASS
