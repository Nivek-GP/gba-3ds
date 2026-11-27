/* La pantalla de abajo: el mapa del juego, capturado por mapcap.c (una copia oculta del emulador
 * en el nucleo 2). La logica de cuando capturar es la de game.c, sin sus partes especiales (HUD
 * partido, mesas de pinball, alternar vistas). */
#ifndef GBADS_3DS_MAPVIEW_H
#define GBADS_3DS_MAPVIEW_H

#include <citro2d.h>
#include <stdbool.h>
#include <stddef.h>

#include "emu.h"

bool mapview_init(void);
void mapview_exit(void);
/* false: GBA DS no tiene mapa para este juego */
bool mapview_open(const char* romPath, const char* gameCode);
void mapview_close(void);
/* despues de cada emu_frame, fuera del dibujado */
void mapview_frame(Emu* live);
/* dentro de un cuadro de citro3d: dibuja en la pantalla de abajo */
void mapview_draw(C3D_RenderTarget* bottom);
/* resumen para el registro: capturas, fallos, duracion */
void mapview_stats(char* out, size_t n);

#endif
