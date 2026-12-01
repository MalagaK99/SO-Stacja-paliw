CC = gcc
CFLAGS = -Wall -Wextra -std=gnu99

all: symulacja kierownik kasjer kierowca

symulacja: symulacja.c common.c common.h
	$(CC) $(CFLAGS) -o symulacja symulacja.c common.c

kierownik: kierownik.c common.c common.h
	$(CC) $(CFLAGS) -o kierownik kierownik.c common.c

kasjer: kasjer.c common.c common.h
	$(CC) $(CFLAGS) -o kasjer kasjer.c common.c

kierowca: kierowca.c common.c common.h
	$(CC) $(CFLAGS) -o kierowca kierowca.c common.c

clean:
	rm -f symulacja kierownik kasjer kierowca symulacja_log.txt
