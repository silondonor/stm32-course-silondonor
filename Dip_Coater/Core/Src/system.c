/*
 * system.c — reloj del micro y manejo de errores
 * Autor: Simon Londoño Restrepo
 */
#include "stm32f4xx_hal.h"     /* Librerias HAL */
#include "system.h"            /* Prototipos de este archivo */

/* Explicacion: el reloj se configura en este archivo para que el main
   quede mas limpio. La funcion no es "static" porque la llama main.c,
   que es otro archivo. */

/*
 * SystemClock_Config: configura el reloj del micro.
 * Se usa el HSI interno de 16 MHz, sin PLL, y todos los buses a 16 MHz.
 */
void SystemClock_Config(void)
{
	RCC_OscInitTypeDef RCC_OscInitStruct = {0}; /* Estructura del oscilador, limpia en 0 */
	RCC_ClkInitTypeDef RCC_ClkInitStruct = {0}; /* Estructura de los buses, limpia en 0 */

	/* El HSI ya esta prendido despues del reset: se confirma y se usa */
	RCC_OscInitStruct.OscillatorType      = RCC_OSCILLATORTYPE_HSI;     /* Oscilador HSI */
	RCC_OscInitStruct.HSIState            = RCC_HSI_ON;                 /* HSI prendido */
	RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT; /* Calibracion de fabrica */
	RCC_OscInitStruct.PLL.PLLState        = RCC_PLL_NONE;               /* Sin PLL */
	HAL_RCC_OscConfig(&RCC_OscInitStruct);                              /* Aplicar la configuracion */

	/* HSI como reloj del sistema y todos los buses divididos por 1 */
	RCC_ClkInitStruct.ClockType      = RCC_CLOCKTYPE_SYSCLK |
									   RCC_CLOCKTYPE_HCLK   |
									   RCC_CLOCKTYPE_PCLK1  |
									   RCC_CLOCKTYPE_PCLK2;  /* Relojes que se van a configurar */
	RCC_ClkInitStruct.SYSCLKSource   = RCC_SYSCLKSOURCE_HSI; /* Reloj del sistema = HSI */
	RCC_ClkInitStruct.AHBCLKDivider  = RCC_SYSCLK_DIV1;      /* HCLK = 16 MHz */
	RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;        /* APB1 = 16 MHz */
	RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;        /* APB2 = 16 MHz */

	/* FLASH_LATENCY_0: la memoria flash no necesita esperas a 16 MHz */
	HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_0);
}

/*
 * Error_Handler: se llama cuando una funcion HAL falla.
 * Apaga las interrupciones y se queda trabado para siempre.
 */
void Error_Handler(void)
{
	__disable_irq();           /* Apagar todas las interrupciones: el LED se congela */
	while (1) {
		/* Se queda aqui; con el debugger se ve en que parte fallo */
	}
}

/* Explicacion: en esta tarea se revisa lo que devuelve cada funcion de
   HAL. Si alguna falla, se llama a Error_Handler(), que apaga las
   interrupciones y se queda aqui para siempre. Como el LED depende de una
   interrupcion, se queda quieto, y asi se sabe que algo salio mal. Con el
   debugger se puede ver en que parte fallo. */
