/*
 * watchdog.c — perro guardian (IWDG): reinicia el micro si se traba
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: el IWDG es un contador que va bajando solo, con su propio reloj
 * (LSI, unos 32 kHz). Si llega a 0, reinicia el micro. El loop lo "patea"
 * (lo vuelve a llenar) en cada vuelta; si el programa se traba (por ejemplo
 * en Error_Handler o en un ciclo que no sale), deja de patearlo y a los
 * ~4 s el micro se reinicia.
 *
 * Por que importa en el dip-coater: si el micro se trabara con el PWM del
 * calefactor prendido, el cartucho seguiria calentando. Al reiniciarse,
 * todos los pines vuelven a entrada, la resistencia de 10 kOhm baja la
 * compuerta del MOSFET y el calefactor queda apagado. El motor tambien
 * queda suelto (ENABLE vuelve a 1).
 */
#include "stm32f4xx_hal.h"     /* Librerias HAL */
#include "watchdog.h"          /* Prototipos de este archivo */
#include "system.h"            /* Para Error_Handler() */

static IWDG_HandleTypeDef hiwdg;           /* Handle del IWDG (static: solo este archivo lo usa) */

/*
 * watchdog_WasReset: mira en el RCC si el ultimo reinicio fue por el IWDG y
 * borra las banderas de reinicio.
 */
bool watchdog_WasReset(void)
{
	bool by_iwdg = (RCC->CSR & RCC_CSR_IWDGRSTF) != 0U;   /* Bandera de reinicio por IWDG */

	RCC->CSR |= RCC_CSR_RMVF;                             /* Borrar las banderas de reinicio */
	return by_iwdg;
}

/*
 * watchdog_Init: prende el IWDG. Con el LSI de ~32 kHz dividido entre 128
 * cuenta 250 veces por segundo; con 1000 cuentas el plazo es de ~4 s.
 */
void watchdog_Init(void)
{
	__HAL_DBGMCU_FREEZE_IWDG();                /* Con el depurador en pausa (F5) el IWDG tambien se pausa */

	hiwdg.Instance       = IWDG;               /* Periferico que se usa: IWDG */
	hiwdg.Init.Prescaler = IWDG_PRESCALER_128; /* 32 kHz / 128 = 250 cuentas por segundo */
	hiwdg.Init.Reload    = 1000U;              /* 1000 / 250 = 4 s de plazo */
	if (HAL_IWDG_Init(&hiwdg) != HAL_OK) {     /* Prender y cargar (una vez prendido no se puede apagar) */
		Error_Handler();                       /* Si falla, el micro se queda trabado */
	}
}

/* Explicacion: se escogio un plazo de ~4 s y no de menos porque guardar la
   receta en la flash detiene el micro 1 a 2 s (borrar el sector). El LSI
   no es exacto (puede ir de 17 a 47 kHz), asi que el plazo real esta entre
   unos 2,7 y 7,5 s. Una vez prendido, el IWDG no se puede apagar hasta el
   siguiente reinicio: por eso es una proteccion confiable. */

/*
 * watchdog_Refresh: vuelve a llenar el contador (se llama en cada vuelta
 * del loop).
 */
void watchdog_Refresh(void)
{
	(void)HAL_IWDG_Refresh(&hiwdg);            /* Escribe 0xAAAA en IWDG->KR */
}
