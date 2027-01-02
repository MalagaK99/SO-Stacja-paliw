#include "common.h"

#define KOLOR_RESET	"\033[0m"
#define KOLOR_KIEROWNIK "\033[1;31m"
#define KOLOR_KIEROWCA	"\033[0;32m"
#define KOLOR_KASJER	"\033[0;33m"
#define KOLOR_SYMULACJA	"\033[1;36m"
#define KOLOR_ALERT	"\033[1;35m"

static const char *wybierz_kolor(const char *nadawca, const char *komunikat) {
	if (strstr(komunikat, "EWAKUACJA") != NULL || strstr(komunikat, "SYGNAL") != NULL || strstr(komunikat, "POZAR") != NULL) {
		return KOLOR_ALERT;
	}
	if (strcmp(nadawca, "Kierownik") == 0) {
		return KOLOR_KIEROWNIK;
	}
	if (strcmp(nadawca, "Kierowca") == 0) {
                return KOLOR_KIEROWCA;
        }
	if (strncmp(nadawca, "KASJER", 6) == 0) {
                return KOLOR_KASJER;
        }
	if (strcmp(nadawca, "Symulacja") == 0) {
                return KOLOR_SYMULACJA;
        }
	return KOLOR_RESET;
}

void zglos_blad(const char *kontekst) {
	perror(kontekst);
}

void zapisz_log(const char *kto, const char *wiadomosc) {
	int fd = open(PLIK_LOGOW, O_WRONLY | O_CREAT | O_APPEND, 0600);
	if (fd == -1) {
		zglos_blad("Blad otwarcia pliku logow(open)");
		return;
	}

	//pobranie i formatowanie czasu
	time_t teraz = time(NULL);
	char czas_str[32];

	if (teraz != (time_t)-1) {
		struct tm *czas_lokalny = localtime(&teraz);
		if (czas_lokalny != NULL) {
			strftime(czas_str, sizeof(czas_str), "%H:%M:%S", czas_lokalny);
		} else {
			strcpy(czas_str, "00:00:00");
		}
	} else {
		zglos_blad("Blad pobrania czasu (time)");
		strcpy(czas_str, "00:00:00");
	}

	//komunikat z PID
	char bufor[512];
	int dlugosc = snprintf(bufor, sizeof(bufor), "[%s] [%s | PID:%d] %s\n", czas_str, kto, (int)getpid(), wiadomosc);

	if (dlugosc > 0){
		if ((size_t)dlugosc >= sizeof(bufor)) {
			dlugosc = (int)(sizeof(bufor) - 1);
			bufor[dlugosc - 1] = '\n';
		}

		if (isatty(STDOUT_FILENO)) {
			const char *kolor = wybierz_kolor(kto, wiadomosc);
			printf("[%s] %s[%s | PID:%d] %s%s\n", czas_str, kolor, kto, (int)getpid(), wiadomosc, KOLOR_RESET);
		} else {
			printf("%s", bufor);
		}

		if (fflush(stdout) == EOF) {
			zglos_blad("Blad fflush(stdout)");
		}

		size_t zapisano = 0;
		size_t do_zapisu = (size_t)dlugosc;

		while (zapisano < do_zapisu) {
			ssize_t w = write(fd, bufor + zapisano, do_zapisu - zapisano);
			if (w == -1) {
				if (errno == EINTR) continue;
				zglos_blad("Blad zapisu do pliku logow(write)");
				break;
			}
			zapisano += (size_t)w;
		}

	}

	if (close(fd) == -1) {
		zglos_blad("Blad zamkniecia pliku logow(close)");
	}
}

int spij_ms(int ms) {
	if (ms <= 0) return 0;
	struct timespec req;
	req.tv_sec = ms / 1000;
	req.tv_nsec = (long)(ms % 1000) * 1000000L;

	if (nanosleep(&req, NULL) == -1) {
		if (errno == EINTR) return -1;
		zglos_blad("Blad nanosleep");
		return -1;
	}
	return 0;
}

int parsuj_int_zakres(const char *tekst, int min_val, int max_val, int *wynik) {
	if (tekst == NULL || *tekst == '\0' || wynik == NULL) return -1;
	errno = 0;
	char *koniec = NULL;
	long val = strtol(tekst, &koniec, 10);
	if (errno != 0 || koniec == tekst) return -1;
	while (*koniec == ' ' || *koniec == '\t' || *koniec == '\n' || *koniec == '\r') {
		koniec++;
	}
	if (*koniec != '\0' || val < min_val || val > max_val) return -1;
	*wynik = (int)val;
	return 0;
}

int ustaw_sygnal(int sig, void (*handler)(int)) {
	struct sigaction sa;
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = handler;
	if (sigemptyset(&sa.sa_mask) == -1) {
		zglos_blad("Blad sigemptyset");
		return -1;
	}
	sa.sa_flags = 0;
	if (sigaction(sig, &sa, NULL) == -1) {
		zglos_blad("Blad sigaction");
		return -1;
	}
	return 0;
}

int pobierz_klucz_msg_kasy(int nr_kasy) {
	switch (nr_kasy) {
		case 0: return KLUCZ_MSG_KASA_0;
		case 1: return KLUCZ_MSG_KASA_1;
		case 2: return KLUCZ_MSG_KASA_2;
		default: return -1;
	}
}

void sem_czekaj(int sem_id, int sem_num) {
	struct sembuf op;
	op.sem_num = sem_num;
	op.sem_op = -1;
	op.sem_flg = 0;

	while (semop(sem_id, &op, 1) == -1) {
		if (errno != EINTR) {
			zglos_blad("Blad semop(czekaj)");
			exit(EXIT_FAILURE);
		}
	}
}

void sem_sygnalizuj_ile(int sem_id, int sem_num, int ile) {
	if (ile <= 0) return;
	struct sembuf op;
	op.sem_num = (unsigned short)sem_num;
	op.sem_op = (short)ile;
	op.sem_flg = 0;

	while (semop(sem_id, &op, 1) == -1) {
		if (errno != EINTR) {
			zglos_blad("Blad semop(sygnalizuj)");
                	exit(EXIT_FAILURE);
		}
	}
}

void sem_sygnalizuj(int sem_id, int sem_num) {
	sem_sygnalizuj_ile(sem_id, sem_num, 1);
}

void aktualizuj_liczbe_kas(StacjaPaliw *stacja, char *log_buf, size_t log_rozmiar) {
	if (log_buf != NULL && log_rozmiar > 0) log_buf[0] = '\0';
	if (stacja->ewakuacja || stacja->zamykanie || !stacja->stacja_otwarta) return;
	int min_kas = (stacja->godzina >= 9 && stacja->godzina < 18) ? 2 : 1;
	int n = stacja->aktywne_kasy;
	int k_suma = 0;
	int przekroczono_5 = 0;
	for (int i = 0; i < LICZBA_KAS; i++) {
		k_suma += stacja->kolejki_kas[i];
		if (i < n && stacja->kolejki_kas[i] > 5) {
			przekroczono_5 = 1;
		}
	}
	if (n < min_kas) {
		stacja->aktywne_kasy = min_kas;
		if (log_buf != NULL) {
			snprintf(log_buf, log_rozmiar,
			         "Godzina %02d:00 - otwarto minimalna liczbe kas: %d (kasa 1 = bistro).",
			         stacja->godzina, stacja->aktywne_kasy);
		}
	} else if (przekroczono_5 && n < LICZBA_KAS) {
		stacja->aktywne_kasy++;
		if (log_buf != NULL) {
			snprintf(log_buf, log_rozmiar,
			         "Kolejka w jednej z kas przekroczyla 5 osob (suma: %d) - otwarto kase nr %d (aktywne: %d).",
			         k_suma, stacja->aktywne_kasy, stacja->aktywne_kasy);
		}
	} else if (!przekroczono_5 && n > min_kas && k_suma < 5 * (n - 1)) {
		stacja->aktywne_kasy--;
		if (log_buf != NULL) {
			snprintf(log_buf, log_rozmiar,
			         "Maly ruch (suma: %d < %d) - zamknieto kase nr %d (aktywne: %d).",
			         k_suma, 5 * (n - 1), n, stacja->aktywne_kasy);
		}
	}
}

void obudz_czekajacych(int sem_id, StacjaPaliw *stacja) {
	int obudz_dyst[LICZBA_DYSTRYBUTOROW];
	int obudz_lad[LICZBA_LADOWAREK];
	int obudz_park_sklep;
	int obudz_park_paliwo;
	sem_czekaj(sem_id, SEM_MUTEX_STACJA);
	for (int i = 0; i < LICZBA_DYSTRYBUTOROW; i++) {
		obudz_dyst[i] = stacja->dystrybutory[i].dlugosc_kolejki;
	}
	for (int i = 0; i < LICZBA_LADOWAREK; i++) {
		obudz_lad[i] = stacja->ladowarki[i].dlugosc_kolejki;
	}
	obudz_park_sklep = stacja->czekajacy_parking_sklep;

	obudz_park_paliwo = stacja->ewakuacja ? stacja->czekajacy_parking_paliwo : 0;
	sem_sygnalizuj(sem_id, SEM_MUTEX_STACJA);
	for (int i = 0; i < LICZBA_DYSTRYBUTOROW; i++) {
		if (obudz_dyst[i] > 0) sem_sygnalizuj_ile(sem_id, SEM_DYST_BASE + i, obudz_dyst[i]);
	}
	for (int i = 0; i < LICZBA_LADOWAREK; i++) {
		if (obudz_lad[i] > 0) sem_sygnalizuj_ile(sem_id, SEM_LAD_BASE + i, obudz_lad[i]);
	}
	if (obudz_park_sklep > 0) sem_sygnalizuj_ile(sem_id, SEM_PARKING_SKLEP, obudz_park_sklep);
	if (obudz_park_paliwo > 0) sem_sygnalizuj_ile(sem_id, SEM_PARKING_PALIWO, obudz_park_paliwo);
}


void wyslij_ewakuacje_kasom(const int msg_kasy[LICZBA_KAS]) {
	KomunikatKasa ew;
	memset(&ew, 0, sizeof(ew));
	ew.mtype = MSG_EWAKUACJA;
	for (int i = 0; i < LICZBA_KAS; i++) {
		if (msgsnd(msg_kasy[i], &ew, sizeof(KomunikatKasa) - sizeof(long), IPC_NOWAIT) == -1) {
			if (errno != EIDRM && errno != EINVAL) {
				zglos_blad("Blad msgsnd (MSG_EWAKUACJA)");
			}
		}
	}
}
