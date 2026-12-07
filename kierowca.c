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
	srand(time(NULL) ^ (getpid() << 16));

	key_t klucz_shm = ftok(KLUCZ_SHM_PATH, KLUCZ_SHM_ID);
	key_t klucz_sem = ftok(KLUCZ_SHM_PATH, KLUCZ_SEM_ID);

	int shm_id = shmget(klucz_shm, sizeof(StacjaPaliw), 0600);
	int sem_id = semget(klucz_sem, LICZBA_SEMAFOROW, 0600);
	if (shm_id == -1 || sem_id == -1) {
		perror("Kierowca: blad dostepu do IPC");
		exit(EXIT_FAILURE);
	}

	StacjaPaliw *stacja = (StacjaPaliw *)shmat(shm_id, NULL, 0);
	if (stacja == (void *)-1) {
		perror("Kierowca: blad shmat");
		exit(EXIT_FAILURE);
	}

	int los = rand() % 100;
	TypKlienta typ;
	int czy_ciezarowka = 0;


	if (los < 2) {
		typ = TYLKO_SKLEP;
	} else if (los < 7) {
		typ = PALIWO_NIEOBSLUGIWANE;
	} else if (los < 17) {
		typ = POJAZD_ELEKTRYCZNY;
	} else if (los < 30) {
		typ = PALIWO_LPG;
	} else {
		typ = (TypKlienta)(rand() % 4);
		if ((typ == PALIWO_B7 || typ == PALIWO_B10) && (rand() % 100 < 20)) {
			czy_ciezarowka = 1;
		}
	}

	if (typ == PALIWO_NIEOBSLUGIWANE) {
		zapisz_log("Kierowca", "Nadjechal pojazd z paliwem CNG/H2 - brak dystrybutora, odjezdza.");
		shmdt(stacja);
		return 0;
	}

	char info[128];
	snprintf(info, sizeof(info), "Przyjechal klient (typ: %d, ciezarowka: %d)", typ, czy_ciezarowka);
	zapisz_log("Kierowca", info);

	shmdt(stacja);
	return 0;
}
