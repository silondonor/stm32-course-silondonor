/*
 * app.c — Etapa 4: interfaz completa (4 pantallas con el encoder)
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: es el programa completo del dip-coater. Junta todo lo probado
 * por etapas (consola, OLED, AHT20, encoder, motor con final de carrera,
 * sensor del baño y calefactor) con las 4 pantallas: reposo, receta,
 * mover/cero y corriendo. Con el encoder (o con comandos por el PC) se
 * hace homing, se fija el cero, se edita la receta y se arranca la corrida.
 *
 * Hardware: todo lo de las etapas 1 a 6.
 * - OLED + AHT20 en I2C1 (PB8/PB9), encoder en PA8/PA9/PA10.
 * - A4988: STEP PA0 (TIM2), DIR PA1, ENABLE PB5. Final de carrera en PB0.
 * - DS18B20 en PA4, calefactor (MOSFET) en PA6 (TIM3 CH1).
 * - LED de estado en PH1 (TIM5), consola por USART2 (PA2/PA3).
 */
#include <stdio.h>             /* Para snprintf(): armar los avisos */
#include "stm32f4xx_hal.h"     /* Para HAL_GetTick() */
#include "app.h"               /* Prototipos de app_Init() y app_Loop() */
#include "heartbeat.h"         /* LED de estado (parpadeo rapido al terminar) */
#include "uart2.h"             /* Consola serie por USART2 */
#include "i2c1.h"              /* Bus I2C1 */
#include "oled.h"              /* Pantalla OLED */
#include "aht20.h"             /* Sensor de ambiente */
#include "encoder.h"           /* Encoder y boton */
#include "recipe.h"            /* Receta */
#include "axis.h"              /* Eje Z con motor y final de carrera */
#include "run.h"               /* Proceso por ciclos */
#include "ui.h"                /* Pantallas */
#include "ds18b20.h"           /* Temperatura del baño */
#include "heater.h"            /* Calefactor */
#include "watchdog.h"          /* Perro guardian (IWDG) */

#define LED_NORMAL_MS   250U    /* Parpadeo normal del LED de estado */
#define LED_DONE_MS     60U     /* Parpadeo rapido al terminar la corrida */
#define LED_DONE_TIME   6000U   /* Cuanto dura el parpadeo rapido */

/* cabeceras (prototipos) de funciones privadas */
static void app_ReportRun(void);

/*
 * app_Init: se ejecuta una vez al prender.
 * Arranca cada modulo en orden: primero lo que los demas necesitan.
 */
void app_Init(void)
{
	uart2_Init();                                       /* Configurar el USART2 y sus DMA */
	uart2_SendText("\r\nDip coater: full interface. Do: home, zero, run.\r\n");
	i2c1_Init();                                        /* Configurar el I2C1 en PB8/PB9 */
	if (oled_Init()) {                                  /* Verificamos que la OLED conteste */
		uart2_SendText("OLED ok at 0x3C\r\n");
	} else {
		uart2_SendText("OLED not found: check wires (try i2c)\r\n");
	}
	aht20_Init();                                       /* El AHT20 se revisa en aht20_Task() */
	encoder_Init();                                     /* TIM1 en PA8/PA9 y boton en PA10 */
	recipe_Init();                                      /* Receta con valores por defecto */
	axis_Init();                                        /* Motor suelto, final de carrera, sin homing ni cero */
	ds18b20_Init();                                     /* Sensor del baño en PA4 */
	heater_Init();                                      /* Calefactor en PA6, apagado */
	run_Init();                                         /* Proceso quieto */
	ui_Init();                                          /* Empezar en Reposo */
	if (watchdog_WasReset()) {                          /* Verificamos si el reinicio fue por el watchdog */
		uart2_SendText("[warning] last reset was by the watchdog (the program got stuck)\r\n");
	}
	uart2_SendText(recipe_WasLoaded() ? "Recipe loaded from flash.\r\n" : "Default recipe (nothing saved yet).\r\n");
	uart2_SendText("Type help for the command list.\r\n");
	watchdog_Init();                                    /* Desde aqui, si el loop se traba ~4 s, se reinicia */
	uart2_SendText("> ");
}

/*
 * app_Loop: el main la llama sin parar.
 * Cada modulo hace un poquito y sale; ninguno se queda esperando.
 */
void app_Loop(void)
{
	uart2_Task();                       /* Recibir, ejecutar comandos y enviar */
	aht20_Task();                       /* Medir el ambiente cada segundo */
	encoder_Task();                     /* Antirrebote del boton */
	axis_Task();                        /* Avanzar el homing */
	ds18b20_Task();                     /* Medir el baño cada segundo */
	heater_Task();                      /* Control del calefactor cada segundo */
	run_Task();                         /* Avanzar la corrida */
	ui_Task();                          /* Leer el encoder y dibujar */
	app_ReportRun();                    /* Avisar al PC los cambios de la corrida */
	watchdog_Refresh();                 /* El loop sigue vivo */
}

/*
 * app_ReportRun: si la corrida cambio de estado, lo avisa por la consola.
 * Al terminar, ademas, pone el LED de estado a parpadear rapido unos
 * segundos.
 */
static void app_ReportRun(void)
{
	static uint32_t seen_changes = 0U;  /* Ultimo contador de cambios que se aviso */
	static uint32_t led_fast_tick = 0U; /* Cuando empezo el parpadeo rapido (ms) */
	static bool led_fast = false;       /* true mientras parpadea rapido */
	char msg[80];                       /* Aviso para el PC */
	uint32_t left_s;                    /* Segundos que faltan */

	if (led_fast && ((HAL_GetTick() - led_fast_tick) >= LED_DONE_TIME)) {
		led_fast = false;
		(void)heartbeat_SetPeriod(LED_NORMAL_MS);                   /* Volver al parpadeo normal */
	}
	if (run_GetChangeCount() == seen_changes) {
		return;                                                     /* Nada nuevo */
	}
	seen_changes = run_GetChangeCount();
	left_s = run_GetTotalRemainingS();
	if (run_GetState() == RUN_DONE) {
		(void)snprintf(msg, sizeof msg, "\r\n[run] Terminado: %ld ciclos listos\r\n> ",
				(long)recipe_Get(RECIPE_CYCLES));
		led_fast = true;
		led_fast_tick = HAL_GetTick();
		(void)heartbeat_SetPeriod(LED_DONE_MS);                     /* LED rapido: se ve de lejos */
	} else if (run_IsBusy()) {
		(void)snprintf(msg, sizeof msg, "\r\n[run] %s, ciclo %lu/%ld, faltan %lu:%02lu\r\n> ",
				run_GetStateName(), (unsigned long)run_GetCycle(), (long)recipe_Get(RECIPE_CYCLES),
				(unsigned long)(left_s / 60U), (unsigned long)(left_s % 60U));
	} else {
		(void)snprintf(msg, sizeof msg, "\r\n[run] %s\r\n> ", run_GetStateName());
	}
	uart2_SendText(msg);
}

/* Explicacion: run.c no sabe nada de la UART: solo suma 1 a un contador
   cada vez que cambia de estado. Aqui se compara ese contador con el
   ultimo que se vio y, si cambio, se manda una linea al PC. Asi desde
   CoolTerm se sigue toda la corrida (calentando, bajando, sumergido,
   subiendo, secando, terminado) sin escribir nada. */

/* Explicacion: el loop no tiene ningun HAL_Delay(): cada modulo revisa con
   HAL_GetTick() si ya le toca hacer algo, lo hace rapido y sale. Por eso
   todo parece pasar al mismo tiempo: la consola responde, el sensor mide,
   el eje avanza y la pantalla se dibuja. El orden importa poco porque el
   loop da muchas vueltas por segundo; lo que mas tarda es mandar la imagen
   a la OLED (unos 25 ms cada 200 ms). */
