#include "common.h"
#include <sys/wait.h>

static int msg_kasy[LICZBA_KAS] = { -1, -1, -1 };
static int msg_odp = -1;
static int shm_id = -1;
static int sem_id = -1;
static StacjaPaliw *stacja = NULL;
volatile sig_atomic_t przerwano = 0;
static void obsluga_zakonczenia(int sig) {
	(void)sig;
	przerwano = 1;
}

static void sprzataj_zasoby(void) {
	if (stacja != NULL && stacja != (void *)-1) {
		if (shmdt(stacja) == -1) zglos_blad("Symulacja: blad shmdt");
		stacja = NULL;
	}
	if (shm_id != -1) {
		if (shmctl(shm_id, IPC_RMID, NULL) == -1) zglos_blad("Symulacja: blad shmctl(IPC_RMID)");
		shm_id = -1;
	}
	if (sem_id != -1) {
		if (semctl(sem_id, 0, IPC_RMID) == -1) zglos_blad("Symulacja: blad semctl(IPC_RMID)");
		sem_id = -1;
	}
	for (int i = 0; i < LICZBA_KAS; i++) {
		if (msg_kasy[i] != -1) {
			if (msgctl(msg_kasy[i], IPC_RMID, NULL) == -1) zglos_blad("Symulacja: blad msgctl(kasa)");
			msg_kasy[i] = -1;
		}
	}
	if (msg_odp != -1) {
		if (msgctl(msg_odp, IPC_RMID, NULL) == -1) zglos_blad("Symulacja: blad msgctl(odp)");
		msg_odp = -1;
	}
	zapisz_log("Symulacja", "Zasoby IPC zostaly poprawnie usuniete.");
}

static void rozlicz_potomka(pid_t pid, pid_t pid_kierownika, const pid_t pid_kasjerow[LICZBA_KAS],
                            int *kierownik_zyje, int kasjer_zyje[LICZBA_KAS], int *aktywni_kierowcy) {
	if (pid_kierownika > 0 && pid == pid_kierownika) {
		*kierownik_zyje = 0;
		return;
	}
	for (int i = 0; i < LICZBA_KAS; i++) {
		if (pid_kasjerow[i] > 0 && pid == pid_kasjerow[i]) {
			kasjer_zyje[i] = 0;
			return;
		}
	}
	if (*aktywni_kierowcy > 0) {
		(*aktywni_kierowcy)--;
	}
}

static void zbierz_zakonczone(pid_t pid_kierownika, const pid_t pid_kasjerow[LICZBA_KAS],
                              int *kierownik_zyje, int kasjer_zyje[LICZBA_KAS], int *aktywni_kierowcy) {
	while (1) {
		pid_t w = waitpid(-1, NULL, WNOHANG);
		if (w > 0) {
			rozlicz_potomka(w, pid_kierownika, pid_kasjerow, kierownik_zyje, kasjer_zyje, aktywni_kierowcy);
			continue;
		}
		if (w == -1 && errno != ECHILD && errno != EINTR) {
			zglos_blad("Symulacja: blad waitpid(WNOHANG)");
		}
		break;
	}
}


static void uruchom_ewakuacje_symulacji(pid_t pid_kierownika, int kierownik_zyje) {
	int nowa = 0;
	sem_czekaj(sem_id, SEM_MUTEX_STACJA);
	if (!stacja->ewakuacja) {
		stacja->ewakuacja = 1;
		stacja->stacja_otwarta = 0;
		wyslij_ewakuacje_kasom(msg_kasy);
		nowa = 1;
	}
	sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
	if (nowa) {
		obudz_czekajacych(sem_id, stacja);
		if (kierownik_zyje && pid_kierownika > 0) {
			if (kill(pid_kierownika, SIGHUP) == -1 && errno != ESRCH) {
				zglos_blad("Symulacja: blad kill(kierownik, SIGHUP)");
			}
		}
	}
}


int main(int argc, char *argv[]) {
	int czas_trwania_s = DOMYSLNY_CZAS_SYMULACJI;
	int max_kierowcow = DOMYSLNY_MAX_KIEROWCOW;

	if (argc > 3) {
		fprintf(stderr, "Uzycie: %s [czas_sekundy 1..%d] [max_kierowcow 1..%d]\n",
		        argv[0], MAX_DOZWOLONY_CZAS, MAX_DOZWOLONY_KIEROWCOW);
		return EXIT_FAILURE;
	}

	if (argc >= 2 && parsuj_int_zakres(argv[1], 1, MAX_DOZWOLONY_CZAS, &czas_trwania_s) == -1) {
		fprintf(stderr, "Blad: niepoprawny czas symulacji '%s' (dozwolone: 1..%d s).\n",
		        argv[1], MAX_DOZWOLONY_CZAS);
		return EXIT_FAILURE;
	}

	if (argc >= 3 && parsuj_int_zakres(argv[2], 1, MAX_DOZWOLONY_KIEROWCOW, &max_kierowcow) == -1) {
		fprintf(stderr, "Blad: niepoprawny limit kierowcow '%s' (dozwolone: 1..%d).\n",
		        argv[2], MAX_DOZWOLONY_KIEROWCOW);
		return EXIT_FAILURE;
	}

	if (atexit(sprzataj_zasoby) != 0) {
		fprintf(stderr, "Symulacja: blad rejestracji atexit.\n");
		return EXIT_FAILURE;
	}

	if (ustaw_sygnal(SIGINT, obsluga_zakonczenia) == -1 ||
	    ustaw_sygnal(SIGTERM, obsluga_zakonczenia) == -1 ||
	    ustaw_sygnal(SIGHUP, obsluga_zakonczenia) == -1) {
		return EXIT_FAILURE;
	}

	char start_info[128];
	snprintf(start_info, sizeof(start_info),
	         "Inicjalizacja systemu (czas: %d s, limit rownoczesnych kierowcow: %d)...",
	         czas_trwania_s, max_kierowcow);
	zapisz_log("Symulacja", start_info);

	key_t klucz_shm = ftok(KLUCZ_SHM_PATH, KLUCZ_SHM_ID);
	key_t klucz_sem = ftok(KLUCZ_SHM_PATH, KLUCZ_SEM_ID);
	key_t klucz_odp = ftok(KLUCZ_SHM_PATH, KLUCZ_MSG_ODP);
	if (klucz_shm == -1 || klucz_sem == -1 || klucz_odp == -1) {
		zglos_blad("Symulacja: blad ftok");
		return EXIT_FAILURE;
	}

	for (int i = 0; i < LICZBA_KAS; i++) {
		key_t kk = ftok(KLUCZ_SHM_PATH, pobierz_klucz_msg_kasy(i));
		if (kk == -1) {
			zglos_blad("Symulacja: blad ftok dla kolejki kasy");
			return EXIT_FAILURE;
		}
		msg_kasy[i] = msgget(kk, IPC_CREAT | IPC_EXCL | 0600);
		if (msg_kasy[i] == -1) {
			zglos_blad("Symulacja: blad msgget(kasa)");
			return EXIT_FAILURE;
		}
	}


	msg_odp = msgget(klucz_odp, IPC_CREAT | IPC_EXCL | 0600);
	if (msg_odp == -1) {
		zglos_blad("Symulacja: blad msgget(odp)");
		return EXIT_FAILURE;
	}

	shm_id = shmget(klucz_shm, sizeof(StacjaPaliw), IPC_CREAT | IPC_EXCL | 0600);

	if (shm_id == -1) {
		zglos_blad("Symulacja: blad shmget");
		return EXIT_FAILURE;
	}
	stacja = (StacjaPaliw *)shmat(shm_id, NULL, 0);

	if (stacja == (void *)-1) {
		zglos_blad("Symulacja: blad shmat");
		return EXIT_FAILURE;
	}
	sem_id = semget(klucz_sem, LICZBA_SEMAFOROW, IPC_CREAT | IPC_EXCL | 0600);

	if (sem_id == -1) {
		zglos_blad("Symulacja: blad semget");
		return EXIT_FAILURE;
	}

	if (semctl(sem_id, SEM_MUTEX_STACJA, SETVAL, 1) == -1) {
		zglos_blad("Symulacja: blad semctl(SEM_MUTEX_STACJA)");
		return EXIT_FAILURE;
	}

	for (int i = 1; i < LICZBA_SEMAFOROW; i++) {
		if (semctl(sem_id, i, SETVAL, 0) == -1) {
			zglos_blad("Symulacja: blad semctl(SETVAL 0)");
			return EXIT_FAILURE;
		}
	}


	//inicjalizacja stanu poczatkowego
	memset(stacja, 0, sizeof(StacjaPaliw));
	stacja->stacja_otwarta = 1;
	stacja->aktywne_kasy = 1;
	stacja->godzina = 8;

	for (int i = 0; i < LICZBA_DYSTRYBUTOROW; i++) {
		stacja->dystrybutory[i].aktywne = 1;
	}

 	for (int i = 0; i < LICZBA_LADOWAREK; i++) {
                stacja->ladowarki[i].aktywne = 1;
        }

	zapisz_log("Symulacja", "Pamieci dzielone, semafory i kolejki zainicjalizowane");

	pid_t pid_kasjerow[LICZBA_KAS] = { -1, -1, -1 };
	int kierownik_zyje = 0;
	int kasjer_zyje[LICZBA_KAS] = { 0, 0, 0 };
	int aktywni_kierowcy = 0;
	int blad_krytyczny = 0;

	//uruchomienie procesu kierownika
	pid_t pid_kierownika = fork();
	if (pid_kierownika == -1) {
		zglos_blad("Blad fork dla kierownika");
		return EXIT_FAILURE;
	} else if (pid_kierownika == 0) {
		if (ustaw_sygnal(SIGINT, SIG_IGN) == -1) _exit(EXIT_FAILURE);
		execl("./kierownik", "kierownik", (char *)NULL);
		zglos_blad("Blad execl dla kierownika");
		_exit(EXIT_FAILURE);
	}
	kierownik_zyje = 1;

	for (int i = 0; i < LICZBA_KAS; i++) {
		pid_t pid_k = fork();
		if (pid_k == -1) {
			zglos_blad("Blad fork dla kasjera");
			blad_krytyczny = 1;
			break;
		} else if (pid_k == 0) {
			char nr_str[16];
			snprintf(nr_str, sizeof(nr_str), "%d", i);
			if (ustaw_sygnal(SIGINT, SIG_IGN) == -1) _exit(EXIT_FAILURE);
			execl("./kasjer", "kasjer", nr_str, (char *)NULL);
			zglos_blad("Symulacja: blad execl (kasjer)");
			_exit(EXIT_FAILURE);
		}
		pid_kasjerow[i] = pid_k;
		kasjer_zyje[i] = 1;
	}

	if (blad_krytyczny) {
		uruchom_ewakuacje_symulacji(pid_kierownika, kierownik_zyje);
	} else {
		srand((unsigned int)time(NULL));
		time_t start_symulacji = time(NULL);
		int ostatnia_godzina = 8;
		int komunikat_limitu = 0;
		while (!przerwano && time(NULL) - start_symulacji < czas_trwania_s) {
			int elap = (int)(time(NULL) - start_symulacji);
			int nowa_godz = (8 + elap) % 24;
			char log_kas[160];
			log_kas[0] = '\0';
			sem_czekaj(sem_id, SEM_MUTEX_STACJA);
			int stop = (!stacja->stacja_otwarta || stacja->zamykanie || stacja->ewakuacja);
			if (!stop && nowa_godz != ostatnia_godzina) {
				ostatnia_godzina = nowa_godz;
				stacja->godzina = nowa_godz;
				aktualizuj_liczbe_kas(stacja, log_kas, sizeof(log_kas));
			}
			sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
			if (log_kas[0] != '\0') zapisz_log("Symulacja", log_kas);
			if (stop) break;
			zbierz_zakonczone(pid_kierownika, pid_kasjerow,
			                  &kierownik_zyje, kasjer_zyje, &aktywni_kierowcy);
			if (aktywni_kierowcy >= max_kierowcow) {
				if (!komunikat_limitu) {
					zapisz_log("Symulacja", "Osiagnieto limit jednoczesnych procesow kierowcow - wstrzymano wjazdy.");
					komunikat_limitu = 1;
				}
				spij_ms(100);
				continue;
			}
			komunikat_limitu = 0;
			pid_t pid_auta = fork();
			if (pid_auta == -1) {
				zglos_blad("Symulacja: blad fork (kierowca)");
				blad_krytyczny = 1;
				break;
			} else if (pid_auta == 0) {
				if (ustaw_sygnal(SIGINT, SIG_IGN) == -1) _exit(EXIT_FAILURE);
				execl("./kierowca", "kierowca", (char *)NULL);
				zglos_blad("Symulacja: blad execl (kierowca)");
				_exit(EXIT_FAILURE);
			}
			aktywni_kierowcy++;
			spij_ms(150 + (rand() % 250));
		}
	}

	if (przerwano || blad_krytyczny) {
		zapisz_log("Symulacja", "Przerwano (SIGINT/SIGTERM lub blad) - ewakuacja i oczekiwanie na procesy...");
		uruchom_ewakuacje_symulacji(pid_kierownika, kierownik_zyje);
	} else {
		int nowe_zamkniecie = 0;
		sem_czekaj(sem_id, SEM_MUTEX_STACJA);

		if (!stacja->zamykanie && !stacja->ewakuacja) {
			stacja->zamykanie = 1;
			stacja->stacja_otwarta = 0;
			for (int i = 0; i < LICZBA_DYSTRYBUTOROW; i++) stacja->dystrybutory[i].aktywne = 0;
			for (int i = 0; i < LICZBA_LADOWAREK; i++) stacja->ladowarki[i].aktywne = 0;
			nowe_zamkniecie = 1;
		}
		sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

		if (nowe_zamkniecie) {
			obudz_czekajacych(sem_id, stacja);
			zapisz_log("Symulacja", "Koniec czasu - brak nowych wjazdow, obecni koncza i opuszczaja stacje.");
		}
	}

	while (aktywni_kierowcy > 0) {
		pid_t w = waitpid(-1, NULL, 0);
		if (w > 0) {
			rozlicz_potomka(w, pid_kierownika, pid_kasjerow,
			                &kierownik_zyje, kasjer_zyje, &aktywni_kierowcy);
			continue;
		}
		if (w == -1 && errno == EINTR) {
			if (przerwano) uruchom_ewakuacje_symulacji(pid_kierownika, kierownik_zyje);
			continue;
		}
		if (w == -1 && errno != ECHILD) {
			zglos_blad("Symulacja: blad waitpid (kierowcy)");
		}
		break;
	}

	KomunikatKasa koniec;
	memset(&koniec, 0, sizeof(koniec));
	koniec.mtype = MSG_KONIEC;
	for (int i = 0; i < LICZBA_KAS; i++) {
		if (kasjer_zyje[i] && msg_kasy[i] != -1) {
			while (msgsnd(msg_kasy[i], &koniec, sizeof(KomunikatKasa) - sizeof(long), 0) == -1) {
				if (errno == EINTR) continue;
				if (errno != EIDRM && errno != EINVAL) zglos_blad("Symulacja: blad msgsnd (MSG_KONIEC)");
				break;
			}
		}
	}

	if (kierownik_zyje && pid_kierownika > 0) {
		if (kill(pid_kierownika, SIGTERM) == -1 && errno != ESRCH) {
			zglos_blad("Symulacja: blad kill(kierownik, SIGTERM)");
		}
	}

	while (1) {
		pid_t w = waitpid(-1, NULL, 0);
		if (w > 0) {
			rozlicz_potomka(w, pid_kierownika, pid_kasjerow,
			                &kierownik_zyje, kasjer_zyje, &aktywni_kierowcy);
			continue;
		}
		if (w == -1 && errno == EINTR) continue;
		if (w == -1 && errno != ECHILD) {
			zglos_blad("Symulacja: blad waitpid (koniec)");
		}
		break;
	}
	zapisz_log("Symulacja", "Zakonczono dzialanie symulacji.");
	return blad_krytyczny ? EXIT_FAILURE : EXIT_SUCCESS;
}
