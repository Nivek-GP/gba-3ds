/* GBA DS para New 3DS. El juego lo corre emu.c (el mismo de GBA DS) y se dibuja en la pantalla de
 * arriba; en la de abajo, el mapa del juego (si GBA DS lo conoce). Tocarla abre el menu. La partida
 * se guarda en el .sav junto a la ROM, el mismo que usa mGBA. */
#include <3ds.h>
#include <citro2d.h>
#include <dirent.h>
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include <mgba/core/config.h>
#include <mgba/core/core.h>
#include <mgba/internal/gba/gba.h>
/* gba.h usa GBA_H como guarda; emu.h lo define como alto de pantalla */
#undef GBA_H
#include "audio.h"
#include "emu.h"
#include "mapview.h"
#include "menu.h"
#include "prefs.h"

u32 __stacksize__ = 256 * 1024;

/* los juegos con mapa en GBA DS, aparte; X en la lista cambia de carpeta */
static const char* const romDirs[2] = { "/roms/gba-ds", "/roms/gba" };
static int romDir = 0;
#define TEX_SIZE 256
#define MAX_ROMS 1024
#define LIST_ROWS 24

static char* roms[MAX_ROMS];
static int nRoms = 0;

static int byName(const void* a, const void* b) {
	return strcasecmp(*(char* const*) a, *(char* const*) b);
}

static void scanRoms(void) {
	while (nRoms) {
		free(roms[--nRoms]);
	}
	DIR* d = opendir(romDirs[romDir]);
	if (!d) {
		return;
	}
	struct dirent* e;
	while (nRoms < MAX_ROMS && (e = readdir(d))) {
		if (e->d_name[0] != '.' && emu_is_rom_name(e->d_name)) {
			roms[nRoms++] = strdup(e->d_name);
		}
	}
	closedir(d);
	qsort(roms, nRoms, sizeof(roms[0]), byName);
}

/* Devuelve el indice elegido, o -1 para salir. */
static int pickRom(int sel) {
	int top = -1;
	bool redraw = true;
	while (aptMainLoop()) {
		hidScanInput();
		u32 down = hidKeysDown() | hidKeysDownRepeat();
		if (down & KEY_START) {
			return -1;
		}
		if (down & KEY_X) {
			romDir = !romDir;
			scanRoms();
			sel = 0;
			top = -1;
			redraw = true;
		}
		if (nRoms) {
			int old = sel;
			if (down & KEY_DOWN) sel = (sel + 1) % nRoms;
			if (down & KEY_UP) sel = (sel + nRoms - 1) % nRoms;
			if (down & KEY_RIGHT) sel = sel + LIST_ROWS < nRoms ? sel + LIST_ROWS : nRoms - 1;
			if (down & KEY_LEFT) sel = sel >= LIST_ROWS ? sel - LIST_ROWS : 0;
			if (sel != old) redraw = true;
			if (down & KEY_A) {
				return sel;
			}
		}
		if (redraw) {
			redraw = false;
			if (top < 0 || sel < top) top = sel;
			if (sel >= top + LIST_ROWS) top = sel - LIST_ROWS + 1;
			consoleClear();
			printf("GBA DS - %d juegos en %s\n", nRoms, romDirs[romDir]);
			printf("A abrir  X otra carpeta  START salir\n\n");
			for (int i = top; i < nRoms && i < top + LIST_ROWS; ++i) {
				printf("%c%.38s\n", i == sel ? '>' : ' ', roms[i]);
			}
		}
		gfxFlushBuffers();
		/* al volver de un juego con mapa, para que la consola se vea */
		gfxScreenSwapBuffers(GFX_BOTTOM, false);
		gspWaitForVBlank();
	}
	return -1;
}

static uint32_t gbaKeys(u32 held) {
	uint32_t k = 0;
	if (held & KEY_A) k |= K_A;
	if (held & KEY_B) k |= K_B;
	if (held & KEY_SELECT) k |= K_SELECT;
	if (held & KEY_START) k |= K_START;
	if (held & KEY_RIGHT) k |= K_RIGHT; /* incluye la palanca circular */
	if (held & KEY_LEFT) k |= K_LEFT;
	if (held & KEY_UP) k |= K_UP;
	if (held & KEY_DOWN) k |= K_DOWN;
	if (held & KEY_R) k |= K_R;
	if (held & KEY_L) k |= K_L;
	return k;
}

/* Copia el cuadro (bytes R,G,B,X) al orden que lee la GPU y lo convierte en textura. */
static void upload(const uint32_t* fb, u32* staging, C3D_Tex* tex) {
	for (int y = 0; y < GBA_H; ++y) {
		const uint32_t* src = &fb[y * GBA_W];
		u32* dst = &staging[y * TEX_SIZE];
		for (int x = 0; x < GBA_W; ++x) {
			dst[x] = __builtin_bswap32(src[x]) | 0xFF;
		}
	}
	GSPGPU_FlushDataCache(staging, TEX_SIZE * GBA_H * 4);
	C3D_SyncDisplayTransfer(staging, GX_BUFFER_DIM(TEX_SIZE, TEX_SIZE), (u32*) tex->data, GX_BUFFER_DIM(TEX_SIZE, TEX_SIZE),
		GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(1) | GX_TRANSFER_RAW_COPY(0) |
		GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGBA8) |
		GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO));
}

static bool hasSound;

/* ---- Hilo de salida (nucleo 2): sonido e imagen del cuadro anterior mientras el nucleo principal
 * ya emula el siguiente. En las zonas pesadas la emulacion sola usa ~16 de los 16.7 ms, asi que
 * todo lo demas tiene que ir aparte. Un solo turno a la vez: entre outputPost y outputWait el
 * hilo principal no toca ni el sonido ni la GPU. */
static struct {
	Thread thread;
	LightEvent go, done;
	bool busy, quit;
	u32* frame; /* copia del cuadro: el emulador ya escribe el siguiente en el suyo */
	C3D_RenderTarget* top;
	C3D_RenderTarget* bottom;
	bool hasMap;
	const char* notice; /* sin mapa: lo que se dice abajo */
	C3D_Tex* tex;
	u32* staging;
	u64 ticks; /* cuanto trabajo el hilo (para el registro) */
} out;
static u32 shownFrame[GBA_W * GBA_H];

/* el juego en la pantalla de arriba, con la escala y el filtro elegidos (dentro de un cuadro) */
static void drawGame(void) {
	/* la parte de la textura con el cuadro: 240x160 arriba a la izquierda */
	static const Tex3DS_SubTexture sub = { GBA_W, GBA_H, 0.f, 1.f, GBA_W / (float) TEX_SIZE, 1.f - GBA_H / (float) TEX_SIZE };
	const C2D_Image img = { out.tex, &sub };
	float x, y, sx, sy;
	scale_rect(settings.gameScale, GBA_W, GBA_H, 400, 240, &x, &y, &sx, &sy);
	GPU_TEXTURE_FILTER_PARAM filter = settings.sharp ? GPU_NEAREST : GPU_LINEAR;
	C3D_TexSetFilter(out.tex, filter, filter);
	C2D_TargetClear(out.top, C2D_Color32(0, 0, 0, 255));
	C2D_SceneBegin(out.top);
	C2D_DrawImageAt(img, x, y, 0.5f, NULL, sx, sy);
}

static void outputRun(void) {
	u64 t = svcGetSystemTick();
	audio_process();
	C3D_FrameBegin(0);
	upload(out.frame, out.staging, out.tex);
	drawGame();
	if (out.hasMap) {
		mapview_draw(out.bottom);
	} else {
		menu_notice(out.bottom, out.notice);
	}
	C3D_FrameEnd(0);
	out.ticks += svcGetSystemTick() - t;
}

static void outputThread(void* arg) {
	(void) arg;
	for (;;) {
		LightEvent_Wait(&out.go);
		if (out.quit) {
			return;
		}
		outputRun();
		LightEvent_Signal(&out.done);
	}
}

static void outputWait(void) {
	if (out.busy) {
		LightEvent_Wait(&out.done);
		out.busy = false;
	}
}

static void outputPost(void) {
	if (!out.thread) {
		outputRun(); /* sin hilo: todo en el principal, como antes */
		return;
	}
	out.busy = true;
	LightEvent_Signal(&out.go);
}

/* menu HOME, tapa cerrada o salir: que el hilo suelte la GPU antes */
static void outputAptHook(APT_HookType hook, void* param) {
	(void) param;
	if (hook == APTHOOK_ONSUSPEND || hook == APTHOOK_ONSLEEP || hook == APTHOOK_ONEXIT) {
		outputWait();
	}
}

static void outputInit(void) {
	static aptHookCookie cookie;
	LightEvent_Init(&out.go, RESET_ONESHOT);
	LightEvent_Init(&out.done, RESET_ONESHOT);
	/* justo por debajo del hilo de video de mGBA (0x18): usa sus ratos libres */
	out.thread = threadCreate(outputThread, NULL, 64 * 1024, 0x19, 2, false);
	aptHook(&cookie, outputAptHook, NULL);
}

static void outputExit(void) {
	if (!out.thread) {
		return;
	}
	outputWait();
	out.quit = true;
	LightEvent_Signal(&out.go);
	threadJoin(out.thread, U64_MAX);
	threadFree(out.thread);
	out.thread = NULL;
}

static float ticksMs(u64 t) {
	return t / (SYSCLOCK_ARM11 / 1000.0);
}

/* ---- Registro de rendimiento: una fila por segundo en memoria; se escribe en /gba-ds/perf.txt
 * al salir del juego (no se toca la SD mientras se juega). */
#define LOG_DIR "/gba-ds"
#define LOG_ROWS 1800
#ifdef PGO_GENERATE
#define PERF_MODE "(recogiendo datos PGO)"
#else
#define PERF_MODE ""
#endif
typedef struct {
	float fps, emuAvg, emuMax, upload, wait, sound;
	unsigned slow; /* cuadros de mas de 16.7 ms de trabajo */
	unsigned gaps, drops; /* cortes de sonido y bloques descartados */
	float blocked, output; /* esperando al hilo de salida; trabajo de ese hilo */
} PerfRow;
static PerfRow perfRows[LOG_ROWS];
static char perfIdle[144]; /* bucle de espera que conoce mGBA para el juego */
static char perfMap[160];
static unsigned nPerfRows;

static void perfSave(const char* name, const char* code) {
	if (!nPerfRows) {
		return;
	}
	mkdir(LOG_DIR, 0777);
	FILE* f = fopen(LOG_DIR "/perf.txt", "a");
	if (f) {
		fprintf(f, "--- %s [%s] video en nucleo 2 (flush 0), %s, %s %s\n", name, code, perfIdle, GBADS_BUILD, PERF_MODE);
		if (perfMap[0]) fprintf(f, "# %s\n", perfMap);
		fprintf(f, "fps emu_ms emu_max subida_ms espera_ms cuadros_lentos sonido_ms cortes descartes aguarda_ms salida_ms\n");
		for (unsigned i = 0; i < nPerfRows; ++i) {
			const PerfRow* r = &perfRows[i];
			fprintf(f, "%.1f %.2f %.2f %.2f %.2f %u %.2f %u %u %.2f %.2f\n", r->fps, r->emuAvg, r->emuMax, r->upload, r->wait,
				r->slow, r->sound, r->gaps, r->drops, r->blocked, r->output);
		}
		fclose(f);
	}
	nPerfRows = 0;
}

#ifdef PGO_GENERATE
extern void __gcov_dump(void);
extern void __gcov_reset(void);
#endif

/* el .sav de la ROM (como mGBA); antes de la primera vez que GBA DS lo abre, una copia */
static void savePathFor(const char* rom, char* out, size_t n) {
	snprintf(out, n, "%s", rom);
	char* dot = strrchr(out, '.');
	if (dot && dot > strrchr(out, '/')) {
		*dot = 0;
	}
	strncat(out, ".sav", n - strlen(out) - 1);
}

static bool backupSave(const char* sav) {
	char bak[600];
	snprintf(bak, sizeof(bak), "%s.antes-gbads", sav);
	struct stat st;
	if (stat(sav, &st) || !stat(bak, &st)) {
		return true; /* no hay partida, o ya se copio */
	}
	FILE* in = fopen(sav, "rb");
	FILE* out = in ? fopen(bak, "wb") : NULL;
	bool ok = out != NULL;
	static char buf[16384];
	size_t got;
	while (ok && (got = fread(buf, 1, sizeof(buf), in)) > 0) {
		ok = fwrite(buf, 1, got, out) == got;
	}
	if (out && fclose(out)) ok = false;
	if (in) fclose(in);
	if (!ok) remove(bak);
	return ok;
}

/* ---- Estados guardados, en una carpeta propia: los .ssN junto a la ROM son de mGBA y no se tocan */
#define STATE_DIR LOG_DIR "/estados"
static Emu* menuEmu;
static char menuRom[256]; /* nombre de la ROM sin extension */

static void statePath(int slot, char* out, size_t n) {
	snprintf(out, n, STATE_DIR "/%s.ss%d", menuRom, slot + 1);
}

static bool stateInfo(int slot, char* when, size_t n) {
	char path[600];
	statePath(slot, path, sizeof(path));
	struct stat st;
	if (stat(path, &st)) {
		return false;
	}
	strncat(path, ".txt", sizeof(path) - strlen(path) - 1);
	FILE* f = fopen(path, "r");
	if (f) {
		if (fgets(when, n, f)) {
			when[strcspn(when, "\n")] = 0;
		}
		fclose(f);
	}
	return true;
}

static bool stateSave(int slot) {
	mkdir(LOG_DIR, 0777);
	mkdir(STATE_DIR, 0777);
	char path[600];
	statePath(slot, path, sizeof(path));
	if (!emu_state_save_file(menuEmu, path)) {
		return false;
	}
	strncat(path, ".txt", sizeof(path) - strlen(path) - 1);
	FILE* f = fopen(path, "w");
	if (f) {
		time_t now = time(NULL);
		char when[32];
		strftime(when, sizeof(when), "%d/%m %H:%M", localtime(&now));
		fprintf(f, "%s\n", when);
		fclose(f);
	}
	return true;
}

static bool stateLoad(int slot) {
	char path[600];
	statePath(slot, path, sizeof(path));
	return emu_state_load_file(menuEmu, path);
}

static const MenuHost menuHost = { drawGame, stateInfo, stateSave, stateLoad };

/* Corre un juego hasta que se elige salir o reiniciar en el menu (tocando la pantalla inferior).
 * resume: seguir desde el estado de la ranura elegida, si hay uno; si no, el juego arranca desde cero.
 * Devuelve true si hay que volver a cargarlo desde cero. */
static bool play(const char* name, C3D_RenderTarget* topTarget, C3D_RenderTarget* bottomTarget, u32* staging,
		C3D_Tex* tex, bool resume) {
	char path[512];
	snprintf(path, sizeof(path), "%s/%s", romDirs[romDir], name);
	consoleClear();
	printf("Abriendo %s...\n", name);
	gfxFlushBuffers();

	static Emu emu;
	memset(&emu, 0, sizeof(emu));
	char sav[512];
	savePathFor(path, sav, sizeof(sav));
	bool saving = backupSave(sav); /* sin copia de seguridad no se toca la partida */
	if (!emu_open(&emu, path, saving ? sav : NULL, true)) {
		printf("No se pudo abrir.\nPulsa A.\n");
		while (aptMainLoop()) {
			hidScanInput();
			if (hidKeysDown() & KEY_A) break;
			gfxFlushBuffers();
			gspWaitForVBlank();
		}
		return false;
	}
	/* el dibujado de la GBA en su propio hilo (nucleo 2), como el mGBA oficial; hay que reiniciar
	 * el nucleo para que lo tome */
	mCoreConfigSetOverrideIntValue(&emu.core->config, "threadedVideo", 1);
	/* sin esto (-1) el nucleo principal espera al hilo de video al final de cada cuadro; con 0,
	 * como el mGBA oficial para 3DS, los dos trabajan a la vez */
	mCoreConfigSetOverrideIntValue(&emu.core->config, "threadedVideo.flushScanline", 0);
	emu_reset(&emu);
	/* si mGBA no conoce el bucle de espera de este juego, que lo busque y se lo salte (F-Zero:
	 * de 49 a 60 fps). La busqueda cuesta algo: si en un minuto no aparece, se deja de buscar. */
	struct GBA* gba = emu.core->platform(emu.core) == mPLATFORM_GBA ? emu.core->board : NULL;
	bool searching = gba && gba->idleLoop == GBA_IDLE_LOOP_NONE;
	unsigned searched = 0;
	if (searching) {
		gba->idleOptimization = IDLE_LOOP_DETECT;
	}
	perfIdle[0] = 0;
	if (gba && !searching) {
		snprintf(perfIdle, sizeof(perfIdle), "bucle conocido %08X", (unsigned) gba->idleLoop);
	}
	menuEmu = &emu;
	snprintf(menuRom, sizeof(menuRom), "%s", name);
	char* dot = strrchr(menuRom, '.');
	if (dot) {
		*dot = 0;
	}
	prefs_load(menuRom);
	char when[32];
	if (resume && stateInfo(settings.slot, when, sizeof(when))) {
		stateLoad(settings.slot); /* si falla, el juego arranca desde cero */
	}
	audio_start(&emu);

	bool hasMap = mapview_open(path, emu.gameCode);
	/* la pantalla de abajo pasa de la consola de texto a la GPU */
	gspWaitForVBlank();
	gfxSetScreenFormat(GFX_BOTTOM, GSP_BGR8_OES);
	gfxSetDoubleBuffering(GFX_BOTTOM, true);

	out.frame = shownFrame;
	out.top = topTarget;
	out.bottom = bottomTarget;
	out.hasMap = hasMap;
	out.notice = !saving ? "SIN GUARDADO: no se pudo copiar el .sav" : !hasSound ? "Sin sonido: falta dspfirm.cdc" :
		"Sin mapa para este juego";
	out.tex = tex;
	out.staging = staging;
	out.ticks = 0;

	u64 secondStart = svcGetSystemTick();
	u64 emuSum = 0, emuMax = 0, upSum = 0, waitSum = 0, soundSum = 0, blockedSum = 0;
	unsigned frames = 0, slow = 0;
	u32 lastVblank = C3D_FrameCounter(0);
	/* botones que cerraron el menu (o que ya estaban pulsados): no llegan al juego hasta soltarlos */
	hidScanInput();
	u32 blockedKeys = hidKeysHeld();
	bool restart = false;
	for (;;) {
		if (aptShouldJumpToHome() || aptShouldClose()) {
			outputWait();
		}
		if (!aptMainLoop()) {
			break;
		}
		hidScanInput();
		if (hidKeysDown() & KEY_TOUCH) {
			outputWait();
			audio_hold(true);
			MenuResult result = menu_run(bottomTarget, hasMap, &menuHost);
			prefs_save(menuRom);
			if (result != MENU_RESUME) {
				restart = result == MENU_RESTART;
				break;
			}
			audio_hold(false);
			blockedKeys = hidKeysHeld();
			/* el tiempo en el menu no cuenta en el registro */
			secondStart = svcGetSystemTick();
			emuSum = emuMax = upSum = waitSum = soundSum = blockedSum = out.ticks = 0;
			frames = slow = 0;
		}
		u32 held = hidKeysHeld();
		blockedKeys &= held;
		u64 t0 = svcGetSystemTick();
		emu_frame(&emu, gbaKeys(held & ~blockedKeys)); /* mientras, el hilo de salida muestra el anterior */
		u64 t1 = svcGetSystemTick();
		outputWait();
		u64 ta = svcGetSystemTick();
		if (searching && (gba->idleLoop != GBA_IDLE_LOOP_NONE || ++searched == 3600)) {
			searching = false;
			if (gba->idleLoop != GBA_IDLE_LOOP_NONE) {
				snprintf(perfIdle, sizeof(perfIdle), "bucle hallado %08X en %u cuadros", (unsigned) gba->idleLoop, searched);
			} else {
				gba->idleOptimization = IDLE_LOOP_REMOVE;
				snprintf(perfIdle, sizeof(perfIdle), "sin bucle");
			}
		}
		audio_collect(&emu);
		mapview_frame(&emu);
		u64 tb = svcGetSystemTick();

		/* una vez por segundo, con el hilo de salida quieto */
		if (frames && tb - secondStart >= SYSCLOCK_ARM11) {
			PerfRow r = {
				frames / (ticksMs(tb - secondStart) / 1000.f), ticksMs(emuSum) / frames, ticksMs(emuMax),
				ticksMs(upSum) / frames, ticksMs(waitSum) / frames, ticksMs(soundSum) / frames, slow, 0, 0,
				ticksMs(blockedSum) / frames, ticksMs(out.ticks) / frames,
			};
			audio_stats(&r.gaps, &r.drops);
			if (nPerfRows < LOG_ROWS) perfRows[nPerfRows++] = r;
			secondStart = tb;
			emuSum = emuMax = upSum = waitSum = soundSum = blockedSum = out.ticks = 0;
			frames = slow = 0;
		}

		/* esperar el refresco solo si vamos adelantados: si un cuadro se paso de 16.7 ms no se
		 * pierde otro entero esperando */
		u64 t2 = svcGetSystemTick();
		while (C3D_FrameCounter(0) == lastVblank) {
			gspWaitForAnyEvent();
		}
		lastVblank = C3D_FrameCounter(0);
		u64 t3 = svcGetSystemTick();

		memcpy(shownFrame, emu.fb, sizeof(shownFrame));
		outputPost();
		u64 t4 = svcGetSystemTick();

		u64 t = t1 - t0;
		emuSum += t;
		if (t > emuMax) emuMax = t;
		blockedSum += ta - t1;
		soundSum += tb - ta;
		waitSum += t3 - t2;
		upSum += t4 - t3;
		if (ticksMs((t2 - t0) + (t4 - t3)) > 16.7f) ++slow;
		++frames;
	}
	outputWait();
	audio_stop();
	if (searching) {
		snprintf(perfIdle, sizeof(perfIdle), "bucle: aun buscando");
	}
	size_t used = strlen(perfIdle);
	snprintf(perfIdle + used, sizeof(perfIdle) - used, ", audio %u Hz, estirado %u%%, dsp perdidos %u", audio_source_rate(), audio_stretched_percent(),
		audio_dsp_dropped());
	perfMap[0] = 0;
	if (hasMap) {
		mapview_stats(perfMap, sizeof(perfMap));
	}
	perfSave(name, emu.gameCode);
	mapview_close();
	emu_close(&emu);
	/* de vuelta a la consola de texto */
	gspWaitForVBlank();
	gfxSetDoubleBuffering(GFX_BOTTOM, false);
	consoleInit(GFX_BOTTOM, NULL);
#ifdef PGO_GENERATE
	/* despues de cerrar (el hilo de video ya termino): guardar los datos del perfil */
	consoleClear();
	printf("Guardando datos del perfil...\nPuede tardar un momento.\n");
	gfxFlushBuffers();
	mkdir(LOG_DIR, 0777);
	mkdir(LOG_DIR "/pgo", 0777);
	__gcov_dump();
	__gcov_reset();
#endif
	return restart;
}

int main(void) {
	osSetSpeedupEnable(true);
	gfxInitDefault();
	C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
	C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
	C2D_Prepare();
	consoleInit(GFX_BOTTOM, NULL);
	gfxSetDoubleBuffering(GFX_BOTTOM, false);
	hidSetRepeatParameters(20, 4);
	hasSound = audio_init();

	C3D_RenderTarget* topTarget = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
	C3D_RenderTarget* bottomTarget = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
	u32* staging = linearAlloc(TEX_SIZE * TEX_SIZE * 4);
	static C3D_Tex tex;
	if (!staging || !C3D_TexInitVRAM(&tex, TEX_SIZE, TEX_SIZE, GPU_RGBA8)) {
		printf("Sin memoria de video. START sale.\n");
		while (aptMainLoop()) {
			hidScanInput();
			if (hidKeysDown() & KEY_START) break;
			gfxFlushBuffers();
			gspWaitForVBlank();
		}
	} else {
		memset(staging, 0, TEX_SIZE * TEX_SIZE * 4);
		C3D_TexSetFilter(&tex, GPU_LINEAR, GPU_LINEAR);
		mapview_init();
		menu_init();
		outputInit();
		scanRoms();
		if (!nRoms) {
			romDir = 1;
			scanRoms();
		}
		int sel = 0;
		while ((sel = pickRom(sel)) >= 0) {
			bool resume = true;
			while (play(roms[sel], topTarget, bottomTarget, staging, &tex, resume)) {
				resume = false; /* reiniciar: desde cero, sin cargar el estado */
			}
		}
		outputExit();
		menu_exit();
		mapview_exit();
		C3D_TexDelete(&tex);
		linearFree(staging);
	}

	audio_exit();
	C2D_Fini();
	C3D_Fini();
	gfxExit();
	return 0;
}
