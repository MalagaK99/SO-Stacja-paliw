#include "common.h"

volatile sig_atomic_t sygnal_od_kierownika = 0;

static void obsluga_sygnalu_kierownika(int sig) {
	sygnal_od_kierownika = sig;
}

static void odpowiedz_kierowcy(int msg_odp, pid_t pid_kierowcy, int status) {
	if (pid_kierowcy <= 0) return;
	KomunikatKasa odp;
	memset(&odp, 0, sizeof(odp));
	odp.mtype = (long)pid_kierowcy;
	odp.pid_kierowcy = pid_kierowcy;
	odp.status = status;
	while (msgsnd(msg_odp, &odp, sizeof(KomunikatKasa) - sizeof(long), 0) == -1) {
		if (errno == EINTR) continue;
		if (errno != EIDRM && errno != EINVAL) {
			zglos_blad("Kasjer: blad msgsnd (odpowiedz)");
		}
		break;
	}
}

int main(int argc, char *argv[]) {
    	if (argc < 2) {
		fprintf(stderr, "Uzycie: %s <numer_kasy 0..%d>\n", argv[0], LICZBA_KAS - 1);
		return EXIT_FAILURE;
	}

	int nr_kasy = -1;
	if (parsuj_int_zakres(argv[1], 0, LICZBA_KAS - 1, &nr_kasy) == -1) {
		fprintf(stderr, "Kasjer: niepoprawny numer kasy '%s' (dozwolone: 0..%d)\n",
			argv[1], LICZBA_KAS - 1);
		return EXIT_FAILURE;
	}

	if (ustaw_sygnal(SIGUSR1, obsluga_sygnalu_kierownika) == -1 ||
	    ustaw_sygnal(SIGUSR2, obsluga_sygnalu_kierownika) == -1 ||
	    ustaw_sygnal(SIGTERM, obsluga_sygnalu_kierownika) == -1 ||
	    ustaw_sygnal(SIGHUP,  obsluga_sygnalu_kierownika) == -1) {
		return EXIT_FAILURE;
	}

	key_t klucz_shm = ftok(KLUCZ_SHM_PATH, KLUCZ_SHM_ID);
	key_t klucz_sem = ftok(KLUCZ_SHM_PATH, KLUCZ_SEM_ID);
	key_t klucz_kasa = ftok(KLUCZ_SHM_PATH, pobierz_klucz_msg_kasy(nr_kasy));
	key_t klucz_odp = ftok(KLUCZ_SHM_PATH, KLUCZ_MSG_ODP);
	if (klucz_shm == -1 || klucz_sem == -1 || klucz_kasa == -1 || klucz_odp == -1) {
		zglos_blad("Kasjer: blad ftok");
		return EXIT_FAILURE;
	}

	int shm_id = shmget(klucz_shm, sizeof(StacjaPaliw), 0600);
	int sem_id = semget(klucz_sem, LICZBA_SEMAFOROW, 0600);
	int msg_kasa = msgget(klucz_kasa, 0600);
	int msg_odp = msgget(klucz_odp, 0600);
	if (shm_id == -1 || sem_id == -1 || msg_kasa == -1 || msg_odp == -1) {
		zglos_blad("Kasjer: blad dostepu do IPC");
		return EXIT_FAILURE;
	}

	StacjaPaliw *stacja = (StacjaPaliw *)shmat(shm_id, NULL, 0);
	if (stacja == (void *)-1) {
		zglos_blad("Kasjer: blad shmat");
		return EXIT_FAILURE;
	}

	sem_czekaj(sem_id, SEM_MUTEX_STACJA);
	stacja->pid_kasjerow[nr_kasy] = getpid();
	sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

	char nazwa[32];
	if (nr_kasy == 0) {
		snprintf(nazwa, sizeof(nazwa), "KASJER_1_BISTRO");
	} else {
		snprintf(nazwa, sizeof(nazwa), "KASJER_%d", nr_kasy + 1);
	}
	zapisz_log(nazwa, "Stanowisko kasowe uruchomione (oczekiwanie blokujace na klientow).");

	KomunikatKasa msg;
	char log_kas[160];

	while (1) {
		if (sygnal_od_kierownika != 0){
			int sig = (int)sygnal_od_kierownika;
			sygnal_od_kierownika = 0;
			char info[128];
			snprintf(info, sizeof(info), "Odebrano sygnal %d od kierownika stacji.", sig);
			zapisz_log(nazwa, info);
		}

		ssize_t odebrano = msgrcv(msg_kasa, &msg, sizeof(KomunikatKasa) - sizeof(long),
		                          -MSG_KONIEC, 0);
		if (odebrano == -1) {
			if (errno == EINTR) continue;
			if (errno == EIDRM || errno == EINVAL) break;
			zglos_blad("Kasjer: blad msgrcv");
			break;
		}
		if (msg.mtype == MSG_EWAKUACJA) {
			zapisz_log(nazwa, "EWAKUACJA! Kasa natychmiast przerywa prace.");

			while (1) {
				ssize_t r = msgrcv(msg_kasa, &msg, sizeof(KomunikatKasa) - sizeof(long),
				                   0, IPC_NOWAIT);
				if (r == -1) {
					if (errno == EINTR) continue;
					if (errno != ENOMSG && errno != EIDRM && errno != EINVAL) {
						zglos_blad("Kasjer: blad msgrcv (oproznianie przy ewakuacji)");
					}
					break;
				}
				if (msg.mtype == MSG_KLIENT_VIP || msg.mtype == MSG_KLIENT_ZWYKLY) {
					odpowiedz_kierowcy(msg_odp, msg.pid_kierowcy, ODP_EWAKUACJA);
				}
			}
			break;
		}

		if (msg.mtype == MSG_KONIEC) {
			zapisz_log(nazwa, "Otrzymano sygnal konca pracy - brak oczekujacych klientow.");
			break;
		}
		sem_czekaj(sem_id, SEM_MUTEX_STACJA);

		if (msg.mtype == MSG_KLIENT_ZWYKLY && stacja->kolejki_kas[nr_kasy] > 0) {
			stacja->kolejki_kas[nr_kasy]--;
		}
		aktualizuj_liczbe_kas(stacja, log_kas, sizeof(log_kas));
		sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

		if (log_kas[0] != '\0') {
			zapisz_log(nazwa, log_kas);
		}
		char info[160];
		snprintf(info, sizeof(info),
		         "Obsluguje klienta PID:%d (VIP:%s, stanowisko:%d, bistro:%s)",
		         (int)msg.pid_kierowcy,
		         (msg.mtype == MSG_KLIENT_VIP ? "TAK" : "NIE"),
		         msg.nr_stanowiska + 1,
		         (msg.czy_bistro ? "TAK" : "NIE"));
		zapisz_log(nazwa, info);
		spij_ms(msg.czy_bistro ? 400 : 200);
		int ewakuacja = 0;
		int obudz_dyst = -1;
		sem_czekaj(sem_id, SEM_MUTEX_STACJA);
		ewakuacja = stacja->ewakuacja;

		if (!ewakuacja && msg.nr_stanowiska >= 0 && msg.nr_stanowiska < LICZBA_DYSTRYBUTOROW) {
			Stanowisko *st = &stacja->dystrybutory[msg.nr_stanowiska];

			if (st->do_zaplaty_id == (int)msg.pid_kierowcy) {
				st->do_zaplaty_id = 0;
				st->zajete = 0;
				if (st->dlugosc_kolejki > 0) {
					obudz_dyst = msg.nr_stanowiska;
				}
			}
		}
		sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

		if (obudz_dyst != -1) {
			sem_sygnalizuj(sem_id, SEM_DYST_BASE + obudz_dyst);
		}
		odpowiedz_kierowcy(msg_odp, msg.pid_kierowcy, ewakuacja ? ODP_EWAKUACJA : ODP_OK);
	}

	zapisz_log(nazwa, "Zamykanie kasy i konczenie pracy.");


	if (shmdt(stacja) == -1) {
		zglos_blad("Kasjer: blad shmdt");
	}
	return EXIT_SUCCESS;
}
