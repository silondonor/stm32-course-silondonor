/*
 * app.c — Etapa 2: OLED + sensor de ambiente AHT20
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: ademas de la Etapa 1, mide temperatura y humedad del ambiente
 * cada segundo con el AHT20 y las muestra en la OLED. El comando "amb" las
 * manda al PC.
 *
 * Hardware nuevo: modulo AHT20 a 3,3 V en el mismo bus que la OLED
 * (SCL PB8, SDA PB9, direccion 0x38).
 */
#include <stdio.h>             /* Para snprintf(): armar textos con numeros */
#include "stm32f4xx_hal.h"     /* Para HAL_GetTick() */
#include "app.h"               /* Prototipos de app_Init() y app_Loop() */
#include "uart2.h"             /* Consola serie por USART2 */
#include "i2c1.h"              /* Bus I2C1 */
#include "oled.h"              /* Pantalla OLED */
#include "aht20.h"             /* Sensor de ambiente */

#define SCREEN_REFRESH_MS  200U    /* Cada cuanto se redibuja la pantalla */

/* cabeceras (prototipos) de funciones privadas */
static void app_DrawScreen(void);

/*
 * app_Init: se ejecuta una vez al prender.
 * Arranca la consola, el bus I2C1, la OLED y el AHT20.
 */
void app_Init(void)
{
	uart2_Init();                                       /* Configurar el USART2 y sus DMA */
	uart2_SendText("\r\nDip coater: stage 2 (OLED + AHT20).\r\n");
	i2c1_Init();                                        /* Configurar el I2C1 en PB8/PB9 */
	if (oled_Init()) {                                  /* Verificamos que la OLED conteste */
		uart2_SendText("OLED ok at 0x3C\r\n");
	} else {
		uart2_SendText("OLED not found: check wires (try i2c)\r\n");
	}
	aht20_Init();                                       /* El AHT20 se revisa en aht20_Task() */
	uart2_SendText("> ");
}

/*
 * app_Loop: el main la llama sin parar.
 * Atiende la consola, el sensor y la pantalla.
 */
void app_Loop(void)
{
	static uint32_t last_refresh = 0U;  /* Ultima vez que se dibujo (ms) */

	uart2_Task();                                       /* Recibir, ejecutar comandos y enviar */
	aht20_Task();                                       /* Medir cada segundo sin esperar */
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
	int32_t temp_x10 = aht20_GetTempX10();          /* Temperatura en decimas */
	uint32_t hum_x10 = aht20_GetHumX10();           /* Humedad en decimas */
	uint32_t temp_abs = (uint32_t)((temp_x10 < 0) ? -temp_x10 : temp_x10);   /* Sin signo */

	oled_Clear();                                       /* Imagen en blanco */
	oled_DrawText(0, 0, "DIP COATER");                  /* Titulo */
	oled_DrawRect(0, 10, (int32_t)OLED_WIDTH, 1);       /* Linea debajo del titulo */
	oled_DrawText(0, 16, "Etapa 2: ambiente");          /* Etapa compilada */
	if (!aht20_IsOk()) {                                /* Verificamos que el sensor conteste */
		oled_DrawText(0, 32, "AHT20 no responde");
	} else if (!aht20_HasData()) {                      /* Verificamos que ya haya medida */
		oled_DrawText(0, 32, "Midiendo...");
	} else {
		(void)snprintf(text, sizeof text, "T:  %s%lu.%lu C", (temp_x10 < 0) ? "-" : "",
				(unsigned long)(temp_abs / 10U), (unsigned long)(temp_abs % 10U));
		oled_DrawText(0, 32, text);                     /* Temperatura */
		(void)snprintf(text, sizeof text, "HR: %lu.%lu %%",
				(unsigned long)(hum_x10 / 10U), (unsigned long)(hum_x10 % 10U));
		oled_DrawText(0, 44, text);                     /* Humedad */
	}
	(void)oled_Update();                                /* Mandar la imagen por I2C */
}

/* Explicacion: la OLED y el AHT20 comparten los dos cables del I2C1; cada
   uno sabe que le hablan a el por su direccion (0x3C y 0x38). La pantalla
   no le pregunta nada al sensor: solo dibuja la ultima medida que guardo
   aht20.c. Asi el sensor mide a su ritmo (1 vez por segundo) y la pantalla
   se dibuja al suyo (cada 200 ms). */
