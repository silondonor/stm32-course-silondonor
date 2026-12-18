/*
 * app.c — Etapa 5: prueba del motor (A4988 + NEMA17) por la consola
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: prueba simple del eje Z. Desde CoolTerm se habilita el motor y
 * se mueve con comandos; la OLED muestra la posicion en grande y si el
 * motor esta habilitado o moviendose.
 *   motor on / motor off   habilitar o soltar el motor
 *   move <mm> [mm/s]       mover relativo (positivo sube), por defecto 1 mm/s
 *   goto <mm> [mm/s]       ir a una posicion desde el cero
 *   stop, zero, pos        parar, fijar el cero, ver la posicion
 *   home, limit            homing con el final de carrera, ver el final de carrera
 *
 * Hardware nuevo: A4988 con MS1-MS3, SLEEP y RESET a 3V3 (1/16 de paso),
 * STEP -> PA0 (TIM2_CH1), DIR -> PA1, ENABLE -> PB5, motor NEMA17 a 12 V
 * con GND comun. Tornillo T8 de 8 mm por vuelta: 400 pasos por mm.
 * Final de carrera arriba: C a GND, NC a PB0 (pull-up interna, EXTI0).
 * El LED de estado (PH1) ahora parpadea con el TIM5.
 */
#include <stdio.h>             /* Para snprintf(): armar textos con numeros */
#include "stm32f4xx_hal.h"     /* Para HAL_GetTick() */
#include "app.h"               /* Prototipos de app_Init() y app_Loop() */
#include "uart2.h"             /* Consola serie por USART2 */
#include "i2c1.h"              /* Bus I2C1 */
#include "oled.h"              /* Pantalla OLED */
#include "axis.h"              /* Eje Z con el motor */
#include "stepper.h"           /* Estado del driver */
#include "limit.h"             /* Final de carrera */

#define SCREEN_REFRESH_MS  200U    /* Cada cuanto se redibuja la pantalla */
#define LIMIT_MSG_MS       500U    /* Minimo entre dos avisos del final de carrera (rebotes) */

/* cabeceras (prototipos) de funciones privadas */
static void app_DrawScreen(void);

/*
 * app_Init: se ejecuta una vez al prender.
 * Arranca la consola, la OLED y el eje (motor suelto hasta "motor on").
 */
void app_Init(void)
{
	uart2_Init();                                       /* Configurar el USART2 y sus DMA */
	uart2_SendText("\r\nDip coater: stage 5 (motor test).\r\n");
	i2c1_Init();                                        /* Configurar el I2C1 en PB8/PB9 */
	if (!oled_Init()) {                                 /* Verificamos que la OLED conteste */
		uart2_SendText("OLED not found: check wires (try i2c)\r\n");
	}
	axis_Init();                                        /* Motor suelto, final de carrera listo, posicion 0 */
	uart2_SendText("Try: home, then zero, move -10 2, pos\r\n> ");
}

/*
 * app_Loop: el main la llama sin parar.
 * Atiende la consola y redibuja la pantalla cada 200 ms.
 */
void app_Loop(void)
{
	static uint32_t last_refresh = 0U;  /* Ultima vez que se dibujo (ms) */
	static uint32_t last_limit = 0U;    /* Ultimo aviso del final de carrera (ms) */

	uart2_Task();                                       /* Recibir, ejecutar comandos y enviar */
	axis_Task();                                        /* Avanzar el homing */
	if (!axis_IsHoming() && limit_TakeEvent() &&
	    ((HAL_GetTick() - last_limit) >= LIMIT_MSG_MS)) {  /* Se toco (sin contar el homing ni los rebotes) */
		last_limit = HAL_GetTick();
		uart2_SendText("\r\n[limit switch]\r\n> ");     /* Avisar al PC */
	}

	/* Explicacion: primero se pregunta si esta en homing y despues se toma
	   el aviso. En C, con &&, si la primera condicion es falsa la segunda ni
	   se evalua: asi, durante el homing el aviso queda guardado para
	   axis.c, que lo necesita para saber si el carro toco. */
	if ((HAL_GetTick() - last_refresh) >= SCREEN_REFRESH_MS) {   /* Verificamos si ya toca dibujar */
		last_refresh = HAL_GetTick();
		app_DrawScreen();
	}
}

/*
 * app_DrawScreen: titulo en la franja amarilla; posicion en grande y el
 * estado del motor en la azul.
 */
static void app_DrawScreen(void)
{
	char text[32];                      /* Texto armado */
	int32_t um = axis_GetPositionUm();  /* Posicion actual */
	uint32_t abs_um = (uint32_t)((um < 0) ? -um : um);

	oled_Clear();                                               /* Imagen en blanco */
	oled_FillRect(0, 0, (int32_t)OLED_WIDTH, 14);               /* Barra del titulo (franja amarilla) */
	oled_DrawTextInverse(3, 3, "MOTOR");
	(void)snprintf(text, sizeof text, "%s%lu.%02lu", (um < 0) ? "-" : "",
			(unsigned long)(abs_um / 1000U), (unsigned long)((abs_um % 1000U) / 10U));
	oled_DrawTextBig(4, 20, text);                              /* Posicion grande */
	oled_DrawText(110, 20, "mm");
	(void)snprintf(text, sizeof text, "Motor %s  %s", stepper_IsEnabled() ? "ON" : "OFF", axis_GetHomeText());
	oled_DrawText(3, 42, text);                                 /* Driver y homing */
	if (limit_IsPressed()) {
		oled_DrawText(3, 54, "Final de carrera!");              /* Tocado o cable suelto */
	} else {
		oled_DrawText(3, 54, axis_IsMoving() ? "Moviendo..." : (axis_IsZeroed() ? "Quieto, cero fijado" : "Quieto"));
	}
	(void)oled_Update();                                        /* Mandar por I2C */
}

/* Que pasaria si...
   1. Si el motor vibra pero no gira, las bobinas estan mezcladas (por
      ejemplo una de cada par en 1A/1B): revisar los pares con el
      multimetro.
   2. Si con "move 5" el carro baja, el sentido esta al reves: se cambia
      STEPPER_DIR_INVERT a 1 en stepper.c, sin recablear.
   3. Si se quita el filtro de 500 ms del aviso del final de carrera, cada
      toque sale varias veces en el PC: el switch rebota y cada rebote es
      un flanco de subida que dispara la EXTI0. Al motor no le afecta,
      porque la primera ya lo freno.
   4. Si el motor pierde pasos a 10 mm/s, la corriente del A4988 (Vref) es
      baja o la velocidad es mucha para el motor sin rampa de aceleracion. */
