test: layout_test
	./layout_test
layout_test: layout_test.c ../shim/layout.h
	$(CC) -std=c99 -Wall -Wextra -O1 -o $@ layout_test.c
clean:
	rm -f layout_test
