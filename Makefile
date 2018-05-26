include config.mk

NAME = saait
VERSION = 0.2
SRC = \
	saait.c
HDR = \
	arg.h\
	config.h
BIN = \
	saait
MAN1 = \
	saait.1
DOC = \
	LICENSE\
	README

OBJ = ${SRC:.c=.o}

all: ${BIN}

.o:
	${CC} ${LDFLAGS} -o $@ ${LIBS}

.c.o:
	${CC} -c ${CFLAGS} ${CPPFLAGS} -o $@ -c $<

dist:
	rm -rf ${NAME}-${VERSION}
	mkdir -p ${NAME}-${VERSION}
	cp -f ${MAN1} ${HDR} ${SRC} ${DOC} \
		Makefile config.mk \
		config.cfg print.css style.css \
		${NAME}-${VERSION}
	# pages and templates examples.
	cp -rf pages templates ${NAME}-${VERSION}
	# make tarball
	tar -cf - ${NAME}-${VERSION} | \
		gzip -c > ${NAME}-${VERSION}.tar.gz
	rm -rf ${NAME}-${VERSION}

${OBJ}: config.mk ${HDR}

saait: saait.o
	${CC} -o $@ saait.o ${LDFLAGS}

clean:
	rm -f ${BIN} ${OBJ} ${NAME}-${VERSION}.tar.gz

install: all
	# installing executable files.
	mkdir -p ${DESTDIR}${PREFIX}/bin
	cp -f ${BIN} ${DESTDIR}${PREFIX}/bin
	for f in ${BIN}; do chmod 755 ${DESTDIR}${PREFIX}/bin/$$f; done
	# installing example files.
	mkdir -p ${DESTDIR}${PREFIX}/share/${NAME}
	cp -f \
		README\
		print.css\
		style.css\
		config.cfg\
		${DESTDIR}${PREFIX}/share/${NAME}
	# pages and templates examples.
	cp -rf pages templates ${DESTDIR}${PREFIX}/share/${NAME}
	# installing manual pages.
	mkdir -p ${DESTDIR}${MANPREFIX}/man1
	cp -f ${MAN1} ${DESTDIR}${MANPREFIX}/man1
	for m in ${MAN1}; do chmod 644 ${DESTDIR}${MANPREFIX}/man1/$$m; done

uninstall:
	# removing executable files.
	for f in ${BIN}; do rm -f ${DESTDIR}${PREFIX}/bin/$$f; done
	# removing example files.
	rm -f \
		${DESTDIR}${PREFIX}/share/${NAME}/README\
		${DESTDIR}${PREFIX}/share/${NAME}/print.css\
		${DESTDIR}${PREFIX}/share/${NAME}/style.css\
		${DESTDIR}${PREFIX}/share/${NAME}/config.cfg
	# pages and templates examples.
	rm -rf ${DESTDIR}${PREFIX}/share/${NAME}/templates \
		${DESTDIR}${PREFIX}/share/${NAME}/pages
	-rmdir ${DESTDIR}${PREFIX}/share/${NAME}
	# removing manual pages.
	for m in ${MAN1}; do rm -f ${DESTDIR}${MANPREFIX}/man1/$$m; done

.PHONY: all clean dist install uninstall
