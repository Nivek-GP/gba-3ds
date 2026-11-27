#include "menu.h"

#include <3ds.h>
#include <stdio.h>

#include "audio.h"

Settings settings = { SCALE_FIT, SCALE_FIT, false, false, 0 };

/* El menu imita los ajustes de la 3DS (medido en capturas de la consola): toda la pantalla a rayas,
 * grupos con titulo y separador, botones unidos con la opcion elegida en verde y una muesca, el
 * cursor de cuatro esquinas turquesa que late, barra de desplazamiento y barra de botones abajo.
 * Se maneja tocando (o arrastrando), o con la cruceta, A y B. */
#define RGB(h) C2D_Color32((h) >> 16 & 0xFF, (h) >> 8 & 0xFF, (h) & 0xFF, 0xFF)

typedef struct {
	u32 bg, stripe, rim, edge, face, shine, ink, faded, line, bar, barLow, thumb, mark;
	/* un boton que sobresale: brillo arriba, canto abajo y sombra por debajo */
	u32 upTop[3], upLow[3], drop[4];
	/* el elegido, hundido: sombra por dentro arriba y brillo abajo */
	u32 on, onTop[3], onLow[3], onInk;
	/* mientras se esta pulsando */
	u32 held, heldTop[3], heldLow[3], heldInk;
} Theme;

static Theme theme(void) {
	if (settings.dark) {
		return (Theme) { RGB(0x2A2A2E), RGB(0x242428), RGB(0x151517), RGB(0x6A6A70), RGB(0x47474D), RGB(0x505057),
			RGB(0xF2F2F2), RGB(0x808086), RGB(0x55555B), RGB(0x46464B), RGB(0x2E2E32), RGB(0x5A5A61), RGB(0xB4B4BA),
			{ RGB(0x5C5C63), RGB(0x66666D), RGB(0x4E4E55) }, { RGB(0x3C3C42), RGB(0x303035), RGB(0x28282C) },
			{ RGB(0x040405), RGB(0x070708), RGB(0x0C0C0E), RGB(0x111113) },
			/* elegido en gris claro (en el tema claro es verde, como la consola) */
			RGB(0xB9B9C1), { RGB(0x6E6E76), RGB(0x86868E), RGB(0xA6A6AE) },
			{ RGB(0xD8D8DE), RGB(0xE2E2E8), RGB(0xC8C8D0) }, RGB(0x18181C),
			RGB(0x2E3234), { RGB(0x17191A), RGB(0x1F2223), RGB(0x272A2C) }, { RGB(0x44494C), RGB(0x4A4F52), RGB(0x3E4346) },
			RGB(0xEEEEEE) };
	}
	/* colores medidos en capturas de la consola */
	return (Theme) { RGB(0xECECF1), RGB(0xE0E0E4), RGB(0xC4C4C4), RGB(0x848484), RGB(0xE5E5E5), RGB(0xF8F8F8),
		RGB(0x424242), RGB(0xA6A6AA), RGB(0xB4B4B8), RGB(0xE4E1DD), RGB(0xCFCBC7), RGB(0xEDEDEB), RGB(0x7C7C80),
		{ RGB(0xF0F0F0), RGB(0xF7F7F7), RGB(0xEEEEEE) }, { RGB(0xD5D5D5), RGB(0xBEBEBE), RGB(0xB2B2B2) },
		{ RGB(0xAFB0B4), RGB(0xB2B3B6), RGB(0xB8B8BB), RGB(0xBFBFC0) },
		RGB(0x8BFBB2), { RGB(0x59AB7A), RGB(0x6AC58B), RGB(0x82EBA8) },
		{ RGB(0xC0FADE), RGB(0xD1F9EB), RGB(0xAEFACF) }, RGB(0x0A6A0A),
		RGB(0x9EACA3), { RGB(0x7D9283), RGB(0x85998C), RGB(0x94A499) }, { RGB(0xB3C0B7), RGB(0xB9C5BD), RGB(0xADB9B1) },
		RGB(0xEEEEEE) };
}

enum { ROW_SLOT, ROW_STATE, ROW_GAME, ROW_MAP, ROW_FILTER, ROW_THEME, ROW_FOOTER, ROWS };
enum { ASK_NOTHING, ASK_EXIT, ASK_RESTART, ASK_LOAD, ASK_OVERWRITE };
enum { FOOT_EXIT, FOOT_RESTART, FOOT_RESUME, FOOT_BUTTONS }; /* la barra de abajo del menu */
/* al preguntar, la barra tiene dos: cancelar y aceptar */
#define ASK_BUTTONS 2
#define GROUPS ROW_FOOTER
#define GROUP_H 82  /* titulo, control y separador */
#define HEAD_H 26
#define CTRL_X 16
#define CTRL_W 264
#define CTRL_H 38
#define VIEW_H 213  /* lo que se ve del contenido, sobre la barra de abajo */
#define FOOT_Y 214 /* barra de 26 px, como la de la consola */
#define SHOWN (GROUPS - noMap) /* grupos a la vista */
#define SCROLL_MAX (SHOWN * GROUP_H - VIEW_H)
#define BAR_X 304   /* la barra de desplazamiento */
#define BAR_TOP 8
#define BAR_H (VIEW_H - 16)
#define CLICK_EVERY 14 /* pixeles de desplazamiento por cada clic */
#define THUMB_H 57  /* como el de la consola */

/* sin imagen en la pantalla de abajo, su grupo no aparece y los de despues suben */
static bool noMap;

/* el sitio de un grupo en la lista, y el grupo que hay en un sitio */
static int placeOf(int row) {
	return row - (noMap && row > ROW_MAP);
}

static int rowAt(int place) {
	return place + (noMap && place >= ROW_MAP);
}

static const int options[GROUPS] = { STATE_SLOTS, 2, SCALE_COUNT, SCALE_COUNT, 2, 2 };
static const char* const titles[GROUPS] = { "Ranura de estado", "", "Pantalla superior", "Pantalla inferior", "Filtro",
	"Tema" };
static const char* const scaleNames[SCALE_COUNT] = { "Entera", "Ajustar", "Zoom", "Estirar" };

/* lo que se sabe de la ranura elegida (para el titulo del grupo y para apagar "Cargar") */
static bool slotUsed;
static char stateTitle[64];

static const char* optionName(int row, int i) {
	static const char* const slot[STATE_SLOTS] = { "1", "2", "3" };
	static const char* const act[] = { "Guardar", "Cargar" };
	static const char* const filter[] = { "Suave", "Nítido" };
	static const char* const look[] = { "Claro", "Oscuro" };
	return row == ROW_SLOT ? slot[i] : row == ROW_STATE ? act[i] : row == ROW_GAME || row == ROW_MAP ? scaleNames[i] :
		row == ROW_FILTER ? filter[i] : look[i];
}

/* la opcion elegida; -1: los botones de accion no se quedan hundidos */
static int value(int row) {
	return row == ROW_SLOT ? settings.slot : row == ROW_STATE ? -1 : row == ROW_GAME ? settings.gameScale :
		row == ROW_MAP ? settings.mapScale : row == ROW_FILTER ? settings.sharp : settings.dark;
}

static void setValue(int row, int v) {
	v = v < 0 ? 0 : v >= options[row] ? options[row] - 1 : v;
	if (row == ROW_SLOT) settings.slot = v;
	else if (row == ROW_GAME) settings.gameScale = v;
	else if (row == ROW_MAP) settings.mapScale = v;
	else if (row == ROW_FILTER) settings.sharp = v;
	else if (row == ROW_THEME) settings.dark = v;
}

static void readSlot(const MenuHost* host) {
	char when[32] = "";
	slotUsed = host->stateInfo(settings.slot, when, sizeof(when));
	snprintf(stateTitle, sizeof(stateTitle), "Ranura %d: %s", settings.slot + 1,
		!slotUsed ? "vacía" : when[0] ? when : "guardada");
}

static C2D_TextBuf textBuf;

void scale_rect(int mode, int sw, int sh, int dw, int dh, float* x, float* y, float* sx, float* sy) {
	float kx = dw / (float) sw, ky = dh / (float) sh;
	float fit = kx < ky ? kx : ky;
	switch (mode) {
	case SCALE_INTEGER:
		/* el mayor multiplo entero que cabe; si ni 1x cabe, ajustar */
		kx = ky = fit >= 1.f ? (float) (int) fit : fit;
		break;
	case SCALE_ZOOM: /* llenar la pantalla recortando lo que sobra */
		kx = ky = kx > ky ? kx : ky;
		break;
	case SCALE_STRETCH:
		break;
	default:
		kx = ky = fit;
		break;
	}
	*sx = kx;
	*sy = ky;
	/* en pixeles enteros, para que "nitido" no quede corrido */
	*x = (float) (int) ((dw - sw * kx) / 2);
	*y = (float) (int) ((dh - sh * ky) / 2);
}

/* align: 0 izquierda, C2D_AlignCenter, C2D_AlignRight */
static void text(const char* s, float x, float y, float size, u32 color, u32 align) {
	C2D_Text t;
	C2D_TextParse(&t, textBuf, s);
	C2D_TextOptimize(&t);
	C2D_DrawText(&t, C2D_WithColor | align, x, y, 0.5f, size, size, color);
}

void menu_notice(C3D_RenderTarget* bottom, const char* s) {
	C2D_TargetClear(bottom, C2D_Color32(0, 0, 0, 255));
	C2D_SceneBegin(bottom);
	C2D_TextBufClear(textBuf);
	text(s, 160, 112, 0.5f, C2D_Color32(110, 110, 110, 255), C2D_AlignCenter);
}

static void rect(float x, float y, float w, float h, u32 c) {
	C2D_DrawRectSolid(x, y, 0.5f, w, h, c);
}

static void dot(float x, float y, float r, u32 c) {
	C2D_DrawCircleSolid(x, y, 0.5f, r, c);
}

static void roundRect(float x, float y, float w, float h, float r, u32 c) {
	rect(x + r, y, w - 2 * r, h, c);
	rect(x, y + r, r, h - 2 * r, c);
	rect(x + w - r, y + r, r, h - 2 * r, c);
	for (int i = 0; i < 4; ++i) {
		dot(i & 1 ? x + w - r : x + r, i & 2 ? y + h - r : y + r, r, c);
	}
}

static void triangle(float x0, float y0, float x1, float y1, float x2, float y2, u32 c) {
	C2D_DrawTriangle(x0, y0, c, x1, y1, c, x2, y2, c, 0.5f);
}

/* el cursor de la 3DS: solo las cuatro esquinas, por fuera del control; laten, separandose unos
 * pixeles del control y volviendo, a la vez que cambian de tono */
static void cursor(float x, float y, float w, float h, unsigned tick) {
	float k = (tick % 64 < 32 ? tick % 64 : 64 - tick % 64) / 32.f;
	k = k * k * (3 - 2 * k); /* frena en los extremos */
	/* turquesa como la consola en claro; en oscuro, de azul claro a casi blanco */
	u32 c = settings.dark ? C2D_Color32(0x4C + (int) (k * 0x80), 0xBE + (int) (k * 0x34), 0xFF, 0xFF) :
		C2D_Color32(0x3A + (int) (k * 0x40), 0xE9, 0xB3 + (int) (k * 0x28), 0xFF);
	/* en controles bajos (la barra), esquinas mas finas y cortas, para que sigan siendo una L */
	const bool low = h + 2 * 3 < 32;
	/* cuanto sobresalen, en pixeles enteros para que brazos y punta no se descuadren */
	const float out = low ? 1 + (int) (k * 2 + 0.5f) : 2 + (int) (k * 3 + 0.5f);
	const float thick = low ? 3 : 4, len = low ? 8 : 14, r = low ? 2 : 4;
	for (int i = 0; i < 4; ++i) {
		float sx = i & 1 ? -1 : 1, sy = i & 2 ? -1 : 1;
		float cx = i & 1 ? x + w + out : x - out, cy = i & 2 ? y + h + out : y - out;
		/* los dos brazos, y la punta de fuera redondeada */
		float hx = sx > 0 ? cx + r : cx - len, vy = sy > 0 ? cy + r : cy - len;
		rect(hx, sy > 0 ? cy : cy - thick, len - r, thick, c);
		rect(sx > 0 ? cx : cx - thick, vy, thick, len - r, c);
		rect(sx > 0 ? cx + r : cx - thick, sy > 0 ? cy + r : cy - thick, thick - r, thick - r, c);
		dot(cx + sx * r, cy + sy * r, r, c);
	}
}

static void stripes(const Theme* t) {
	rect(0, 0, 320, 240, t->bg);
	for (int y = 3; y < 240; y += 4) {
		rect(0, y, 320, 1, t->stripe);
	}
}

/* ---- Iconos de los titulos: 16x16 con bordes suaves, calculados una vez (el dibujo con rectangulos
 * y circulos de citro2d no suaviza y se veian deformes). Una textura de solo transparencia, que al
 * dibujar se tine del color del tema. */
#define ICON 16
#define ICONS GROUPS
#define ICON_TEX 128
static C3D_Tex iconTex;
static bool iconsReady;

static bool inRect(float x, float y, float x0, float y0, float x1, float y1, float r) {
	float cx = x < x0 + r ? x0 + r : x > x1 - r ? x1 - r : x;
	float cy = y < y0 + r ? y0 + r : y > y1 - r ? y1 - r : y;
	return x >= x0 && x <= x1 && y >= y0 && y <= y1 && (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r;
}

/* el punto (x, y) del icono esta pintado? */
static bool iconAt(int which, float x, float y) {
	if (which == ROW_SLOT || which == ROW_STATE) { /* una tarjeta SD */
		bool body = inRect(x, y, 2.5f, 0.5f, 13.5f, 15.5f, 1.5f) && x + y >= 7; /* la esquina cortada */
		bool contacts = y > 2 && y < 6 && x > 7 && x < 12 && ((int) x - 7) % 2 == 0;
		return body && !contacts;
	}
	if (which <= ROW_MAP) { /* la consola abierta; la pantalla del grupo, rellena */
		bool top = inRect(x, y, 1, 0.5f, 15, 7.5f, 1.5f), low = inRect(x, y, 2.5f, 9.5f, 13.5f, 15.5f, 1.5f);
		bool topHole = inRect(x, y, 2.5f, 2, 13.5f, 6, 0.5f), lowHole = inRect(x, y, 4, 11, 12, 14, 0.5f);
		return (top && !(which != ROW_GAME && topHole)) || (low && !(which != ROW_MAP && lowHole));
	}
	if (which == ROW_FILTER) { /* lupa */
		float dx = x - 6.5f, dy = y - 6.5f, d = dx * dx + dy * dy;
		float along = (x + y) / 2 - 6.5f, across = (x - y) / 2;
		bool handle = along > 3.2f && along < 8.2f && across > -1 && across < 1;
		return (d <= 5.8f * 5.8f && d >= 3.8f * 3.8f) || handle;
	}
	float dx = x - 8, dy = y - 8, d = dx * dx + dy * dy; /* tema: circulo medio relleno */
	return d <= 7 * 7 && (x < 8 || d >= 5.4f * 5.4f);
}

static void iconsInit(void) {
	/* el ancho de una textura es potencia de dos */
	if (!C3D_TexInit(&iconTex, ICON_TEX, ICON, GPU_A8)) {
		return;
	}
	uint8_t* data = iconTex.data;
	for (int y = 0; y < ICON; ++y) {
		for (int x = 0; x < ICON_TEX; ++x) {
			int in = 0;
			for (int s = 0; x / ICON < ICONS && s < 16; ++s) {
				/* las formas estan en una rejilla de 16; se dibujan a ~12 px, como los de la consola */
				in += iconAt(x / ICON, (x % ICON + (s % 4 + 0.5f) / 4) * 1.3f, (y + (s / 4 + 0.5f) / 4) * 1.3f);
			}
			/* las texturas de la 3DS van en baldosas de 8x8 en orden Z */
			int z = (x & 1) | (y & 1) << 1 | (x & 2) << 1 | (y & 2) << 2 | (x & 4) << 2 | (y & 4) << 3;
			data[((y / 8) * (ICON_TEX / 8) + x / 8) * 64 + z] = in * 255 / 16;
		}
	}
	C3D_TexFlush(&iconTex);
	C3D_TexSetFilter(&iconTex, GPU_LINEAR, GPU_LINEAR);
	iconsReady = true;
}

static void icon(int row, float x, float y, u32 color) {
	if (!iconsReady) {
		return;
	}
	const float w = ICON_TEX;
	const Tex3DS_SubTexture sub = { ICON, ICON, row * ICON / w, 1.f, (row + 1) * ICON / w, 0.f };
	const C2D_Image img = { &iconTex, &sub };
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, color, 1.f);
	C2D_DrawImageAt(img, x, y, 0.5f, &tint, 1.f, 1.f);
}

void menu_init(void) {
	textBuf = C2D_TextBufNew(512);
	iconsInit();
}

void menu_exit(void) {
	if (iconsReady) {
		C3D_TexDelete(&iconTex);
	}
	C2D_TextBufDelete(textBuf);
}

/* a medio camino entre dos colores */
static u32 mix(u32 a, u32 b) {
	return ((a >> 1) & 0x7F7F7F7F) + ((b >> 1) & 0x7F7F7F7F) + (a & b & 0x01010101);
}

/* una celda del control partido. Como en la consola, tres estados que cambian en seco: sin elegir
 * (sobresale, con sombra debajo), pulsandose (hundida, gris y texto claro) y elegida (hundida,
 * verde y con muesca) */
static void cell(const Theme* t, int row, int i, float y, bool held) {
	bool dim = row == ROW_STATE && i == 1 && !slotUsed;
	float w = CTRL_W / (float) options[row], x = CTRL_X + i * w;
	bool on = value(row) == i;
	float x0 = x + (i ? 1 : 0), x1 = x + w;
	bool first = i == 0, last = i == options[row] - 1;
	float lx = x0 + (first ? 4 : 0), lw = x1 - x0 - (first ? 4 : 0) - (last ? 4 : 0);
	/* bajo la linea de abajo del boton (que no se tapa), la sombra de los que sobresalen */
	if (!on && !held) {
		rect(lx, y + CTRL_H, lw, 1, mix(t->edge, t->drop[0]));
		for (int r = 0; r < 3; ++r) {
			rect(lx, y + CTRL_H + 1 + r, lw, 1, t->drop[r + 1]);
		}
	}
	u32 face = on ? t->on : held ? t->held : t->face;
	if (first || last) { /* las puntas, redondeadas por fuera */
		roundRect(x0, y, x1 - x0, CTRL_H, 5, face);
		rect(first ? x1 - 5 : x0, y, 5, CTRL_H, face);
	} else {
		rect(x0, y, x1 - x0, CTRL_H, face);
	}
	for (int r = 0; r < 3; ++r) {
		rect(lx, y + r, lw, 1, on ? t->onTop[r] : held ? t->heldTop[r] : t->upTop[r]);
		rect(lx, y + CTRL_H - 3 + r, lw, 1, on ? t->onLow[r] : held ? t->heldLow[r] : t->upLow[r]);
	}
	if (i) rect(x, y, 1, CTRL_H, t->edge);
	if (on) { /* la muesca: el borde entra en el boton elegido */
		float cx = x + w / 2;
		triangle(cx - 8.5f, y - 1, cx + 8.5f, y - 1, cx, y + 6, t->edge);
		triangle(cx - 7, y - 1, cx + 7, y - 1, cx, y + 4.5f, t->rim);
	}
	text(optionName(row, i), x + w / 2, y + 8, 0.65f, dim ? t->faded : on ? t->onInk : held ? t->heldInk : t->ink,
		C2D_AlignCenter);
}

/* un grupo: titulo con icono, control partido y separador */
static void group(const Theme* t, int row, float top, int focused, int held, unsigned tick) {
	const char* title = row == ROW_STATE ? stateTitle : titles[row];
	/* a la izquierda, alineados con el control, como en la consola */
	icon(row, CTRL_X - 2, top + 9, t->mark);
	text(title, CTRL_X + 14, top + 6, 0.55f, t->ink, 0);

	float y = top + HEAD_H + 4, w = CTRL_W / (float) options[row];
	roundRect(CTRL_X - 4, y - 4, CTRL_W + 8, CTRL_H + 8, 8, t->rim);
	roundRect(CTRL_X - 1, y - 1, CTRL_W + 2, CTRL_H + 2, 6, t->edge);
	for (int i = 0; i < options[row]; ++i) {
		cell(t, row, i, y, held == i);
	}
	if (focused >= 0) {
		cursor(CTRL_X + focused * w, y, w, CTRL_H, tick);
	}
	rect(8, top + GROUP_H - 3, 280, 1, t->line);
	rect(8, top + GROUP_H - 2, 280, 1, t->shine);
}

static void scrollbar(const Theme* t, float scroll) {
	rect(BAR_X - 1, BAR_TOP, 2, BAR_H, t->edge);
	float y = BAR_TOP + (BAR_H - THUMB_H) * scroll / SCROLL_MAX;
	roundRect(BAR_X - 10, y, 20, THUMB_H, 5, t->edge);
	roundRect(BAR_X - 9, y + 1, 18, THUMB_H - 3, 4, t->thumb);
	for (int i = 0; i < 2; ++i) {
		rect(BAR_X - 6, y + THUMB_H / 2 - 4 + i * 6, 12, 2, t->edge);
	}
}

/* la barra de abajo, n botones a todo lo ancho */
static void footer(const Theme* t, const char* const* labels, int n, int focus, int down, unsigned tick) {
	rect(0, FOOT_Y - 1, 320, 1, t->edge);
	C2D_DrawRectangle(0, FOOT_Y, 0.5f, 320, 240 - FOOT_Y, t->bar, t->bar, t->barLow, t->barLow);
	rect(0, FOOT_Y, 320, 1, t->shine);
	for (int i = 0; i < n; ++i) {
		int x = i * 320 / n, w = (i + 1) * 320 / n - x;
		if (down == i) { /* pulsandose */
			rect(x, FOOT_Y, w, 240 - FOOT_Y, t->held);
			for (int r = 0; r < 3; ++r) {
				rect(x, FOOT_Y + r, w, 1, t->heldTop[r]);
			}
		}
		if (i) {
			rect(x - 1, FOOT_Y, 1, 240 - FOOT_Y, t->edge);
			rect(x, FOOT_Y, 1, 240 - FOOT_Y, t->shine);
		}
		text(labels[i], x + w / 2, FOOT_Y + 3, 0.65f, down == i ? t->heldInk : t->ink, C2D_AlignCenter);
	}
	if (focus >= 0) { /* encima de las divisiones */
		int x = focus * 320 / n, w = (focus + 1) * 320 / n - x;
		cursor(x + 6, FOOT_Y + 4, w - 12, 19, tick);
	}
}

static void drawMenu(C3D_RenderTarget* bottom, int sel, int foot, int act, int heldRow, int heldCell, float scroll,
		unsigned tick) {
	Theme t = theme();
	C2D_TargetClear(bottom, t.bg);
	C2D_SceneBegin(bottom);
	C2D_TextBufClear(textBuf);
	stripes(&t);
	for (int place = 0; place < SHOWN; ++place) {
		int row = rowAt(place);
		float top = place * GROUP_H - (int) scroll;
		if (top < VIEW_H && top + GROUP_H > 0) {
			int focus = sel != row ? -1 : row == ROW_STATE ? act : value(row);
			group(&t, row, top, focus, heldRow == row ? heldCell : -1, tick);
		}
	}
	scrollbar(&t, scroll);
	static const char* const labels[FOOT_BUTTONS] = { "Salir", "Reiniciar", "Continuar" };
	footer(&t, labels, FOOT_BUTTONS, sel == ROW_FOOTER ? foot : -1, heldRow == ROW_FOOTER ? heldCell : -1, tick);
}

static void drawConfirm(C3D_RenderTarget* bottom, int ask, int foot, int down, unsigned tick) {
	static const char* const question[] = { "", "¿Salir del juego?", "¿Reiniciar el juego?", "¿Cargar el estado?",
		"¿Sobrescribir la ranura?" };
	static const char* const line1[] = { "", "Lo que no hayas guardado", "Lo que no hayas guardado",
		"Perderás el avance desde", "El estado que hay en la ranura" };
	static const char* const line2[] = { "", "dentro del juego se perderá.", "dentro del juego se perderá.",
		"que se guardó ese estado.", "se reemplazará." };
	static const char* const yes[] = { "", "Salir", "Reiniciar", "Cargar", "Guardar" };
	Theme t = theme();
	C2D_TargetClear(bottom, t.bg);
	C2D_SceneBegin(bottom);
	C2D_TextBufClear(textBuf);
	stripes(&t);
	text(question[ask], 160, 56, 0.7f, t.ink, C2D_AlignCenter);
	text(line1[ask], 160, 100, 0.6f, t.ink, C2D_AlignCenter);
	text(line2[ask], 160, 122, 0.6f, t.ink, C2D_AlignCenter);
	const char* const labels[ASK_BUTTONS] = { "Cancelar", yes[ask] };
	footer(&t, labels, ASK_BUTTONS, foot, down, tick);
}

/* el boton que hay en un punto de la pantalla (la barra de abajo es la fila ROW_FOOTER) */
static bool buttonAt(int x, int y, int scroll, bool confirm, int* row, int* cellOut) {
	if (y >= FOOT_Y) {
		*row = ROW_FOOTER;
		*cellOut = x * (confirm ? ASK_BUTTONS : FOOT_BUTTONS) / 320;
		return true;
	}
	if (confirm || x < CTRL_X || x >= CTRL_X + CTRL_W) {
		return false;
	}
	int at = y + scroll, place = at / GROUP_H;
	int inside = at - place * GROUP_H - (HEAD_H + 4);
	if (place >= SHOWN || inside < -4 || inside >= CTRL_H + 4) {
		return false;
	}
	int i = rowAt(place);
	*row = i;
	*cellOut = (x - CTRL_X) * options[i] / CTRL_W;
	return true;
}

#define HELD_AFTER 4 /* cuadros con el dedo quieto antes de hundir: si no, cada arrastre sonaria */
#define PUSH_FOR 6   /* cuadros hundido cuando se pulsa con un boton o con un toque muy corto */

static void saveSlot(const MenuHost* host) {
	bool ok = host->stateSave(settings.slot);
	readSlot(host);
	if (!ok) {
		snprintf(stateTitle, sizeof(stateTitle), "Ranura %d: no se pudo guardar", settings.slot + 1);
	}
}

MenuResult menu_run(C3D_RenderTarget* bottom, bool hasMap, const MenuHost* host) {
	noMap = !hasMap;
	int sel = ROW_SLOT;
	int act = 0; /* en el grupo de acciones: 0 guardar, 1 cargar */
	readSlot(host);
	int foot = FOOT_RESUME; /* al preguntar: 0 cancelar, 1 aceptar */
	int confirm = ASK_NOTHING;
	float scroll = 0, target = 0;
	int detent = 0; /* ultimo "diente" del desplazamiento que sono */
	/* el toque en curso: solo los que empiezan dentro del menu (el que lo abrio no cuenta) */
	bool touching = false, dragging = false, onBar = false;
	int startX = 0, startY = 0, lastX = 0, lastY = 0, touchFrames = 0;
	float startScroll = 0;
	unsigned tick = 0;
	/* el boton que se ve hundido (pulsandose) */
	int heldRow = -1, heldCell = -1;
	/* los cuadros que faltan para soltarlo solo (0: lo sostiene el dedo) */
	int wait = 0;
	while (aptMainLoop()) {
		C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
		host->drawTop();
		if (confirm) {
			drawConfirm(bottom, confirm, foot, heldRow == ROW_FOOTER ? heldCell : -1, tick);
		} else {
			/* con el dedo puesto la consola no muestra el cursor */
			drawMenu(bottom, touching ? -1 : sel, foot, act, heldRow, heldCell, scroll, tick);
		}
		C3D_FrameEnd(0);
		++tick;

		hidScanInput();
		u32 down = hidKeysDown(), held = hidKeysHeld(), up = hidKeysUp();
		int apply = -1, applyCell = 0; /* el boton que se suelta en este cuadro */

		if (wait) {
			if (--wait == 0) {
				apply = heldRow;
				applyCell = heldCell;
				heldRow = heldCell = -1;
				touching = false;
			}
		} else {
			bool tapped = false;
			if (down & KEY_TOUCH) {
				touchPosition touch;
				hidTouchRead(&touch);
				touching = true;
				dragging = false;
				touchFrames = 0;
				startX = lastX = touch.px;
				startY = lastY = touch.py;
				onBar = !confirm && touch.px >= BAR_X - 16 && touch.py < FOOT_Y;
				startScroll = scroll;
			} else if (touching && (held & KEY_TOUCH)) {
				touchPosition touch;
				hidTouchRead(&touch);
				lastX = touch.px;
				lastY = touch.py;
				if (!confirm && startY < FOOT_Y && (onBar || lastY - startY > 6 || startY - lastY > 6)) {
					dragging = true;
				}
			}
			if (touching && dragging) {
				/* la barra: el boton sigue al dedo; el resto: el contenido */
				float s = onBar ? (lastY - BAR_TOP - THUMB_H / 2) * (float) SCROLL_MAX / (BAR_H - THUMB_H) :
					startScroll - (lastY - startY);
				target = scroll = s < 0 ? 0 : s > SCROLL_MAX ? SCROLL_MAX : s;
				heldRow = heldCell = -1;
			}
			if (touching && (up & KEY_TOUCH)) {
				touching = false;
				tapped = !dragging;
				/* el arrastre termina al levantar el dedo: si no, la lista no seguiria despues al cursor */
				dragging = false;
			}

			/* el boton bajo el dedo, si no es ya el elegido */
			int row = -1, col = -1;
			bool on = (touching || tapped) && !dragging && !onBar &&
				buttonAt(startX, startY, (int) scroll, confirm, &row, &col) &&
				!(row != ROW_FOOTER && value(row) == col);
			if (on && touching) {
				int nowRow, nowCol;
				bool still = buttonAt(lastX, lastY, (int) scroll, confirm, &nowRow, &nowCol) && nowRow == row &&
					nowCol == col;
				if (!still) {
					heldRow = heldCell = -1; /* el dedo se salio */
				} else if (++touchFrames >= HELD_AFTER && heldRow < 0) {
					heldRow = row;
					heldCell = col;
					audio_click(CLICK_DOWN);
				}
			} else if (on && tapped) {
				if (heldRow == row && heldCell == col) {
					apply = row;
					applyCell = col;
					heldRow = heldCell = -1;
				} else if (touchFrames < HELD_AFTER) { /* toque muy corto: que se vea igual */
					heldRow = row;
					heldCell = col;
					wait = PUSH_FOR;
					audio_click(CLICK_DOWN);
				}
			} else if (!touching) {
				heldRow = heldCell = -1;
			}

			/* botones de la consola */
			int pushRow = -1, pushCell = 0;
			const int wasSel = sel, wasAct = act, wasFoot = foot;
			int dir = down & KEY_RIGHT ? 1 : down & KEY_LEFT ? -1 : 0;
			if (confirm) {
				if (dir) foot = dir > 0;
				if (down & KEY_A) {
					pushRow = ROW_FOOTER;
					pushCell = foot;
				} else if (down & KEY_B) {
					audio_click(CLICK_UP);
					confirm = ASK_NOTHING;
					foot = FOOT_RESUME;
				}
			} else {
				if (down & KEY_B) {
					audio_click(CLICK_UP);
					return MENU_RESUME;
				}
				int step = down & KEY_DOWN ? 1 : down & KEY_UP ? ROWS - 1 : 0;
				if (step) {
					sel = (sel + step) % ROWS;
					if (sel == ROW_MAP && noMap) sel = (sel + step) % ROWS;
				}
				/* que el grupo elegido quede a la vista, tambien si el dedo se lo habia llevado y se
				 * pulsa izquierda, derecha o A: nada cambia sin verse */
				if (sel < GROUPS && (down & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT | KEY_A))) {
					float top = placeOf(sel) * GROUP_H;
					if (top < target) target = top;
					if (top + GROUP_H > target + VIEW_H) target = top + GROUP_H - VIEW_H;
				}
				if (sel == ROW_STATE) {
					if (dir) act = dir > 0;
					if (down & KEY_A) {
						pushRow = sel;
						pushCell = act;
					}
				} else if (sel == ROW_FOOTER) {
					if (dir && foot + dir >= 0 && foot + dir < FOOT_BUTTONS) foot += dir;
					if (down & KEY_A) {
						pushRow = ROW_FOOTER;
						pushCell = foot;
					}
				} else {
					int v = value(sel) + dir;
					if (down & KEY_A) v = (value(sel) + 1) % options[sel];
					if (v >= 0 && v < options[sel] && v != value(sel)) {
						pushRow = sel;
						pushCell = v;
					}
				}
			}
			/* el cursor cambio de sitio (si ademas se pulsa algo, basta con el clic del boton) */
			if (pushRow < 0 && (down & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)) &&
					(sel != wasSel || act != wasAct || foot != wasFoot)) {
				audio_click(CLICK_MOVE);
			}
			if (pushRow >= 0) {
				heldRow = pushRow;
				heldCell = pushCell;
				wait = PUSH_FOR;
				audio_click(CLICK_DOWN);
			}
		}

		if (apply >= 0) {
			audio_click(CLICK_UP);
			if (apply == ROW_STATE) {
				sel = apply;
				act = applyCell;
				if (!applyCell) {
					if (slotUsed) {
						confirm = ASK_OVERWRITE;
						foot = 0;
					} else {
						saveSlot(host);
					}
				} else if (slotUsed) {
					confirm = ASK_LOAD;
					foot = 0;
				}
			} else if (apply != ROW_FOOTER) {
				sel = apply;
				setValue(apply, applyCell);
				if (apply == ROW_SLOT) {
					readSlot(host);
				}
			} else if (confirm) {
				int what = applyCell ? confirm : ASK_NOTHING;
				confirm = ASK_NOTHING;
				if (what == ASK_EXIT) {
					return MENU_EXIT;
				}
				if (what == ASK_RESTART) {
					return MENU_RESTART;
				}
				if (what == ASK_OVERWRITE) {
					saveSlot(host);
				}
				if (what == ASK_LOAD) {
					if (host->stateLoad(settings.slot)) {
						return MENU_RESUME; /* a jugar desde ahi */
					}
					snprintf(stateTitle, sizeof(stateTitle), "Ranura %d: no se pudo cargar", settings.slot + 1);
				}
				foot = FOOT_RESUME;
			} else {
				if (applyCell == FOOT_RESUME) {
					return MENU_RESUME;
				}
				confirm = applyCell == FOOT_EXIT ? ASK_EXIT : ASK_RESTART;
				foot = 0; /* por defecto, cancelar */
			}
		}

		if (!dragging) {
			scroll += (target - scroll) * 0.3f;
			if (target - scroll < 0.5f && scroll - target < 0.5f) scroll = target;
		}
		/* un clic cada vez que el contenido avanza un diente arrastrado con el dedo (con la cruceta
		 * ya sono el cambio del cursor) */
		int at = (int) (scroll + 0.5f) / CLICK_EVERY;
		if (at != detent) {
			detent = at;
			if (dragging) {
				audio_click(CLICK_SCROLL);
			}
		}
	}
	return MENU_EXIT;
}
