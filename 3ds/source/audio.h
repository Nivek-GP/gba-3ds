/* Sonido del port 3DS: de emu.c al DSP, con una reserva que absorbe caidas cortas. */
#ifndef GBADS_3DS_AUDIO_H
#define GBADS_3DS_AUDIO_H

#include <stdbool.h>

#include "emu.h"

bool audio_init(void); /* false: sin DSP (falta sdmc:/3ds/dspfirm.cdc): se juega sin sonido */
void audio_exit(void);
void audio_start(Emu* e); /* al abrir un juego */
/* despues de cada emu_frame, en dos partes: collect saca las muestras del emulador (hilo que
 * emula, ~nada de CPU); process las filtra, estira y envia al DSP (puede ir en otro hilo, pero
 * nunca a la vez que collect ni que las demas funciones de aqui) */
void audio_collect(Emu* e);
void audio_process(void);
void audio_stop(void);    /* al salir del juego */
void audio_hold(bool on); /* callar y retomar donde quedo (menu) */
/* los sonidos de los menus; suenan aunque el juego este callado */
/* desplazar, hundir un boton, soltarlo, mover el cursor */
typedef enum { CLICK_SCROLL, CLICK_DOWN, CLICK_UP, CLICK_MOVE } Click;
void audio_click(Click kind);
/* cortes (la reserva se vacio) y bloques descartados desde la llamada anterior */
void audio_stats(unsigned* gaps, unsigned* drops);
unsigned audio_stretched_percent(void); /* cuanto del sonido hubo que estirar */
unsigned audio_source_rate(void); /* Hz a los que genera el juego */
unsigned audio_dsp_dropped(void); /* cuadros que el DSP no llego a mezclar desde audio_start */

#endif
