#!/bin/sh
# make check: l3afpad --html FROM.md [TO.html], without a display.
B=${L3AFPAD:-src/l3afpad}
S=${srcdir:-.}/tests/sample.md
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; exit 1; }
unset DISPLAY WAYLAND_DISPLAY

"$B" --html "$S" "$T/out.html" || fail "exit status"
# the link spelled as the id (md4c percent-encodes it; not every browser decodes that)
for want in '<h1 id="sample-document">' '<h2 id="второй-раздел">' '<a href="#второй-раздел">' \
	'<table>' 'class="task-list-item' '<mark>a mark</mark>' '<code class="language-python">' \
	'class="markdown-body"'; do
	grep -qF "$want" "$T/out.html" || fail "no $want"
done
grep -qi 'class="admonition-note"' "$T/out.html" || fail "no note block"
grep -q 'front: matter' "$T/out.html" && fail "front matter shown"
# to standard output, relative links made absolute (a <base> would break the #anchors)
printf '[x](other.md) [y](#y)\n' > "$T/rel.md"
"$B" --html "$T/rel.md" > "$T/rel.html" || fail "standard output"
grep -q "href=\"file://$T/other.md\"" "$T/rel.html" || fail "relative link not made absolute"
grep -q 'href="#y"' "$T/rel.html" || fail "anchor changed"
grep -q '<base' "$T/rel.html" && fail "a <base>"
"$B" --html "$T/missing.md" "$T/x.html" 2>/dev/null && fail "a missing file accepted"
printf '\377\n' > "$T/bad.md"
"$B" --html "$T/bad.md" 2>/dev/null && fail "non-UTF-8 accepted"
echo PASS
