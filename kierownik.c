#include "common.h"
#include <signal.h>

volatile sig_atomic_t sygnal_zamknij_dystrybutor = 0;

void obsluga_sigusr1(int sig) {
	(void)sig;
	sygnal_zamknij_dystrybutor = 1;
}

volatile sig_atomic_t sygnal_ewakuacja = 0;

void obsluga_sigusr2(int sig) {
	(void)sig;
	sygnal_ewakuacja = 1;
}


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

	signal(SIGUSR1, obsluga_sigusr1);
	signal(SIGUSR2, obsluga_sigusr2);

	while (1) {
		sem_czekaj(sem_id, SEM_MUTEX_STACJA);
		int otwarta = stacja->stacja_otwarta;
		int ewakuacja = stacja->ewakuacja;
		sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

		if (sygnal_zamknij_dystrybutor) {
			sygnal_zamknij_dystrybutor = 0;
			sem_czekaj(sem_id, SEM_MUTEX_STACJA);
			int zamkniety = -1;
			for (int i = LICZBA_DYSTRYBUTOROW - 1; i >= 0; i++) {
				if (stacja->dystrybutory[i].aktywne) {
					stacja->dystrybutory[i].aktywne = 0;
					zamkniety = i;
					break;
				}
			}
			sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

			if (zamkniety != -1) {
				char info[128];
				snprintf(info, sizeof(info), "SYGNAL 1 (SIGUSR1): Zamknieto dystrybutor nr %d!", zamkniety + 1);
				zapisz_log("Kierownik", info);
			} else {
				zapisz_log("Kierownik", "SYGNAL 1 (SIGUSR1): Wszystkie dystrybutory sa juz zamkniete.");
			}
		}

		if (sygnal_ewakuacja) {
			sygnal_ewakuacja = 0;
			sem_czekaj(sem_id, SEM_MUTEX_STACJA);
			stacja->ewakuacja = 1;
			stacja->stacja_otwarta = 0;
			sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

			zapisz_log("Kierownik", "SYGNAL 2 (SIGUSR2): ZARZADZONO EWAKUACJE STACJI! Wszyscy opuszczaja teren.");
			break;
		}

		if (!otwarta || ewakuacja) {
			break;
		}
		usleep(300000);
	}

	zapisz_log("Kierownik", "Kierownik konczy zmiane");
	shmdt(stacja);
	return 0;
}
