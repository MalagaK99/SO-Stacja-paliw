#include "common.h"

void aktualizuj_liczbe_kas(StacjaPaliw *stacja, const char *nazwa_kasjera) {
	int k = stacja->kolejki_kas[0];
	int n = stacja->aktywne_kasy;
	int min_kas = (stacja->godzina >= 9 && stacja->godzina < 18) ? 2 : 1;

	if (k > 5 * n && n < LICZBA_KAS) {
		stacja->aktywne_kasy++;
		char info[128];
		snprintf(info, sizeof(info), "Kolejka wynosi %d osob (>5) - otwarto kase nr %d (aktywne: %d).",
			 k, stacja->aktywne_kasy, stacja->aktywne_kasy);
		zapisz_log(nazwa_kasjera, info);
	} else if (n > min_kas && k < 5 * (n - 1)) {
		char info[128];
		snprintf(info, sizeof(info), "Maly ruch (kolejka: %d) - zamknieto kase nr %d (aktywne: %d).",
			 k, stacja->aktywne_kasy, stacja->aktywne_kasy - 1);
		stacja->aktywne_kasy--;
		zapisz_log(nazwa_kasjera, info);
	}
}


int main(int argc, char *argv[]) {
    	if (argc < 2) {
		fprintf(stderr, "Uzycie: %s <numer_kasy>\n", argv[0]);
		exit(EXIT_FAILURE);
	}
	int nr_kasy = atoi(argv[1]);

	key_t klucz_shm = ftok(KLUCZ_SHM_PATH, KLUCZ_SHM_ID);
	key_t klucz_sem = ftok(KLUCZ_SHM_PATH, KLUCZ_SEM_ID);
	key_t klucz_msg = ftok(KLUCZ_SHM_PATH, KLUCZ_MSG_ID);

	int shm_id = shmget(klucz_shm, sizeof(StacjaPaliw), 0600);
	int sem_id = semget(klucz_sem, LICZBA_SEMAFOROW, 0600);
	int msg_id = msgget(klucz_msg, 0600);

	if (shm_id == -1 || sem_id == -1 || msg_id == -1) {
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

	KomunikatKasa msg;

	time_t ostatnia_godzina_czas = time(NULL);

	while (1) {
		sem_czekaj(sem_id, SEM_MUTEX_STACJA);
		int otwarta = stacja->stacja_otwarta;
		int ewakuacja = stacja->ewakuacja;
		int aktywne = stacja->aktywne_kasy;
		sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

		if (!otwarta || ewakuacja) {
			break;
		}

		if (nr_kasy >= aktywne) {
			usleep(200000);
			continue;
		}

		if (nr_kasy == 0) {
			time_t teraz = time(NULL);
			//1s = 1h symulacji
			if (teraz - ostatnia_godzina_czas >= 1) {
				ostatnia_godzina_czas = teraz;
				sem_czekaj(sem_id, SEM_MUTEX_STACJA);
				stacja->godzina = (stacja->godzina + 1) % 24;
				int min_kas = (stacja->godzina >= 9 && stacja->godzina < 18) ? 2 : 1;

				if (stacja->aktywne_kasy < min_kas) {
					stacja->aktywne_kasy = min_kas;
					char info[128];
					snprintf(info, sizeof(info), "Godzina %02d:00 - otwarto minimalna liczbe kas %d",
						 stacja->godzina, stacja->aktywne_kasy);
					zapisz_log(nazwa, info);
				} else if (stacja->godzina == 18 && stacja->aktywne_kasy > 1 && stacja->kolejki_kas[0] == 0) {
					stacja->aktywne_kasy = 1;
					zapisz_log(nazwa, "Godzina 18:00 - koniec szczytu, powrot do 1 aktywnej kasy.");
				}
				sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
			}
			sem_czekaj(sem_id, SEM_MUTEX_STACJA);
			aktualizuj_liczbe_kas(stacja, nazwa);
			sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
		}

		ssize_t odebrano = msgrcv(msg_id, &msg, sizeof(KomunikatKasa) - sizeof(long), MSG_KLIENT_VIP, IPC_NOWAIT);

		if (odebrano == -1 && errno == ENOMSG) {
			odebrano = msgrcv(msg_id, &msg, sizeof(KomunikatKasa) - sizeof(long), MSG_KLIENT_ZWYKLY, IPC_NOWAIT);
		}

		if (odebrano > 0) {
			char info[128];
			snprintf(info, sizeof(info), "Obsluguje klienta PID:%d (VIP:%s, stanowisko:%d, bistro:%d)",
				msg.pid_kierowcy, (msg.mtype == MSG_KLIENT_VIP ? "TAK" : "NIE"),
				msg.nr_stanowiska + 1, msg.czy_bistro);
			zapisz_log(nazwa, info);

			usleep(msg.czy_bistro ? 400000 : 200000); //dluzszy czas obslugi w bistro

			if (msg.nr_stanowiska >= 0 && msg.nr_stanowiska < LICZBA_DYSTRYBUTOROW) {
				sem_czekaj(sem_id, SEM_MUTEX_STACJA);
				stacja->dystrybutory[msg.nr_stanowiska].zajete = 0;
				stacja->dystrybutory[msg.nr_stanowiska].do_zaplaty_id = 0;
				sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
			}

			msg.mtype = msg.pid_kierowcy;
			if (msgsnd(msg_id, &msg, sizeof(KomunikatKasa) - sizeof(long), 0) == -1) {
				if (errno != EIDRM && errno != EINVAL) {
					perror("Kasjer: blad msgsnd(potwierdzanie)");
				}
			}

		} else {
			usleep(100000);
		}
	}

	zapisz_log(nazwa, "Zamykanie kasy i konczenie pracy");
	shmdt(stacja);
	return 0;
}
