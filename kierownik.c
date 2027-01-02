#include "common.h"

volatile sig_atomic_t flaga_zamknij	= 0;
volatile sig_atomic_t flaga_otworz 	= 0;
volatile sig_atomic_t flaga_koniec	= 0;
volatile sig_atomic_t flaga_pozar	= 0;

static void obsluga_sigusr1(int sig)	{ (void)sig; flaga_zamknij = 1; }
static void obsluga_sigusr2(int sig)	{ (void)sig; flaga_otworz  = 1; }
static void obsluga_sigterm(int sig)	{ (void)sig; flaga_koniec  = 1; }
static void obsluga_sighup(int sig) 	{ (void)sig; flaga_pozar   = 1; }

static int wczytaj_nr_stanowiska(void) {
	int fd = open(PLIK_CMD_KIEROWNIK, O_RDONLY);

	if (fd == -1) {
		if (errno != ENOENT) zglos_blad("Kierownik: blad open(kierownik_cmd.txt)");
		return 0;
	}
	char buf[64];
	ssize_t n = read(fd, buf, sizeof(buf) - 1);

	if (n == -1) zglos_blad("Kierownik: blad read(kierownik_cmd.txt)");
	if (close(fd) == -1) zglos_blad("Kierownik: blad close(kierownik_cmd.txt)");

	if (unlink(PLIK_CMD_KIEROWNIK) == -1 && errno != ENOENT) {
		zglos_blad("Kierownik: blad unlink(kierownik_cmd.txt)");
	}

	if (n <= 0) return -1;
	buf[n] = '\0';
	int nr = 0;

	if (parsuj_int_zakres(buf, 1, LICZBA_DYSTRYBUTOROW + LICZBA_LADOWAREK, &nr) == -1) {
		return -1;
	}
	return nr;
}

static void powiadom_kase(int sem_id, StacjaPaliw *stacja, int sig) {
	sem_czekaj(sem_id, SEM_MUTEX_STACJA);
	pid_t pid_kasy = stacja->pid_kasjerow[0];
	sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

	if (pid_kasy > 0) {
		if (kill(pid_kasy, sig) == -1 && errno != ESRCH) {
			zglos_blad("Kierownik: blad kill (powiadomienie kasy)");
		}
	}
}

static Stanowisko *wskaznik_stanowiska(StacjaPaliw *stacja, int nr_1_do_10, int *out_sem) {
	if (nr_1_do_10 >= 1 && nr_1_do_10 <= LICZBA_DYSTRYBUTOROW) {
		int idx = nr_1_do_10 - 1;
		if (out_sem) *out_sem = SEM_DYST_BASE + idx;
		return &stacja->dystrybutory[idx];
	}

	if (nr_1_do_10 > LICZBA_DYSTRYBUTOROW &&
	    nr_1_do_10 <= LICZBA_DYSTRYBUTOROW + LICZBA_LADOWAREK) {
		int idx = nr_1_do_10 - LICZBA_DYSTRYBUTOROW - 1;
		if (out_sem) *out_sem = SEM_LAD_BASE + idx;
		return &stacja->ladowarki[idx];
	}
	return NULL;
}

int main(void) {

	if (ustaw_sygnal(SIGUSR1, obsluga_sigusr1) == -1 ||
	    ustaw_sygnal(SIGUSR2, obsluga_sigusr2) == -1 ||
	    ustaw_sygnal(SIGTERM, obsluga_sigterm) == -1 ||
	    ustaw_sygnal(SIGHUP,  obsluga_sighup)  == -1) {
		return EXIT_FAILURE;
	}


	key_t klucz_shm = ftok(KLUCZ_SHM_PATH, KLUCZ_SHM_ID);
	key_t klucz_sem = ftok(KLUCZ_SHM_PATH, KLUCZ_SEM_ID);
	if (klucz_shm == -1 || klucz_sem == -1) {
		zglos_blad("Kierownik: blad ftok");
		return EXIT_FAILURE;
	}

	int msg_kasy[LICZBA_KAS];
	for (int i = 0; i < LICZBA_KAS; i++) {
		key_t kk = ftok(KLUCZ_SHM_PATH, pobierz_klucz_msg_kasy(i));
		if (kk == -1) {
			zglos_blad("Kierownik: blad ftok dla kolejki kasy");
			return EXIT_FAILURE;
		}
		msg_kasy[i] = msgget(kk, 0600);
		if (msg_kasy[i] == -1) {
			zglos_blad("Kierownik: blad msgget");
			return EXIT_FAILURE;
		}
	}


	int shm_id = shmget(klucz_shm, sizeof(StacjaPaliw), 0600);
	int sem_id = semget(klucz_sem, LICZBA_SEMAFOROW, 0600);
	if (shm_id == -1 || sem_id == -1) {
		zglos_blad("Kierownik: blad dostepu do IPC");
		return EXIT_FAILURE;
	}

	StacjaPaliw *stacja = (StacjaPaliw *)shmat(shm_id, NULL, 0);
	if (stacja == (void *)-1) {
		zglos_blad("Kierwonik: blad shmat");
		return EXIT_FAILURE;
	}

	zapisz_log("Kierownik", "Objal zmiane. Sygnaly: USR1=zamknij, USR2=otworz, TERM=koniec dnia, HUP=pozar.");

	sigset_t maska, stara_maska;
	sigemptyset(&maska);
	sigaddset(&maska, SIGUSR1);
	sigaddset(&maska, SIGUSR2);
	sigaddset(&maska, SIGTERM);
	sigaddset(&maska, SIGHUP);
	if (sigprocmask(SIG_BLOCK, &maska, &stara_maska) == -1) {
		zglos_blad("Kierownik: blad sigprocmask");
		if (shmdt(stacja) == -1) zglos_blad("Kierownik: blad shmdt");
		return EXIT_FAILURE;
	}

while (1) {
		if (!flaga_zamknij && !flaga_otworz && !flaga_koniec && !flaga_pozar) {
			sigsuspend(&stara_maska);
		}
		if (flaga_zamknij) {
			flaga_zamknij = 0;
			int cel = wczytaj_nr_stanowiska();
			if (cel == -1) {
				zapisz_log("Kierownik", "SYGNAL 1: Bledny numer stanowiska w kierownik_cmd.txt (dozwolone 1..10).");
			} else {
				int zamkniety = -1;
				int sem_do_budzenia = -1;
				int ilosc_do_budzenia = 0;
				sem_czekaj(sem_id, SEM_MUTEX_STACJA);
				if (cel > 0) {
					Stanowisko *st = wskaznik_stanowiska(stacja, cel, &sem_do_budzenia);
					if (st && st->aktywne) {
						st->aktywne = 0;
						zamkniety = cel;
						ilosc_do_budzenia = st->dlugosc_kolejki;
					}
				} else {
					for (int nr = LICZBA_DYSTRYBUTOROW + LICZBA_LADOWAREK; nr >= 1; nr--) {
						Stanowisko *st = wskaznik_stanowiska(stacja, nr, &sem_do_budzenia);
						if (st && st->aktywne) {
							st->aktywne = 0;
							zamkniety = nr;
							ilosc_do_budzenia = st->dlugosc_kolejki;
							break;
						}
					}
				}
				sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
				if (zamkniety != -1) {
					if (ilosc_do_budzenia > 0) {
						sem_sygnalizuj_ile(sem_id, sem_do_budzenia, ilosc_do_budzenia);
					}
					powiadom_kase(sem_id, stacja, SIGUSR1);
					char info[128];
					snprintf(info, sizeof(info),
					         "SYGNAL 1 (SIGUSR1): Zamknieto %s nr %d (przekierowano kolejke: %d).",
					         zamkniety <= LICZBA_DYSTRYBUTOROW ? "dystrybutor" : "ladowarke",
					         zamkniety <= LICZBA_DYSTRYBUTOROW ? zamkniety : zamkniety - LICZBA_DYSTRYBUTOROW,
					         ilosc_do_budzenia);
					zapisz_log("Kierownik", info);
				} else {
					zapisz_log("Kierownik", "SYGNAL 1 (SIGUSR1): Wybrane lub wszystkie stanowiska sa juz zamkniete.");
				}
			}
		}
		if (flaga_otworz) {
			flaga_otworz = 0;
			int cel = wczytaj_nr_stanowiska();
			if (cel == -1) {
				zapisz_log("Kierownik", "SYGNAL 2: Bledny numer stanowiska w kierownik_cmd.txt (dozwolone 1..10).");
			} else {
				int otwarty = -1;
				int zablokowane = 0;
				sem_czekaj(sem_id, SEM_MUTEX_STACJA);
				if (stacja->zamykanie || stacja->ewakuacja) {
					zablokowane = 1;
				} else if (cel > 0) {
					Stanowisko *st = wskaznik_stanowiska(stacja, cel, NULL);
					if (st && !st->aktywne) {
						st->aktywne = 1;
						otwarty = cel;
					}
				} else {
					for (int nr = 1; nr <= LICZBA_DYSTRYBUTOROW + LICZBA_LADOWAREK; nr++) {
						Stanowisko *st = wskaznik_stanowiska(stacja, nr, NULL);
						if (st && !st->aktywne) {
							st->aktywne = 1;
							otwarty = nr;
							break;
						}
					}
				}
				sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
				if (zablokowane) {
					zapisz_log("Kierownik", "SYGNAL 2 (SIGUSR2): Nie mozna otworzyc stanowiska w trakcie zamykania/ewakuacji.");
				} else if (otwarty != -1) {
					powiadom_kase(sem_id, stacja, SIGUSR2);
					char info[128];
					snprintf(info, sizeof(info),
					         "SYGNAL 2 (SIGUSR2): Ponownie otwarto %s nr %d.",
					         otwarty <= LICZBA_DYSTRYBUTOROW ? "dystrybutor" : "ladowarke",
					         otwarty <= LICZBA_DYSTRYBUTOROW ? otwarty : otwarty - LICZBA_DYSTRYBUTOROW);
					zapisz_log("Kierownik", info);
				} else {
					zapisz_log("Kierownik", "SYGNAL 2 (SIGUSR2): Wybrane lub wszystkie stanowiska sa juz otwarte.");
				}
			}
		}
		if (flaga_pozar) {
			flaga_pozar = 0;
			int nowa_ewakuacja = 0;
			sem_czekaj(sem_id, SEM_MUTEX_STACJA);
			if (!stacja->ewakuacja) {
				stacja->ewakuacja = 1;
				stacja->stacja_otwarta = 0;
				wyslij_ewakuacje_kasom(msg_kasy);
				nowa_ewakuacja = 1;
			}
			sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
			if (nowa_ewakuacja) {
				obudz_czekajacych(sem_id, stacja);
				powiadom_kase(sem_id, stacja, SIGHUP);
				zapisz_log("Kierownik", "SYGNAL 4 (SIGHUP - POZAR): EWAKUACJA! Wszyscy opuszczaja stacje.");
			}
			break;
		}
		if (flaga_koniec) {
			flaga_koniec = 0;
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
				powiadom_kase(sem_id, stacja, SIGTERM);
				zapisz_log("Kierownik", "SYGNAL 3 (SIGTERM): Zamknieto wszystkie stanowiska. Obecni koncza i opuszczaja stacje.");
			}
			break;
		}
	}
	zapisz_log("Kierownik", "Kierownik konczy zmiane.");
	if (shmdt(stacja) == -1) {
		zglos_blad("Kierownik: blad shmdt");
	}
	return EXIT_SUCCESS;
}
