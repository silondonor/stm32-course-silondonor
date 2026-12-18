/*
 * watchdog.h — perro guardian (IWDG): reinicia el micro si se traba
 * Autor: Simon Londoño Restrepo
 */
#ifndef _WATCHDOG_H_           /* Evita incluir el archivo dos veces */
#define _WATCHDOG_H_

#include <stdbool.h>           /* Para usar bool */

bool watchdog_WasReset(void);  /* true si el ultimo reinicio lo hizo el watchdog (llamar antes de watchdog_Init) */
void watchdog_Init(void);      /* Prende el IWDG con unos 4 s de plazo */
void watchdog_Refresh(void);   /* "Patear el perro": avisar que el loop sigue vivo */

#endif /* _WATCHDOG_H_ */
