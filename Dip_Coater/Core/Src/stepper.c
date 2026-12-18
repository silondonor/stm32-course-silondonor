/*
 * stepper.c — motor paso a paso con driver A4988 (STEP PA0 / TIM2, DIR PA1, ENABLE PB5)
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: mueve el motor NEMA17 una cantidad exacta de pasos a una
 * velocidad dada. El TIM2 saca por PA0 (STEP) un pulso por cada periodo, y
 * cada vez que termina un periodo (interrupcion de actualizacion) se cuenta
 * un paso; al llegar a la cantidad pedida se apaga el timer.
 *
 * Hardware:
 * - A4988 con MS1, MS2 y MS3 a 3V3: 1/16 de paso (3200 pasos por vuelta).
 * - STEP -> PA0 (TIM2_CH1, AF1).
 * - DIR  -> PA1 (salida normal): con STEPPER_DIR_INVERT = 1, 0 = sube y 1 = baja.
 * - ENABLE -> PB5 (salida normal): 0 = motor habilitado, 1 = motor suelto.
 * - SLEEP y RESET del A4988 a 3V3. Motor a 12 V, GND comun con la Nucleo.
 *
 * Timer: TIM2 a 1 MHz (cuenta cada 1 us). El ARR fija el tiempo entre pasos:
 * 4000 pasos/s -> ARR = 249; 4 pasos/s -> ARR = 249999 (el TIM2 es de 32 bits).
 */
#include "stm32f4xx_hal.h"     /* Librerias HAL */
#include "stepper.h"           /* Prototipos de este archivo */
#include "system.h"            /* Para Error_Handler() */

#define STEP_TIM             TIM2           /* Timer de los pasos */
#define STEP_TIM_HZ          1000000U       /* El timer cuenta a 1 MHz */
#define STEP_PORT            GPIOA          /* Puerto de STEP y DIR */
#define STEP_PIN             GPIO_PIN_0     /* STEP = PA0 */
#define DIR_PIN              GPIO_PIN_1     /* DIR = PA1 */
#define ENABLE_PORT          GPIOB          /* Puerto de ENABLE */
#define ENABLE_PIN           GPIO_PIN_5     /* ENABLE = PB5 */
#define STEPPER_DIR_INVERT   1              /* 1: con este cableado, DIR en 0 hace subir el carro (probado en la placa) */

static TIM_HandleTypeDef htim_step;            /* Handle del TIM2 (static: solo este archivo lo usa) */
static volatile int32_t step_position = 0;     /* Posicion actual en pasos */
static volatile uint32_t step_remaining = 0U;  /* Pasos que faltan */
static volatile int32_t step_dir = 1;          /* +1 sube, -1 baja */
static volatile bool step_moving = false;      /* true mientras el timer esta sacando pasos */
static bool step_enabled = false;              /* true si el driver esta habilitado */
static bool step_started = false;              /* true cuando ya se llamo stepper_Init() */

/* cabeceras (prototipos) de funciones privadas */
static uint32_t stepper_TimerClockHz(void);
static void stepper_StepCallback(void);

/*
 * stepper_Init: configura DIR y ENABLE como salidas, deja el driver suelto
 * y prepara el TIM2 en PWM por PA0, apagado.
 */
void stepper_Init(void)
{
	GPIO_InitTypeDef gpio = {0};             /* Estructura de los pines, limpia en 0 */
	TIM_OC_InitTypeDef oc = {0};             /* Configuracion del canal, limpia en 0 */

	/* 1. Relojes */
	__HAL_RCC_GPIOA_CLK_ENABLE();            /* Activar señal reloj de GPIOA (STEP, DIR) */
	__HAL_RCC_GPIOB_CLK_ENABLE();            /* Activar señal reloj de GPIOB (ENABLE) */
	__HAL_RCC_TIM2_CLK_ENABLE();             /* Activar señal reloj de TIM2 */

	/* 2. ENABLE (PB5) en 1 antes de volverlo salida: el motor arranca suelto */
	HAL_GPIO_WritePin(ENABLE_PORT, ENABLE_PIN, GPIO_PIN_SET);
	gpio.Pin   = ENABLE_PIN;                 /* Pin 5 */
	gpio.Mode  = GPIO_MODE_OUTPUT_PP;        /* Salida push-pull */
	gpio.Pull  = GPIO_NOPULL;
	gpio.Speed = GPIO_SPEED_FREQ_LOW;
	HAL_GPIO_Init(ENABLE_PORT, &gpio);       /* Aplicar la configuracion */

	/* 3. DIR (PA1) como salida */
	gpio.Pin = DIR_PIN;                      /* Pin 1 */
	HAL_GPIO_Init(STEP_PORT, &gpio);         /* Misma configuracion: salida push-pull */

	/* 4. STEP (PA0) en funcion alterna del TIM2 */
	gpio.Pin       = STEP_PIN;               /* Pin 0 */
	gpio.Mode      = GPIO_MODE_AF_PP;        /* Funcion alterna: lo maneja el TIM2 */
	gpio.Speed     = GPIO_SPEED_FREQ_HIGH;   /* Flancos limpios para el A4988 */
	gpio.Alternate = GPIO_AF1_TIM2;          /* AF1 = TIM2 */
	HAL_GPIO_Init(STEP_PORT, &gpio);

	/* 5. TIM2 en PWM modo 2 por el canal 1 */
	htim_step.Instance               = STEP_TIM;                                  /* Timer que se usa: TIM2 */
	htim_step.Init.Prescaler         = (stepper_TimerClockHz() / STEP_TIM_HZ) - 1U; /* PSC: que cuente cada 1 us */
	htim_step.Init.CounterMode       = TIM_COUNTERMODE_UP;                        /* Cuenta hacia arriba */
	htim_step.Init.Period            = 999U;                                      /* ARR inicial (se cambia en cada movimiento) */
	htim_step.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
	htim_step.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;            /* El ARR nuevo se usa enseguida */
	if (HAL_TIM_PWM_Init(&htim_step) != HAL_OK) {                                 /* Verificamos que se configuro bien */
		Error_Handler();                                                          /* Si falla, el micro se queda trabado */
	}
	oc.OCMode     = TIM_OCMODE_PWM2;         /* PWM 2: en 0 la primera mitad, en 1 la segunda */
	oc.Pulse      = 500U;                    /* CCR1 inicial: la mitad del periodo */
	oc.OCPolarity = TIM_OCPOLARITY_HIGH;     /* Sin invertir */
	oc.OCFastMode = TIM_OCFAST_DISABLE;
	if (HAL_TIM_PWM_ConfigChannel(&htim_step, &oc, TIM_CHANNEL_1) != HAL_OK) {    /* Verificamos que se configuro bien */
		Error_Handler();
	}
	STEP_TIM->CCMR1 &= ~TIM_CCMR1_OC1PE;     /* Sin precarga del CCR1: el valor nuevo se usa enseguida */

	/* 6. Prender el canal y dejar el contador quieto */
	if (HAL_TIM_PWM_Start(&htim_step, TIM_CHANNEL_1) != HAL_OK) {                 /* CC1E = 1 (y CEN = 1) */
		Error_Handler();
	}
	STEP_TIM->CR1 &= ~TIM_CR1_CEN;           /* Contador apagado hasta el primer movimiento */
	STEP_TIM->CNT = 0U;                      /* En 0: con PWM 2 la salida queda en 0 */

	/* 7. Interrupcion de actualizacion (un aviso por cada paso) */
	HAL_NVIC_SetPriority(TIM2_IRQn, 1, 0);   /* Prioridad 1: mas importante que la UART y el LED */
	HAL_NVIC_EnableIRQ(TIM2_IRQn);           /* Registra la interrupcion */
	step_started = true;                     /* Ya se puede usar */
}

/* Explicacion: con PWM modo 2 la salida esta en 0 mientras CNT < CCR1 y en
   1 despues. Asi cada periodo es: medio periodo en 0 y medio en 1, y justo
   al final (cuando CNT vuelve a 0 y salta la interrupcion de
   actualizacion) la salida baja. Por eso, cuando se cuenta un paso en la
   interrupcion, ese pulso ya termino completo, y si se apaga el timer ahi
   la salida queda en 0 sin pulsos a medias. Se quita la precarga del
   CCR1 y del ARR para que el valor nuevo se use de una vez al arrancar un
   movimiento con el timer quieto. */

/*
 * stepper_Enable: true habilita el driver (el motor queda firme); false lo
 * suelta (se puede girar a mano y no se calienta). Si se suelta, se para.
 */
void stepper_Enable(bool on)
{
	if (!step_started) {                     /* Verificamos que la etapa use el motor */
		return;
	}
	if (!on) {
		stepper_Stop();                                             /* Sin driver no hay pasos */
	}
	HAL_GPIO_WritePin(ENABLE_PORT, ENABLE_PIN, on ? GPIO_PIN_RESET : GPIO_PIN_SET);   /* ENABLE se activa con 0 */
	step_enabled = on;
}

/*
 * stepper_IsEnabled: true si el driver esta habilitado.
 */
bool stepper_IsEnabled(void)
{
	return step_enabled;
}

/*
 * stepper_Move: da 'steps' pasos (positivo sube, negativo baja) a
 * 'steps_per_s' pasos por segundo. Si ya se estaba moviendo, para y
 * arranca el movimiento nuevo. Devuelve false si el driver esta suelto.
 */
bool stepper_Move(int32_t steps, uint32_t steps_per_s)
{
	uint32_t arr;                            /* Periodo del timer en us, menos 1 */
	bool up = (steps > 0);                   /* Sentido */

	if (!step_enabled) {                     /* Verificamos que el driver este habilitado */
		return false;
	}
	stepper_Stop();                          /* Parar lo que este haciendo */
	if (steps == 0) {
		return true;                         /* Nada que mover */
	}
	if (steps_per_s < STEPPER_MIN_SPS) {     /* Velocidad dentro del rango */
		steps_per_s = STEPPER_MIN_SPS;
	}
	if (steps_per_s > STEPPER_MAX_SPS) {
		steps_per_s = STEPPER_MAX_SPS;
	}
	arr = (STEP_TIM_HZ / steps_per_s) - 1U;  /* us entre pasos, menos 1 */

	HAL_GPIO_WritePin(STEP_PORT, DIR_PIN, (up != (STEPPER_DIR_INVERT != 0)) ? GPIO_PIN_SET : GPIO_PIN_RESET);   /* Sentido */
	step_dir = up ? 1 : -1;
	step_remaining = (uint32_t)(up ? steps : -steps);   /* Pasos que faltan */
	step_moving = true;

	STEP_TIM->ARR  = arr;                    /* Tiempo entre pasos */
	STEP_TIM->CCR1 = (arr + 1U) / 2U;        /* Pulso del 50 % */
	STEP_TIM->CNT  = 0U;                     /* Empezar el periodo desde 0 */
	STEP_TIM->SR  &= ~TIM_SR_UIF;            /* Limpiando bandera vieja */
	STEP_TIM->DIER |= TIM_DIER_UIE;          /* Activar la interrupcion de actualizacion */
	STEP_TIM->CR1 |= TIM_CR1_CEN;            /* Prender el contador: empiezan los pasos */
	return true;
}

/* Explicacion: el A4988 da un paso por cada flanco de subida en STEP, en
   el sentido que diga DIR. Por eso primero se pone DIR y despues se prende
   el timer. Con el timer a 1 MHz, el ARR es el tiempo entre pasos en us:
   para 400 pasos/s (1 mm/s) son 2500 us, ARR = 2499. Aqui se usan los
   registros directamente (ARR, CCR1, CNT, SR, DIER, CR1), igual que en las
   tareas bare-metal, porque HAL no tiene una funcion para cambiar el
   periodo y arrancar en un solo paso. */

/*
 * stepper_Stop: apaga el timer y borra los pasos que faltaban.
 */
void stepper_Stop(void)
{
	__disable_irq();                         /* Que la interrupcion no se meta en medio */
	STEP_TIM->CR1 &= ~TIM_CR1_CEN;           /* Contador apagado */
	STEP_TIM->DIER &= ~TIM_DIER_UIE;         /* Sin interrupcion */
	STEP_TIM->CNT = 0U;                      /* En 0: la salida STEP queda en 0 */
	step_remaining = 0U;
	step_moving = false;
	__enable_irq();
}

/*
 * stepper_IsMoving: true mientras faltan pasos.
 */
bool stepper_IsMoving(void)
{
	return step_moving;
}

/*
 * stepper_IsMovingUp: true si se esta moviendo hacia arriba (lo usa el
 * final de carrera para decidir si tiene que parar).
 */
bool stepper_IsMovingUp(void)
{
	return step_moving && (step_dir > 0);
}

/*
 * stepper_GetPosition: posicion actual en pasos.
 */
int32_t stepper_GetPosition(void)
{
	return step_position;
}

/*
 * stepper_SetPosition: cambia la posicion guardada sin mover el motor
 * (se usa para fijar el cero).
 */
void stepper_SetPosition(int32_t steps)
{
	__disable_irq();
	step_position = steps;
	__enable_irq();
}

/* ---- ISR y callback del TIM2 ---- */

/*
 * TIM2_IRQHandler: interrupcion del TIM2 (termino un periodo = salio un paso).
 * Limpia la bandera y llama al callback.
 */
void TIM2_IRQHandler(void)
{
	if ((STEP_TIM->SR & TIM_SR_UIF) != 0U) {    /* Verificamos que sea la de actualizacion */
		STEP_TIM->SR &= ~TIM_SR_UIF;            /* Limpiando bandera */
		stepper_StepCallback();                 /* Contar el paso */
	}
}

/*
 * stepper_StepCallback: cuenta el paso que acaba de salir y, si era el
 * ultimo, apaga el timer.
 */
static void stepper_StepCallback(void)
{
	step_position += step_dir;               /* Un paso mas en el sentido actual */
	if (step_remaining > 0U) {
		step_remaining--;                    /* Un paso menos por dar */
	}
	if (step_remaining == 0U) {              /* Verificamos si era el ultimo */
		STEP_TIM->CR1 &= ~TIM_CR1_CEN;       /* Apagar el contador: no mas pasos */
		STEP_TIM->DIER &= ~TIM_DIER_UIE;     /* Sin interrupcion */
		step_moving = false;                 /* Llego */
	}
}

/* Explicacion: aqui el callback hace un poco mas que levantar una bandera:
   cuenta el paso y apaga el timer en el ultimo. Si solo levantara una
   bandera y el conteo se hiciera en el loop, a 4000 pasos/s (un paso cada
   250 us) el loop se podria demorar mas que eso dibujando la OLED (25 ms) y
   se perderian pasos: la posicion dejaria de ser exacta y el motor daria
   pasos de mas. Son tres lineas cortas, asi que la interrupcion sigue
   siendo rapida. La ISR se escribe con registros (sin HAL_TIM_IRQHandler)
   porque HAL_TIM_PeriodElapsedCallback ya la usa heartbeat.c para el LED, y
   solo puede existir una en todo el programa. */

/*
 * stepper_TimerClockHz: dice a que frecuencia le llega el reloj al TIM2.
 * TIM2 esta en APB1: recibe lo mismo que APB1, o el doble si APB1 esta dividido.
 */
static uint32_t stepper_TimerClockHz(void)
{
	uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();                    /* Leer la frecuencia de APB1 */

	if ((RCC->CFGR & RCC_CFGR_PPRE1) == RCC_CFGR_PPRE1_DIV1) {  /* Verificamos si APB1 no esta dividido */
		return pclk1;                                           /* Entonces el timer va igual que APB1 */
	}
	return 2U * pclk1;                                          /* Si esta dividido, el timer va al doble */
}
