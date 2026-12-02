#include "common.h"

void zapisz_log(const char *kto, const char *wiadomosc) {
	int fd = open(PLIK_LOGOW, O_WRONLY | O_CREAT | O_APPEND, 0640); //rw-r-----
	if (fd == -1) {
		perror("Blad otwarcia pliku logow(open)");
		return;
	}


	//pobranie i formatowanie czasu
	time_t teraz = time(NULL);
	struct tm *czas_lokalny = localtime(&teraz);
	char czas_str[32];

	if (czas_lokalny != NULL) {
		strftime(czas_str, sizeof(czas_str), "%H:%M:%S", czas_lokalny);
	}else{
		strcpy(czas_str, "00:00:00");
	}

	//komunikat z PID
	char bufor[512];
	int dlugosc = snprintf(bufor, sizeof(bufor), "[%s] [%s | PID:%d] %s\n", czas_str, kto, getpid(), wiadomosc);

	if (dlugosc > 0){
		printf("%s", bufor);
		if (write(fd, bufor, dlugosc) == -1) {
			perror("Blad zapisu do pliku logow(write)");
		}
	}

	if (close(fd) == -1) {
		perror("Blad zamkniecia plikuu logow(close)");
	}
}

//TODO
void sem_czekaj();

void sem_sygnalizuj();
