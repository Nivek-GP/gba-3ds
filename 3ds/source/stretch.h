/* Estirar sonido sin cambiar el tono (WSOLA): cuando la emulacion va lenta se alargan trocitos
 * en vez de cortar. Con ratio 1 la salida es la entrada, muestra por muestra. Estereo s16. */
#ifndef GBADS_3DS_STRETCH_H
#define GBADS_3DS_STRETCH_H

#include <stddef.h>
#include <stdint.h>

#define STRETCH_HOP 384 /* muestras que salen por paso: ~12 ms a 32768 Hz */

void stretch_reset(void);
void stretch_push(const int16_t* in, size_t frames);
/* Un paso: escribe STRETCH_HOP muestras en out y devuelve STRETCH_HOP, o 0 si falta entrada.
 * ratio = duracion de salida / duracion de entrada (1 a 1.25). */
size_t stretch_pull(float ratio, int16_t* out);

#endif
