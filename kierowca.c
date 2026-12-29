#include "common.h"

int czy_pasuje_stanowisko(int nr_stanowiska, TypKlienta typ, int czy_ciezarowka) {
	if (czy_ciezarowka) {
		return (nr_stanowiska == 7 && (typ == PALIWO_B7 || typ == PALIWO_B10));
	}
	if (nr_stanowiska == 7) return 0;
	if (typ == PALIWO_LPG) return (nr_stanowiska == 6);
	return (nr_stanowiska >= 0 && nr_stanowiska <= 6);
}

int main() {
	srand(time(NULL) ^ (getpid() << 16));

	key_t klucz_shm = ftok(KLUCZ_SHM_PATH, KLUCZ_SHM_ID);
	key_t klucz_sem = ftok(KLUCZ_SHM_PATH, KLUCZ_SEM_ID);
	key_t klucz_msg = ftok(KLUCZ_SHM_PATH, KLUCZ_MSG_ID);

	int shm_id = shmget(klucz_shm, sizeof(StacjaPaliw), 0600);
	int sem_id = semget(klucz_sem, LICZBA_SEMAFOROW, 0600);
	int msg_id = msgget(klucz_msg, 0600);

	if (msg_id == -1) {
		perror("Kierowca: blad dostepu do kolejki komunikatow");
		exit(EXIT_FAILURE);
	}

	if (shm_id == -1 || sem_id == -1) {
		perror("Kierowca: blad dostepu do IPC");
		exit(EXIT_FAILURE);
	}

	StacjaPaliw* stacja = (StacjaPaliw*)shmat(shm_id, NULL, 0);
	if (stacja == (void*)-1) {
		perror("Kierowca: blad shmat");
		exit(EXIT_FAILURE);
	}

	int los = rand() % 100;
	TypKlienta typ;
	int czy_ciezarowka = 0;

	if (los < 2) {
		typ = TYLKO_SKLEP;
	}
	else if (los < 7) {
		typ = PALIWO_NIEOBSLUGIWANE;
	}
	else if (los < 17) {
		typ = POJAZD_ELEKTRYCZNY;
	}
	else if (los < 30) {
		typ = PALIWO_LPG;
	}
	else {
		typ = (TypKlienta)(rand() % 4);
		if ((typ == PALIWO_B7 || typ == PALIWO_B10) && (rand() % 100 < 20)) {
			czy_ciezarowka = 1;
		}
	}

	int czy_vip = ((rand() % 1000) < 3) ? 1 : 0;
	int czy_bistro = (typ == TYLKO_SKLEP || (rand() % 100 < 20)) ? 1 : 0;

	// ok. 2% na zjazd na parking przed zaplata
	int zwalnia_przed_zaplata = (rand() % 100 < 2) ? 1 : 0;
	int zajeto_parking = 0;

	if (typ == PALIWO_NIEOBSLUGIWANE) {
		zapisz_log("Kierowca", "Nadjechal pojazd z paliwem CNG/H2 - brak dystrybutora, odjezdza.");
		shmdt(stacja);
		return 0;
	}

	int wybrane_stanowisko = -1;

	if (typ != TYLKO_SKLEP) {
		sem_czekaj(sem_id, SEM_MUTEX_STACJA);
		int min_kolejka = 999999;

		if (typ == POJAZD_ELEKTRYCZNY) {
			for (int i = 0; i < LICZBA_LADOWAREK; i++) {
				int aktualne_obciazenie = stacja->ladowarki[i].dlugosc_kolejki + stacja->ladowarki[i].zajete;
				if (stacja->ladowarki[i].aktywne &&
					aktualne_obciazenie < min_kolejka) {
					min_kolejka = aktualne_obciazenie;
					wybrane_stanowisko = i;
				}
			}

			if (wybrane_stanowisko != -1) {
				stacja->ladowarki[wybrane_stanowisko].dlugosc_kolejki++;
			}
		}
		else {
			for (int i = 0; i < LICZBA_DYSTRYBUTOROW; i++) {
				int aktualne_obciazenie = stacja->dystrybutory[i].dlugosc_kolejki + stacja->dystrybutory[i].zajete;
				if (stacja->dystrybutory[i].aktywne &&
					czy_pasuje_stanowisko(i, typ, czy_ciezarowka) &&
					aktualne_obciazenie < min_kolejka) {
					min_kolejka = aktualne_obciazenie;
					wybrane_stanowisko = i;
				}
			}

			if (wybrane_stanowisko != -1) {
				stacja->dystrybutory[wybrane_stanowisko].dlugosc_kolejki++;
			}
		}

		sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

		if (wybrane_stanowisko == -1) {
			zapisz_log("Kierowca", "Brak aktywnego stanowiska dla tego pojazdu. Odjezdza.");
			shmdt(stacja);
			return 0;
		}

		char info[128];
		snprintf(info, sizeof(info), "Wybral %s nr %d (kolejka przed nim %d).",
			(typ == POJAZD_ELEKTRYCZNY ? "ladowarke" : "dystrybutor"),
			wybrane_stanowisko + 1, min_kolejka);
		zapisz_log("Kierowca", info);

		while (1) {
			sem_czekaj(sem_id, SEM_MUTEX_STACJA);
			if (stacja->ewakuacja || !stacja->stacja_otwarta) {
				int ew = stacja->ewakuacja;
				if (typ == POJAZD_ELEKTRYCZNY) stacja->ladowarki[wybrane_stanowisko].dlugosc_kolejki--;
				else stacja->dystrybutory[wybrane_stanowisko].dlugosc_kolejki--;
				sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
				zapisz_log("Kierowca", ew ? "EWAKUACJA! Opuszcza kolejke i wyjezdza ze stacji." :
					   "Stacja zamknieta - kierowca opuszcza kolejke i wyjezdza.");
				shmdt(stacja);
				return 0;
			}

			Stanowisko* st = (typ == POJAZD_ELEKTRYCZNY) ?
				&stacja->ladowarki[wybrane_stanowisko] :
				&stacja->dystrybutory[wybrane_stanowisko];
			if (!st->aktywne) {
				st->dlugosc_kolejki--;
				int nowe_stanowisko = -1;
				int min_kol = 999999;

				if (typ == POJAZD_ELEKTRYCZNY) {
					for (int i = 0; i < LICZBA_LADOWAREK; i++) {
						int obc = stacja->ladowarki[i].dlugosc_kolejki + stacja->ladowarki[i].zajete;
						if (stacja->ladowarki[i].aktywne && obc < min_kol) {
							min_kol = obc;
							nowe_stanowisko = i;
						}
					}
					if (nowe_stanowisko != -1) {
						stacja->ladowarki[nowe_stanowisko].dlugosc_kolejki++;
					}
				}
				else {
					for (int i = 0; i < LICZBA_DYSTRYBUTOROW; i++) {
						int obc = stacja->dystrybutory[i].dlugosc_kolejki + stacja->dystrybutory[i].zajete;
						if (stacja->dystrybutory[i].aktywne &&
							czy_pasuje_stanowisko(i, typ, czy_ciezarowka) &&
							obc < min_kol) {
							min_kol = obc;
							nowe_stanowisko = i;
						}
					}
					if (nowe_stanowisko != -1) {
						stacja->dystrybutory[nowe_stanowisko].dlugosc_kolejki++;
					}
				}

				sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

				if (nowe_stanowisko != -1) {
					char msg_przek[128];
					snprintf(msg_przek, sizeof(msg_przek),
						"Stanowisko nr %d zamkniete - przekierowanie na stanowisko nr %d.",
						wybrane_stanowisko + 1, nowe_stanowisko + 1);
					zapisz_log("Kierowca", msg_przek);
					wybrane_stanowisko = nowe_stanowisko;
					continue;
				}
				else {
					zapisz_log("Kierowca", "Stanowisko zostalo zamkniete i brak innych pasujacych. Odjezdza.");
					shmdt(stacja);
					return 0;
				}
			}

			if (!st->zajete) {
				st->zajete = 1;
				st->dlugosc_kolejki--;
				st->do_zaplaty_id = getpid();
				sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
				break;
			}
			sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
			usleep(100000);
		}

		if (typ == POJAZD_ELEKTRYCZNY) {
			zapisz_log("Kierowca", "Rozpoczyna szybkie ladowanie baterii...");
			usleep(600000);
			sem_czekaj(sem_id, SEM_MUTEX_STACJA);
			stacja->ladowarki[wybrane_stanowisko].zajete = 0;
			sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
			zapisz_log("Kierowca", "Zakonczyl ladowanie i zwalnia ladowarke.");
		}
		else {
			zapisz_log("Kierowca", "Rozpoczyna tankowanie paliwa...");
			usleep(300000);
			zapisz_log("Kierowca", "Zakonczyl tankowanie i idzie oplacic rachunek.");
			if (zwalnia_przed_zaplata) {
				zapisz_log("Kierowca", "Zwalnia dystrybutor przed zaplata i szuka miejsca na parkingu.");
				sem_czekaj(sem_id, SEM_PARKING);
				zajeto_parking = 1;

				sem_czekaj(sem_id, SEM_MUTEX_STACJA);
				stacja->zajete_parkingi++;
				stacja->dystrybutory[wybrane_stanowisko].zajete = 0;
				sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

				wybrane_stanowisko = -1;
			}
		}
	}
	else {
		zapisz_log("Kierowca", "Przyjechal tylko na zakupy. Szuka miejsca parkingowego...");
		sem_czekaj(sem_id, SEM_PARKING);
		zajeto_parking = 1;

		sem_czekaj(sem_id, SEM_MUTEX_STACJA);
		stacja->zajete_parkingi++;
		sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
	}

	if (typ == TYLKO_SKLEP || typ != POJAZD_ELEKTRYCZNY || czy_bistro) {
		KomunikatKasa msg;
		msg.mtype = czy_vip ? MSG_KLIENT_VIP : MSG_KLIENT_ZWYKLY;
		msg.pid_kierowcy = getpid();
		msg.nr_stanowiska = (typ == POJAZD_ELEKTRYCZNY || typ == TYLKO_SKLEP) ? -1 : wybrane_stanowisko;
		msg.czy_bistro = czy_bistro;
		msg.czy_ciezarowka = czy_ciezarowka;

		sem_czekaj(sem_id, SEM_MUTEX_STACJA);
		stacja->kolejki_kas[0]++;
		sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
		zapisz_log("Kierowca", czy_vip ? "Wchodzi do pawilonu jako VIP(omija kolejke)." : "Ustawia sie w kolejce do kasy.");

		if (msgsnd(msg_id, &msg, sizeof(KomunikatKasa) - sizeof(long), 0) == -1) {
			perror("Kierowca: blad msgsnd");
		}
		else {
			KomunikatKasa odp;
			int oplacono = 0;
			while (1) {
				sem_czekaj(sem_id, SEM_MUTEX_STACJA);
				int ewakuacja = stacja->ewakuacja;
				int otwarta = stacja->stacja_otwarta;
				sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

				if (ewakuacja || !otwarta) {
					zapisz_log("Kierowca", ewakuacja ?
						"EWAKUACJA! Opuszcza pawilon bez czekania na paragon." :
						"Stacja zamknieta - kasy nieczynne, kierowca opuszcza pawilon.");
					break;
				}

				ssize_t r = msgrcv(msg_id, &odp, sizeof(KomunikatKasa) - sizeof(long), getpid(), IPC_NOWAIT);
				if (r != -1) {
					oplacono = 1;
					break;
				}
				if (errno != ENOMSG && errno != EINTR) {
					perror("Kierowca: blad msgrcv");
					break;
				}
				usleep(50000);
			}
			if (oplacono) {
				zapisz_log("Kierowca", "Oplacil rachunek przy kasie i opuszcza stacje.");
			}
		}

		sem_czekaj(sem_id, SEM_MUTEX_STACJA);
		if (stacja->kolejki_kas[0] > 0) stacja->kolejki_kas[0]--;
		sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
	}

	if (zajeto_parking) {
		sem_czekaj(sem_id, SEM_MUTEX_STACJA);
		stacja->zajete_parkingi--;
		sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
		sem_sygnalizuj(sem_id, SEM_PARKING);
		zapisz_log("Kierowca", "Zwolnil miejsce parkingowe.");
	}

	shmdt(stacja);
	return 0;
}
