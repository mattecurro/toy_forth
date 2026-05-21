all: toy_forth

toy_forth: toy_forth.c
	$(CC) toy_forth.c -Wall -W -O2 -o toy_forth

clean: 
	rm -rf toy_forth