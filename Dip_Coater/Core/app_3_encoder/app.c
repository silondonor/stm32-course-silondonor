/*
 * app.c — Etapa 3: OLED + AHT20 + encoder con boton
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: ademas de la Etapa 2, lee el encoder (TIM1 en modo encoder) y
 * su boton (EXTI10). La OLED muestra la posicion y las presiones, y con
 * cada presion del boton se manda un aviso al PC. El comando "enc" responde
 * lo mismo.
 *
 * Hardware nuevo: modulo encoder KY-040 a 3,3 V
 * (CLK PA8, DT PA9, SW PA10).
 */
#include <stdio.h>             /* Para snprintf(): armar textos con numeros */
#include "stm32f4xx_hal.h"     /* Para HAL_GetTick() */
#include "app.h"               /* Prototipos de app_Init() y app_Loop() */
#include "uart2.h"             /* Consola serie por USART2 */
#include "i2c1.h"              /* Bus I2C1 */
#include "oled.h"              /* Pantalla OLED */
#include "aht20.h"             /* Sensor de ambiente */
#include "encoder.h"           /* Encoder y boton */

#define SCREEN_REFRESH_MS  200U    /* Cada cuanto se redibuja la pantalla */

/* cabeceras (prototipos) de funciones privadas */
static void app_DrawScreen(void);

/*
 * app_Init: se ejecuta una vez al prender.
 * Arranca la consola, el bus I2C1, la OLED, el AHT20 y el encoder.
 */
void app_Init(void)
{
	uart2_Init();                                       /* Configurar el USART2 y sus DMA */
	uart2_SendText("\r\nDip coater: stage 3 (OLED + AHT20 + encoder).\r\n");
	i2c1_Init();                                        /* Configurar el I2C1 en PB8/PB9 */
	if (oled_Init()) {                                  /* Verificamos que la OLED conteste */
		uart2_SendText("OLED ok at 0x3C\r\n");
	} else {
		uart2_SendText("OLED not found: check wires (try i2c)\r\n");
	}
	aht20_Init();                                       /* El AHT20 se revisa en aht20_Task() */
	encoder_Init();                                     /* TIM1 en PA8/PA9 y boton en PA10 */
	uart2_SendText("> ");
}

/*
 * app_Loop: el main la llama sin parar.
 * Atiende la consola, el sensor, el boton y la pantalla.
 */
void app_Loop(void)
{
	static uint32_t last_refresh = 0U;  /* Ultima vez que se dibujo (ms) */
	char msg[48];                       /* Aviso para el PC */

	uart2_Task();                                       /* Recibir, ejecutar comandos y enviar */
	aht20_Task();                                       /* Medir cada segundo sin esperar */
	encoder_Task();                                     /* Antirrebote del boton */
	if (encoder_TakeButtonEvent()) {                    /* Verificamos si se presiono el boton */
		(void)snprintf(msg, sizeof msg, "\r\n[button %lu, position %ld]\r\n> ",
				(unsigned long)encoder_GetPresses(), (long)encoder_GetPosition());
		uart2_SendText(msg);                            /* Avisar al PC */
	}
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
	char text[32];                      /* Una linea de la pantalla (caben 21 letras; el resto no se ve) */
	int32_t temp_x10 = aht20_GetTempX10();          /* Temperatura en decimas */
	uint32_t hum_x10 = aht20_GetHumX10();           /* Humedad en decimas */
	uint32_t temp_abs = (uint32_t)((temp_x10 < 0) ? -temp_x10 : temp_x10);   /* Sin signo */

	oled_Clear();                                       /* Imagen en blanco */
	oled_DrawText(0, 0, "DIP COATER");                  /* Titulo */
	oled_DrawRect(0, 10, (int32_t)OLED_WIDTH, 1);       /* Linea debajo del titulo */
	if (aht20_IsOk() && aht20_HasData()) {              /* Verificamos que haya medida */
		(void)snprintf(text, sizeof text, "T %s%lu.%luC  HR %lu%%", (temp_x10 < 0) ? "-" : "",
				(unsigned long)(temp_abs / 10U), (unsigned long)(temp_abs % 10U),
				(unsigned long)(hum_x10 / 10U));
		oled_DrawText(0, 16, text);                     /* Ambiente en una linea */
	} else {
		oled_DrawText(0, 16, "Ambiente: ---");          /* Sin medida todavia */
	}
	(void)snprintf(text, sizeof text, "Posicion: %ld", (long)encoder_GetPosition());
	oled_DrawText(0, 32, text);                         /* Clics del encoder */
	(void)snprintf(text, sizeof text, "Boton:    %lu", (unsigned long)encoder_GetPresses());
	oled_DrawText(0, 44, text);                         /* Presiones del boton */
	(void)oled_Update();                                /* Mandar la imagen por I2C */
}

/* Explicacion: el giro del encoder no necesita interrupciones: el TIM1
   cuenta solo y aqui solo se lee su contador. El boton si usa interrupcion,
   pero la ISR solo levanta una bandera; el antirrebote y el aviso al PC se
   hacen en el loop. Con esto ya estan las tres piezas de la interfaz del
   dip-coater (pantalla, ambiente y perilla) para armar las 4 pantallas. */
