/*
 * heartbeat.c — LED de estado (heartbeat) con TIM5
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: hace parpadear el LED2 de la adaptadora (PH1) con interrupciones
 * del TIM5. Si el LED parpadea, el micro esta vivo; si se congela, el micro
 * se trabo.
 *
 * Se usa el TIM5 y no el TIM2 porque el TIM2 se necesita para el motor: su
 * canal 1 sale por PA0, que es el pin STEP del A4988. El TIM5 solo se usa
 * por su interrupcion, no saca nada por ningun pin.
 */
#include "stm32f4xx_hal.h"     /* Librerias HAL */
#include "heartbeat.h"         /* Prototipos de este archivo */
#include "system.h"            /* Para Error_Handler() */

#define HB_TIM       TIM5          /* Timer del heartbeat */
#define HB_TICK_HZ   10000U        /* El contador va a 10 kHz: cuenta cada 0,1 ms */
#define HB_LED_PORT  GPIOH         /* Puerto del LED */
#define HB_LED_PIN   GPIO_PIN_1    /* LED2 verde de la adaptadora (PH1), prende con 1 */

static TIM_HandleTypeDef htim_hb;        /* Handle del TIM5 (static: solo este archivo lo usa) */
static volatile uint32_t hb_period_ms;   /* Velocidad actual del LED en ms (volatile: puede cambiar en cualquier momento) */

/* Explicacion: con "static" en una variable de afuera de las funciones,
   solo este archivo la puede usar. Asi ningun otro archivo puede cambiar
   el handle del TIM5 por error; si otro archivo quiere cambiar el LED,
   tiene que usar las funciones de heartbeat.h. */

/*
 * heartbeat_TimerClockHz: dice a que frecuencia le llega el reloj al TIM5.
 * TIM5 esta en APB1: recibe lo mismo que APB1, o el doble si APB1 esta dividido.
 */
static uint32_t heartbeat_TimerClockHz(void)
{
	uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();                    /* Leer la frecuencia de APB1 */
	if ((RCC->CFGR & RCC_CFGR_PPRE1) == RCC_CFGR_PPRE1_DIV1) {  /* Verificamos si APB1 no esta dividido */
		return pclk1;                                           /* Entonces el timer va igual que APB1 */
	}
	return 2U * pclk1;                                          /* Si esta dividido, el timer va al doble */
}

/* Explicacion: se calcula el reloj que le llega al timer en vez de poner
   16 MHz fijo. Hoy da 16 MHz, pero si algun dia se cambia el reloj del
   micro (por ejemplo con el PLL), el LED sigue parpadeando a la velocidad
   correcta sin cambiar nada aqui. */

/*
 * heartbeat_Init: configura PH1 como salida y el TIM5 para que interrumpa
 * cada toggle_ms. Cada interrupcion cambia el LED.
 */
void heartbeat_Init(uint32_t toggle_ms)
{
	GPIO_InitTypeDef gpio = {0};             /* Estructura del pin, limpia en 0 */

	/* 1. Relojes: GPIOH para el LED, TIM5 para el timer */
	__HAL_RCC_GPIOH_CLK_ENABLE();            /* Activar señal reloj de GPIOH */
	__HAL_RCC_TIM5_CLK_ENABLE();             /* Activar señal reloj de TIM5 */

	/* 2. Pin del LED */
	gpio.Pin   = HB_LED_PIN;                 /* Pin 1 */
	gpio.Mode  = GPIO_MODE_OUTPUT_PP;        /* Salida push-pull */
	gpio.Pull  = GPIO_NOPULL;                /* Sin pull-up ni pull-down */
	gpio.Speed = GPIO_SPEED_FREQ_LOW;        /* Velocidad baja (un LED no necesita mas) */
	HAL_GPIO_Init(HB_LED_PORT, &gpio);       /* Aplicar la configuracion */

	/* 3. Configuracion del timer */
	hb_period_ms = toggle_ms;                                                /* Guardar la velocidad */
	htim_hb.Instance               = HB_TIM;                                 /* Timer que se usa: TIM5 */
	htim_hb.Init.Prescaler         = (heartbeat_TimerClockHz() / HB_TICK_HZ) - 1U; /* PSC: que cuente cada 0,1 ms */
	htim_hb.Init.CounterMode       = TIM_COUNTERMODE_UP;                     /* Cuenta hacia arriba */
	htim_hb.Init.Period            = (toggle_ms * (HB_TICK_HZ / 1000U)) - 1U; /* ARR: pasar los ms a conteos */
	htim_hb.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;                 /* Sin division extra */
	htim_hb.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;          /* El ARR nuevo se usa en la siguiente vuelta */
	if (HAL_TIM_Base_Init(&htim_hb) != HAL_OK) {                             /* Verificamos que se configuro bien */
		Error_Handler();                                                     /* Si falla, el micro se queda trabado */
	}

	/* Explicacion: con el prescaler el timer cuenta cada 0,1 ms, y con el ARR
	   se le dice hasta donde contar: para 250 ms cuenta hasta 2499. Cuando
	   llega ahi da la vuelta, salta la interrupcion y se invierte el LED. La
	   precarga sirve para que cuando se cambia la velocidad, el cambio
	   entre en la siguiente vuelta y el LED no se quede pegado. */

	/* Explicacion: PH1 es un pin del cristal externo (HSE), pero como el
	   reloj es el HSI y el HSE no se usa, PH1 queda libre como salida
	   normal. El LED2 de la adaptadora prende con 1. */

	/* 4. Interrupcion: primero el NVIC, despues prender el timer con su interrupcion */
	HAL_NVIC_SetPriority(TIM5_IRQn, 3, 0);                 /* Prioridad 3 para el TIM5 */
	HAL_NVIC_EnableIRQ(TIM5_IRQn);                         /* Registra la interrupcion */
	if (HAL_TIM_Base_Start_IT(&htim_hb) != HAL_OK) {       /* Prender el TIM5 y su interrupcion */
		Error_Handler();                                   /* Si falla, el micro se queda trabado */
	}

	/* Explicacion: el orden siempre es el mismo: relojes, pines, periferico,
	   interrupcion y prender. Los relojes van primero porque si el reloj de un
	   periferico esta apagado, ignora todo lo que se le escriba. La
	   interrupcion se activa antes de prender el timer para no perder la
	   primera. */
}

/*
 * heartbeat_SetPeriod: cambia cada cuanto parpadea el LED.
 * Devuelve false si el valor esta fuera de 50..5000 ms (para que el LED siempre se vea).
 */
bool heartbeat_SetPeriod(uint32_t toggle_ms)
{
	if ((toggle_ms < HEARTBEAT_MIN_MS) || (toggle_ms > HEARTBEAT_MAX_MS)) {   /* Verificamos el rango */
		return false;                       /* Fuera de rango: no se cambia */
	}
	hb_period_ms = toggle_ms;                                                   /* Guardar la velocidad nueva */
	__HAL_TIM_SET_AUTORELOAD(&htim_hb, (toggle_ms * (HB_TICK_HZ / 1000U)) - 1U); /* Cargar el ARR nuevo */
	return true;                            /* Cambio aceptado */
}

/*
 * heartbeat_GetPeriod: devuelve la velocidad actual del LED en ms (la usa "info").
 */
uint32_t heartbeat_GetPeriod(void)
{
	return hb_period_ms;                    /* Velocidad actual */
}

/* ---- ISR y callback del TIM5 ---- */

/*
 * TIM5_IRQHandler: interrupcion del TIM5. Le pasa el aviso a HAL.
 */
void TIM5_IRQHandler(void)
{
	HAL_TIM_IRQHandler(&htim_hb);           /* HAL verifica y limpia la bandera y llama al callback */
}

/*
 * HAL_TIM_PeriodElapsedCallback: HAL la llama cada vez que un timer da la vuelta.
 * Si fue el TIM5, invierte el LED.
 */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
	if (htim->Instance == HB_TIM) {                      /* Verificamos que sea el TIM5 */
		HAL_GPIO_TogglePin(HB_LED_PORT, HB_LED_PIN);     /* Invertir el LED */
	}
}

/* Explicacion: HAL ya trae estas funciones pero vacias. Como aqui estan
   escritas con el mismo nombre exacto, el programa usa estas. Por eso los
   nombres tienen que estar bien escritos: si hay un error en una letra,
   compila igual pero se usa la vacia y el LED no parpadea. */
