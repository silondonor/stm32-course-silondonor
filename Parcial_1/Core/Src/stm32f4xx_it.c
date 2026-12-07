/*
 * stm32f4xx_it.c
 * Rutinas de interrupcion (ISR)
 * Autor: Simon Londoño Restrepo
 *
 * Aqui solo queda la ISR del SysTick. Las demas ISR estan en el archivo de
 * quien las usa:
 *   TIM2_IRQHandler          -> heartbeat.c (LED de estado)
 *   USART2_IRQHandler,
 *   DMA1_Stream5/6_IRQHandler -> app.c (UART con DMA)
 *   DMA1_Stream2_IRQHandler  -> rgb.c (respiro del LED RGB)
 *   EXTI1_IRQHandler         -> accel.c (INT1 del ADXL345)
 */

#include "stm32f4xx_hal.h"      // Librerias HAL

/*
 * SysTick_Handler: interrupcion que llega cada 1 ms.
 * HAL la usa para contar el tiempo (HAL_Delay(), HAL_GetTick() y los timeouts).
 */
void SysTick_Handler(void)
{
    HAL_IncTick();              // Sumar 1 ms al contador de tiempo de HAL
}

/* Explicacion: cada interrupcion va en el archivo que la usa, para que su
   handle pueda ser "static". Una funcion de interrupcion solo puede
   existir una vez en todo el programa; si estuviera aqui y tambien en
   otro archivo, el compilador daria error de que esta repetida. */
