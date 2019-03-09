# customize below to fit your system

# paths
PREFIX = /usr/local
MANPREFIX = ${PREFIX}/man
DOCPREFIX = ${PREFIX}/share/doc/saait

# compiler and linker
CC = cc

SAAIT_CFLAGS = ${CFLAGS}
SAAIT_LDFLAGS = ${LDFLAGS}
SAAIT_CPPFLAGS = -D_DEFAULT_SOURCE

# debug
#SAAIT_CFLAGS = -fstack-protector-all -O0 -g -std=c99 -Wall -Wextra -pedantic
#SAAIT_LDFLAGS =
