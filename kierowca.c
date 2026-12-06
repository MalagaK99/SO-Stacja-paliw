#include "common.h"

int czy_pasuje_stanowisko(int nr_stanowiska, TypKlienta typ, int czy_ciezarowka) {
	if (czy_ciezarowka) {
		return (nr_stanowiska == 7 && (typ == PALIWO_B7 || typ == PALIWO_B10));
	}
	if (nr_stanowiska == 7) return 0;
	if (typ == PALIWO_LPG) return (nr_stanowiska == 6);
	return (nr_stanowiska >= 0 && nr_stanowiska <=6);
}

int main() {
    printf("Dziala kierowca\n");
    return 0;
}
