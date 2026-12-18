/*
 * main.c
 * Autor: Simon Londoño Restrepo
 *
 * DESCRIPCION GENERAL
 * Dip-coater: pruebas por partes en la NUCLEO-F411RE, con HAL y sin CubeMX.
 * Desde el PC (CoolTerm) se le escriben comandos a la placa por el puerto
 * serie y ella los ejecuta (help, info en la base).
 * Este main.c es el mismo para todas las etapas: cada etapa tiene su propio
 * app.c, y en CMake se escoge cual se compila con la variable APP.
 *
 * HARDWARE
 * - NUCLEO-F411RE con reloj HSI de 16 MHz (sin PLL).
 * - USART2 (PA2/PA3) va por el ST-LINK al PC como /dev/ttyACM0.
 *
 * PINES Y TIMERS
 * - PH1: LED2 verde de la adaptadora, heartbeat (muestra que el micro esta vivo).
 * - TIM5: interrupcion cada 250 ms para el heartbeat (LED de estado).
 * - TIM2 + PA0: pasos del motor (STEP) en la etapa motor.
 * - PA2/PA3: USART2 con DMA (RX DMA1 Stream5, TX DMA1 Stream6).
 *
 * FUNCIONAMIENTO POR PARTES
 * 1. main() prepara HAL, el reloj y el heartbeat.
 * 2. Llama a app_Init() una vez y a app_Loop() siempre (los trae la etapa).
 * 3. El LED parpadea solo, desde la interrupcion de TIM5 (heartbeat.c).
 */

/* include: librerias que se van a usar */
#include "stm32f4xx_hal.h"     /* Librerias HAL */
#include "system.h"            /* Para SystemClock_Config() y Error_Handler() */
#include "heartbeat.h"         /* Para heartbeat_Init() */
#include "app.h"               /* Para app_Init() y app_Loop() */

/*
 * main: lo primero que corre (despues del startup).
 * Prepara todo y despues se queda repitiendo app_Loop() para siempre.
 */
int main(void)
{
	HAL_Init();                /* Iniciar HAL: SysTick de 1 ms, cache y prioridades */
	SystemClock_Config();      /* Configurar el reloj: HSI a 16 MHz */
	heartbeat_Init(250U);      /* El LED cambia cada 250 ms = parpadea a 2 Hz */
	app_Init();                /* Preparar la etapa que se compilo */

	while (1) {                /* Bucle infinito */
		app_Loop();            /* Trabajo de la etapa, una y otra vez */
	}
}

/* Explicacion: este main no se toca en ninguna etapa. El reloj esta en
   system.c y el LED en heartbeat.c. Asi el main solo prepara lo basico y
   despues le pasa el trabajo a la etapa que este compilada. Para cambiar de etapa no
   se toca el main, solo se cambia APP en settings.json. */
