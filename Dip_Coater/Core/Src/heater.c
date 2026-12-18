/*
 * heater.c — control de temperatura del baño (calefactor en PA6 + DS18B20)
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: cada segundo compara la temperatura del baño (DS18B20) con el
 * objetivo y calcula cuanta potencia darle al calefactor (0 a 100 %) con un
 * control PI. La potencia sale como PWM por PA6 (pwm.c, TIM3 CH1 a 1 kHz)
 * hacia la compuerta del MOSFET IRL540N.
 *
 * Protecciones: si no hay objetivo, si el sensor deja de contestar o si el
 * baño pasa de 60 C, el calefactor se apaga. Ademas, en el circuito esta
 * el termostato KSD9700, que corta el cartucho a 60 C aunque el programa
 * falle.
 */
#include "stm32f4xx_hal.h"     /* Para HAL_GetTick() */
#include "heater.h"            /* Prototipos de este archivo */
#include "pwm.h"               /* Salida PWM en PA6 */
#include "ds18b20.h"           /* Temperatura del baño */

#define HEATER_PERIOD_MS   1000U   /* El control se calcula una vez por segundo */
#define HEATER_KP          20      /* % de potencia por cada grado de error (a 5 C o mas del objetivo da 100 %) */
#define HEATER_KI_DIV      1000    /* Integral: 1 % por cada 100 grados x segundo acumulados (el agua es lenta) */
#define HEATER_I_MAX       100000  /* Tope de la suma (en decimas x s): la integral no da mas de 100 % */
#define HEATER_BAND_X10    10      /* +-1,0 C se considera "llego" */
#define HEATER_MAX_DUTY    50      /* Tope de potencia al prender, en % (se cambia con "heat max <%>") */
#define HEATER_DUTY_LIMIT  60      /* Lo maximo que deja poner "heat max": a mas potencia el bloque pasa de 200 C */

/* Estado del calefactor (un valor por linea) */
typedef enum {
	HEATER_OFF,                /* Sin objetivo */
	HEATER_HEATING,            /* Controlando */
	HEATER_SENSOR_ERROR,       /* El DS18B20 no contesta: apagado */
	HEATER_OVERTEMP            /* Paso de 60 C: apagado */
} heater_state_t;

static heater_state_t heater_state = HEATER_OFF;
static int32_t heater_target_c = 0;        /* Objetivo en C (0 = apagado) */
static int32_t heater_integral = 0;        /* Suma de errores (decimas x s) */
static uint32_t heater_duty = 0U;          /* Potencia actual en % */
static uint32_t heater_last_tick = 0U;     /* Ultimo calculo (ms) */
static bool heater_started = false;        /* true cuando ya se llamo heater_Init() */
static int32_t heater_max_duty = HEATER_MAX_DUTY;   /* Tope de potencia actual en % */

/* cabeceras (prototipos) de funciones privadas */
static void heater_Apply(uint32_t duty);

/*
 * heater_Init: prende el PWM de PA6 en 0 % y deja el calefactor apagado.
 */
void heater_Init(void)
{
	pwm_Init();                         /* TIM3 CH1 en PA6, 0 % */
	heater_target_c = 0;
	heater_integral = 0;
	heater_state = HEATER_OFF;
	heater_Apply(0U);
	heater_last_tick = HAL_GetTick();
	heater_started = true;
}

/*
 * heater_Task: se llama sin parar desde el loop. Cada segundo revisa las
 * protecciones y calcula la potencia nueva.
 */
void heater_Task(void)
{
	int32_t error_x10;                  /* Objetivo - temperatura, en decimas */
	int32_t duty;                       /* Potencia calculada en % */
	int32_t temp_x10 = ds18b20_GetTempX10();

	if ((HAL_GetTick() - heater_last_tick) < HEATER_PERIOD_MS) {
		return;                                                 /* Todavia no toca */
	}
	heater_last_tick = HAL_GetTick();

	if (heater_target_c == 0) {                                 /* Sin objetivo */
		heater_state = HEATER_OFF;
	} else if (!ds18b20_IsOk()) {                               /* Sensor sin medida reciente */
		heater_state = HEATER_SENSOR_ERROR;
	} else if (temp_x10 >= (HEATER_MAX_C * 10)) {               /* Muy caliente */
		heater_state = HEATER_OVERTEMP;
	} else {
		heater_state = HEATER_HEATING;
	}
	if (heater_state != HEATER_HEATING) {
		heater_integral = 0;                                    /* Empezar de cero la proxima vez */
		heater_Apply(0U);                                       /* Apagado */
		return;
	}

	error_x10 = (heater_target_c * 10) - temp_x10;             /* Cuanto falta, en decimas */
	duty = ((HEATER_KP * error_x10) / 10) + (heater_integral / HEATER_KI_DIV);   /* P + I */
	if ((duty > 0) && (duty < heater_max_duty)) {
		heater_integral += error_x10;                           /* Solo se acumula si no esta saturado */
	}
	heater_integral = (heater_integral > HEATER_I_MAX) ? HEATER_I_MAX : heater_integral;
	heater_integral = (heater_integral < -HEATER_I_MAX) ? -HEATER_I_MAX : heater_integral;
	duty = (duty < 0) ? 0 : ((duty > heater_max_duty) ? heater_max_duty : duty);   /* Potencia entre 0 y el tope */
	heater_Apply((uint32_t)duty);
}

/* Explicacion: es un control PI. La parte P da potencia proporcional a lo
   que falta: con 20 % por grado, a 5 C o mas del objetivo da 100 %, a 2 C da 40 % y cerca del
   objetivo casi nada. Solo con P el baño se quedaria un poco por debajo,
   porque para mantener la temperatura hace falta algo de potencia aunque
   el error sea 0. La parte I suma el error cada segundo y va subiendo la
   potencia hasta que el baño llega justo al objetivo. Si la potencia ya
   esta en 0 o en el tope, no se sigue sumando ("anti-windup"): si no, la
   suma creceria mientras el baño se calienta y despues se pasaria mucho.
   La integral es lenta a proposito (con 3 C de error sube unos 2 % por
   minuto): el agua tarda minutos en calentarse, y una integral rapida
   (la primera prueba subia 20 % por minuto) llega al objetivo con la suma
   muy alta y el baño se pasa varios grados.
   Todo en enteros, con la temperatura en decimas para no usar float.
   La potencia nunca pasa de un tope (50 % al prender, maximo 60 % con
   "heat max"). El cartucho esta dentro de un bloque que pasa el calor a la
   placa, y la placa al agua. Si se le da mucha potencia, el calor no
   alcanza a salir del bloque y este se recalienta: a 100 % el bloque paso
   de 200 C (se le quemo la pintura) mientras el agua iba en 50 C. El
   termostato esta en la placa, asi que no ve la temperatura del bloque;
   por eso el tope es la proteccion del bloque. */

/*
 * heater_SetMaxDuty: cambia el tope de potencia (10 a 60 %).
 */
bool heater_SetMaxDuty(int32_t percent)
{
	if ((percent < 10) || (percent > HEATER_DUTY_LIMIT)) {   /* Verificamos el rango */
		return false;
	}
	heater_max_duty = percent;
	heater_integral = 0;                        /* La suma vieja era para otro tope */
	return true;
}

/*
 * heater_GetMaxDuty: tope de potencia actual en %.
 */
int32_t heater_GetMaxDuty(void)
{
	return heater_max_duty;
}

/*
 * heater_IsStarted: true si la etapa arranco el calefactor.
 */
bool heater_IsStarted(void)
{
	return heater_started;
}

/*
 * heater_SetTarget: cambia el objetivo (0 apaga). Acepta 0 o de 20 a 60 C.
 */
bool heater_SetTarget(int32_t celsius)
{
	if ((celsius != 0) && ((celsius < 20) || (celsius > HEATER_MAX_C))) {   /* Verificamos el rango */
		return false;
	}
	heater_target_c = celsius;
	heater_integral = 0;                /* Objetivo nuevo: la suma empieza de cero */
	if (celsius == 0) {
		heater_state = HEATER_OFF;
		heater_Apply(0U);               /* Apagar enseguida, sin esperar el segundo */
	}
	return true;
}

/*
 * heater_GetTarget: objetivo actual (0 = apagado).
 */
int32_t heater_GetTarget(void)
{
	return heater_target_c;
}

/*
 * heater_GetDuty: potencia actual en %.
 */
uint32_t heater_GetDuty(void)
{
	return heater_duty;
}

/*
 * heater_IsAtTarget: true si hay objetivo, el sensor esta bien y el baño
 * esta a +-1 C.
 */
bool heater_IsAtTarget(void)
{
	int32_t diff = ds18b20_GetTempX10() - (heater_target_c * 10);   /* Diferencia en decimas */

	if ((heater_target_c == 0) || !ds18b20_IsOk()) {
		return false;
	}
	return (diff <= HEATER_BAND_X10) && (diff >= -HEATER_BAND_X10);
}

/*
 * heater_GetStateText: estado en palabras para la pantalla y el PC.
 */
const char *heater_GetStateText(void)
{
	switch (heater_state) {
	case HEATER_HEATING:      return "heating";
	case HEATER_SENSOR_ERROR: return "sensor error";
	case HEATER_OVERTEMP:     return "overtemp";
	case HEATER_OFF:
	default:                  return "off";
	}
}

/*
 * heater_Apply: pone la potencia en el PWM y la recuerda.
 */
static void heater_Apply(uint32_t duty)
{
	heater_duty = duty;
	(void)pwm_SetDuty(duty);            /* CCR1 del TIM3 = duty % del ARR */
}
