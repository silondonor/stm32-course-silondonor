/*
 * stm32f4xx_it.c
 * Rutinas de interrupcion (ISR)
 * Autor: Simon Londoño Restrepo
 *
 * Aqui solo queda la ISR del SysTick. Las demas ISR estan en el archivo de
 * quien las usa (heartbeat.c y el app.c de cada etapa).
 */

#include "stm32f4xx_hal.h"      /* Librerias HAL */

/*
 * SysTick_Handler: interrupcion que llega cada 1 ms.
 * HAL la usa para contar el tiempo (HAL_Delay(), HAL_GetTick() y los timeouts).
 */
void SysTick_Handler(void)
{
	HAL_IncTick();              /* Sumar 1 ms al contador de tiempo de HAL */
}

/* Explicacion: la interrupcion del TIM5 esta en heartbeat.c y no aqui.
   Una funcion de interrupcion solo puede existir una vez en todo el
   programa; si quedara en los dos archivos, el compilador daria error de
   que esta repetida. */
