#include "prefs.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "menu.h"

/* general.txt: el tema (de todos los juegos) y la imagen con la que empieza un juego nuevo.
 * juegos/<rom>.txt: la imagen y la ranura de ese juego. Lineas clave=valor. */
#define PREFS_DIR "/gba-ds/ajustes"
#define GENERAL PREFS_DIR "/general.txt"
#define GAMES_DIR PREFS_DIR "/juegos"

static Settings saved; /* lo que hay en la SD, para no escribir sin cambios */

static void gamePath(const char* rom, char* out, size_t n) {
	snprintf(out, n, GAMES_DIR "/%s.txt", rom);
}

/* game: es el archivo de un juego (el tema no se toma de ahi); si no, la ranura no se toma */
static void readFile(const char* path, bool game) {
	FILE* f = fopen(path, "r");
	if (!f) {
		return;
	}
	char line[64], key[32];
	int v;
	while (fgets(line, sizeof(line), f)) {
		if (sscanf(line, "%31[a-z_]=%d", key, &v) != 2) {
			continue;
		}
		bool scale = v >= 0 && v < SCALE_COUNT;
		if (!strcmp(key, "escala_arriba") && scale) {
			settings.gameScale = v;
		} else if (!strcmp(key, "escala_abajo") && scale) {
			settings.mapScale = v;
		} else if (!strcmp(key, "nitido")) {
			settings.sharp = v != 0;
		} else if (!strcmp(key, "oscuro") && !game) {
			settings.dark = v != 0;
		} else if (!strcmp(key, "ranura") && game && v >= 0 && v < STATE_SLOTS) {
			settings.slot = v;
		}
	}
	fclose(f);
}

static void writeFile(const char* path, bool game) {
	FILE* f = fopen(path, "w");
	if (!f) {
		return;
	}
	fprintf(f, "escala_arriba=%d\nescala_abajo=%d\nnitido=%d\n", settings.gameScale, settings.mapScale, settings.sharp);
	if (game) {
		fprintf(f, "ranura=%d\n", settings.slot);
	} else {
		fprintf(f, "oscuro=%d\n", settings.dark);
	}
	fclose(f);
}

void prefs_load(const char* rom) {
	char path[600];
	gamePath(rom, path, sizeof(path));
	settings.slot = 0;
	readFile(GENERAL, false);
	readFile(path, true);
	saved = settings;
}

void prefs_save(const char* rom) {
	if (settings.gameScale == saved.gameScale && settings.mapScale == saved.mapScale && settings.sharp == saved.sharp &&
			settings.dark == saved.dark && settings.slot == saved.slot) {
		return;
	}
	mkdir("/gba-ds", 0777);
	mkdir(PREFS_DIR, 0777);
	mkdir(GAMES_DIR, 0777);
	char path[600];
	gamePath(rom, path, sizeof(path));
	writeFile(path, true);
	writeFile(GENERAL, false);
	saved = settings;
}
