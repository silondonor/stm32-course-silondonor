/*
 * app.c — Etapa 1: pantalla OLED por I2C1
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: ademas de la base (LED de estado y consola), prende la OLED y
 * cada 200 ms dibuja el nombre del equipo y el tiempo que lleva prendida.
 * El comando "i2c" dice que dispositivos contestan en el bus.
 *
 * Hardware nuevo: OLED SSD1306 128 x 64 a 3,3 V (SCL PB8, SDA PB9, 0x3C).
 */
#include <stdio.h>             /* Para snprintf(): armar textos con numeros */
#include "stm32f4xx_hal.h"     /* Para HAL_GetTick() */
#include "app.h"               /* Prototipos de app_Init() y app_Loop() */
#include "uart2.h"             /* Consola serie por USART2 */
#include "i2c1.h"              /* Bus I2C1 */
#include "oled.h"              /* Pantalla OLED */

#define SCREEN_REFRESH_MS  200U    /* Cada cuanto se redibuja la pantalla */

/* cabeceras (prototipos) de funciones privadas */
static void app_DrawScreen(void);

/*
 * app_Init: se ejecuta una vez al prender.
 * Arranca la consola, el bus I2C1 y la OLED.
 */
void app_Init(void)
{
	uart2_Init();                                       /* Configurar el USART2 y sus DMA */
	uart2_SendText("\r\nDip coater: stage 1 (OLED).\r\n");
	i2c1_Init();                                        /* Configurar el I2C1 en PB8/PB9 */
	if (oled_Init()) {                                  /* Verificamos que la OLED conteste */
		uart2_SendText("OLED ok at 0x3C\r\n> ");
	} else {
		uart2_SendText("OLED not found: check wires (try i2c)\r\n> ");   /* Sin pantalla el resto sigue */
	}
}

/*
 * app_Loop: el main la llama sin parar.
 * Atiende la consola y redibuja la pantalla cada 200 ms.
 */
void app_Loop(void)
{
	static uint32_t last_refresh = 0U;  /* Ultima vez que se dibujo (ms) */

	uart2_Task();                                       /* Recibir, ejecutar comandos y enviar */
	if ((HAL_GetTick() - last_refresh) >= SCREEN_REFRESH_MS) {   /* Verificamos si ya toca dibujar */
		last_refresh = HAL_GetTick();                   /* Guardar cuando fue */
		app_DrawScreen();                               /* Dibujar y mandar a la OLED */
	}
}

/*
 * app_DrawScreen: arma la imagen en memoria y la manda a la OLED.
 */
static void app_DrawScreen(void)
{
	char text[22];                      /* Una linea de la pantalla (21 letras + '\0') */
	uint32_t seconds = HAL_GetTick() / 1000U;   /* Segundos desde que prendio */

	oled_Clear();                                       /* Imagen en blanco */
	oled_DrawText(0, 0, "DIP COATER");                  /* Titulo */
	oled_DrawRect(0, 10, (int32_t)OLED_WIDTH, 1);       /* Linea debajo del titulo */
	oled_DrawText(0, 16, "Etapa 1: OLED");              /* Etapa compilada */
	(void)snprintf(text, sizeof text, "Tiempo: %lu s", (unsigned long)seconds);
	oled_DrawText(0, 32, text);                         /* Tiempo prendida */
	(void)oled_Update();                                /* Mandar la imagen por I2C */
}

/* Explicacion: la pantalla se redibuja cada 200 ms y no en cada vuelta del
   loop, porque mandar la imagen por I2C tarda unos 25 ms. El tiempo se mide
   con HAL_GetTick() y no con HAL_Delay(), asi la consola sigue respondiendo
   mientras tanto. Todo el I2C se hace desde el loop y nunca desde una
   interrupcion. */
