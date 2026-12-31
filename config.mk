# dwm version
VERSION = 1.4

# Customize below to fit your system

# paths
PREFIX = /usr
MANPREFIX = ${PREFIX}/share/man

X11INC = /usr/X11R6/include
X11LIB = /usr/X11R6/lib

# Xinerama, comment if you don't want it
XINERAMALIBS  = -lXinerama
XINERAMAFLAGS = -DXINERAMA

# Imlib2 for png support
IMLIB2 = -lImlib2

# freetype
FREETYPELIBS = -lfontconfig -lXft
FREETYPEINC = /usr/include/freetype2
# OpenBSD (uncomment)
#FREETYPEINC = ${X11INC}/freetype2

# includes and libs
INCS = -I${X11INC} -I${FREETYPEINC}
LIBS = -L${X11LIB} -lX11 ${XINERAMALIBS} ${FREETYPELIBS} ${IMLIB2} -lX11-xcb -lxcb -lxcb-res -lXrender -L. -ldwm-conf

# flags
# pdwm's own flags stay apart from CFLAGS/CPPFLAGS/LDFLAGS, so the ones makepkg (or
# "make CFLAGS=...") passes are used as well: _FORTIFY_SOURCE, -z relro/now, sanitizers
PDWM_CPPFLAGS = -D_DEFAULT_SOURCE -D_BSD_SOURCE -D_POSIX_C_SOURCE=200809L -DVERSION=\"${VERSION}\" ${XINERAMAFLAGS}
PDWM_CFLAGS = -std=gnu99 -pedantic -Wall -Wno-deprecated-declarations ${INCS} ${PDWM_CPPFLAGS}
CFLAGS ?= -Os
LDFLAGS ?=
LIBS_BLOCKS = -L${X11LIB} -lX11 -lconfig

# Solaris
#CFLAGS = -fast ${INCS} -DVERSION=\"${VERSION}\"
#LDFLAGS = ${LIBS}

# compiler and linker
CC = cc
