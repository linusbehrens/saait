test: build
	mkdir -p output
	./saait `ls -1r pages/*.cfg`

build: clean
	cc -ggdb saait.c -o saait -Wall -std=c99 -Wextra -pedantic

clean:
	rm -f saait
