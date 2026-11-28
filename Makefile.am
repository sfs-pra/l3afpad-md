SUBDIRS = data po src

# make check: tests/html-test.sh needs no display; tests/edit-test.sh runs in Xvfb (xvfb-run,
# xdotool), and is skipped without them
TESTS = tests/html-test.sh tests/edit-test.sh
AM_TESTS_ENVIRONMENT = L3AFPAD='$(abs_top_builddir)/src/l3afpad'; export L3AFPAD;
EXTRA_DIST = $(TESTS) tests/sample.md tests/edit-expected.md README.md CHANGELOG.md CHANGELOG.ru.md
