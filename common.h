#ifndef COMMON_H
#define COMMON_H

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <string.h>
#include <sys/types.h>
#include <sys/ipc.h>
#include <errno.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/shm.h>
#include <sys/sem.h>
#include <sys/msg.h>

#define LICZBA_DYSTRYBUTOROW 8
#define LICZBA_LADOWAREK 2
#define MIEJSCA_PARKINGOWE 10
#define LICZBA_KAS 3

#define SEM_MUTEX_STACJA 0
#define SEM_PARKING 1
#define LICZBA_SEMAFOROW 2

#define PLIK_LOGOW "symulacja_log.txt"

#define KLUCZ_SHM_PATH "."
#define KLUCZ_SHM_ID 'S'
#define KLUCZ_SEM_ID 'M'

#define KLUCZ_MSG_ID 'K'

#define MSG_KLIENT_ZWYKLY 1
#define MSG_KLIENT_VIP 2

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
} KomunikatKasa;


typedef struct {
	int aktywne;
	int zajete;
	int dlugosc_kolejki;
	int do_zaplaty_id;
} Stanowisko;

typedef struct {
	Stanowisko dystrybutory[LICZBA_DYSTRYBUTOROW];
	Stanowisko ladowarki[LICZBA_LADOWAREK];

	int zajete_parkingi;
	int kolejka_do_parkingu;

	int aktywne_kasy;
	int kolejki_kas[LICZBA_KAS];
	int godzina;

	int stacja_otwarta;
	int ewakuacja;
} StacjaPaliw;


void zapisz_log(const char *kto, const char *wiadomosc);

void sem_czekaj(int sem_id, int sem_num);
void sem_sygnalizuj(int sem_id, int sem_num);


#endif
