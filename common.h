#ifndef COMMON_H
#define COMMON_H

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <string.h>
#include <errno.h>


#define LICZBA_DYSTRYBUTOROW 8
#define LICZBA_LADOWAREK 2
#define MIEJSCA_PARKINGOWE 10
#define LICZBA_KAS 3

#define PLIK_LOGOW "symulacja_log.txt"


void zapisz_log(const char *kto, const char *wiadomosc);


#endif
