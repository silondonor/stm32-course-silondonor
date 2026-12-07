/*
 * system.h — reloj del micro y manejo de errores
 * Autor: Simon Londoño Restrepo
 */
#ifndef SYSTEM_H               // Evita incluir el archivo dos veces
#define SYSTEM_H

void SystemClock_Config(void); // Configura el reloj: HSI + PLL a 100 MHz
void Error_Handler(void);      // Si algo falla: apaga las interrupciones y se queda trabado

#endif
