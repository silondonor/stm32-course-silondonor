/*
 * pwm.c — salida PWM con TIM3 canal 1 en PA6 (Arduino D12), a 1 kHz
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: saca por PA6 una señal que se prende y apaga 1000 veces por
 * segundo. Cambiando cuanto tiempo esta prendida (0 a 100 %), cambia la
 * potencia que recibe el calefactor: PA6 va a la compuerta del MOSFET
 * IRL540N, que prende y apaga el cartucho de 12 V. Lo usa heater.c.
 */
#include "stm32f4xx_hal.h"     /* Librerias HAL */
#include "pwm.h"               /* Prototipos de este archivo */
#include "system.h"            /* Para Error_Handler() */

#define PWM_TICK_HZ        1000000U   /* El contador va a 1 MHz: cuenta cada 1 us */
#define PWM_PERIOD_TICKS   1000U      /* 1000 cuentas = 1 ms, o sea 1 kHz */

static TIM_HandleTypeDef htim_pwm;     /* Handle del TIM3 (static: solo este archivo lo usa) */
static bool pwm_started = false;       /* true cuando ya se llamo pwm_Init() */
static uint32_t pwm_duty = 0U;         /* Ultimo % que puse */

/* cabeceras (prototipos) de funciones */
static uint32_t pwm_TimerClockHz(void);

/*
 * pwm_Init: configura el TIM3 para sacar el PWM de 1 kHz por PA6 y lo prende en 0 %.
 * Mismo orden de siempre: relojes, pin, timer, canal y prender.
 */
void pwm_Init(void)
{
	GPIO_InitTypeDef gpio = {0};            /* Estructura del pin, limpia en 0 */
	TIM_OC_InitTypeDef channel = {0};       /* Estructura del canal, limpia en 0 */

	/* 1. Relojes: GPIOA para el pin, TIM3 para el timer */
	__HAL_RCC_GPIOA_CLK_ENABLE();           /* Activar señal reloj de GPIOA */
	__HAL_RCC_TIM3_CLK_ENABLE();            /* Activar señal reloj de TIM3 */

	/* 2. Pin: PA6 para TIM3 canal 1 con AF2 */
	gpio.Pin       = GPIO_PIN_6;            /* Pin 6 */
	gpio.Mode      = GPIO_MODE_AF_PP;       /* Funcion alterna: el pin lo maneja el TIM3 */
	gpio.Pull      = GPIO_NOPULL;           /* Sin pull-up ni pull-down */
	gpio.Speed     = GPIO_SPEED_FREQ_LOW;   /* Velocidad baja (1 kHz es lento) */
	gpio.Alternate = GPIO_AF2_TIM3;         /* AF2 = TIM3 (sale de la tabla del datasheet) */
	HAL_GPIO_Init(GPIOA, &gpio);            /* Aplicar la configuracion */

	/* 3. Base de tiempo: cuenta a 1 MHz hasta 999, asi cada vuelta dura 1 ms */
	htim_pwm.Instance               = TIM3;                                     /* Timer que se usa: TIM3 */
	htim_pwm.Init.Prescaler         = (pwm_TimerClockHz() / PWM_TICK_HZ) - 1U; /* PSC: que cuente cada 1 us */
	htim_pwm.Init.CounterMode       = TIM_COUNTERMODE_UP;                       /* Cuenta hacia arriba */
	htim_pwm.Init.Period            = PWM_PERIOD_TICKS - 1U;                    /* ARR = 999 */
	htim_pwm.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;                   /* Sin division extra */
	htim_pwm.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;            /* El ARR nuevo se usa en la siguiente vuelta */
	if (HAL_TIM_PWM_Init(&htim_pwm) != HAL_OK) {                                /* Verificamos que se configuro bien */
		Error_Handler();                                                        /* Si falla, el micro se queda trabado */
	}

	/* 4. Canal 1: el pin esta en 1 mientras el contador va por debajo del CCR */
	channel.OCMode     = TIM_OCMODE_PWM1;   /* Modo PWM1 */
	channel.Pulse      = 0U;                /* Arranca en 0 % */
	channel.OCPolarity = TIM_OCPOLARITY_HIGH; /* Activo en 1 */
	channel.OCFastMode = TIM_OCFAST_DISABLE;  /* Sin modo rapido */
	if (HAL_TIM_PWM_ConfigChannel(&htim_pwm, &channel, TIM_CHANNEL_1) != HAL_OK) {   /* Verificamos que se configuro bien */
		Error_Handler();                                                             /* Si falla, el micro se queda trabado */
	}

	/* 5. Prender: no hace falta interrupcion, el timer maneja el pin solo */
	if (HAL_TIM_PWM_Start(&htim_pwm, TIM_CHANNEL_1) != HAL_OK) {   /* Prender el PWM */
		Error_Handler();                                           /* Si falla, el micro se queda trabado */
	}
	pwm_started = true;                     /* Ya se puede cambiar el % */
}

/* Explicacion: el timer cuenta de 0 a 999 en 1 ms, o sea 1000 veces por
   segundo (1 kHz). Mientras el contador va por debajo del CCR el pin PA6
   esta prendido, y cuando lo pasa se apaga. Entonces con CCR = 250 el LED
   esta prendido el 25 % del tiempo y se ve mas bajito. Es lo mismo que en
   las tareas anteriores con el CCR y el ARR: el CCR nunca se pasa del ARR. */

/*
 * pwm_SetDuty: cambia el % de tiempo que PA6 esta prendido (el brillo).
 * Devuelve false si el % es mayor que 100 o si el PWM nunca se prendio.
 */
bool pwm_SetDuty(uint32_t percent)
{
	if ((!pwm_started) || (percent > 100U)) {           /* Verificamos que se pueda */
		return false;                                   /* No se puede: no se cambia nada */
	}
	pwm_duty = percent;                                                                /* Guardar el % */
	__HAL_TIM_SET_COMPARE(&htim_pwm, TIM_CHANNEL_1, percent * (PWM_PERIOD_TICKS / 100U)); /* CCR = % x 10 */
	return true;                                        /* Cambio hecho */
}

/* Explicacion: el porcentaje se multiplica por 10 para tener el CCR (50 %
   -> 500). Antes de cambiarlo se revisa que el PWM se haya prendido,
   porque commands.c tambien se usa en etapas que no prenden el PWM, y asi
   no se escribe en un timer apagado. */

/*
 * pwm_GetDuty: devuelve el ultimo % que se puso.
 */
uint32_t pwm_GetDuty(void)
{
	return pwm_duty;                        /* Ultimo % */
}

/*
 * pwm_TimerClockHz: dice a que frecuencia le llega el reloj al TIM3.
 * TIM3 esta en APB1: recibe lo mismo que APB1, o el doble si APB1 esta dividido.
 */
static uint32_t pwm_TimerClockHz(void)
{
	uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();                    /* Leer la frecuencia de APB1 */

	if ((RCC->CFGR & RCC_CFGR_PPRE1) == RCC_CFGR_PPRE1_DIV1) {  /* Verificamos si APB1 no esta dividido */
		return pclk1;                                           /* Entonces el timer va igual que APB1 */
	}
	return 2U * pclk1;                                          /* Si esta dividido, el timer va al doble */
}
