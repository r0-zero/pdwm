# pdwm - shared library configuration window manager for phyOS
# dwm - dynamic window manager
# See LICENSE file for copyright and license details.

include config.mk

SRC = drw.c pdwm.c util.c ipc.c place.c libpath.c
OBJ = ${SRC:.c=.o}
OBJ_PDWM = pdwmc/*
# per-user config template that pdwmc copies to ~/.config/phyos/pdwm (pdwmc -g)
CONF_FILES = appearance buttons keys rules colors.h dwm.h dwm-conf.c
SRC_BLOCKS = dwmblocks.c
OBJ_BLOCKS = ${SRC_BLOCKS:.c=.o}

all: options pdwm pdwm-msg pdwm-layout dwmblocks dwm-conf

options:
	@echo dwm build options:
	@echo "CFLAGS   = ${PDWM_CFLAGS} ${CPPFLAGS} ${CFLAGS}"
	@echo "LDFLAGS  = ${LDFLAGS} ${LIBS}"
	@echo "CC       = ${CC}"

%.o: %.c
	${CC} -c ${PDWM_CFLAGS} ${CPPFLAGS} ${CFLAGS} $<

${OBJ}: config.h config.mk

pdwm.o: ipc.h ipccmd.c place.h dock.c

ipc.o: ipc.h

place.o: place.h

libpath.o: libpath.h

pdwm.o: libpath.h

${OBJ_BLOCKS}: dwmblocks.h

pdwm: dwm-conf ${OBJ}
	${CC} ${CFLAGS} -o $@ ${OBJ} ${LDFLAGS} ${LIBS}

pdwm-msg: pdwm-msg.c ipc.c ipc.h
	${CC} -std=gnu99 -pedantic -Wall -D_DEFAULT_SOURCE ${CPPFLAGS} ${CFLAGS} -o $@ pdwm-msg.c ipc.c ${LDFLAGS}

pdwm-layout: pdwm-layout.c ipc.c ipc.h
	${CC} -std=gnu99 -pedantic -Wall -D_DEFAULT_SOURCE ${CPPFLAGS} ${CFLAGS} -o $@ pdwm-layout.c ipc.c ${LDFLAGS}

# tests that need only libc, no X server
test: test-ipc test-place test-layout

test-ipc: tests/test_ipc.c ipc.c ipc.h
	${CC} -std=gnu99 -pedantic -Wall -g -D_DEFAULT_SOURCE -o tests/test_ipc tests/test_ipc.c ipc.c
	./tests/test_ipc

test-place: tests/test_place.c place.c place.h
	${CC} -std=gnu99 -pedantic -Wall -g -D_DEFAULT_SOURCE -o tests/test_place tests/test_place.c place.c
	./tests/test_place

# the user's config library goes on pdwm's own library path only (libpath.h)
test: test-libpath
clean: clean-libpath
.PHONY: test-libpath clean-libpath

test-libpath: tests/test_libpath.c libpath.c libpath.h
	${CC} -std=gnu99 -pedantic -Wall -g -D_DEFAULT_SOURCE -o tests/test_libpath tests/test_libpath.c libpath.c
	./tests/test_libpath

clean-libpath:
	rm -f tests/test_libpath

test-layout: pdwm-layout tests/fake-pdwm.c ipc.c ipc.h
	${CC} -std=gnu99 -pedantic -Wall -g -D_DEFAULT_SOURCE -o tests/fake-pdwm tests/fake-pdwm.c ipc.c
	sh tests/test_layout.sh ./pdwm-layout ./tests/fake-pdwm

# dwmblocks in stdout mode, built with the sanitizers
test: test-blocks
clean: clean-blocks
.PHONY: test-blocks clean-blocks

clean-blocks:
	rm -f tests/dwmblocks-san

test-blocks: dwmblocks.c dwmblocks.h tests/test_dwmblocks.sh
	${CC} ${PDWM_CFLAGS} -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer \
		-o tests/dwmblocks-san dwmblocks.c ${LIBS_BLOCKS}
	ASAN_OPTIONS=detect_leaks=0 sh tests/test_dwmblocks.sh ./tests/dwmblocks-san

# the window manager itself, on its own Xvfb with two monitors
test: test-wm
clean: clean-wm
.PHONY: test-wm clean-wm

clean-wm:
	rm -f tests/xwin

test-wm: pdwm pdwm-msg tests/xwin.c tests/test_wm.sh
	${CC} -std=gnu99 -pedantic -Wall -g -o tests/xwin tests/xwin.c -lX11
	sh tests/test_wm.sh ./pdwm ./pdwm-msg ./tests/xwin

dwm-conf: ${OBJ_PDWM}
	${CC} ${CPPFLAGS} ${CFLAGS} -fPIC -c pdwmc/$@.c
	${CC} ${CFLAGS} -shared $@.o -o libdwm-conf.so ${LDFLAGS}

dwmblocks: ${OBJ_BLOCKS}
	${CC} ${CFLAGS} -o $@ ${OBJ_BLOCKS} ${LDFLAGS} ${LIBS_BLOCKS}

clean:
	rm -f pdwm pdwm-msg pdwm-layout tests/test_ipc tests/test_place tests/fake-pdwm dwmblocks ${OBJ} ${OBJ_BLOCKS} dwm-${VERSION}.tar.gz *.orig *.rej *.so

dist: clean
	mkdir -p dwm-${VERSION}
	cp -R LICENSE Makefile README.md config.mk\
		dwm.1 drw.h util.h ipc.h place.h ipccmd.c dock.c pdwm-msg.c pdwm-layout.c ${SRC} transient.c \
		dwm-${VERSION}
	tar -cf dwm-${VERSION}.tar dwm-${VERSION}
	gzip dwm-${VERSION}.tar
	rm -rf dwm-${VERSION}

install: all
	mkdir -p ${DESTDIR}${PREFIX}/bin
	cp -f pdwm pdwm-msg pdwm-layout dwmblocks ${DESTDIR}${PREFIX}/bin
	chmod 755 ${DESTDIR}${PREFIX}/bin/pdwm
	chmod 755 ${DESTDIR}${PREFIX}/bin/pdwm-msg
	chmod 755 ${DESTDIR}${PREFIX}/bin/pdwm-layout
	chmod 755 ${DESTDIR}${PREFIX}/bin/dwmblocks
	mkdir -p ${DESTDIR}${MANPREFIX}/man1
	cp -f dwm.1 ${DESTDIR}${MANPREFIX}/man1/dwm.1
	mkdir -p ${DESTDIR}${PREFIX}/share/phyos/dwm/icons
	cp -f patches/icons/*.png ${DESTDIR}${PREFIX}/share/phyos/dwm/icons
	mkdir -p $(DESTDIR)${PREFIX}/share/xsessions
	cp -f patches/pdwm.desktop ${DESTDIR}${PREFIX}/share/xsessions/pdwm.desktop
	mkdir -p ${DESTDIR}${PREFIX}/lib
	cp -f libdwm-conf.so ${DESTDIR}${PREFIX}/lib
	mkdir -p ${DESTDIR}${PREFIX}/lib/pkgconfig
	cp -f dwm-conf.pc ${DESTDIR}${PREFIX}/lib/pkgconfig
	for f in ${CONF_FILES}; do install -Dm644 pdwmc/$$f ${DESTDIR}/etc/xdg/pdwm/$$f; done

install_pdwm:
	mkdir -p ${DESTDIR}${PREFIX}/bin
	cp -f pdwm pdwm-msg pdwm-layout ${DESTDIR}${PREFIX}/bin
	chmod 755 ${DESTDIR}${PREFIX}/bin/pdwm
	chmod 755 ${DESTDIR}${PREFIX}/bin/pdwm-msg
	chmod 755 ${DESTDIR}${PREFIX}/bin/pdwm-layout
	mkdir -p $(DESTDIR)${PREFIX}/share/xsessions
	cp -f patches/pdwm.desktop ${DESTDIR}${PREFIX}/share/xsessions/pdwm.desktop
	mkdir -p ${DESTDIR}${PREFIX}/lib
	cp -f libdwm-conf.so ${DESTDIR}${PREFIX}/lib
	mkdir -p ${DESTDIR}${PREFIX}/lib/pkgconfig
	cp -f dwm-conf.pc ${DESTDIR}${PREFIX}/lib/pkgconfig
	for f in ${CONF_FILES}; do install -Dm644 pdwmc/$$f ${DESTDIR}/etc/xdg/pdwm/$$f; done

uninstall:
	rm -f ${DESTDIR}${PREFIX}/bin/pdwm \
		${DESTDIR}${PREFIX}/bin/pdwm-msg \
		${DESTDIR}${PREFIX}/bin/pdwm-layout \
		${DESTDIR}${PREFIX}/bin/dwmblocks \
		${DESTDIR}${MANPREFIX}/man1/dwm.1
	rm -rf ${DESTDIR}${PREFIX}/share/phyos/dwm
	rm -f ${DESTDIR}${PREFIX}/share/xsessions/pdwm.desktop
	rm -f ${DESTDIR}${PREFIX}/lib/libdwm-conf.so \
		${DESTDIR}${PREFIX}/lib/pkgconfig/dwm-conf.pc

.PHONY: all dwm-conf options clean test test-ipc test-place test-layout dist install install_pdwm uninstall
