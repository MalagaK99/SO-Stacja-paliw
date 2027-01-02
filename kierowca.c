#include "common.h"

static const char *nazwa_typu(TypKlienta typ) {
	switch (typ) {
		case PALIWO_E5:			return "E5";
		case PALIWO_E10:		return "E10";
		case PALIWO_B7:			return "B7";
		case PALIWO_B10:		return "B10";
		case PALIWO_LPG:		return "LPG";
		case PALIWO_NIEOBSLUGIWANE:	return "CNG/LNG/H2";
		case POJAZD_ELEKTRYCZNY:	return "EV";
		case TYLKO_SKLEP:		return "SKLEP";
		default:			return "INNE";
	}
}

static int czy_pasuje_stanowisko(int nr_stanowiska, TypKlienta typ, int czy_ciezarowka) {
	if (czy_ciezarowka) {
		return (nr_stanowiska == 7 && (typ == PALIWO_B7 || typ == PALIWO_B10));
	}
	if (nr_stanowiska == 7) return 0;
	if (typ == PALIWO_LPG) return (nr_stanowiska == 6);
	return (nr_stanowiska >= 0 && nr_stanowiska <= 6);
}

static int wybierz_stanowisko(const StacjaPaliw *stacja, TypKlienta typ,
                              int czy_ciezarowka, int *out_obc) {
	int wybrane = -1;
	int min_obc = 999999;
	if (typ == POJAZD_ELEKTRYCZNY) {
		for (int i = 0; i < LICZBA_LADOWAREK; i++) {
			const Stanowisko *st = &stacja->ladowarki[i];
			int obc = st->dlugosc_kolejki + st->zajete;
			if (st->aktywne && obc < min_obc) {
				min_obc = obc;
				wybrane = i;
			}
		}
	} else {
		for (int i = 0; i < LICZBA_DYSTRYBUTOROW; i++) {
			const Stanowisko *st = &stacja->dystrybutory[i];
			int obc = st->dlugosc_kolejki + st->zajete;
			if (st->aktywne && czy_pasuje_stanowisko(i, typ, czy_ciezarowka) && obc < min_obc) {
				min_obc = obc;
				wybrane = i;
			}
		}
	}
	if (out_obc != NULL) *out_obc = min_obc;
	return wybrane;
}

static int wybierz_kase(const StacjaPaliw *stacja, int czy_bistro) {
	int n = stacja->aktywne_kasy;
	if (n < 1) n = 1;
	if (n > LICZBA_KAS) n = LICZBA_KAS;
	int wybrane = 0;
	int min_kol = stacja->kolejki_kas[0];
	//preferowana kasa bistro 0 dla zakupow w bistro albo kase ogolna 1 przy remisie dlka paliwa
	if (!czy_bistro && n > 1) {
		wybrane = 1;
		min_kol = stacja->kolejki_kas[1];
	}
	for (int i = 0; i < n; i++) {
		if (stacja->kolejki_kas[i] < min_kol) {
			min_kol = stacja->kolejki_kas[i];
			wybrane = i;
		}
	}
	return wybrane;
}

static int zajmij_parking(int sem_id, StacjaPaliw *stacja, int priorytet) {
	int jest_w_kolejce = 0;
	while (1) {
		int obudz_paliwo = 0;
		sem_czekaj(sem_id, SEM_MUTEX_STACJA);

		if (stacja->ewakuacja || (!priorytet && (stacja->zamykanie || !stacja->stacja_otwarta))) {
			if (jest_w_kolejce) {
				if (priorytet) stacja->czekajacy_parking_paliwo--;
				else stacja->czekajacy_parking_sklep--;
			}
			sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
			return 0;
		}
		int wolne = (stacja->zajete_parkingi < MIEJSCA_PARKINGOWE);

		if (wolne && (priorytet || stacja->czekajacy_parking_paliwo == 0)) {
			if (jest_w_kolejce) {
				if (priorytet) stacja->czekajacy_parking_paliwo--;
				else stacja->czekajacy_parking_sklep--;
			}
			stacja->zajete_parkingi++;
			sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
			return 1;
		}

		if (wolne && !priorytet && stacja->czekajacy_parking_paliwo > 0) {
			obudz_paliwo = 1;
		}

		if (!jest_w_kolejce) {
			if (priorytet) stacja->czekajacy_parking_paliwo++;
			else stacja->czekajacy_parking_sklep++;
			jest_w_kolejce = 1;
		}
		sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

		if (obudz_paliwo) {
			sem_sygnalizuj(sem_id, SEM_PARKING_PALIWO);
		}
		sem_czekaj(sem_id, priorytet ? SEM_PARKING_PALIWO : SEM_PARKING_SKLEP);
	}
}

static void zwolnij_parking(int sem_id, StacjaPaliw *stacja) {
	int obudz_sem = -1;
	sem_czekaj(sem_id, SEM_MUTEX_STACJA);
	if (stacja->zajete_parkingi > 0) {
		stacja->zajete_parkingi--;
	}

	if (stacja->czekajacy_parking_paliwo > 0) {
		obudz_sem = SEM_PARKING_PALIWO;
	} else if (stacja->czekajacy_parking_sklep > 0) {
		obudz_sem = SEM_PARKING_SKLEP;
	}
	sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

	if (obudz_sem != -1) {
		sem_sygnalizuj(sem_id, obudz_sem);
	}
}

int main(void) {
	srand((unsigned int)(time(NULL) ^ ((unsigned int)getpid() << 16)));

	key_t klucz_shm = ftok(KLUCZ_SHM_PATH, KLUCZ_SHM_ID);
	key_t klucz_sem = ftok(KLUCZ_SHM_PATH, KLUCZ_SEM_ID);
	key_t klucz_odp = ftok(KLUCZ_SHM_PATH, KLUCZ_MSG_ODP);
	if (klucz_shm == -1 || klucz_sem == -1 || klucz_odp == -1) {
		zglos_blad("Kierowca: blad ftok");
		return EXIT_FAILURE;
	}

	int msg_kasy[LICZBA_KAS];
	for (int i = 0; i < LICZBA_KAS; i++) {
		key_t kk = ftok(KLUCZ_SHM_PATH, pobierz_klucz_msg_kasy(i));
		if (kk == -1) {
			zglos_blad("Kierowca: blad ftok dla kolejki kasy");
			return EXIT_FAILURE;
		}
		msg_kasy[i] = msgget(kk, 0600);

		if (msg_kasy[i] == -1) {
			zglos_blad("Kierowca: blad msgget dla kasy");
			return EXIT_FAILURE;
		}
	}


	int shm_id = shmget(klucz_shm, sizeof(StacjaPaliw), 0600);
	int sem_id = semget(klucz_sem, LICZBA_SEMAFOROW, 0600);
	int msg_odp = msgget(klucz_odp, 0600);
	if (shm_id == -1 || sem_id == -1 || msg_odp == -1) {
		zglos_blad("Kierowca: blad dostepu do IPC");
		return EXIT_FAILURE;
	}

	StacjaPaliw* stacja = (StacjaPaliw*)shmat(shm_id, NULL, 0);
	if (stacja == (void*)-1) {
		zglos_blad("Kierowca: blad shmat");
		return EXIT_FAILURE;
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

	int czy_vip = ((rand() % 10000) < 29) ? 1 : 0;
	int czy_bistro = (typ == TYLKO_SKLEP || (rand() % 100 < 20)) ? 1 : 0;

	// ok. 2% na zjazd na parking przed zaplata
	int zwalnia_przed_zaplata = (typ != TYLKO_SKLEP && typ != POJAZD_ELEKTRYCZNY && rand() % 100 < 2) ? 1 : 0;
	int zajeto_parking = 0;
	int wybrane_stanowisko = -1;

	if (typ == PALIWO_NIEOBSLUGIWANE) {
		zapisz_log("Kierowca", "Nadjechal pojazd z paliwem LNG/CNG/H2 - brak dystrybutora, odjezdza.");
		if (shmdt(stacja) == -1) zglos_blad("Kierowca: blad shmdt");
		return EXIT_SUCCESS;
	}

	if (typ != TYLKO_SKLEP) {
		int min_kol = 0;
		int zajeto_stanowisko = 0;
		int brak_stacji = 0;
		int stacja_zamknieta = 0;

		sem_czekaj(sem_id, SEM_MUTEX_STACJA);

		if (stacja->ewakuacja || stacja->zamykanie || !stacja->stacja_otwarta) {
			stacja_zamknieta = 1;
		} else {
			wybrane_stanowisko = wybierz_stanowisko(stacja, typ, czy_ciezarowka, &min_kol);
			if (wybrane_stanowisko == -1) {
				brak_stacji = 1;
			} else {
				Stanowisko *st = (typ == POJAZD_ELEKTRYCZNY)
					? &stacja->ladowarki[wybrane_stanowisko]
					: &stacja->dystrybutory[wybrane_stanowisko];
				if (!st->zajete && st->do_zaplaty_id == 0 && st->dlugosc_kolejki == 0) {
					st->zajete = 1;
					st->do_zaplaty_id = (typ == POJAZD_ELEKTRYCZNY) ? 0 : (int)getpid();
					zajeto_stanowisko = 1;
				} else {
					st->dlugosc_kolejki++;
				}
			}
		}

		sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

		if (stacja_zamknieta) {
			zapisz_log("Kierowca", "Stacja zamknieta lub ewakuacja - nie wjezdza.");
			if (shmdt(stacja) == -1) zglos_blad("Kierowca: blad shmdt");
			return EXIT_SUCCESS;
		}
		if (brak_stacji) {
			char info[128];
			snprintf(info, sizeof(info), "Brak aktywnego stanowiska dla [%s%s]. Odjezdza.",
			         nazwa_typu(typ), czy_ciezarowka ? ", CIEZAROWKA" : "");
			zapisz_log("Kierowca", info);
			if (shmdt(stacja) == -1) zglos_blad("Kierowca: blad shmdt");
			return EXIT_SUCCESS;
		}
		char info[192];
		snprintf(info, sizeof(info),
		         "Wybral %s nr %d [%s%s%s%s] (przed nim: %d).",
		         (typ == POJAZD_ELEKTRYCZNY ? "ladowarke" : "dystrybutor"),
		         wybrane_stanowisko + 1,
		         nazwa_typu(typ),
		         czy_ciezarowka ? ", CIEZAROWKA" : "",
		         czy_vip ? ", VIP" : "",
		         czy_bistro ? ", BISTRO" : "",
		         min_kol);
		zapisz_log("Kierowca", info);
		while (!zajeto_stanowisko) {
			int sem_idx = (typ == POJAZD_ELEKTRYCZNY)
				? (SEM_LAD_BASE + wybrane_stanowisko)
				: (SEM_DYST_BASE + wybrane_stanowisko);
			sem_czekaj(sem_id, sem_idx);
			int stary = wybrane_stanowisko;
			int przekierowano = -1;
			int wyjscie_powod = 0; /* 1=ewakuacja, 2=zamkniecie, 3=brak innych */
			sem_czekaj(sem_id, SEM_MUTEX_STACJA);
			Stanowisko *st = (typ == POJAZD_ELEKTRYCZNY)
				? &stacja->ladowarki[wybrane_stanowisko]
				: &stacja->dystrybutory[wybrane_stanowisko];
			if (stacja->ewakuacja || stacja->zamykanie || !stacja->stacja_otwarta) {
				st->dlugosc_kolejki--;
				wyjscie_powod = stacja->ewakuacja ? 1 : 2;
			} else if (!st->aktywne) {
				st->dlugosc_kolejki--;
				int nowe = wybierz_stanowisko(stacja, typ, czy_ciezarowka, NULL);
				if (nowe == -1) {
					wyjscie_powod = 3;
				} else {
					Stanowisko *st_nowe = (typ == POJAZD_ELEKTRYCZNY)
						? &stacja->ladowarki[nowe]
						: &stacja->dystrybutory[nowe];
					wybrane_stanowisko = nowe;
					przekierowano = nowe;
					if (!st_nowe->zajete && st_nowe->do_zaplaty_id == 0 && st_nowe->dlugosc_kolejki == 0) {
						st_nowe->zajete = 1;
						st_nowe->do_zaplaty_id = (typ == POJAZD_ELEKTRYCZNY) ? 0 : (int)getpid();
						zajeto_stanowisko = 1;
					} else {
						st_nowe->dlugosc_kolejki++;
					}
				}
			} else if (!st->zajete && st->do_zaplaty_id == 0) {
				st->zajete = 1;
				st->do_zaplaty_id = (typ == POJAZD_ELEKTRYCZNY) ? 0 : (int)getpid();
				st->dlugosc_kolejki--;
				zajeto_stanowisko = 1;
			}
			sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
			if (wyjscie_powod != 0) {
				if (wyjscie_powod == 1) {
					zapisz_log("Kierowca", "EWAKUACJA! Opuszcza kolejke i wyjezdza ze stacji.");
				} else if (wyjscie_powod == 2) {
					zapisz_log("Kierowca", "Stacja zamykana - opuszcza kolejke i wyjezdza.");
				} else {
					zapisz_log("Kierowca", "Stanowisko zamkniete i brak innych pasujacych. Odjezdza.");
				}
				if (shmdt(stacja) == -1) zglos_blad("Kierowca: blad shmdt");
				return EXIT_SUCCESS;
			}
			if (przekierowano != -1) {
				char msg_przek[128];
				snprintf(msg_przek, sizeof(msg_przek),
				         "Stanowisko nr %d zamkniete - przekierowanie na nr %d.",
				         stary + 1, przekierowano + 1);
				zapisz_log("Kierowca", msg_przek);
			}
		}

		if (typ == POJAZD_ELEKTRYCZNY) {
			//1s=1h, 40-60min = 667-1000ms
			int czas_ladowania_ms = 667 + (rand() % 334);
			zapisz_log("Kierowca", "Rozpoczyna szybkie ladowanie baterii (DC 50-100 kW)...");
			spij_ms(czas_ladowania_ms);

			int obudz = 0;
			sem_czekaj(sem_id, SEM_MUTEX_STACJA);

			stacja->ladowarki[wybrane_stanowisko].zajete = 0;

			if (stacja->ladowarki[wybrane_stanowisko].dlugosc_kolejki > 0) obudz = 1;
			sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

			if (obudz) sem_sygnalizuj(sem_id, SEM_LAD_BASE + wybrane_stanowisko);
			zapisz_log("Kierowca", "Zakonczyl ladowanie i zwalnia ladowarke.");
		} else {
			int czas_tankowania_ms = 200 + (rand() % 200);
			zapisz_log("Kierowca", "Rozpoczyna tankowanie paliwa...");
			spij_ms(czas_tankowania_ms);
			zapisz_log("Kierowca", "Zakonczyl tankowanie i idzie oplacic rachunek.");

			if (zwalnia_przed_zaplata) {
				zapisz_log("Kierowca", "[PARKING_PRZED_ZAPLATA] Szuka miejsca parkingowego (ma pierwszenstwo)...");
				zajeto_parking = zajmij_parking(sem_id, stacja, 1);
				if (!zajeto_parking) {
					int obudz = 0;
					sem_czekaj(sem_id, SEM_MUTEX_STACJA);
					stacja->dystrybutory[wybrane_stanowisko].zajete = 0;
					stacja->dystrybutory[wybrane_stanowisko].do_zaplaty_id = 0;

					if (stacja->dystrybutory[wybrane_stanowisko].dlugosc_kolejki > 0) obudz = 1;
					sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);

					if (obudz) sem_sygnalizuj(sem_id, SEM_DYST_BASE + wybrane_stanowisko);
					zapisz_log("Kierowca", "EWAKUACJA! Opuszcza stacje bez czekania na parking.");

					if (shmdt(stacja) == -1) zglos_blad("Kierowca: blad shmdt");
					return EXIT_SUCCESS;
				}

				sem_czekaj(sem_id, SEM_MUTEX_STACJA);
				stacja->dystrybutory[wybrane_stanowisko].zajete = 0;
				sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
				zapisz_log("Kierowca", "Zaparkowal po tankowaniu; dystrybutor czeka na wyzerowanie przez kase.");
			}
		}
	} else {
		zapisz_log("Kierowca", "Przyjechal [SKLEP] - szuka miejsca parkingowego...");
		zajeto_parking = zajmij_parking(sem_id, stacja, 0);

		if (!zajeto_parking) {
			zapisz_log("Kierowca", "Stacja zamknieta lub ewakuacja - rezygnuje z parkingu i wyjezdza.");

			if (shmdt(stacja) == -1) zglos_blad("Kierowca: blad shmdt");
			return EXIT_SUCCESS;
		}
	}
if (typ == TYLKO_SKLEP || typ != POJAZD_ELEKTRYCZNY || czy_bistro) {
		KomunikatKasa msg;
		memset(&msg, 0, sizeof(msg));
		msg.mtype = czy_vip ? MSG_KLIENT_VIP : MSG_KLIENT_ZWYKLY;
		msg.pid_kierowcy = getpid();
		msg.nr_stanowiska = (typ == POJAZD_ELEKTRYCZNY || typ == TYLKO_SKLEP) ? -1 : wybrane_stanowisko;
		msg.czy_bistro = czy_bistro;
		msg.czy_ciezarowka = czy_ciezarowka;
		int wyslano = 0;
		int ewakuacja_przed = 0;
		int nr_kasy = 0;
		char log_kas[160];
		log_kas[0] = '\0';
		/* Sprawdzenie ewakuacji i wysylka pod jednym muteksem gwarantuja scisle uporzadkowanie z MSG_EWAKUACJA. */
		sem_czekaj(sem_id, SEM_MUTEX_STACJA);
		if (stacja->ewakuacja) {
			ewakuacja_przed = 1;
		} else {
			nr_kasy = wybierz_kase(stacja, czy_bistro);
			if (msgsnd(msg_kasy[nr_kasy], &msg, sizeof(KomunikatKasa) - sizeof(long), IPC_NOWAIT) == -1) {
				if (errno != EIDRM && errno != EINVAL) {
					zglos_blad("Kierowca: blad msgsnd do kasy");
				}
			} else {
				wyslano = 1;
				if (!czy_vip) {
					stacja->kolejki_kas[nr_kasy]++;
				}
				aktualizuj_liczbe_kas(stacja, log_kas, sizeof(log_kas));
			}
		}
		sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
		if (log_kas[0] != '\0') {
			zapisz_log("Kierowca", log_kas);
		}
		if (ewakuacja_przed) {
			zapisz_log("Kierowca", "EWAKUACJA! Opuszcza pawilon bez wchodzenia do kolejki.");
		} else if (wyslano) {
			char info[128];
			snprintf(info, sizeof(info),
			         czy_vip ? "Wchodzi jako VIP do kasy nr %d (omija kolejke)."
			                 : "Ustawia sie w najkrotszej kolejce (kasa nr %d).",
			         nr_kasy + 1);
			zapisz_log("Kierowca", info);
			KomunikatKasa odp;
			while (1) {
				ssize_t r = msgrcv(msg_odp, &odp, sizeof(KomunikatKasa) - sizeof(long),
				                   (long)getpid(), 0);
				if (r == -1) {
					if (errno == EINTR) continue;
					if (errno != EIDRM && errno != EINVAL) {
						zglos_blad("Kierowca: blad msgrcv odpowiedzi z kasy");
					}
					break;
				}
				if (odp.status == ODP_EWAKUACJA) {
					zapisz_log("Kierowca", "EWAKUACJA! Opuszcza pawilon bez paragonu.");
				} else {
					zapisz_log("Kierowca", "Oplacil rachunek przy kasie i opuszcza stacje.");
				}
				break;
			}
		}
	}
	if (zajeto_parking) {
		zwolnij_parking(sem_id, stacja);
		zapisz_log("Kierowca", "Zwolnil miejsce parkingowe.");
	}
	if (shmdt(stacja) == -1) {
		zglos_blad("Kierowca: blad shmdt");
	}
	return EXIT_SUCCESS;
}
