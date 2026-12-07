/*
 * display.h — paginas de la OLED: reloj, LED RGB, acelerometro y bolita
 * Autor: Simon Londoño Restrepo
 */
#ifndef _DISPLAY_H_            // Evita incluir el archivo dos veces
#define _DISPLAY_H_

#include <stdbool.h>           // Para usar bool
#include <stdint.h>            // Para usar uint32_t

#define DISPLAY_PAGES  4U      // Cuantas paginas hay

void display_Init(void);                 // Prende la OLED y muestra la pagina 1
void display_Task(void);                 // Se llama siempre desde app_loop(): redibuja cada 200 ms
bool display_SetPage(uint32_t page);     // Cambia de pagina (1 a 4)
uint32_t display_GetPage(void);          // Pagina actual
const char *display_GetPageName(void);   // Nombre de la pagina actual
void display_ShowAlarm(void);            // Muestra el aviso de alarma por 5 s

#endif /* _DISPLAY_H_ */
