#include "common.h"

int main(int argc, char *argv[]) {
    	if (argc < 2) {
		fprintf(stderr, "Uzycie: %s <numer_kasy>\n", argv[0]);
		exit(EXIT_FAILURE);
	}
	int nr_kasy = atoi(argv[1]);

	key_t klucz_shm = ftok(KLUCZ_SHM_PATH, KLUCZ_SHM_ID);
	key_t klucz_sem = ftok(KLUCZ_SHM_PATH, KLUCZ_SEM_ID);

	int shm_id = shmget(klucz_shm, sizeof(StacjaPaliw), 0600);
	int sem_id = semget(klucz_sem, LICZBA_SEMAFOROW, 0600);
	if (shm_id == -1 || sem_id == -1) {
		perror("Kasjer: blad dostepu do IPC");
		exit(EXIT_FAILURE);
	}

	StacjaPaliw *stacja = (StacjaPaliw *)shmat(shm_id, NULL, 0);
	if (stacja == (void *)-1) {
		perror("Kasjer: blad shmat");
		exit(EXIT_FAILURE);
	}

	char nazwa[32];
	snprintf(nazwa, sizeof(nazwa), "KASJER_%d", nr_kasy + 1);

	zapisz_log(nazwa, "Stanowisko kasowe uruchomione i podlaczone do pamieci stacji");

	while (1) {
		sem_czekaj(sem_id, SEM_MUTEX_STACJA);
		int otwarta = stacja->stacja_otwarta;
		int ewakuacja = stacja->ewakuacja;
		sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

		if (!otwarta || ewakuacja) {
			break;
		}
		usleep(200000);
	}

	zapisz_log(nazwa, "Zamykanie kasy i konczenie pracy");
	shmdt(stacja);
	return 0;
}
