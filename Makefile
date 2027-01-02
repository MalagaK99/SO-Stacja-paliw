CC = gcc
CFLAGS = -Wall -Wextra -Wpedantic -std=c11 -O2 -D_XOPEN_SOURCE=700

TARGETS = symulacja kierownik kasjer kierowca

all: $(TARGETS)

symulacja: symulacja.c common.c common.h
	$(CC) $(CFLAGS) symulacja.c common.c -o symulacja

kierownik: kierownik.c common.c common.h
	$(CC) $(CFLAGS) kierownik.c common.c -o kierownik

kasjer: kasjer.c common.c common.h
	$(CC) $(CFLAGS) kasjer.c common.c -o kasjer

kierowca: kierowca.c common.c common.h
	$(CC) $(CFLAGS) kierowca.c common.c -o kierowca

clean:
	rm -f $(TARGETS) symulacja_log.txt kierownik_cmd.txt

.PHONY: all clean
