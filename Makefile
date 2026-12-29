# pdwm - shared library configuration window manager for phyOS
# dwm - dynamic window manager
# See LICENSE file for copyright and license details.

include config.mk

SRC = drw.c pdwm.c util.c ipc.c
OBJ = ${SRC:.c=.o}
OBJ_PDWM = pdwmc/*
# per-user config template that pdwmc copies to ~/.config/phyos/pdwm (pdwmc -g)
CONF_FILES = appearance buttons keys rules colors.h dwm.h dwm-conf.c
SRC_BLOCKS = dwmblocks.c
OBJ_BLOCKS = ${SRC_BLOCKS:.c=.o}

all: options pdwm pdwm-msg dwmblocks dwm-conf

options:
	@echo dwm build options:
	@echo "CFLAGS   = ${CFLAGS}"
	@echo "LDFLAGS  = ${LDFLAGS}"
	@echo "CC       = ${CC}"

%.o: %.c
	${CC} -c ${CFLAGS} $<

${OBJ}: config.h config.mk

pdwm.o: ipc.h ipccmd.c

ipc.o: ipc.h

${OBJ_BLOCKS}: dwmblocks.h

pdwm: dwm-conf ${OBJ}
	${CC} -o $@ ${OBJ} ${LDFLAGS}

pdwm-msg: pdwm-msg.c ipc.c ipc.h
	${CC} -std=gnu99 -pedantic -Wall -Os -D_DEFAULT_SOURCE -o $@ pdwm-msg.c ipc.c

# IPC unit tests: need only libc, no X server
test-ipc: tests/test_ipc.c ipc.c ipc.h
	${CC} -std=gnu99 -pedantic -Wall -g -D_DEFAULT_SOURCE -o tests/test_ipc tests/test_ipc.c ipc.c
	./tests/test_ipc

dwm-conf: ${OBJ_PDWM}
	${CC} -c pdwmc/$@.c -fPIC
	${CC} -shared $@.o -o libdwm-conf.so

dwmblocks: ${OBJ_BLOCKS}
	${CC} -o $@ ${OBJ_BLOCKS} ${LDFLAGS_BLOCKS}

clean:
	rm -f pdwm pdwm-msg tests/test_ipc dwmblocks ${OBJ} ${OBJ_BLOCKS} dwm-${VERSION}.tar.gz *.orig *.rej *.so

dist: clean
	mkdir -p dwm-${VERSION}
	cp -R LICENSE Makefile README config.mk\
		dwm.1 drw.h util.h keys.h ipc.h ipccmd.c pdwm-msg.c ${SRC} transient.c \
		dwm-${VERSION}
	tar -cf dwm-${VERSION}.tar dwm-${VERSION}
	gzip dwm-${VERSION}.tar
	rm -rf dwm-${VERSION}

install: all
	mkdir -p ${DESTDIR}${PREFIX}/bin
	cp -f pdwm pdwm-msg dwmblocks ${DESTDIR}${PREFIX}/bin
	chmod 755 ${DESTDIR}${PREFIX}/bin/pdwm
	chmod 755 ${DESTDIR}${PREFIX}/bin/pdwm-msg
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
	cp -f pdwm pdwm-msg ${DESTDIR}${PREFIX}/bin
	chmod 755 ${DESTDIR}${PREFIX}/bin/pdwm
	chmod 755 ${DESTDIR}${PREFIX}/bin/pdwm-msg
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
		${DESTDIR}${PREFIX}/bin/dwmblocks \
		${DESTDIR}${MANPREFIX}/man1/dwm.1
	rm -rf ${DESTDIR}${PREFIX}/share/phyos/dwm
	rm -f ${DESTDIR}${PREFIX}/share/xsessions/pdwm.desktop
	rm -f ${DESTDIR}${PREFIX}/lib/libdwm-conf.so \
		${DESTDIR}${PREFIX}/lib/pkgconfig/dwm-conf.pc

.PHONY: all dwm-conf options clean test-ipc dist install install_pdwm uninstall
