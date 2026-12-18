/*
 * aht20.c — sensor de ambiente AHT20 (temperatura y humedad) por I2C1
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: cada segundo le pide una medida al AHT20, espera a que la tenga
 * lista (unos 80 ms) y la lee. Todo se hace sin esperar dentro de una
 * funcion: aht20_Task() se llama en el loop y mira con HAL_GetTick() si ya
 * paso el tiempo de cada paso.
 *
 * Hardware: modulo AHT20 a 3,3 V en el bus I2C1 (PB8 = SCL, PB9 = SDA),
 * direccion 0x38. Comparte el bus con la OLED (0x3C).
 */
#include "stm32f4xx_hal.h"     /* Para HAL_GetTick() */
#include "aht20.h"             /* Prototipos de este archivo */
#include "i2c1.h"              /* Para hablar por el bus I2C1 */

#define AHT20_ADDRESS       0x38U  /* Direccion I2C del AHT20 (7 bits) */
#define AHT20_CMD_STATUS    0x71U  /* Comando: leer el byte de estado */
#define AHT20_CMD_INIT      0xBEU  /* Comando: cargar la calibracion */
#define AHT20_CMD_MEASURE   0xACU  /* Comando: empezar una medida */
#define AHT20_STATUS_BUSY   0x80U  /* Bit 7 del estado: midiendo */
#define AHT20_STATUS_CAL    0x08U  /* Bit 3 del estado: calibrado */
#define AHT20_POWERUP_MS    100U   /* Espera despues de prender (la hoja de datos pide 40 ms) */
#define AHT20_INIT_MS       10U    /* Espera despues de cargar la calibracion */
#define AHT20_MEASURE_MS    80U    /* Lo que tarda una medida */
#define AHT20_PERIOD_MS     1000U  /* Una medida cada segundo */
#define AHT20_RETRY_MS      2000U  /* Si no contesta, reintentar cada 2 s */
#define AHT20_FULL_SCALE    1048576U   /* 2^20: el valor crudo tiene 20 bits */

/* Pasos de la maquina de estados (un valor por linea) */
typedef enum {
	AHT20_STATE_POWERUP,           /* Esperando a que el sensor arranque */
	AHT20_STATE_CHECK,             /* Revisar si esta calibrado */
	AHT20_STATE_INIT_WAIT,         /* Esperando despues de cargar la calibracion */
	AHT20_STATE_IDLE,              /* Esperando la siguiente medida */
	AHT20_STATE_MEASURING,         /* Midiendo: esperar 80 ms */
	AHT20_STATE_ERROR              /* No contesto: se reintenta cada 2 s */
} aht20_state_t;

static aht20_state_t aht20_state = AHT20_STATE_POWERUP;   /* Paso actual */
static uint32_t aht20_step_tick = 0U;                     /* Cuando empezo el paso actual (ms) */
static bool aht20_started = false;                        /* true cuando ya se llamo aht20_Init() */
static bool aht20_has_data = false;                       /* true cuando ya hay una medida buena */
static int32_t aht20_temp_x10 = 0;                        /* Temperatura en decimas de grado */
static uint32_t aht20_hum_x10 = 0U;                       /* Humedad en decimas de % */

/* cabeceras (prototipos) de funciones privadas */
static bool aht20_StartMeasure(void);
static bool aht20_ReadMeasure(void);

/*
 * aht20_Init: deja la maquina de estados en el primer paso. El sensor se
 * revisa despues, en aht20_Task(), cuando ya paso el tiempo de arranque.
 */
void aht20_Init(void)
{
	aht20_state = AHT20_STATE_POWERUP;  /* Empezar esperando el arranque */
	aht20_step_tick = HAL_GetTick();    /* Desde ahora se cuenta el tiempo */
	aht20_started = true;               /* El modulo ya esta en uso */
}

/*
 * aht20_Task: se llama sin parar desde el loop. Mira en que paso esta y si
 * ya paso su tiempo; si no, sale enseguida.
 */
void aht20_Task(void)
{
	uint32_t now = HAL_GetTick();       /* Tiempo actual en ms */
	uint32_t elapsed = now - aht20_step_tick;   /* Tiempo que lleva el paso actual */
	uint8_t status = 0U;                /* Byte de estado del sensor */
	uint8_t init_args[2] = {0x08U, 0x00U};      /* Datos del comando de calibracion */

	switch (aht20_state) {
	case AHT20_STATE_POWERUP:                                   /* Esperar el arranque */
		if (elapsed >= AHT20_POWERUP_MS) {
			aht20_state = AHT20_STATE_CHECK;                    /* Ya arranco: revisar calibracion */
		}
		break;
	case AHT20_STATE_CHECK:                                     /* Revisar si esta calibrado */
		if (!i2c1_Read(AHT20_ADDRESS, AHT20_CMD_STATUS, &status, 1U)) {
			aht20_step_tick = now;
			aht20_state = AHT20_STATE_ERROR;                    /* No contesto: cable o direccion */
		} else if ((status & AHT20_STATUS_CAL) == 0U) {         /* Verificamos el bit de calibrado */
			(void)i2c1_Write(AHT20_ADDRESS, AHT20_CMD_INIT, init_args, 2U);   /* Cargar la calibracion */
			aht20_step_tick = now;
			aht20_state = AHT20_STATE_INIT_WAIT;
		} else {
			aht20_step_tick = now - AHT20_PERIOD_MS;            /* Medir de una vez */
			aht20_state = AHT20_STATE_IDLE;
		}
		break;
	case AHT20_STATE_INIT_WAIT:                                 /* Esperar la calibracion */
		if (elapsed >= AHT20_INIT_MS) {
			aht20_state = AHT20_STATE_CHECK;                    /* Volver a revisar */
		}
		break;
	case AHT20_STATE_IDLE:                                      /* Esperar el segundo */
		if (elapsed >= AHT20_PERIOD_MS) {
			aht20_step_tick = now;
			aht20_state = aht20_StartMeasure() ? AHT20_STATE_MEASURING : AHT20_STATE_ERROR;   /* Si falla, se reintenta */
		}
		break;
	case AHT20_STATE_MEASURING:                                 /* Esperar los 80 ms */
		if (elapsed >= AHT20_MEASURE_MS) {
			if (aht20_ReadMeasure()) {
				aht20_state = AHT20_STATE_IDLE;                 /* Medida lista: esperar la siguiente */
			} else if (elapsed > (4U * AHT20_MEASURE_MS)) {
				aht20_step_tick = now;
				aht20_state = AHT20_STATE_ERROR;                /* Nunca termino: algo anda mal */
			}
		}
		break;
	case AHT20_STATE_ERROR:                                     /* No contesto */
		if (elapsed >= AHT20_RETRY_MS) {
			aht20_step_tick = now;
			aht20_state = AHT20_STATE_CHECK;                    /* Volver a intentar */
		}
		break;
	default:
		aht20_state = AHT20_STATE_ERROR;                        /* No deberia pasar */
		break;
	}
}

/* Explicacion: el AHT20 tarda unos 80 ms en medir. Si se esperara con
   HAL_Delay(), la consola y la pantalla se congelarian ese tiempo. Por eso
   se usa una maquina de estados: cada vez que pasa el loop se mira si ya se
   cumplio el tiempo del paso actual con HAL_GetTick(); si no, se sale
   enseguida y el micro sigue con lo demas. La resta now - aht20_step_tick
   funciona aunque el contador de ms de la vuelta (cada 49 dias). */

/*
 * aht20_IsStarted: true si la etapa arranco el sensor.
 */
bool aht20_IsStarted(void)
{
	return aht20_started;
}

/*
 * aht20_IsOk: false si el sensor no contesto (se quedo en error).
 */
bool aht20_IsOk(void)
{
	return aht20_state != AHT20_STATE_ERROR;
}

/*
 * aht20_HasData: true cuando ya hay por lo menos una medida buena.
 */
bool aht20_HasData(void)
{
	return aht20_has_data;
}

/*
 * aht20_GetTempX10: ultima temperatura en decimas de grado (253 = 25,3 C).
 */
int32_t aht20_GetTempX10(void)
{
	return aht20_temp_x10;
}

/*
 * aht20_GetHumX10: ultima humedad en decimas de % (456 = 45,6 %).
 */
uint32_t aht20_GetHumX10(void)
{
	return aht20_hum_x10;
}

/*
 * aht20_StartMeasure: manda el comando de medir (0xAC 0x33 0x00).
 */
static bool aht20_StartMeasure(void)
{
	uint8_t args[2] = {0x33U, 0x00U};   /* Datos fijos del comando de medir */

	return i2c1_Write(AHT20_ADDRESS, AHT20_CMD_MEASURE, args, 2U);   /* true si contesto */
}

/*
 * aht20_ReadMeasure: lee los 6 bytes de la medida y los pasa a grados y %.
 * Devuelve false si no contesto o si todavia estaba midiendo.
 */
static bool aht20_ReadMeasure(void)
{
	uint8_t raw[6] = {0U};              /* Estado + 5 bytes de datos */
	uint32_t hum_raw;                   /* Humedad cruda (20 bits) */
	uint32_t temp_raw;                  /* Temperatura cruda (20 bits) */

	if (!i2c1_Receive(AHT20_ADDRESS, raw, 6U)) {               /* Leer la medida */
		return false;                                           /* No contesto */
	}
	if ((raw[0] & AHT20_STATUS_BUSY) != 0U) {                   /* Verificamos que ya termino */
		return false;                                           /* Sigue midiendo: probar despues */
	}
	hum_raw  = ((uint32_t)raw[1] << 12) | ((uint32_t)raw[2] << 4) | ((uint32_t)raw[3] >> 4);   /* Juntar los 20 bits */
	temp_raw = (((uint32_t)raw[3] & 0x0FU) << 16) | ((uint32_t)raw[4] << 8) | (uint32_t)raw[5]; /* Juntar los 20 bits */

	aht20_hum_x10  = (hum_raw * 1000U) / AHT20_FULL_SCALE;                     /* 0..1000 = 0..100,0 % */
	aht20_temp_x10 = (int32_t)((temp_raw * 2000U) / AHT20_FULL_SCALE) - 500;   /* -500..1500 = -50..150,0 C */
	aht20_has_data = true;                                                     /* Ya hay medida */
	return true;
}

/* Explicacion: el AHT20 entrega humedad y temperatura como numeros de 20
   bits cada uno, repartidos en 5 bytes (el byte 3 tiene la mitad de cada
   uno). La hoja de datos da las formulas: humedad = crudo / 2^20 x 100 % y
   temperatura = crudo / 2^20 x 200 - 50 C. Para no usar float se trabaja en
   decimas: se multiplica por 1000 o 2000 antes de dividir, y el numero mas
   grande (1048575 x 2000) todavia cabe en 32 bits. */

/* Que pasaria si...
   1. Si ningun modulo del bus trae resistencias pull-up, las lineas no
      suben a 1 y el comando "i2c" no encuentra nada.
   2. Si no se revisa el bit 7 (midiendo) y se lee antes de los 80 ms, la
      medida sale con los datos viejos o mezclados. */
