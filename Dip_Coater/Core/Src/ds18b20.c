/*
 * ds18b20.c — sensor de temperatura del baño DS18B20 por 1-Wire (PA4)
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: cada segundo le pide una medida al DS18B20, espera 750 ms (lo
 * que tarda con 12 bits) y la lee. Todo sin HAL_Delay(): ds18b20_Task() se
 * llama en el loop y mira con HAL_GetTick() si ya toca el siguiente paso.
 *
 * Hardware: sonda DS18B20 a 3,3 V. Rojo a 3V3, negro a GND, amarillo (DATA)
 * a PA4, con una resistencia de 4,7 kOhm entre DATA y 3V3 (pull-up).
 *
 * El bus 1-Wire usa un solo cable para hablar en los dos sentidos. Todos
 * solo pueden bajar la linea a 0 (colector abierto, como el I2C) y la
 * pull-up la sube. Cada bit es una "ranura" de unos 60 us, asi que hace
 * falta un reloj de microsegundos: el TIM11 contando a 1 MHz.
 */
#include "stm32f4xx_hal.h"     /* Librerias HAL */
#include "ds18b20.h"           /* Prototipos de este archivo */
#include "system.h"            /* Para Error_Handler() */

#define OW_PORT            GPIOA       /* Puerto del DATA */
#define OW_PIN             GPIO_PIN_4  /* PA4 */
#define US_TIM             TIM11       /* Timer usado como reloj de microsegundos */
#define DS_CMD_SKIP_ROM    0xCCU       /* Hablarle al unico sensor del bus */
#define DS_CMD_CONVERT     0x44U       /* Empezar una medida */
#define DS_CMD_READ        0xBEU       /* Leer la memoria (scratchpad, 9 bytes) */
#define DS_CONVERT_MS      750U        /* Lo que tarda una medida de 12 bits */
#define DS_PERIOD_MS       1000U       /* Una medida cada segundo */
#define DS_VALID_MS        3000U       /* Una medida vale por 3 s; despues se toma como error */

/* Pasos de la maquina de estados (un valor por linea) */
typedef enum {
	DS_STATE_IDLE,             /* Esperando para pedir la siguiente medida */
	DS_STATE_CONVERTING        /* Midiendo: esperar 750 ms */
} ds_state_t;

static TIM_HandleTypeDef htim_us;          /* Handle del TIM11 (static: solo este archivo lo usa) */
static ds_state_t ds_state = DS_STATE_IDLE;
static uint32_t ds_step_tick = 0U;         /* Cuando empezo el paso actual (ms) */
static uint32_t ds_last_ok_tick = 0U;      /* Ultima medida buena (ms) */
static bool ds_has_data = false;           /* true si ya hubo al menos una medida buena */
static bool ds_started = false;            /* true cuando ya se llamo ds18b20_Init() */
static int32_t ds_temp_x10 = 0;            /* Ultima temperatura en decimas */

/* cabeceras (prototipos) de funciones privadas */
static void ds_DelayUs(uint32_t us);
static bool ds_Reset(void);
static void ds_WriteBit(bool bit);
static bool ds_ReadBit(void);
static void ds_WriteByte(uint8_t value);
static uint8_t ds_ReadByte(void);
static uint8_t ds_Crc8(const uint8_t *data, uint32_t length);
static bool ds_ReadTemp(void);

/*
 * ds18b20_Init: PA4 como salida de colector abierto (suelta, en 1) y el
 * TIM11 contando a 1 MHz como reloj de microsegundos.
 */
void ds18b20_Init(void)
{
	GPIO_InitTypeDef gpio = {0};             /* Estructura del pin, limpia en 0 */

	__HAL_RCC_GPIOA_CLK_ENABLE();            /* Activar señal reloj de GPIOA */
	__HAL_RCC_TIM11_CLK_ENABLE();            /* Activar señal reloj de TIM11 */

	HAL_GPIO_WritePin(OW_PORT, OW_PIN, GPIO_PIN_SET);   /* Linea suelta (la sube la pull-up) */
	gpio.Pin   = OW_PIN;                     /* Pin 4 */
	gpio.Mode  = GPIO_MODE_OUTPUT_OD;        /* Colector abierto: solo puede bajar la linea */
	gpio.Pull  = GPIO_NOPULL;                /* La pull-up es la de 4,7 kOhm externa */
	gpio.Speed = GPIO_SPEED_FREQ_LOW;
	HAL_GPIO_Init(OW_PORT, &gpio);           /* Aplicar la configuracion */

	htim_us.Instance           = US_TIM;                       /* Timer que se usa: TIM11 */
	htim_us.Init.Prescaler     = (HAL_RCC_GetPCLK2Freq() / 1000000U) - 1U;   /* PSC: que cuente cada 1 us (APB2 sin dividir) */
	htim_us.Init.CounterMode   = TIM_COUNTERMODE_UP;
	htim_us.Init.Period        = 0xFFFFU;                      /* ARR: todo el rango de 16 bits */
	htim_us.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
	if (HAL_TIM_Base_Init(&htim_us) != HAL_OK) {               /* Verificamos que se configuro bien */
		Error_Handler();                                       /* Si falla, el micro se queda trabado */
	}
	if (HAL_TIM_Base_Start(&htim_us) != HAL_OK) {              /* Prender el contador (sin interrupcion) */
		Error_Handler();
	}

	ds_state = DS_STATE_IDLE;
	ds_step_tick = HAL_GetTick() - DS_PERIOD_MS;               /* Medir de una vez */
	ds_started = true;
}

/* Explicacion: con GPIO_MODE_OUTPUT_OD, escribir 0 baja la linea y escribir
   1 la "suelta" (el pin queda flotando y la resistencia de 4,7 kOhm la
   sube). Asi el sensor tambien puede bajarla cuando responde, y el micro
   la lee con el IDR aunque el pin sea salida. El TIM11 solo cuenta: no
   tiene interrupcion ni pin; se lee su CNT para medir microsegundos. */

/*
 * ds18b20_Task: se llama sin parar desde el loop. Pide la medida, espera
 * 750 ms y la lee; despues espera el resto del segundo.
 */
void ds18b20_Task(void)
{
	uint32_t now = HAL_GetTick();       /* Tiempo actual en ms */

	switch (ds_state) {
	case DS_STATE_IDLE:                                         /* Esperar el segundo */
		if ((now - ds_step_tick) >= DS_PERIOD_MS) {
			ds_step_tick = now;
			if (ds_Reset()) {                                   /* Verificamos que el sensor conteste */
				ds_WriteByte(DS_CMD_SKIP_ROM);                  /* Un solo sensor en el bus */
				ds_WriteByte(DS_CMD_CONVERT);                   /* Empezar a medir */
				ds_state = DS_STATE_CONVERTING;
			}
		}
		break;
	case DS_STATE_CONVERTING:                                   /* Esperar los 750 ms */
		if ((now - ds_step_tick) >= DS_CONVERT_MS) {
			if (ds_ReadTemp()) {
				ds_last_ok_tick = now;                          /* Medida buena */
				ds_has_data = true;
			}
			ds_state = DS_STATE_IDLE;                           /* Siguiente medida al cumplir el segundo */
		}
		break;
	default:
		ds_state = DS_STATE_IDLE;                               /* No deberia pasar */
		break;
	}
}

/*
 * ds18b20_IsStarted: true si la etapa arranco el sensor.
 */
bool ds18b20_IsStarted(void)
{
	return ds_started;
}

/*
 * ds18b20_IsOk: true si hay una medida buena de los ultimos 3 s. Si el
 * sensor se desconecta, a los 3 s pasa a false (y el calefactor se apaga).
 */
bool ds18b20_IsOk(void)
{
	return ds_has_data && ((HAL_GetTick() - ds_last_ok_tick) < DS_VALID_MS);
}

/*
 * ds18b20_GetTempX10: ultima temperatura buena en decimas (253 = 25,3 C).
 */
int32_t ds18b20_GetTempX10(void)
{
	return ds_temp_x10;
}

/* ---- 1-Wire (funciones privadas) ---- */

/*
 * ds_DelayUs: espera 'us' microsegundos mirando el contador del TIM11.
 */
static void ds_DelayUs(uint32_t us)
{
	uint16_t start = (uint16_t)US_TIM->CNT;            /* Cuenta al empezar */

	while ((uint16_t)((uint16_t)US_TIM->CNT - start) < us) {
		/* Esperar: maximo 'us' microsegundos (us < 65536) */
	}
}

/* Explicacion: la resta se hace en 16 bits sin signo, asi funciona aunque
   el contador de la vuelta (de 65535 a 0) en medio de la espera. Estas
   esperas son de microsegundos, no de milisegundos: se permiten porque son
   mas cortas que cualquier otra cosa del loop. */

/*
 * ds_Reset: pulso de reset (480 us en 0) y revisa si el sensor responde
 * con su pulso de presencia. Devuelve true si hay sensor.
 */
static bool ds_Reset(void)
{
	bool present;                                       /* true si el sensor respondio */

	HAL_GPIO_WritePin(OW_PORT, OW_PIN, GPIO_PIN_RESET); /* Bajar la linea */
	ds_DelayUs(480U);                                   /* Reset: minimo 480 us */
	__disable_irq();                                    /* Tiempo exacto desde aqui */
	HAL_GPIO_WritePin(OW_PORT, OW_PIN, GPIO_PIN_SET);   /* Soltar */
	ds_DelayUs(70U);                                    /* El sensor responde entre 15 y 60 us despues, por 60-240 us */
	present = (HAL_GPIO_ReadPin(OW_PORT, OW_PIN) == GPIO_PIN_RESET);   /* Si esta en 0, hay sensor */
	__enable_irq();
	ds_DelayUs(410U);                                   /* Terminar la ventana del reset */
	return present;
}

/*
 * ds_WriteBit: manda un bit. Un 1 es un pulso corto en 0 (6 us); un 0 es
 * un pulso largo (60 us).
 */
static void ds_WriteBit(bool bit)
{
	__disable_irq();                                    /* Que nada alargue el pulso */
	HAL_GPIO_WritePin(OW_PORT, OW_PIN, GPIO_PIN_RESET); /* Empieza la ranura */
	ds_DelayUs(bit ? 6U : 60U);                         /* Corto = 1, largo = 0 */
	HAL_GPIO_WritePin(OW_PORT, OW_PIN, GPIO_PIN_SET);   /* Soltar */
	ds_DelayUs(bit ? 64U : 10U);                        /* Completar la ranura */
	__enable_irq();
}

/*
 * ds_ReadBit: lee un bit. El micro baja la linea 6 us y la suelta; si el
 * sensor la mantiene en 0 es un 0, si sube es un 1.
 */
static bool ds_ReadBit(void)
{
	bool bit;                                           /* Bit leido */

	__disable_irq();                                    /* El momento de leer tiene que ser exacto */
	HAL_GPIO_WritePin(OW_PORT, OW_PIN, GPIO_PIN_RESET); /* Empieza la ranura */
	ds_DelayUs(6U);
	HAL_GPIO_WritePin(OW_PORT, OW_PIN, GPIO_PIN_SET);   /* Soltar */
	ds_DelayUs(9U);                                     /* Leer antes de 15 us */
	bit = (HAL_GPIO_ReadPin(OW_PORT, OW_PIN) == GPIO_PIN_SET);
	__enable_irq();
	ds_DelayUs(55U);                                    /* Completar la ranura */
	return bit;
}

/* Explicacion: en el 1-Wire el reloj lo da el micro: cada bit empieza
   cuando el micro baja la linea, y lo que importa es cuanto dura en 0. Por
   eso durante cada ranura se apagan las interrupciones (menos de 70 us): si
   llegara la del motor o la de la UART en medio, el pulso se alargaria y el
   sensor entenderia otro bit. Lo peor que pasa es que un paso del motor
   sale unos microsegundos tarde, y eso no se nota. */

/*
 * ds_WriteByte: manda un byte, empezando por el bit menos significativo.
 */
static void ds_WriteByte(uint8_t value)
{
	for (uint32_t i = 0U; i < 8U; i++) {
		ds_WriteBit(((value >> i) & 1U) != 0U);        /* Bit i */
	}
}

/*
 * ds_ReadByte: lee un byte, empezando por el bit menos significativo.
 */
static uint8_t ds_ReadByte(void)
{
	uint8_t value = 0U;                 /* Byte que se va armando */

	for (uint32_t i = 0U; i < 8U; i++) {
		if (ds_ReadBit()) {
			value |= (uint8_t)(1U << i);                /* Poner el bit i */
		}
	}
	return value;
}

/*
 * ds_Crc8: calcula el CRC del 1-Wire (el que manda el sensor en el byte 9).
 */
static uint8_t ds_Crc8(const uint8_t *data, uint32_t length)
{
	uint8_t crc = 0U;                   /* CRC que se va calculando */

	for (uint32_t i = 0U; i < length; i++) {
		uint8_t byte = data[i];
		for (uint32_t b = 0U; b < 8U; b++) {
			uint8_t mix = (uint8_t)((crc ^ byte) & 0x01U);
			crc >>= 1;
			if (mix != 0U) {
				crc ^= 0x8CU;                           /* Polinomio del 1-Wire (X8 + X5 + X4 + 1) */
			}
			byte >>= 1;
		}
	}
	return crc;
}

/* Explicacion: el sensor manda 8 bytes de datos y un noveno que es un CRC
   calculado con esos 8. Aqui se calcula de nuevo: si no coincide, algun
   bit llego mal (ruido o cable flojo) y la medida se descarta. */

/*
 * ds_ReadTemp: lee los 9 bytes de la memoria, revisa el CRC y pasa la
 * temperatura a decimas. Devuelve false si algo fallo.
 */
static bool ds_ReadTemp(void)
{
	uint8_t data[9];                    /* Memoria del sensor (scratchpad) */
	int16_t raw;                        /* Temperatura cruda: 1/16 de grado por unidad */

	if (!ds_Reset()) {                  /* Verificamos que siga conectado */
		return false;
	}
	ds_WriteByte(DS_CMD_SKIP_ROM);
	ds_WriteByte(DS_CMD_READ);          /* Pedir la memoria */
	for (uint32_t i = 0U; i < 9U; i++) {
		data[i] = ds_ReadByte();
	}
	if (ds_Crc8(data, 8U) != data[8]) { /* Verificamos el CRC */
		return false;                   /* Llego mal: no se usa */
	}
	raw = (int16_t)(((uint16_t)data[1] << 8) | data[0]);   /* Byte alto y bajo */
	ds_temp_x10 = ((int32_t)raw * 10) / 16;                 /* 1/16 de grado -> decimas */
	return true;
}

/* Explicacion: el DS18B20 entrega la temperatura en un numero de 16 bits
   con signo donde cada unidad es 1/16 de grado (0,0625 C). Por ejemplo
   25,5 C llega como 408 (408 / 16 = 25,5). Para no usar float se
   multiplica por 10 y se divide entre 16: 408 x 10 / 16 = 255 decimas. */
