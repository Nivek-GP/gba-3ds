#include "mapview.h"

#include <3ds.h>
#include <stdio.h>
#include <string.h>

#include "mapcap.h"
#include "menu.h"
#include "profiles.h"

#define TEX 512
#define INTERVAL 60 /* fotogramas entre capturas (map_interval de GBA DS) */

static C3D_Tex tex;
static u32* staging;
static MapCapture* mc;
static MapResult res;
static bool shown;
static int mapW, mapH, frameIdx;
static unsigned long frame, shownAt, sinceRequest, seenRoomFor;
static uint32_t seenRoom, lastRoom;
static bool wasDark, forceMap;
static long refreshAt;
/* medicion */
static unsigned nRequests, nOk;
static u64 requestTick, totalTicks, maxTicks;
static bool waiting;
static char lastWhy[48];

bool mapview_init(void) {
	staging = linearAlloc(TEX * TEX * 4);
	if (!staging || !C3D_TexInitVRAM(&tex, TEX, TEX, GPU_RGBA8)) {
		return false;
	}
	C3D_TexSetFilter(&tex, GPU_LINEAR, GPU_LINEAR);
	return true;
}

void mapview_exit(void) {
	mapview_close();
	C3D_TexDelete(&tex);
	linearFree(staging);
}

bool mapview_open(const char* romPath, const char* gameCode) {
	mapview_close();
	frame = shownAt = seenRoomFor = 0;
	sinceRequest = INTERVAL;
	seenRoom = lastRoom = 0;
	wasDark = forceMap = waiting = shown = false;
	refreshAt = -1;
	nRequests = nOk = 0;
	totalTicks = maxTicks = 0;
	lastWhy[0] = 0;
	memset(&res, 0, sizeof(res));
	if (!staging) {
		return false;
	}
	mc = mapcap_create(romPath, gameCode, true);
	if (!mc) {
		return false;
	}
	mapcap_size(mc, &mapW, &mapH);
	if (mapW > TEX || mapH > TEX || mapW <= 0 || mapH <= 0) {
		mapview_close();
		return false;
	}
	return true;
}

void mapview_close(void) {
	if (mc) {
		mapcap_destroy(mc);
		mc = NULL;
	}
	shown = false;
}

/* una imagen del mapa (bytes R,G,B,X) a la textura */
static void upload(const uint32_t* px) {
	for (int y = 0; y < mapH; ++y) {
		const uint32_t* src = &px[y * mapW];
		u32* dst = &staging[y * TEX];
		for (int x = 0; x < mapW; ++x) {
			dst[x] = __builtin_bswap32(src[x]) | 0xFF;
		}
	}
	GSPGPU_FlushDataCache(staging, TEX * mapH * 4);
	C3D_SyncDisplayTransfer(staging, GX_BUFFER_DIM(TEX, TEX), (u32*) tex.data, GX_BUFFER_DIM(TEX, TEX),
		GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(1) | GX_TRANSFER_RAW_COPY(0) |
		GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGBA8) |
		GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO));
}

static bool isDark(const uint32_t* fb) {
	for (int i = 0; i < GBA_W * GBA_H; i += 97) {
		uint32_t p = fb[i];
		if ((p & 0xFF) > 24 || (p >> 8 & 0xFF) > 24 || (p >> 16 & 0xFF) > 24) {
			return false;
		}
	}
	return true;
}

void mapview_frame(Emu* live) {
	if (!mc) {
		return;
	}
	++frame;
	++sinceRequest;

	/* despues de una transicion en negro (cambio de sala), actualizar pronto */
	bool dark = isDark(live->fb);
	if (wasDark && !dark) {
		refreshAt = (long) frame + 6;
	}
	wasDark = dark;
	if (refreshAt >= 0 && (long) frame >= refreshAt) {
		forceMap = true;
		refreshAt = -1;
	}
	if (shown && frame % 30 == 0 && mapcap_in_menu(mc, live)) {
		shown = false; /* volvio al titulo: ese mapa era de otra partida */
		forceMap = true;
	}

	uint32_t room = mapcap_room_key(mc, live);
	if (room != seenRoom) {
		seenRoom = room;
		seenRoomFor = 0;
	} else {
		++seenRoomFor;
	}
	bool roomChanged = room && room != lastRoom && seenRoomFor >= 2;
	if (roomChanged && mapcap_busy(mc)) {
		mapcap_cancel(mc);
	}

	const char* why = NULL;
	int fails = mapcap_failures(mc, &why);
	if (fails && why) {
		snprintf(lastWhy, sizeof(lastWhy), "%s", why);
	}
	bool cheapFail = why && !strncmp(why, "map button did nothing", 22);
	const MapProfile* p = mapcap_profile(mc);
	int every = p && p->interval > 0 && p->interval < INTERVAL ? p->interval : INTERVAL;
	/* si las capturas fallan, esperar mas: cada intento emula unos segundos */
	unsigned interval = cheapFail ? every : every << (fails < 3 ? fails : 3);
	bool due = sinceRequest >= interval || ((forceMap || roomChanged) && (!fails || sinceRequest >= (unsigned) every));
	if (due && !mapcap_busy(mc) && mapcap_live_ok(mc, live) && mapcap_request(mc, live)) {
		sinceRequest = 0;
		lastRoom = room;
		forceMap = false;
		++nRequests;
		requestTick = svcGetSystemTick();
		waiting = true;
	}

	if (mapcap_poll(mc, res.serial, &res) && !mapcap_in_menu(mc, live)) {
		++nOk;
		if (waiting) {
			u64 t = svcGetSystemTick() - requestTick;
			totalTicks += t;
			if (t > maxTicks) {
				maxTicks = t;
			}
			waiting = false;
		}
		shown = true;
		shownAt = frame;
		frameIdx = 0;
		upload(res.frames[0]);
	} else if (shown && res.nFrames > 1 && res.frameStep > 0) {
		/* el marcador del mapa parpadea (o las paginas se turnan) */
		int idx = (int) ((frame - shownAt) / res.frameStep % res.nFrames);
		if (idx != frameIdx) {
			frameIdx = idx;
			upload(res.frames[idx]);
		}
	}
}

void mapview_draw(C3D_RenderTarget* bottom) {
	C2D_TargetClear(bottom, C2D_Color32(0, 0, 0, 255));
	C2D_SceneBegin(bottom);
	if (!mc || !shown) {
		return;
	}
	float x, y, sx, sy;
	scale_rect(settings.mapScale, mapW, mapH, 320, 240, &x, &y, &sx, &sy);
	GPU_TEXTURE_FILTER_PARAM filter = settings.sharp ? GPU_NEAREST : GPU_LINEAR;
	C3D_TexSetFilter(&tex, filter, filter);
	const Tex3DS_SubTexture sub = { mapW, mapH, 0.f, 1.f, mapW / (float) TEX, 1.f - mapH / (float) TEX };
	const C2D_Image img = { &tex, &sub };
	C2D_DrawImageAt(img, x, y, 0.5f, NULL, sx, sy);
}

void mapview_stats(char* out, size_t n) {
	snprintf(out, n, "mapa: %u capturas, %u buenas, %.0f ms media, %.0f ms max%s%s", nRequests, nOk,
		nOk ? totalTicks / (SYSCLOCK_ARM11 / 1000.0) / nOk : 0.0, maxTicks / (SYSCLOCK_ARM11 / 1000.0),
		lastWhy[0] ? ", ultimo fallo: " : "", lastWhy);
}
