#include "common.h"
#include <sys/wait.h>

int main() {
	zapisz_log("Symulacja", "Inicjalizacja systemu stacji paliw.");

	pid_t pid_kierownika = fork();
	if (pid_kierownika == -1) {
		perror("Blad fork dla kierownika");
		exit(EXIT_FAILURE);
	}

	if (pid_kierownika == 0) {
		//proces potomny odpala kierownika
		execl("./kierownik", "kierownik", NULL);
		perror("Blad execl dla kierownika");
		exit(EXIT_FAILURE);
	}

	wait(NULL);
	zapisz_log("Symulacja", "Zakonczono dzialanie symulacji.");
	return 0;
}
