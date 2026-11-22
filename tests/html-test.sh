#!/bin/sh
# make check: l3afpad --html FROM.md [TO.html], without a display.
B=${L3AFPAD:-src/l3afpad}
S=${srcdir:-.}/tests/sample.md
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fail() { echo "FAIL: $*"; exit 1; }
unset DISPLAY WAYLAND_DISPLAY

"$B" --html "$S" "$T/out.html" || fail "exit status"
# the link is percent-encoded by md4c, browsers decode it to find the id
for want in '<h1 id="sample-document">' '<h2 id="второй-раздел">' '<a href="#%D0%B2%D1%82%D0%BE%D1%80%D0%BE%D0%B9-%D1%80%D0%B0%D0%B7%D0%B4%D0%B5%D0%BB">' \
	'<table>' 'class="task-list-item' '<mark>a mark</mark>' '<code class="language-python">' \
	'class="markdown-body"'; do
	grep -qF "$want" "$T/out.html" || fail "no $want"
done
grep -qi 'class="admonition-note"' "$T/out.html" || fail "no note block"
grep -q 'front: matter' "$T/out.html" && fail "front matter shown"
"$B" --html "$S" | grep -q '<base href="file://' || fail "standard output, or no <base>"
"$B" --html "$T/missing.md" "$T/x.html" 2>/dev/null && fail "a missing file accepted"
printf '\377\n' > "$T/bad.md"
"$B" --html "$T/bad.md" 2>/dev/null && fail "non-UTF-8 accepted"
echo PASS
