/* Sonido del port 3DS.
 *
 * Lo que sonaba a saturacion en el mGBA oficial era el DSP quedandose sin
 * datos cada vez que la emulacion bajaba de 60 fps; y seguir la velocidad real cambiando el tono
 * molesta. Por eso: bloques cortos, una reserva de ~125 ms para las caidas breves, y el tono solo
 * se ajusta hasta 0.5% (no se percibe). Si la reserva se vacia, se pausa y se vuelve a llenar:
 * un corte limpio en vez de un tartamudeo. */
#include "audio.h"
#include "stretch.h"

#include <3ds.h>
#include <math.h>
#include <string.h>

#define BLOCK 1024  /* muestras estereo por bloque: ~31 ms */
#define NBUF 12
#define TARGET 4    /* bloques en cola que se intenta mantener */
#define PREFILL 3   /* bloques antes de (volver a) sonar */
#define MAX_QUEUED 8

/* refresco de la pantalla 3DS / fotogramas por segundo de la GBA: se emula un poco mas rapido que
 * una GBA real, asi que se produce un poco mas de audio */
#define SPEED_RATIO (59.831f / 59.7275f)

static bool ready;
/* el clic de los menus, en su propio canal */
#define CLICK_RATE 32728 /* la del DSP: sin cambiar de frecuencia suena mas limpio */
/* desplazar (7 ms), hundir un boton (30 ms), soltarlo (20 ms) y mover el cursor (como desplazar, mas
 * fuerte), seguidos en un mismo bufer */
#define CLICKS 4
static const unsigned clickLen[CLICKS] = { 224, 960, 640, 224 };
static const unsigned clickAt[CLICKS] = { 0, 224, 224 + 960, 224 + 960 + 640 };
#define CLICK_TOTAL (224 + 960 + 640 + 224)
static int16_t* click;
static ndspWaveBuf clickBuf;
static int16_t* mem;
static ndspWaveBuf bufs[NBUF];
static int next;
static int16_t pending[BLOCK * 2];
static unsigned nPending;
static unsigned rate;   /* la que se envia al DSP */
static unsigned source; /* la del juego */
static bool paused;
static unsigned gapCount, dropCount;
#define GAIN 1.4f /* la salida de la GBA es baja */
static u64 playEnd; /* cuando se acaba lo encolado (tics): para saber si hubo un corte */
static u32 droppedStart;
/* cuanto estirar: segun lo que tarda de verdad cada fotograma */
static u64 lastFrame;
static float slow = 1.f; /* duracion media de un fotograma / la de 60 fps */
static unsigned hops, stretched;
/* lo sacado del emulador y aun sin procesar */
#define GRAB 8192
static int16_t grabbed[GRAB * 2];
static unsigned nGrabbed;
static float grabRatio = 1.f;

/* El DSP reproduce a ~32.7 kHz y al bajar la frecuencia no filtra: un juego que genera a 65536 Hz
 * (F-Zero) sonaba aspero. Se baja aqui a 32768 Hz con un filtro de media banda por cada mitad. */
#define OUT_RATE 32768
#define TAPS 11
static const int halfband[TAPS] = { 3, 0, -25, 0, 150, 256, 150, 0, -25, 0, 3 }; /* suma 512 */
#define STAGES 3 /* hasta 262144 Hz */
static struct { int16_t hist[TAPS][2]; unsigned pos, phase; } stage[STAGES];
static unsigned nStages;

static unsigned halve(unsigned s, int16_t* io, unsigned frames) {
	unsigned out = 0;
	for (unsigned i = 0; i < frames; ++i) {
		unsigned pos = stage[s].pos;
		stage[s].hist[pos][0] = io[i * 2];
		stage[s].hist[pos][1] = io[i * 2 + 1];
		stage[s].pos = pos + 1 == TAPS ? 0 : pos + 1;
		stage[s].phase ^= 1;
		if (stage[s].phase) {
			continue;
		}
		int l = 0, r = 0;
		unsigned h = stage[s].pos; /* la muestra mas vieja */
		for (unsigned k = 0; k < TAPS; ++k) {
			l += halfband[k] * stage[s].hist[h][0];
			r += halfband[k] * stage[s].hist[h][1];
			h = h + 1 == TAPS ? 0 : h + 1;
		}
		l >>= 9;
		r >>= 9;
		io[out * 2] = l > 32767 ? 32767 : l < -32768 ? -32768 : l;
		io[out * 2 + 1] = r > 32767 ? 32767 : r < -32768 ? -32768 : r;
		++out;
	}
	return out;
}

/* la frecuencia del juego decide cuantas veces se parte por dos; devuelve la que se envia al DSP */
static unsigned setSource(unsigned source) {
	if (!source) {
		source = OUT_RATE;
	}
	nStages = 0;
	while (nStages < STAGES && source > OUT_RATE * 3 / 2) {
		source /= 2;
		++nStages;
	}
	memset(stage, 0, sizeof(stage));
	return source;
}

static int16_t softLimit(float v) {
	const float knee = 20000.f, range = 32767.f - knee;
	float a = v < 0 ? -v : v;
	if (a > knee) {
		a = knee + range * tanhf((a - knee) / range);
	}
	return (int16_t) (v < 0 ? -a : a);
}

static unsigned queued(void) {
	unsigned n = 0;
	for (int i = 0; i < NBUF; ++i) {
		if (bufs[i].status == NDSP_WBUF_QUEUED || bufs[i].status == NDSP_WBUF_PLAYING) {
			++n;
		}
	}
	return n;
}

static u64 blockTicks(unsigned blocks) {
	return (u64) ((double) blocks * BLOCK / (rate * SPEED_RATIO) * SYSCLOCK_ARM11);
}

unsigned audio_dsp_dropped(void) {
	return ready ? ndspGetDroppedFrames() - droppedStart : 0;
}

static void setPaused(bool on) {
	paused = on;
	ndspChnSetPaused(0, on);
}

/* Como una tecla de membrana: al hundirla, un chasquido seco (ruido y un golpe agudo que se apagan
 * en pocos milisegundos) sobre un cuerpo grave corto; al soltarla, solo un chasquido mas suave. */
static void makeClicks(void) {
	uint32_t seed = 0x1234567;
	for (unsigned kind = 0; kind < CLICKS; ++kind) {
		float prev = 0;
		for (unsigned i = 0; i < clickLen[kind]; ++i) {
			float t = (float) i / CLICK_RATE;
			seed ^= seed << 13;
			seed ^= seed >> 17;
			seed ^= seed << 5;
			float white = (int32_t) seed / 2147483648.f;
			float hiss = (white - prev) * 0.5f; /* sin graves: suena a plastico, no a golpe */
			prev = white;
			float v;
			if (kind == CLICK_SCROLL || kind == CLICK_MOVE) {
				v = (kind == CLICK_MOVE ? 14000.f : 9000.f) * sinf(6.2831853f * 2400.f * t) * expf(-t * 900.f);
			} else if (kind == CLICK_DOWN) {
				v = 16000.f * hiss * expf(-t * 700.f) + 6500.f * sinf(6.2831853f * 4900.f * t) * expf(-t * 1100.f) +
					7000.f * sinf(6.2831853f * 700.f * t) * expf(-t * 260.f);
			} else {
				v = 8000.f * hiss * expf(-t * 1000.f) + 4000.f * sinf(6.2831853f * 3700.f * t) * expf(-t * 900.f);
			}
			click[clickAt[kind] + i] = (int16_t) (v > 32000.f ? 32000.f : v < -32000.f ? -32000.f : v);
		}
	}
}

bool audio_init(void) {
	if (R_FAILED(ndspInit())) {
		return false;
	}
	mem = linearAlloc(NBUF * BLOCK * 2 * sizeof(int16_t));
	if (!mem) {
		ndspExit();
		return false;
	}
	click = linearAlloc(CLICK_TOTAL * sizeof(int16_t));
	if (click) {
		makeClicks();
		DSP_FlushDataCache(click, CLICK_TOTAL * sizeof(int16_t));
	}
	ready = true;
	return true;
}

void audio_exit(void) {
	if (!ready) {
		return;
	}
	audio_stop();
	ndspExit();
	linearFree(mem);
	if (click) {
		linearFree(click);
	}
	ready = false;
}

void audio_start(Emu* e) {
	if (!ready) {
		return;
	}
	ndspSetOutputMode(NDSP_OUTPUT_STEREO);
	ndspChnReset(0);
	ndspChnSetFormat(0, NDSP_FORMAT_STEREO_PCM16);
	ndspChnSetInterp(0, NDSP_INTERP_POLYPHASE);
	source = emu_audio_rate(e);
	rate = setSource(source);
	ndspChnSetRate(0, rate * SPEED_RATIO);
	memset(bufs, 0, sizeof(bufs));
	next = 0;
	nPending = 0;
	gapCount = dropCount = 0;
	playEnd = 0;
	stretch_reset();
	slow = 1.f;
	hops = stretched = 0;
	nGrabbed = 0;
	lastFrame = svcGetSystemTick();
	droppedStart = ndspGetDroppedFrames();
	setPaused(true);
}

void audio_click(Click kind) {
	if (!ready || !click) {
		return;
	}
	ndspChnReset(1);
	ndspChnSetFormat(1, NDSP_FORMAT_MONO_PCM16);
	ndspChnSetRate(1, CLICK_RATE);
	memset(&clickBuf, 0, sizeof(clickBuf));
	clickBuf.data_pcm16 = click + clickAt[kind];
	clickBuf.nsamples = clickLen[kind];
	ndspChnWaveBufAdd(1, &clickBuf);
}

void audio_hold(bool on) {
	if (!ready) {
		return;
	}
	ndspChnSetPaused(0, on || paused);
	if (!on) {
		/* el tiempo en el menu no es un corte ni emulacion lenta */
		playEnd = 0;
		lastFrame = svcGetSystemTick();
	}
}

void audio_stop(void) {
	if (ready) {
		ndspChnWaveBufClear(0);
	}
}

static void submit(void) {
	unsigned n = queued();
	u64 now = svcGetSystemTick();
	bool gap = false;
	if (!paused && !n) {
		setPaused(true);
		gap = true;
	}
	/* el corte se detecta por tiempo: el estado de los buffers del DSP tarda en actualizarse y se
	 * perdian casi todos */
	if (playEnd && now > playEnd) {
		gap = true;
		playEnd = 0;
		/* volver a llenar la reserva: un corte en vez de un microcorte tras otro */
		setPaused(true);
	}
	if (gap) {
		++gapCount;
	}
	if (n >= MAX_QUEUED || bufs[next].status == NDSP_WBUF_QUEUED || bufs[next].status == NDSP_WBUF_PLAYING) {
		++dropCount;
		return;
	}
	int16_t* dst = &mem[next * BLOCK * 2];
	for (unsigned i = 0; i < BLOCK * 2; ++i) {
		dst[i] = softLimit(pending[i] * GAIN);
	}
	DSP_FlushDataCache(dst, BLOCK * 2 * sizeof(int16_t));
	memset(&bufs[next], 0, sizeof(bufs[next]));
	bufs[next].data_pcm16 = dst;
	bufs[next].nsamples = BLOCK;
	ndspChnWaveBufAdd(0, &bufs[next]);
	next = (next + 1) % NBUF;
	++n;

	/* ajuste minimo del tono para que la cola vuelva al objetivo */
	float k = 1.f + 0.005f * ((int) n - TARGET) / TARGET;
	if (k > 1.005f) k = 1.005f;
	if (k < 0.995f) k = 0.995f;
	ndspChnSetRate(0, rate * SPEED_RATIO * k);
	if (paused && n >= PREFILL) {
		setPaused(false);
	}
	if (paused) {
		playEnd = 0;
	} else {
		/* nunca mas alla de lo que hay encolado, para que el calculo no se desvie */
		u64 most = now + blockTicks(n);
		playEnd = playEnd ? playEnd + (u64) (blockTicks(1) / k) : most;
		if (playEnd > most) playEnd = most;
	}
}

static float stretchRatio(void) {
	u64 now = svcGetSystemTick();
	float d = (float) (now - lastFrame) / SYSCLOCK_ARM11 * 59.831f;
	lastFrame = now;
	if (d > 15.f) {
		slow = 1.f; /* venimos de una pausa (menu HOME) */
	} else {
		if (d > 2.f) d = 2.f;
		slow += 0.1f * (d - slow);
	}
	float r = slow;
	if (!paused && queued() < 2) {
		r += 0.04f; /* recuperar la reserva */
	}
	if (r < 1.015f) {
		return 1.f; /* a velocidad completa no se toca el sonido */
	}
	return r > 1.25f ? 1.25f : r;
}

static void feed(const int16_t* in, unsigned frames) {
	for (unsigned done = 0; done < frames;) {
		unsigned n = frames - done;
		if (n > BLOCK - nPending) {
			n = BLOCK - nPending;
		}
		memcpy(&pending[nPending * 2], &in[done * 2], n * 2 * sizeof(int16_t));
		nPending += n;
		done += n;
		if (nPending == BLOCK) {
			submit();
			nPending = 0;
		}
	}
}

void audio_collect(Emu* e) {
	if (!ready) {
		return;
	}
	unsigned now = emu_audio_rate(e); /* un juego puede cambiarla (SOUNDBIAS) */
	if (now && now != source) {
		source = now;
		rate = setSource(source);
		ndspChnSetRate(0, rate * SPEED_RATIO);
		nPending = 0;
		stretch_reset();
	}
	grabRatio = stretchRatio();
	nGrabbed = 0;
	size_t got;
	while (nGrabbed < GRAB && (got = emu_audio_read(e, &grabbed[nGrabbed * 2], GRAB - nGrabbed)) > 0) {
		nGrabbed += got;
	}
}

void audio_process(void) {
	if (!ready) {
		return;
	}
	for (unsigned done = 0; done < nGrabbed;) {
		int16_t* in = &grabbed[done * 2];
		unsigned frames = nGrabbed - done > 512 ? 512 : nGrabbed - done;
		done += frames;
		for (unsigned st = 0; st < nStages; ++st) {
			frames = halve(st, in, frames);
		}
		stretch_push(in, frames);
		int16_t out[STRETCH_HOP * 2];
		while (stretch_pull(grabRatio, out)) {
			++hops;
			stretched += grabRatio > 1.f;
			feed(out, STRETCH_HOP);
		}
	}
	nGrabbed = 0;
}

unsigned audio_stretched_percent(void) {
	return hops ? stretched * 100 / hops : 0;
}

unsigned audio_source_rate(void) {
	return source;
}

void audio_stats(unsigned* gaps, unsigned* drops) {
	*gaps = gapCount;
	*drops = dropCount;
	gapCount = dropCount = 0;
}
