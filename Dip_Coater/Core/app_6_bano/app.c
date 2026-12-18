/*
 * app.c — Etapa 6: prueba del baño (DS18B20 + calefactor) por la consola
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: prueba simple de la parte termica. Se lee la temperatura del
 * baño cada segundo y, con "heat <C>", el calefactor la lleva a ese valor
 * con el control PI. La OLED muestra la temperatura en grande, el objetivo
 * y la potencia.
 *   temp         temperatura del baño, objetivo, potencia y estado
 *   heat 40      calentar el baño a 40 C (20 a 60)
 *   heat off     apagar el calefactor
 *
 * Hardware nuevo:
 * - DS18B20: rojo a 3V3, negro a GND, amarillo (DATA) a PA4, con 4,7 kOhm
 *   entre DATA y 3V3.
 * - Calefactor: PA6 -> compuerta del MOSFET IRL540N (220 Ohm en serie y
 *   10 kOhm a GND). 12 V -> termostato KSD9700 -> cartucho -> drenador;
 *   fuente a GND. GND de los 12 V comun con la Nucleo.
 */
#include <stdio.h>             /* Para snprintf(): armar textos con numeros */
#include "stm32f4xx_hal.h"     /* Para HAL_GetTick() */
#include "app.h"               /* Prototipos de app_Init() y app_Loop() */
#include "uart2.h"             /* Consola serie por USART2 */
#include "i2c1.h"              /* Bus I2C1 */
#include "oled.h"              /* Pantalla OLED */
#include "ds18b20.h"           /* Temperatura del baño */
#include "heater.h"            /* Calefactor */

#define SCREEN_REFRESH_MS  200U    /* Cada cuanto se redibuja la pantalla */

/* cabeceras (prototipos) de funciones privadas */
static void app_DrawScreen(void);

/*
 * app_Init: se ejecuta una vez al prender.
 * Arranca la consola, la OLED, el sensor y el calefactor (apagado).
 */
void app_Init(void)
{
	uart2_Init();                                       /* Configurar el USART2 y sus DMA */
	uart2_SendText("\r\nDip coater: stage 6 (bath sensor + heater).\r\n");
	i2c1_Init();                                        /* Configurar el I2C1 en PB8/PB9 */
	if (!oled_Init()) {                                 /* Verificamos que la OLED conteste */
		uart2_SendText("OLED not found: check wires (try i2c)\r\n");
	}
	ds18b20_Init();                                     /* PA4 y TIM11 */
	heater_Init();                                      /* PA6 en 0 % */
	uart2_SendText("Try: temp, then heat 35, heat off\r\n> ");
}

/*
 * app_Loop: el main la llama sin parar.
 * Atiende la consola, mide, controla y redibuja.
 */
void app_Loop(void)
{
	static uint32_t last_refresh = 0U;  /* Ultima vez que se dibujo (ms) */

	uart2_Task();                                       /* Recibir, ejecutar comandos y enviar */
	ds18b20_Task();                                     /* Medir el baño cada segundo */
	heater_Task();                                      /* Control PI cada segundo */
	if ((HAL_GetTick() - last_refresh) >= SCREEN_REFRESH_MS) {   /* Verificamos si ya toca dibujar */
		last_refresh = HAL_GetTick();
		app_DrawScreen();
	}
}

/*
 * app_DrawScreen: titulo en la franja amarilla; temperatura grande,
 * objetivo, potencia y estado en la azul.
 */
static void app_DrawScreen(void)
{
	char text[32];                      /* Texto armado */
	int32_t t = ds18b20_GetTempX10();   /* Temperatura en decimas */
	uint32_t t_abs = (uint32_t)((t < 0) ? -t : t);

	oled_Clear();                                               /* Imagen en blanco */
	oled_FillRect(0, 0, (int32_t)OLED_WIDTH, 14);               /* Barra del titulo (franja amarilla) */
	oled_DrawTextInverse(3, 3, "BANO");
	if (ds18b20_IsOk()) {
		(void)snprintf(text, sizeof text, "%s%lu.%lu", (t < 0) ? "-" : "",
				(unsigned long)(t_abs / 10U), (unsigned long)(t_abs % 10U));
		oled_DrawTextBig(4, 20, text);                          /* Temperatura grande */
		oled_DrawText(70, 20, "C");
	} else {
		oled_DrawText(3, 24, "Sin sensor (PA4)");
	}
	if (heater_GetTarget() != 0) {
		(void)snprintf(text, sizeof text, "Obj %ld C  P %lu%%", (long)heater_GetTarget(),
				(unsigned long)heater_GetDuty());
	} else {
		(void)snprintf(text, sizeof text, "Calefactor apagado");
	}
	oled_DrawText(3, 42, text);                                 /* Objetivo y potencia */
	oled_DrawText(3, 54, heater_GetStateText());                /* Estado */
	(void)oled_Update();                                        /* Mandar por I2C */
}

/* Que pasaria si...
   1. Si se quita la resistencia de 4,7 kOhm, la linea nunca sube a 1 y el
      sensor no responde al reset: sale "Sin sensor".
   2. Si se desconecta el sensor mientras calienta, a los 3 s el control lo
      nota (no hay medida reciente) y apaga el calefactor.
   3. Si se pone el objetivo muy alto, el termostato KSD9700 corta el
      cartucho a 60 C aunque el programa siguiera dando potencia. */
