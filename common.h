#ifndef COMMON_H
#define COMMON_H

#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/ipc.h>
#include <sys/stat.h>
#include <sys/shm.h>
#include <sys/sem.h>
#include <sys/msg.h>

#define LICZBA_DYSTRYBUTOROW 	8
#define LICZBA_LADOWAREK 	2
#define MIEJSCA_PARKINGOWE 	10
#define LICZBA_KAS 		3

#define DOMYSLNY_CZAS_SYMULACJI 16
#define DOMYSLNY_MAX_KIEROWCOW 	40
#define MAX_DOZWOLONY_CZAS 	300
#define MAX_DOZWOLONY_KIEROWCOW 100

#define SEM_MUTEX_STACJA	0
#define SEM_PARKING_PALIWO	1
#define SEM_PARKING_SKLEP	2
#define SEM_DYST_BASE		3
#define SEM_LAD_BASE		(SEM_DYST_BASE + LICZBA_DYSTRYBUTOROW)
#define LICZBA_SEMAFOROW	(SEM_LAD_BASE + LICZBA_LADOWAREK)

#define PLIK_LOGOW 		"symulacja_log.txt"
#define PLIK_CMD_KIEROWNIK	"kierownik_cmd.txt"

#define KLUCZ_SHM_PATH		"."
#define KLUCZ_SHM_ID		'S'
#define KLUCZ_SEM_ID		'M'
#define KLUCZ_MSG_KASA_0	'K'
#define KLUCZ_MSG_KASA_1	'L'
#define KLUCZ_MSG_KASA_2	'N'
#define KLUCZ_MSG_ODP		'O'

#define MSG_EWAKUACJA		1
#define MSG_KLIENT_VIP		2
#define MSG_KLIENT_ZWYKLY	3
#define MSG_KONIEC		4

#define ODP_OK		1
#define ODP_EWAKUACJA	2

typedef enum {
	PALIWO_E5,
	PALIWO_E10,
	PALIWO_B7,
	PALIWO_B10,
	PALIWO_LPG,
	PALIWO_NIEOBSLUGIWANE, //CNG, LNG, H2 - odjazd bez tankowania
	POJAZD_ELEKTRYCZNY,
	TYLKO_SKLEP
} TypKlienta;

typedef struct {
	long mtype; //1-zwykly, 2-VIP. lub PID kierowcy przy odpowiedzi z kasy
	pid_t pid_kierowcy;
	int nr_stanowiska;
	int czy_bistro;
	int czy_ciezarowka;
	int status;
} KomunikatKasa;


typedef struct {
	int aktywne;
	int zajete;
	int do_zaplaty_id;
	int dlugosc_kolejki;
} Stanowisko;

typedef struct {
	Stanowisko dystrybutory[LICZBA_DYSTRYBUTOROW];
	Stanowisko ladowarki[LICZBA_LADOWAREK];

	int zajete_parkingi;
	int czekajacy_parking_paliwo;
	int czekajacy_parking_sklep;

	int aktywne_kasy;
	int kolejki_kas[LICZBA_KAS];
	pid_t pid_kasjerow[LICZBA_KAS];

	int godzina;

	int stacja_otwarta;
	int zamykanie;
	int ewakuacja;
} StacjaPaliw;

void zglos_blad(const char *kontekst);
void zapisz_log(const char *kto, const char *wiadomosc);
int spij_ms(int ms);
int parsuj_int_zakres(const char *tekst, int min_val, int max_val, int *wynik);
int ustaw_sygnal(int sig, void (*handler)(int));
int pobierz_klucz_msg_kasy(int nr_kasy);

void sem_czekaj(int sem_id, int sem_num);
void sem_sygnalizuj(int sem_id, int sem_num);
void sem_sygnalizuj_ile(int sem_id, int sem_num, int ile);

void aktualizuj_liczbe_kas(StacjaPaliw *stacja, char *log_buf, size_t log_rozmiar);

void obudz_czekajacych(int sem_id, StacjaPaliw *stacja);

void wyslij_ewakuacje_kasom(const int msg_kasy[LICZBA_KAS]);

#endif
