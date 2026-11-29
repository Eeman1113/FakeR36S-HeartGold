test: layout_test pace_test menu_test
	./layout_test
	./pace_test
	SDL_VIDEODRIVER=$${SDL_VIDEODRIVER:-dummy} ./menu_test
layout_test: layout_test.c ../shim/layout.h
	$(CC) -std=c99 -Wall -Wextra -O1 -o $@ layout_test.c
pace_test: pace_test.c ../shim/hgshim.c ../shim/layout.h ../shim/compose.h
	$(CC) -std=gnu99 -O1 -w $$(sdl2-config --cflags) -o $@ pace_test.c $$(sdl2-config --libs) -ldl
menu_test: menu_test.c ../shim/hgshim.c ../shim/layout.h ../shim/compose.h
	$(CC) -std=gnu99 -O1 -w $$(sdl2-config --cflags) -o $@ menu_test.c ../shim/hgshim.c $$(sdl2-config --libs) -ldl
clean:
	rm -f layout_test pace_test menu_test
