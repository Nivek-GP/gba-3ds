#include "stretch.h"

#include <string.h>

#define OVERLAP 128 /* cruce entre un trozo y el siguiente */
#define SEARCH 224  /* cuanto se puede mover el corte para que las ondas coincidan */
#define FIFO 8192

static int16_t fifo[FIFO * 2];
/* la misma cola en mono y con 3 bits menos, para buscar el corte: se calcula una vez por muestra y
 * las sumas caben en 32 bits */
static int16_t monoFifo[FIFO];
static size_t have;  /* muestras en la cola */
static double pos;   /* donde "deberia" empezar el siguiente trozo */
static size_t cont;  /* donde continua, sin cortes, lo ultimo que salio */

void stretch_reset(void) {
	have = 0;
	pos = 0;
	cont = 0;
}

static void drop(size_t n) {
	if (!n) {
		return;
	}
	memmove(fifo, &fifo[n * 2], (have - n) * 2 * sizeof(int16_t));
	memmove(monoFifo, &monoFifo[n], (have - n) * sizeof(int16_t));
	have -= n;
	pos -= n;
	cont -= n;
}

void stretch_push(const int16_t* in, size_t frames) {
	/* soltar lo que ya no hace falta (nunca lo anterior a la continuacion ni a la busqueda) */
	size_t keep = cont;
	if (pos - SEARCH < keep) {
		keep = pos > SEARCH ? (size_t) (pos - SEARCH) : 0;
	}
	if (have + frames > FIFO / 2) {
		drop(keep);
	}
	if (have + frames > FIFO) { /* no deberia pasar: empezar de nuevo */
		stretch_reset();
		if (frames > FIFO) {
			frames = FIFO;
		}
	}
	memcpy(&fifo[have * 2], in, frames * 2 * sizeof(int16_t));
	for (size_t i = have; i < have + frames; ++i) {
		monoFifo[i] = (fifo[i * 2] + fifo[i * 2 + 1]) >> 4;
	}
	have += frames;
}

/* parecido entre lo que venia en "cont" y lo que empieza en c, mirando una muestra de cada "step" */
static float similarity(size_t c, unsigned step) {
	const int16_t* a = &monoFifo[cont];
	const int16_t* b = &monoFifo[c];
	int32_t xy = 0, yy = 1;
	for (unsigned i = 0; i < OVERLAP; i += step) {
		int32_t x = a[i], y = b[i];
		xy += x * y;
		yy += y * y;
	}
	float f = (float) xy;
	return f * (f < 0 ? -f : f) / (float) yy;
}

/* el comienzo cercano a "at" que mejor continua lo que venia en "cont": primero una pasada gruesa y
 * despues se afina alrededor del mejor. Hacerlo entero costaba ~1 ms por fotograma en la 3DS, justo
 * cuando la emulacion ya iba lenta */
static size_t bestStart(size_t at) {
	size_t lo = at > SEARCH ? at - SEARCH : 0;
	size_t hi = at + SEARCH;
	size_t best = at;
	float bestScore = -1e30f;
	for (size_t c = lo; c <= hi; c += 2) {
		float score = similarity(c, 4);
		if (score > bestScore) {
			bestScore = score;
			best = c;
		}
	}
	size_t centre = best;
	bestScore = similarity(centre, 2);
	for (size_t c = centre > lo + 3 ? centre - 3 : lo; c <= centre + 3 && c <= hi; ++c) {
		float score = similarity(c, 2);
		if (score > bestScore) {
			bestScore = score;
			best = c;
		}
	}
	return best;
}

size_t stretch_pull(float ratio, int16_t* out) {
	size_t start;
	if (ratio <= 1.001f) {
		/* sin estirar: seguir exactamente donde quedo */
		if (cont + STRETCH_HOP > have) {
			return 0;
		}
		start = cont;
		memcpy(out, &fifo[start * 2], STRETCH_HOP * 2 * sizeof(int16_t));
		pos = start + STRETCH_HOP;
		cont = start + STRETCH_HOP;
		return STRETCH_HOP;
	}
	size_t at = pos > 0 ? (size_t) pos : 0;
	if (at + SEARCH + STRETCH_HOP + OVERLAP > have || cont + OVERLAP > have) {
		return 0;
	}
	start = bestStart(at);
	for (unsigned i = 0; i < STRETCH_HOP; ++i) {
		for (unsigned ch = 0; ch < 2; ++ch) {
			int v = fifo[(start + i) * 2 + ch];
			if (i < OVERLAP) {
				v = (fifo[(cont + i) * 2 + ch] * (int) (OVERLAP - i) + v * (int) i) / OVERLAP;
			}
			out[i * 2 + ch] = v;
		}
	}
	cont = start + STRETCH_HOP;
	pos += STRETCH_HOP / ratio;
	return STRETCH_HOP;
}
