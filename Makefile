test: build
	mkdir -p output
	./saait

build: clean
	cc -ggdb saait.c -o saait -Wall -std=c99

clean:
	rm -f saait
