/* Menu de pausa (pantalla de abajo, se abre tocandola) y los ajustes de imagen. */
#ifndef GBADS_3DS_MENU_H
#define GBADS_3DS_MENU_H

#include <citro2d.h>
#include <stdbool.h>
#include <stddef.h>

typedef enum { SCALE_INTEGER, SCALE_FIT, SCALE_ZOOM, SCALE_STRETCH, SCALE_COUNT } ScaleMode;

typedef struct {
	int gameScale, mapScale; /* ScaleMode */
	bool sharp;              /* pixeles nitidos (sin filtro) */
	bool dark;               /* menu oscuro */
	int slot;                /* ranura de estado elegida, 0 a STATE_SLOTS - 1 */
} Settings;

/* Solo cambian con el menu abierto, con el hilo de salida quieto. */
extern Settings settings;

/* donde y a que tamano dibujar una imagen de sw x sh en una pantalla de dw x dh */
void scale_rect(int mode, int sw, int sh, int dw, int dh, float* x, float* y, float* sx, float* sy);

void menu_init(void);
void menu_exit(void);
/* un texto tenue en el centro de la pantalla de abajo (juegos sin mapa), dentro de un cuadro */
void menu_notice(C3D_RenderTarget* bottom, const char* text);
#define STATE_SLOTS 3

/* lo que el menu pide al juego */
typedef struct {
	void (*drawTop)(void); /* el juego detenido arriba, con los ajustes nuevos */
	/* false: la ranura esta vacia; si no, en when cuando se guardo (puede quedar en blanco) */
	bool (*stateInfo)(int slot, char* when, size_t n);
	bool (*stateSave)(int slot);
	bool (*stateLoad)(int slot);
} MenuHost;

typedef enum {
	MENU_RESUME,  /* seguir jugando */
	MENU_RESTART, /* volver a cargar el juego desde cero */
	MENU_EXIT,    /* salir a la lista */
} MenuResult;

/* El menu, hasta que se cierra. */
MenuResult menu_run(C3D_RenderTarget* bottom, bool hasMap, const MenuHost* host);

#endif
