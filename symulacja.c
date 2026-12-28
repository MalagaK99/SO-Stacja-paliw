#include "common.h"
#include <sys/wait.h>
#include <signal.h>

int msg_id = -1;

int shm_id = -1;
int sem_id = -1;
StacjaPaliw *stacja = NULL;

volatile sig_atomic_t przerwano = 0;

void sprzataj_zasoby() {
	if (stacja != NULL && stacja != (void *)-1) {
		if (shmdt(stacja) == -1) {
			perror("Blad odlaczenia pamieci dzielonej(shmdt)");
		}
	}
	if (shm_id != -1) {
		if (shmctl(shm_id, IPC_RMID, NULL) == -1) {
			perror("Blad usuniecia pamieci dzielonej(shmctl)");
		}
	}
	if (sem_id != -1) {
		if (semctl(sem_id, 0, IPC_RMID) == -1) {
			perror("Blad usuniecia semaforow(semctl)");
		}
	}

	if (msg_id != -1) {
		if (msgctl(msg_id, IPC_RMID, NULL) == -1) {
			perror("Blad usunieccia kolejki komunikatow(msgctl)");
		}
	}
	zapisz_log("Symulacja", "Zasoby IPC zostaly poprawnie usuniete.");
}


void obsluga_sigint(int sig) {
	(void)sig;
	przerwano = 1;
}


int main() {
	atexit(sprzataj_zasoby);
	signal(SIGINT, obsluga_sigint);

	zapisz_log("Symulacja", "Inicjalizacja systemu stacji paliw...");

	key_t klucz_shm = ftok(KLUCZ_SHM_PATH, KLUCZ_SHM_ID);
	key_t klucz_sem = ftok(KLUCZ_SHM_PATH, KLUCZ_SEM_ID);

	key_t klucz_msg = ftok(KLUCZ_SHM_PATH, KLUCZ_MSG_ID);
	if (klucz_msg == -1) {
		perror("Blad ftok dla kolejki");
		exit(EXIT_FAILURE);
	}

	msg_id = msgget(klucz_msg, IPC_CREAT | IPC_EXCL | 0600);
	if (msg_id == -1) {
		perror("Blad msgget");
		exit(EXIT_FAILURE);
	}

	if (klucz_shm == -1 || klucz_sem == -1) {
		perror("Blad ftok");
		exit(EXIT_FAILURE);
	}

	shm_id = shmget(klucz_shm, sizeof(StacjaPaliw), IPC_CREAT | IPC_EXCL | 0600);
	if (shm_id == -1) {
		perror("Blad shmget");
		exit(EXIT_FAILURE);
	}

	stacja = (StacjaPaliw *)shmat(shm_id, NULL, 0);
	if (stacja == (void *)-1) {
		perror("Blad shmat");
                exit(EXIT_FAILURE);
	}

	sem_id = semget(klucz_sem, LICZBA_SEMAFOROW, IPC_CREAT | IPC_EXCL | 0600);
	if (sem_id == -1) {
		perror("Blad semget");
                exit(EXIT_FAILURE);
	}

	if (semctl(sem_id, SEM_MUTEX_STACJA, SETVAL, 1) == -1 || semctl(sem_id, SEM_PARKING, SETVAL, MIEJSCA_PARKINGOWE) == -1) {
		perror("Blad semctl(SETVAL)");
                exit(EXIT_FAILURE);
	}


	//inicjalizacja stanu poczatkowego
	memset(stacja, 0, sizeof(StacjaPaliw));
	stacja->stacja_otwarta = 1;
	stacja->ewakuacja = 0;
	stacja->aktywne_kasy = 1;
	stacja->godzina = 8;

	for (int i = 0; i < LICZBA_DYSTRYBUTOROW; i++) {
		stacja->dystrybutory[i].aktywne = 1;
	}

 	for (int i = 0; i < LICZBA_LADOWAREK; i++) {
                stacja->ladowarki[i].aktywne = 1;
        }

	zapisz_log("Symulacja", "Pamieci dzielone i semafory zainicjalizowane");

	//uruchomienie procesu kierownika
	pid_t pid_kierownika = fork();
	if (pid_kierownika == -1) {
		perror("Blad fork dla kierownika");
		exit(EXIT_FAILURE);
	} else if (pid_kierownika == 0) {
		//proces potomny odpala kierownika
		signal(SIGINT, SIG_IGN);
		execl("./kierownik", "kierownik", NULL);
		perror("Blad execl dla kierownika");
		_exit(EXIT_FAILURE);
	}

	for (int i = 0; i < LICZBA_KAS; i++) {
		pid_t pid_kasy = fork();
		if (pid_kasy == -1) {
			perror("Blad fork dla kasjera");
			exit(EXIT_FAILURE);
		} else if (pid_kasy == 0) {
			char nr_kasy[8];
			snprintf(nr_kasy, sizeof(nr_kasy), "%d", i);
			signal(SIGINT, SIG_IGN);
			execl("./kasjer", "kasjer", nr_kasy, NULL);
			perror("Blad execl dla kasjera");
			_exit(EXIT_FAILURE);
		}
	}
	srand(time(NULL));
	time_t start_symulacji = time(NULL);
	int czas_trwania_sekundy = 16; //16h symulacji (od 8 do 24)
	while (!przerwano && time(NULL) - start_symulacji < czas_trwania_sekundy) {
		sem_czekaj(sem_id, SEM_MUTEX_STACJA);
		int stop = (!stacja->stacja_otwarta || stacja->ewakuacja);
		sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
		if (stop) break;

		while (waitpid(-1, NULL, WNOHANG) > 0);

		pid_t pid_auta = fork();
		if (pid_auta == -1) {
			perror("Blad fork dla kierowcy");
			exit(EXIT_FAILURE);
		} else if (pid_auta == 0) {
			signal(SIGINT, SIG_IGN);
			execl("./kierowca", "kierowca", NULL);
			perror("Blad execl dla kierowcy");
			_exit(EXIT_FAILURE);
		}
		usleep((rand() % 250 + 150) * 1000);
	}

	sem_czekaj(sem_id, SEM_MUTEX_STACJA);

	if (przerwano) {
		stacja->ewakuacja = 1;
	}
	stacja->stacja_otwarta = 0;
	sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

	if (przerwano) {
		zapisz_log("Symulacja", "Otrzymano SIGINT. Ewakuacja i oczekiwanie na zakonczenie procesow...");
	}

	while (1) {
		pid_t w = wait(NULL);
		if (w == -1 && errno == EINTR) continue;
		if (w <= 0) break;
	}

	zapisz_log("Symulacja", "Zakonczono dzialanie symulacji.");
	return 0;
}
