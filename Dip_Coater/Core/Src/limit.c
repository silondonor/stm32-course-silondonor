/*
 * limit.c — final de carrera de arriba (PB0, EXTI0)
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: vigila el final de carrera que esta arriba de la columna. Si el
 * carro lo toca mientras sube, la interrupcion para el motor en ese mismo
 * instante. Tambien sirve para el homing (axis.c): el punto donde se toca
 * es la posicion 0 de la maquina.
 *
 * Hardware: microswitch con C a GND y NC a PB0, con la pull-up interna.
 * - En reposo NC esta cerrado: PB0 = 0.
 * - Al tocarlo NC se abre y la pull-up sube el pin: PB0 = 1.
 * - Si se suelta un cable, la pull-up tambien deja PB0 = 1: el programa lo
 *   toma como tocado y no deja subir. Asi la falla es segura.
 */
#include "stm32f4xx_hal.h"     /* Librerias HAL */
#include "limit.h"             /* Prototipos de este archivo */
#include "stepper.h"           /* Para parar el motor */

#define LIMIT_PORT   GPIOB         /* Puerto del final de carrera */
#define LIMIT_PIN    GPIO_PIN_0    /* PB0 */

static volatile bool flag_limit = false;   /* La interrupcion avisa que se toco */

/* cabeceras (prototipos) de funciones privadas */
static void limit_Callback(void);

/*
 * limit_Init: PB0 como entrada con pull-up y con interrupcion EXTI0 en el
 * flanco de subida (cuando se toca).
 */
void limit_Init(void)
{
	GPIO_InitTypeDef gpio = {0};             /* Estructura del pin, limpia en 0 */

	__HAL_RCC_GPIOB_CLK_ENABLE();            /* Activar señal reloj de GPIOB */
	__HAL_RCC_SYSCFG_CLK_ENABLE();           /* Activar señal reloj de SYSCFG (escoge el puerto del EXTI) */

	gpio.Pin  = LIMIT_PIN;                   /* Pin 0 */
	gpio.Mode = GPIO_MODE_IT_RISING;         /* Interrupcion cuando pasa de 0 a 1 (se toca) */
	gpio.Pull = GPIO_PULLUP;                 /* Pull-up interna: con NC abierto se lee 1 */
	HAL_GPIO_Init(LIMIT_PORT, &gpio);        /* Aplicar (escribe SYSCFG->EXTICR1, IMR y RTSR) */

	HAL_NVIC_SetPriority(EXTI0_IRQn, 0, 0);  /* Prioridad 0: la mas alta, es de seguridad */
	HAL_NVIC_EnableIRQ(EXTI0_IRQn);          /* Registra la interrupcion */
}

/* Explicacion: igual que en bare-metal, la linea 0 del EXTI se conecta al
   puerto B en SYSCFG->EXTICR1, se desenmascara en EXTI->IMR y se activa el
   flanco de subida en EXTI->RTSR. Tiene la prioridad mas alta (0) porque
   es la que protege la maquina: si llega al mismo tiempo que otra, se
   atiende primero. */

/*
 * limit_IsPressed: true si PB0 esta en 1 (tocado o cable suelto).
 */
bool limit_IsPressed(void)
{
	return HAL_GPIO_ReadPin(LIMIT_PORT, LIMIT_PIN) == GPIO_PIN_SET;
}

/*
 * limit_TakeEvent: devuelve true una sola vez por cada vez que se toco.
 */
bool limit_TakeEvent(void)
{
	bool event = flag_limit;            /* Copiar el aviso */

	flag_limit = false;                 /* Limpiando bandera */
	return event;
}

/* ---- ISR y callback del EXTI0 ---- */

/*
 * EXTI0_IRQHandler: interrupcion de la linea 0 (PB0). Limpia la bandera y
 * llama al callback.
 */
void EXTI0_IRQHandler(void)
{
	if ((EXTI->PR & EXTI_PR_PR0) != 0U) {    /* Verificamos que sea la linea 0 */
		EXTI->PR |= EXTI_PR_PR0;             /* Limpiando bandera (se limpia escribiendo 1) */
		limit_Callback();
	}
}

/*
 * limit_Callback: si el motor iba subiendo, lo para ya; despues levanta la
 * bandera para que el loop se entere.
 */
static void limit_Callback(void)
{
	if (stepper_IsMovingUp()) {              /* Verificamos que estuviera subiendo */
		stepper_Stop();                      /* Parar en este mismo instante */
	}
	flag_limit = true;                       /* Levantar bandera */
}

/* Explicacion: el callback hace algo mas que levantar la bandera: para el
   motor. Si esperara al loop, el carro seguiria subiendo y empujando el
   final de carrera mientras el loop termina lo que esta haciendo (por
   ejemplo, mandar la imagen a la OLED tarda unos 25 ms). Solo se para si
   iba subiendo: al bajar el switch se suelta y puede rebotar, y esos
   rebotes no deben frenar el movimiento de bajada.
   La ISR se escribe con registros (sin HAL_GPIO_EXTI_IRQHandler) porque el
   callback de HAL de los EXTI ya lo usa el boton del encoder en encoder.c,
   y solo puede existir uno en todo el programa. */
