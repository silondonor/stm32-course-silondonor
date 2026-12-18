/*
 * system.h — reloj del micro y manejo de errores
 * Autor: Simon Londoño Restrepo
 */
#ifndef _SYSTEM_H_               /* Evita incluir el archivo dos veces */
#define _SYSTEM_H_

void SystemClock_Config(void); /* Configura el reloj: HSI a 16 MHz */
void Error_Handler(void);      /* Si algo falla: apaga las interrupciones y se queda trabado */

#endif /* _SYSTEM_H_ */
