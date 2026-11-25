bin_PROGRAMS = l3afpad

AM_CPPFLAGS = -DICONDIR=\"$(datadir)/pixmaps\" -I$(srcdir)

if ENABLE_CHARDETECT
AM_CPPFLAGS += -I/usr/include/uchardet
endif

l3afpad_SOURCES = \
	l3afpad.h main.c \
	autosave.h autosave.c \
	window.h window.c \
	menu.h menu.c \
	callback.h callback.c \
	view.h view.c \
	undo.h undo.c \
	font.h font.c \
	linenum.h linenum.c \
	indent.h indent.c \
	hlight.h hlight.c \
	syntax.h syntax.c \
	mdtools.h mdtools.c \
	mdpreview.h mdpreview.c \
	mdhtml.h mdhtml.c \
	position.h position.c \
	filewatch.h filewatch.c \
	mdlive.h mdlive.c \
	emojipicker.h emojipicker.c emojisymbols.h \
	statusbar.h statusbar.c \
	linetools.h linetools.c \
	html2md.h html2md.c \
	md4c/md4c.h md4c/md4c.c \
	md4c/md4c-html.h md4c/md4c-html.c \
	md4c/entity.h md4c/entity.c \
	highlight/highlight.h highlight/highlight.c \
	selector.h selector.c \
	file.h file.c \
	encoding.h encoding.c \
	search.h search.c \
	dialog.h dialog.c \
	gtkprint.h gtkprint.c \
	dnd.h dnd.c \
	utils.h utils.c \
	emacs.h emacs.c \
	gtksourceiter.h gtksourceiter.c \
        recent.h recent.c

# github-markdown.css as a C string literal for mdhtml.c
BUILT_SOURCES = github-markdown-css/github-markdown.css.h
CLEANFILES = $(BUILT_SOURCES)
EXTRA_DIST = github-markdown-css/github-markdown.css github-markdown-css/license github-markdown-css/README
github-markdown-css/github-markdown.css.h: $(srcdir)/github-markdown-css/github-markdown.css
	$(MKDIR_P) github-markdown-css
	sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/"/' -e 's/$$/\\n"/' $(srcdir)/github-markdown-css/github-markdown.css > $@

l3afpad_CFLAGS  = $(GTK_CFLAGS)
l3afpad_LDADD   = $(GTK_LIBS) $(INTLLIBS)

if ENABLE_CHARDETECT
l3afpad_LDADD += -luchardet -lstdc++
endif
