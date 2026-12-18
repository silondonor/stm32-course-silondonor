/*
 * ui.h — interfaz de usuario: 4 pantallas en la OLED manejadas con el encoder
 * Autor: Simon Londoño Restrepo
 */
#ifndef _UI_H_                 /* Evita incluir el archivo dos veces */
#define _UI_H_

#include <stdbool.h>           /* Para usar bool */
#include <stdint.h>            /* Para usar uint32_t */

/* Pantallas (un valor por linea) */
typedef enum {
	UI_PAGE_IDLE,              /* Reposo: estado general */
	UI_PAGE_RECIPE,            /* Editar receta */
	UI_PAGE_MOVE,              /* Mover eje y fijar cero */
	UI_PAGE_RUN,               /* Corriendo: progreso de la corrida */
	UI_PAGE_COUNT              /* Cuantas pantallas hay */
} ui_page_t;

void        ui_Init(void);                 /* Arranca en la pantalla de reposo */
void        ui_Task(void);                 /* Lee el encoder y redibuja (va en el loop) */
bool        ui_IsStarted(void);            /* true si la etapa arranco la interfaz */
bool        ui_SetPage(uint32_t page);     /* Cambia de pantalla (comando "page"); false si no existe */
ui_page_t   ui_GetPage(void);              /* Pantalla actual */
const char *ui_GetPageName(void);          /* Nombre de la pantalla actual */

#endif /* _UI_H_ */
