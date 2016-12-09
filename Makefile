test: build
	mkdir -p output
	./saait `ls -1r pages/*.cfg`

build: clean
	cc -g -ggdb saait.c -o saait -Wall -std=c99 -Wextra -pedantic -D_DEFAULT_SOURCE

clean:
	rm -f saait
