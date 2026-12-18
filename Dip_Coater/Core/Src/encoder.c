/*
 * encoder.c — encoder rotatorio (KY-040) con TIM1 y su boton con EXTI10
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: el TIM1 en modo encoder cuenta solo los giros (sube en un
 * sentido y baja en el otro), sin interrupciones. El boton del encoder
 * genera una interrupcion EXTI al presionarse; la ISR solo levanta una
 * bandera y el antirrebote se hace en el loop con HAL_GetTick().
 *
 * Hardware: modulo KY-040 a 3,3 V.
 * - CLK -> PA8 (TIM1_CH1, AF1)
 * - DT  -> PA9 (TIM1_CH2, AF1)
 * - SW  -> PA10 (entrada con pull-up, EXTI10, se lee 0 al presionar)
 */
#include "stm32f4xx_hal.h"     /* Librerias HAL */
#include "encoder.h"           /* Prototipos de este archivo */
#include "system.h"            /* Para Error_Handler() */

#define ENC_TIM            TIM1            /* Timer en modo encoder */
#define ENC_PORT           GPIOA           /* Puerto de los tres pines */
#define ENC_PIN_CLK        GPIO_PIN_8      /* CLK = canal 1 del TIM1 */
#define ENC_PIN_DT         GPIO_PIN_9      /* DT = canal 2 del TIM1 */
#define ENC_PIN_SW         GPIO_PIN_10     /* Boton */
#define ENC_COUNT_START    32768U          /* El contador arranca en la mitad */
#define ENC_COUNTS_STEP    4U              /* Cuentas por cada "clic" del KY-040 */
#define ENC_FILTER         10U             /* Filtro de entrada del timer (0..15) */
#define ENC_DEBOUNCE_MS    200U            /* Tiempo minimo entre dos presiones */

static TIM_HandleTypeDef htim_enc;         /* Handle del TIM1 (static: solo este archivo lo usa) */
static volatile bool flag_button = false;  /* La ISR avisa que hubo un flanco en el boton */
static uint32_t button_last_tick = 0U;     /* Ultima presion aceptada (ms) */
static uint32_t button_presses = 0U;       /* Cuantas presiones van */
static bool button_event = false;          /* true si hay una presion sin atender */
static bool encoder_started = false;       /* true cuando ya se llamo encoder_Init() */

/* cabeceras (prototipos) de funciones privadas */
static void encoder_ConfigPins(void);
static void encoder_ConfigTimer(void);

/*
 * encoder_Init: configura los pines, el TIM1 en modo encoder y la
 * interrupcion del boton.
 */
void encoder_Init(void)
{
	encoder_ConfigPins();               /* Pines PA8, PA9, PA10 y el EXTI10 */
	encoder_ConfigTimer();              /* TIM1 en modo encoder */
	encoder_started = true;             /* El modulo ya esta en uso */
}

/*
 * encoder_Task: se llama sin parar desde el loop. Si la ISR aviso un
 * flanco del boton, revisa el antirrebote y cuenta la presion.
 */
void encoder_Task(void)
{
	uint32_t now = HAL_GetTick();       /* Tiempo actual en ms */

	if (flag_button) {                                              /* Verificamos si la ISR aviso */
		flag_button = false;                                        /* Limpiando bandera */
		if (((now - button_last_tick) >= ENC_DEBOUNCE_MS) &&
		    (HAL_GPIO_ReadPin(ENC_PORT, ENC_PIN_SW) == GPIO_PIN_RESET)) {   /* Paso el tiempo y sigue presionado */
			button_last_tick = now;                                 /* Guardar cuando fue */
			button_presses++;                                       /* Una presion mas */
			button_event = true;                                    /* Avisar a la etapa */
		}
	}
}

/* Explicacion: un boton mecanico rebota: al presionarlo se abre y se cierra
   varias veces en pocos milisegundos, y cada rebote es un flanco que
   dispara la interrupcion. Por eso la ISR no cuenta nada, solo levanta la
   bandera. En el loop se acepta la presion solo si pasaron 200 ms desde la
   anterior y si el pin todavia esta en 0 (sigue presionado). */

/*
 * encoder_IsStarted: true si la etapa arranco el encoder.
 */
bool encoder_IsStarted(void)
{
	return encoder_started;
}

/*
 * encoder_GetPosition: cuantos clics se ha girado desde que prendio
 * (positivo en un sentido, negativo en el otro).
 */
int32_t encoder_GetPosition(void)
{
	uint32_t count = __HAL_TIM_GET_COUNTER(&htim_enc);       /* Leer el CNT del TIM1 */

	return (int32_t)(count / ENC_COUNTS_STEP) - (int32_t)(ENC_COUNT_START / ENC_COUNTS_STEP);   /* Pasar a clics */
}

/* Explicacion: el contador del TIM1 es de 16 bits sin signo (0..65535). Si
   arrancara en 0 y se girara hacia atras, saltaria a 65535. Por eso arranca
   en la mitad (32768) y la posicion es la distancia a esa mitad. El KY-040
   da 4 cuentas por cada clic, porque el timer cuenta los flancos de subida
   y de bajada de las dos señales (CLK y DT). */

/*
 * encoder_GetPresses: cuantas veces se ha presionado el boton.
 */
uint32_t encoder_GetPresses(void)
{
	return button_presses;
}

/*
 * encoder_TakeButtonEvent: devuelve true una sola vez por cada presion.
 */
bool encoder_TakeButtonEvent(void)
{
	bool event = button_event;          /* Copiar el aviso */

	button_event = false;               /* Ya se atendio */
	return event;
}

/* ---- ISR y callback del EXTI10 ---- */

/*
 * EXTI15_10_IRQHandler: interrupcion de las lineas EXTI 10 a 15. Le pasa el
 * aviso a HAL.
 */
void EXTI15_10_IRQHandler(void)
{
	HAL_GPIO_EXTI_IRQHandler(ENC_PIN_SW);   /* HAL limpia la bandera (EXTI->PR) y llama al callback */
}

/*
 * HAL_GPIO_EXTI_Callback: HAL la llama cuando una linea EXTI se activa.
 * Si fue la del boton, solo levanta la bandera.
 */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
	if (GPIO_Pin == ENC_PIN_SW) {       /* Verificamos que sea el boton (PA10) */
		flag_button = true;             /* Levantar bandera */
	}
}

/* Explicacion: HAL_GPIO_EXTI_Callback es una sola para todas las lineas
   EXTI que pasan por HAL. Por eso el final de carrera (PB0, EXTI0) no la
   usa: su ISR esta en limit.c y se escribio con registros. */

/* ---- Funciones privadas ---- */

/*
 * encoder_ConfigPins: PA8 y PA9 en funcion alterna AF1 (TIM1) y PA10 como
 * entrada con interrupcion en el flanco de bajada.
 */
static void encoder_ConfigPins(void)
{
	GPIO_InitTypeDef gpio = {0};             /* Estructura de los pines, limpia en 0 */

	/* 1. Relojes: GPIOA para los pines, TIM1 para el timer, SYSCFG para el EXTI */
	__HAL_RCC_GPIOA_CLK_ENABLE();            /* Activar señal reloj de GPIOA */
	__HAL_RCC_TIM1_CLK_ENABLE();             /* Activar señal reloj de TIM1 */
	__HAL_RCC_SYSCFG_CLK_ENABLE();           /* Activar señal reloj de SYSCFG (escoge el puerto del EXTI) */

	/* 2. CLK y DT: funcion alterna del TIM1 */
	gpio.Pin       = ENC_PIN_CLK | ENC_PIN_DT;   /* Pines 8 y 9 */
	gpio.Mode      = GPIO_MODE_AF_PP;            /* Funcion alterna: los lee el TIM1 */
	gpio.Pull      = GPIO_PULLUP;                /* Pull-up por si el modulo no las trae */
	gpio.Speed     = GPIO_SPEED_FREQ_LOW;        /* Velocidad baja: son entradas lentas */
	gpio.Alternate = GPIO_AF1_TIM1;              /* AF1 = TIM1 */
	HAL_GPIO_Init(ENC_PORT, &gpio);              /* Aplicar la configuracion */

	/* 3. Boton: entrada con interrupcion en el flanco de bajada */
	gpio.Pin       = ENC_PIN_SW;                 /* Pin 10 */
	gpio.Mode      = GPIO_MODE_IT_FALLING;       /* Interrupcion cuando pasa de 1 a 0 (presionar) */
	gpio.Pull      = GPIO_PULLUP;                /* Pull-up: suelto se lee 1 */
	gpio.Alternate = 0U;                         /* Sin funcion alterna */
	HAL_GPIO_Init(ENC_PORT, &gpio);              /* Aplicar (tambien escribe SYSCFG->EXTICR y EXTI) */

	/* 4. NVIC: interrupcion de las lineas 10 a 15 */
	HAL_NVIC_SetPriority(EXTI15_10_IRQn, 3, 0);  /* Prioridad 3, igual que el heartbeat */
	HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);          /* Registra la interrupcion */
}

/* Explicacion: con GPIO_MODE_IT_FALLING, HAL_GPIO_Init hace lo mismo que
   en bare-metal: pone PA10 como entrada (MODER), escoge el puerto A para la
   linea 10 en SYSCFG->EXTICR3, desenmascara la linea (EXTI->IMR) y activa
   el flanco de bajada (EXTI->FTSR). Por eso hay que prender antes el reloj
   del SYSCFG. Las lineas 10 a 15 comparten una sola interrupcion en el
   NVIC: EXTI15_10. */

/*
 * encoder_ConfigTimer: configura el TIM1 en modo encoder con las dos
 * señales (TI1 y TI2) y lo prende.
 */
static void encoder_ConfigTimer(void)
{
	TIM_Encoder_InitTypeDef enc = {0};       /* Configuracion del modo encoder, limpia en 0 */

	htim_enc.Instance               = ENC_TIM;                    /* Timer que se usa: TIM1 */
	htim_enc.Init.Prescaler         = 0U;                         /* Sin division: cuenta cada flanco */
	htim_enc.Init.CounterMode       = TIM_COUNTERMODE_UP;         /* El sentido lo pone el encoder */
	htim_enc.Init.Period            = 0xFFFFU;                    /* ARR: todo el rango de 16 bits */
	htim_enc.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;     /* Sin division extra */
	htim_enc.Init.RepetitionCounter = 0U;                         /* Solo existe en TIM1: no se usa */
	htim_enc.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;   /* El ARR no cambia */

	enc.EncoderMode  = TIM_ENCODERMODE_TI12;         /* Cuenta con los flancos de CLK y de DT */
	enc.IC1Polarity  = TIM_ICPOLARITY_RISING;        /* CLK sin invertir */
	enc.IC1Selection = TIM_ICSELECTION_DIRECTTI;     /* Canal 1 lee su propio pin (PA8) */
	enc.IC1Prescaler = TIM_ICPSC_DIV1;               /* Cada flanco cuenta */
	enc.IC1Filter    = ENC_FILTER;                   /* Filtro contra ruido y rebote */
	enc.IC2Polarity  = TIM_ICPOLARITY_RISING;        /* DT sin invertir */
	enc.IC2Selection = TIM_ICSELECTION_DIRECTTI;     /* Canal 2 lee su propio pin (PA9) */
	enc.IC2Prescaler = TIM_ICPSC_DIV1;               /* Cada flanco cuenta */
	enc.IC2Filter    = ENC_FILTER;                   /* Filtro contra ruido y rebote */
	if (HAL_TIM_Encoder_Init(&htim_enc, &enc) != HAL_OK) {      /* Verificamos que se configuro bien */
		Error_Handler();                                        /* Si falla, el micro se queda trabado */
	}

	__HAL_TIM_SET_COUNTER(&htim_enc, ENC_COUNT_START);           /* Arrancar en la mitad */
	if (HAL_TIM_Encoder_Start(&htim_enc, TIM_CHANNEL_ALL) != HAL_OK) {   /* Prender el TIM1 con los dos canales */
		Error_Handler();                                        /* Si falla, el micro se queda trabado */
	}
}

/* Explicacion: es el mismo modo encoder de los timers en bare-metal, pero
   con HAL. HAL_TIM_Encoder_Init escribe en el TIM1: SMCR con SMS = 011
   (modo encoder con TI1 y TI2), CCMR1 con CC1S = 01 y CC2S = 01 (cada canal
   lee su pin) y los filtros IC1F/IC2F, y CCER con la polaridad. Despues
   HAL_TIM_Encoder_Start prende los canales (CC1E, CC2E) y el contador
   (CEN). El timer sube o baja solo segun cual señal llegue primero. El
   filtro hace que un pulso tenga que durar varios ciclos del reloj para
   contar, asi los rebotes cortos del encoder se ignoran.
   PA8 y PA9 se escogieron porque son TIM1_CH1 y TIM1_CH2 (AF1): solo los
   canales 1 y 2 de un timer sirven para el modo encoder. */
