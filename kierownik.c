#include "common.h"

int main() {
	key_t klucz_shm = ftok(KLUCZ_SHM_PATH, KLUCZ_SHM_ID);
	key_t klucz_sem = ftok(KLUCZ_SHM_PATH, KLUCZ_SEM_ID);

	int shm_id = shmget(klucz_shm, sizeof(StacjaPaliw), 0600);
	int sem_id = semget(klucz_sem, LICZBA_SEMAFOROW, 0600);
	if (shm_id == -1 || sem_id == -1) {
		perror("Kierownik: blad dostepu do IPC");
		exit(EXIT_FAILURE);
	}

	StacjaPaliw *stacja = (StacjaPaliw *)shmat(shm_id, NULL, 0);
	if (stacja == (void *)-1) {
		perror("Kierwonik: blad shmat");
		exit(EXIT_FAILURE);
	}

	zapisz_log("Kierownik", "Kierownik stacji objal zmiane");

	while (1) {
		sem_czekaj(sem_id, SEM_MUTEX_STACJA);
		int otwarta = stacja->stacja_otwarta;
		int ewakuacja = stacja->ewakuacja;
		sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

		if (!otwarta || ewakuacja) {
			break;
		}
		usleep(300000);
	}

	zapisz_log("Kierownik", "Kierownik konczy zmiane");
	shmdt(stacja);
	return 0;
}
