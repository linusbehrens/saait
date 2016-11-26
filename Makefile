test: build
	./saait

build: clean
	cc -ggdb saait.c -o saait -Wall -std=c99 -Wextra -pedantic

clean:
	rm -f saait
