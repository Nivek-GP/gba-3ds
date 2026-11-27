/* Los ajustes del menu, en la SD. */
#ifndef GBADS_3DS_PREFS_H
#define GBADS_3DS_PREFS_H

/* Deja en `settings` los del juego `rom` (nombre sin extension). Un juego sin ajustes propios toma
 * los ultimos que se eligieron en cualquiera, con la ranura 1. */
void prefs_load(const char* rom);
/* Guarda `settings` para ese juego y como punto de partida de los nuevos; no escribe si no cambiaron
 * desde prefs_load o el ultimo prefs_save. */
void prefs_save(const char* rom);

#endif
