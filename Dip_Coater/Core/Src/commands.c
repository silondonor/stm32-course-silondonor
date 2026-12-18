/*
 * commands.c — lo que hace cada comando
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: recibe un comando ya separado por el parser, lo ejecuta y arma
 * la respuesta. Aqui no hay nada del UART: solo se decide que hacer.
 * Comandos: help, info, i2c, amb, enc, page, recipe, motor, move, goto,
 * stop, zero, pos, set, run, home, limit, temp, heat, save. Con ellos se puede hacer por el PC todo lo que
 * se hace con el encoder. Si la etapa compilada no arranco el
 * modulo de un comando, el comando responde un error.
 */
#include <stdio.h>             /* Para snprintf(): armar la respuesta */
#include <stdlib.h>            /* Para strtol(): pasar texto a numero */
#include <string.h>            /* Para strcmp(): comparar palabras */
#include "stm32f4xx_hal.h"     /* Para HAL_GetTick() */
#include "commands.h"          /* Prototipos de este archivo */
#include "heartbeat.h"         /* Para leer la velocidad del LED */
#include "i2c1.h"              /* Para buscar dispositivos en el bus */
#include "oled.h"              /* Para los contadores de errores de la OLED */
#include "aht20.h"             /* Para leer temperatura y humedad */
#include "encoder.h"           /* Para leer el encoder */
#include "ui.h"                /* Para ver y cambiar la pantalla */
#include "recipe.h"            /* Para mostrar la receta */
#include "run.h"               /* Para mostrar el estado de la corrida */
#include "axis.h"              /* Para mover el eje */
#include "stepper.h"           /* Para habilitar o soltar el motor */
#include "limit.h"             /* Para leer el final de carrera */
#include "ds18b20.h"           /* Para la temperatura del baño */
#include "heater.h"            /* Para el calefactor */

#define MOVE_DEFAULT_UM_S  1000    /* Velocidad de move/goto si no se escribe: 1 mm/s */

#define I2C_FIRST_ADDRESS  0x08U   /* Primera direccion valida de 7 bits */
#define I2C_LAST_ADDRESS   0x77U   /* Ultima direccion valida de 7 bits */

/* Texto del comando "help", en español y con un ejemplo de cada comando */
static const char commands_help[] =
	"Comandos (Enter despues de cada uno):\r\n"
	" GENERAL\r\n"
	"  help            esta lista\r\n"
	"  status          todo el estado en una linea\r\n"
	"  info            tiempo prendida\r\n"
	"  page 1..4       ir a una pantalla (1 reposo, 2 receta, 3 mover, 4 corriendo)\r\n"
	"  i2c / amb / enc revisar OLED+AHT20 / ambiente / encoder\r\n"
	" EJE (motor)\r\n"
	"  home            buscar el final de carrera (hacer al prender)\r\n"
	"  move -5 1       mover 5 mm hacia abajo a 1 mm/s (+ sube, - baja)\r\n"
	"  goto -10 2      ir a -10 mm desde el cero a 2 mm/s\r\n"
	"  zero            el sustrato justo encima del liquido = 0\r\n"
	"  pos / limit     posicion / final de carrera\r\n"
	"  motor on|off    motor firme o suelto\r\n"
	"  stop            parar (si corre: sube al cero y apaga el calor)\r\n"
	" RECETA (set <nombre> <valor>, ver con recipe)\r\n"
	"  set vdown 1.5   velocidad de bajada (0.01-10 mm/s)\r\n"
	"  set vup 0.5     velocidad de subida (0.01-10 mm/s, define el espesor)\r\n"
	"  set depth 20    profundidad (mm)\r\n"
	"  set dip 30      tiempo sumergido (s)\r\n"
	"  set dry 60      tiempo de secado entre ciclos (s)\r\n"
	"  set cycles 3    numero de ciclos\r\n"
	"  set temp 40     temperatura del bano (0 = sin calentar, o 20-60)\r\n"
	"  save            guardar la receta (queda al apagar)\r\n"
	"  defaults        receta por defecto (save para que quede)\r\n"
	"  run             arrancar la corrida\r\n"
	" BANO (calefactor)\r\n"
	"  temp            temperatura, objetivo y potencia\r\n"
	"  heat 40 / off   calentar a 40 C / apagar\r\n"
	"  heat max 50     tope de potencia (10-60 %)";

/* cabeceras (prototipos) de funciones privadas */
static void commands_I2c(char *reply, size_t size);
static void commands_Amb(char *reply, size_t size);
static void commands_Enc(char *reply, size_t size);
static void commands_Page(const cmd_t *cmd, char *reply, size_t size);
static void commands_Recipe(char *reply, size_t size);
static void commands_Motor(const cmd_t *cmd, char *reply, size_t size);
static void commands_Move(const cmd_t *cmd, bool absolute, char *reply, size_t size);
static void commands_Pos(char *reply, size_t size);
static void commands_Set(const cmd_t *cmd, char *reply, size_t size);
static void commands_Run(char *reply, size_t size);
static void commands_Temp(char *reply, size_t size);
static void commands_Status(char *reply, size_t size);
static void commands_Heat(const cmd_t *cmd, char *reply, size_t size);
static bool commands_ParseFixed(const char *text, uint8_t decimals, int32_t *value);

/*
 * commands_Execute: mira que comando es y hace lo que corresponde.
 * La respuesta queda escrita en 'reply'.
 */
void commands_Execute(const cmd_t *cmd, char *reply, size_t size)
{
	if (cmd->too_many_args) {                                       /* Verificamos si sobran palabras */
		(void)snprintf(reply, size, "error: too many arguments");   /* Responder el error */
		return;                                                     /* No hacer nada mas */
	}
	switch (cmd->id) {                                              /* Segun el comando... */
	case CMD_HELP:                                                  /* "help": lista de comandos */
		(void)snprintf(reply, size, "%s", commands_help);
		break;
	case CMD_INFO:                                                  /* "info": tiempo prendida y velocidad del LED */
		(void)snprintf(reply, size, "uptime %lu ms, blink %lu ms",
				(unsigned long)HAL_GetTick(), (unsigned long)heartbeat_GetPeriod());
		break;
	case CMD_I2C:                                                   /* "i2c": buscar dispositivos */
		commands_I2c(reply, size);
		break;
	case CMD_AMB:                                                   /* "amb": temperatura y humedad */
		commands_Amb(reply, size);
		break;
	case CMD_ENC:                                                   /* "enc": encoder */
		commands_Enc(reply, size);
		break;
	case CMD_PAGE:                                                  /* "page": pantalla */
		commands_Page(cmd, reply, size);
		break;
	case CMD_RECIPE:                                                /* "recipe": receta */
		commands_Recipe(reply, size);
		break;
	case CMD_MOTOR:                                                 /* "motor": driver */
		commands_Motor(cmd, reply, size);
		break;
	case CMD_MOVE:                                                  /* "move": relativo */
		commands_Move(cmd, false, reply, size);
		break;
	case CMD_GOTO:                                                  /* "goto": absoluto */
		commands_Move(cmd, true, reply, size);
		break;
	case CMD_STOP:                                                  /* "stop": parar todo */
		if (axis_IsHoming()) {
			axis_Stop();                                            /* Cancelar el homing */
			(void)snprintf(reply, size, "ok: homing cancelled");
		} else if (run_IsBusy()) {
			run_Stop();                                             /* Corriendo: detener y sacar el sustrato al cero */
			(void)snprintf(reply, size, "ok: run stopped, going up to zero");
		} else {
			axis_Stop();                                            /* Quieto: parar el motor donde va */
			(void)snprintf(reply, size, "ok: stopped");
		}
		break;
	case CMD_ZERO:                                                  /* "zero": fijar cero */
		if (run_IsBusy() || axis_IsHoming()) {
			(void)snprintf(reply, size, "error: running, stop first");
		} else {
			axis_SetZero();
			(void)snprintf(reply, size, "ok: zero set here");
		}
		break;
	case CMD_POS:                                                   /* "pos": estado del eje */
		commands_Pos(reply, size);
		break;
	case CMD_SET:                                                   /* "set": receta */
		commands_Set(cmd, reply, size);
		break;
	case CMD_RUN:                                                   /* "run": corrida */
		commands_Run(reply, size);
		break;
	case CMD_HOME:                                                  /* "home": homing */
		if (run_IsBusy()) {
			(void)snprintf(reply, size, "error: running, stop first");
		} else if (!axis_StartHoming()) {
			(void)snprintf(reply, size, "error: already homing");
		} else {
			(void)snprintf(reply, size, "ok: homing (going up to the limit switch)");
		}
		break;
	case CMD_STATUS:                                                /* "status": resumen */
		commands_Status(reply, size);
		break;
	case CMD_DEFAULTS:                                              /* "defaults": receta por defecto */
		if (run_IsBusy()) {
			(void)snprintf(reply, size, "error: running, stop first");
		} else {
			recipe_Defaults();
			(void)snprintf(reply, size, "ok: default recipe (use save to keep it)");
		}
		break;
	case CMD_SAVE:                                                  /* "save": receta a la flash */
		if (run_IsBusy() || axis_IsMoving()) {
			(void)snprintf(reply, size, "error: busy, wait until stopped (saving stops the micro 1-2 s)");
		} else {
			(void)snprintf(reply, size, recipe_Save() ? "ok: recipe saved in flash" : "error: flash write failed");
		}
		break;
	case CMD_TEMP:                                                  /* "temp": baño */
		commands_Temp(reply, size);
		break;
	case CMD_HEAT:                                                  /* "heat": calefactor */
		commands_Heat(cmd, reply, size);
		break;
	case CMD_LIMIT:                                                 /* "limit": final de carrera */
		(void)snprintf(reply, size, "limit switch (PB0): %s",
				limit_IsPressed() ? "PRESSED (or loose wire)" : "free");
		break;
	case CMD_UNKNOWN:
	default:                                                        /* Palabra desconocida */
		(void)snprintf(reply, size, "error: unknown command '%s' (type help)", cmd->name);
		break;
	}
}

/* Explicacion: el programa esta dividido en tres partes: uart2.c recibe las
   letras, cmd_parser.c separa las palabras y commands.c decide que hacer
   con el comando. Para agregar un comando nuevo se tocan 4 partes: el enum
   en cmd_parser.h, la tabla en cmd_parser.c, el case con su funcion aqui y
   el texto de help. */

/*
 * commands_I2c: "i2c". Pregunta en cada direccion del bus si alguien
 * contesta y responde la lista (OLED = 0x3C, AHT20 = 0x38).
 */
static void commands_I2c(char *reply, size_t size)
{
	size_t used = 0U;                   /* Cuantas letras van en la respuesta */
	uint32_t found = 0U;                /* Cuantos dispositivos contestaron */
	int written;                        /* Letras que escribio snprintf() */
	bool scl_high;                      /* SCL en 1 */
	bool sda_high;                      /* SDA en 1 */

	if (!i2c1_IsStarted()) {                                        /* Verificamos que el bus este listo */
		(void)snprintf(reply, size, "error: i2c is not started in this stage");
		return;
	}
	if (!i2c1_LinesHigh(&scl_high, &sda_high)) {                    /* Verificamos que el bus este libre */
		(void)snprintf(reply, size, "i2c: bus stuck, SCL(PB8)=%d SDA(PB9)=%d (0 = no pull-up, loose wire or short to GND)",
				scl_high ? 1 : 0, sda_high ? 1 : 0);
		return;                                                     /* Problema de cables: no buscar */
	}
	written = snprintf(reply, size, "i2c:");                        /* Empezar la respuesta */
	used = (written > 0) ? (size_t)written : 0U;
	for (uint8_t address = I2C_FIRST_ADDRESS; address <= I2C_LAST_ADDRESS; address++) {   /* Cada direccion */
		if (i2c1_IsReady(address) && (used < size)) {               /* Verificamos si contesto */
			written = snprintf(&reply[used], size - used, " 0x%02X", address);   /* Agregarla a la lista */
			if ((written < 0) || ((size_t)written >= (size - used))) {
				break;                                              /* Ya no cabe: parar */
			}
			used += (size_t)written;
			found++;
		}
	}
	if (found == 0U) {                                              /* Verificamos si no hubo nadie */
		(void)snprintf(reply, size, "i2c: nothing found (check SCL PB8, SDA PB9, 3V3 and GND)");
	} else if (used < size) {
		(void)snprintf(&reply[used], size - used, " | oled errors %lu, recovered %lu",
				(unsigned long)oled_GetErrorCount(), (unsigned long)oled_GetRecoverCount());
	}
}

/* Explicacion: en el I2C el maestro manda una direccion y, si hay un
   dispositivo con esa direccion, responde con un ACK (baja SDA). Este
   comando prueba todas las direcciones de 0x08 a 0x77 y anota las que
   respondieron. Es la primera prueba cuando se conecta algo nuevo al bus:
   si no aparece, el problema es de cables, no del codigo. */

/*
 * commands_Amb: "amb". Responde la ultima temperatura y humedad del AHT20.
 */
static void commands_Amb(char *reply, size_t size)
{
	int32_t temp_x10 = aht20_GetTempX10();                          /* Temperatura en decimas */
	uint32_t hum_x10 = aht20_GetHumX10();                           /* Humedad en decimas */
	uint32_t temp_abs = (uint32_t)((temp_x10 < 0) ? -temp_x10 : temp_x10);   /* Sin signo para separar la decima */

	if (!aht20_IsStarted()) {                                       /* Verificamos que la etapa use el sensor */
		(void)snprintf(reply, size, "error: amb is not started in this stage");
	} else if (!aht20_IsOk()) {                                     /* Verificamos que haya contestado */
		(void)snprintf(reply, size, "error: AHT20 not answering at 0x38 (try i2c)");
	} else if (!aht20_HasData()) {                                  /* Verificamos que ya haya medida */
		(void)snprintf(reply, size, "amb: waiting for first reading");
	} else {
		(void)snprintf(reply, size, "amb: T %s%lu.%lu C, RH %lu.%lu %%",
				(temp_x10 < 0) ? "-" : "",
				(unsigned long)(temp_abs / 10U), (unsigned long)(temp_abs % 10U),
				(unsigned long)(hum_x10 / 10U), (unsigned long)(hum_x10 % 10U));
	}
}

/*
 * commands_Enc: "enc". Responde la posicion del encoder y las presiones.
 */
static void commands_Enc(char *reply, size_t size)
{
	if (!encoder_IsStarted()) {                                     /* Verificamos que la etapa use el encoder */
		(void)snprintf(reply, size, "error: enc is not started in this stage");
	} else {
		(void)snprintf(reply, size, "enc: position %ld, presses %lu",
				(long)encoder_GetPosition(), (unsigned long)encoder_GetPresses());
	}
}

/*
 * commands_Page: "page" dice la pantalla actual; "page <1..4>" la cambia.
 * Sirve para probar las pantallas aunque el encoder no este conectado.
 */
static void commands_Page(const cmd_t *cmd, char *reply, size_t size)
{
	char *end = NULL;                   /* strtol() deja aqui hasta donde pudo leer */
	long page;                          /* Numero que escribieron */

	if (!ui_IsStarted()) {                                          /* Verificamos que la etapa use pantallas */
		(void)snprintf(reply, size, "error: page is not started in this stage");
		return;
	}
	if (cmd->argc == 0U) {                                          /* Sin numero: solo mostrar */
		(void)snprintf(reply, size, "page %u: %s", (unsigned)ui_GetPage() + 1U, ui_GetPageName());
		return;
	}
	page = strtol(cmd->argv[0], &end, 10);                          /* Pasar el texto a numero */
	if ((end == cmd->argv[0]) || (*end != '\0') || (page < 1L) ||
	    !ui_SetPage((uint32_t)(page - 1L))) {                       /* Verificamos que sea 1..4 */
		(void)snprintf(reply, size, "usage: page [1..%u]", (unsigned)UI_PAGE_COUNT);
	} else {
		(void)snprintf(reply, size, "ok: page %ld (%s)", page, ui_GetPageName());
	}
}

/*
 * commands_Recipe: "recipe". Responde la receta en una linea y el estado.
 */
static void commands_Recipe(char *reply, size_t size)
{
	size_t used = 0U;                   /* Cuantas letras van en la respuesta */
	char value[16];                     /* Valor de un parametro */
	int written;                        /* Letras que escribio snprintf() */

	for (uint8_t i = 0U; i < (uint8_t)RECIPE_PARAM_COUNT; i++) {   /* Cada parametro */
		recipe_Format((recipe_param_t)i, value, sizeof value);
		written = snprintf(&reply[used], size - used, "%s=%s, ",
				recipe_GetName((recipe_param_t)i), value);
		if ((written < 0) || ((size_t)written >= (size - used))) {
			return;                                                 /* Ya no cabe: lo que alcanzo queda */
		}
		used += (size_t)written;
	}
	(void)snprintf(&reply[used], size - used, "state %s, cycle %lu",
			run_GetStateName(), (unsigned long)run_GetCycle());
}

/*
 * commands_Motor: "motor" dice si el driver esta habilitado; "motor on" lo
 * habilita (motor firme) y "motor off" lo suelta (se puede girar a mano).
 */
static void commands_Motor(const cmd_t *cmd, char *reply, size_t size)
{
	if (cmd->argc == 0U) {                                          /* Sin palabra: solo mostrar */
		(void)snprintf(reply, size, "motor %s", stepper_IsEnabled() ? "on" : "off");
	} else if (strcmp(cmd->argv[0], "on") == 0) {
		stepper_Enable(true);                                       /* ENABLE (PB5) en 0 */
		(void)snprintf(reply, size, "ok: motor on");
	} else if (strcmp(cmd->argv[0], "off") == 0) {
		run_Stop();                                                 /* Sin motor no hay corrida */
		stepper_Enable(false);                                      /* ENABLE (PB5) en 1 */
		(void)snprintf(reply, size, "ok: motor off (free)");
	} else {
		(void)snprintf(reply, size, "usage: motor [on|off]");
	}
}

/*
 * commands_Move: "move <mm> [mm/s]" mueve relativo a donde esta;
 * "goto <mm> [mm/s]" va a una posicion medida desde el cero. Los mm
 * aceptan hasta 2 decimales (por ejemplo "move -2.5" o "goto 10 0.5").
 */
static void commands_Move(const cmd_t *cmd, bool absolute, char *reply, size_t size)
{
	int32_t mm_x100;                    /* Distancia o posicion en centesimas de mm */
	int32_t speed_x100 = MOVE_DEFAULT_UM_S / 10;   /* Velocidad en centesimas de mm/s */
	int32_t target_um;                  /* Destino en um */
	uint32_t abs_um;                    /* Destino sin signo, para escribirlo */

	if ((cmd->argc < 1U) || (cmd->argc > 2U) ||
	    !commands_ParseFixed(cmd->argv[0], 2U, &mm_x100) ||
	    ((cmd->argc == 2U) && !commands_ParseFixed(cmd->argv[1], 2U, &speed_x100))) {   /* Verificamos los numeros */
		(void)snprintf(reply, size, "usage: %s <mm> [mm/s]  (example: %s 5 1.5)",
				absolute ? "goto" : "move", absolute ? "goto" : "move");
		return;
	}
	if (run_IsBusy() || axis_IsHoming()) {                          /* No mover a mano mientras corre */
		(void)snprintf(reply, size, "error: busy (running or homing), stop first");
		return;
	}
	if (absolute && (!axis_IsHomed() || !axis_IsZeroed())) {        /* goto necesita homing y cero */
		(void)snprintf(reply, size, "error: goto needs home and zero first");
		return;
	}
	if ((speed_x100 < 1) || (speed_x100 > 1000)) {                  /* Verificamos 0,01 a 10 mm/s */
		(void)snprintf(reply, size, "error: speed must be 0.01 to 10 mm/s");
		return;
	}
	if ((mm_x100 > 20000) || (mm_x100 < -20000)) {                  /* Verificamos que no pase de 200 mm */
		(void)snprintf(reply, size, "error: max 200 mm per command");
		return;
	}
	target_um = (mm_x100 * 10) + (absolute ? 0 : axis_GetPositionUm());   /* Destino en um */
	if (!axis_IsInRange(target_um)) {                               /* Verificamos el recorrido */
		(void)snprintf(reply, size, "error: out of travel (%s)",
				axis_IsHomed() ? "-146 to -1 mm from the limit switch" : "+-100 mm, no homing yet");
		return;
	}
	axis_MoveTo(target_um, speed_x100 * 10);                        /* Arrancar (habilita el motor) */
	abs_um = (uint32_t)((target_um < 0) ? -target_um : target_um);
	(void)snprintf(reply, size, "ok: going to %s%lu.%02lu mm", (target_um < 0) ? "-" : "",
			(unsigned long)(abs_um / 1000U), (unsigned long)((abs_um % 1000U) / 10U));
}

/* Explicacion: con homing el carro solo puede ir de -146 a -1 mm medido
   desde el final de carrera; sin homing, +-100 mm desde donde prendio. Si
   se pide ir mas alla, se responde un error en vez de mover: asi el
   usuario sabe por que no se movio. Los mm se guardan en centesimas (2.5 mm -> 250) para no usar
   float, igual que las velocidades de la receta. Para pasar a micras se
   multiplica por 10 (250 -> 2500 um). En "move" el destino es la posicion
   actual mas la distancia; en "goto" es la distancia medida desde el cero. */

/*
 * commands_Pos: "pos". Posicion, si se mueve, si hay cero y si el motor esta
 * habilitado.
 */
static void commands_Pos(char *reply, size_t size)
{
	int32_t um = axis_GetPositionUm();  /* Posicion actual */
	uint32_t abs_um = (uint32_t)((um < 0) ? -um : um);

	int32_t mum = axis_GetMachineUm();  /* Posicion desde el final de carrera */
	uint32_t abs_mum = (uint32_t)((mum < 0) ? -mum : mum);

	(void)snprintf(reply, size, "pos %s%lu.%02lu mm (machine %s%lu.%02lu mm), %s, %s, %s, motor %s",
			(um < 0) ? "-" : "", (unsigned long)(abs_um / 1000U), (unsigned long)((abs_um % 1000U) / 10U),
			(mum < 0) ? "-" : "", (unsigned long)(abs_mum / 1000U), (unsigned long)((abs_mum % 1000U) / 10U),
			axis_IsMoving() ? "moving" : "stopped",
			axis_GetHomeText(),
			axis_IsZeroed() ? "zero set" : "no zero",
			stepper_IsEnabled() ? "on" : "off");
}

/*
 * commands_Set: "set <parametro> <valor>". Cambia un parametro de la
 * receta, por ejemplo "set vup 0.25" o "set cycles 5".
 */
static void commands_Set(const cmd_t *cmd, char *reply, size_t size)
{
	recipe_param_t param;               /* Parametro escogido */
	int32_t value;                      /* Valor en unidades internas */
	char text[16];                      /* Valor ya guardado, para responder */

	if (cmd->argc != 2U) {                                          /* Verificamos parametro y valor */
		(void)snprintf(reply, size, "usage: set <vdown|vup|depth|dip|dry|cycles|temp> <value>");
		return;
	}
	if (run_IsBusy()) {                                             /* No cambiar la receta a mitad */
		(void)snprintf(reply, size, "error: running, stop first");
		return;
	}
	param = recipe_FindKey(cmd->argv[0]);                           /* Buscar el nombre */
	if (param == RECIPE_PARAM_COUNT) {
		(void)snprintf(reply, size, "error: unknown parameter '%s'", cmd->argv[0]);
	} else if (!commands_ParseFixed(cmd->argv[1], recipe_GetDecimals(param), &value) ||
	           !recipe_Set(param, value)) {                         /* Verificamos numero y rango */
		(void)snprintf(reply, size, "error: bad value for %s", cmd->argv[0]);
	} else {
		recipe_Format(param, text, sizeof text);
		(void)snprintf(reply, size, "ok: %s = %s", cmd->argv[0], text);
	}
}

/*
 * commands_Run: "run". Arranca la corrida con la receta actual.
 */
static void commands_Run(char *reply, size_t size)
{
	switch (run_Start()) {
	case RUN_START_OK:
		(void)snprintf(reply, size, "ok: run started (stop to cancel)");
		break;
	case RUN_START_BUSY:
		(void)snprintf(reply, size, "error: already running");
		break;
	case RUN_START_NO_HEATER:
		(void)snprintf(reply, size, "error: recipe needs bath temp but this stage has no heater");
		break;
	case RUN_START_NO_HOME:
		(void)snprintf(reply, size, "error: do homing first (home)");
		break;
	case RUN_START_TOO_DEEP:
		(void)snprintf(reply, size, "error: depth goes past the bottom limit, lower depth or zero");
		break;
	case RUN_START_NO_ZERO:
	default:
		(void)snprintf(reply, size, "error: set zero first (zero)");
		break;
	}
}

/*
 * commands_ParseFixed: pasa un texto como "-2.5" a entero con 'decimals'
 * decimales ("-2.5" con 2 decimales -> -250). Devuelve false si no es un
 * numero valido o tiene mas decimales de los permitidos.
 */
static bool commands_ParseFixed(const char *text, uint8_t decimals, int32_t *value)
{
	int32_t result = 0;                 /* Numero que se va armando */
	int32_t sign = 1;                   /* Signo */
	uint8_t frac_digits = 0U;           /* Decimales leidos */
	bool dot = false;                   /* true despues del punto */
	bool digit = false;                 /* true si hubo al menos un digito */
	uint32_t i = 0U;                    /* Letra que se esta leyendo */

	if ((text[0] == '-') || (text[0] == '+')) {                     /* Signo opcional */
		sign = (text[0] == '-') ? -1 : 1;
		i++;
	}
	for (; (text[i] != '\0') && (i < 12U); i++) {                   /* Maximo 12 letras */
		if ((text[i] == '.') && !dot) {
			dot = true;                                             /* Empiezan los decimales */
		} else if ((text[i] >= '0') && (text[i] <= '9')) {
			if (dot && (frac_digits >= decimals)) {
				return false;                                       /* Demasiados decimales */
			}
			result = (result * 10) + (int32_t)(text[i] - '0');      /* Agregar el digito */
			frac_digits += dot ? 1U : 0U;
			digit = true;
		} else {
			return false;                                           /* Letra que no es numero */
		}
	}
	if (!digit || (text[i] != '\0')) {
		return false;                                               /* Vacio o demasiado largo */
	}
	for (; frac_digits < decimals; frac_digits++) {
		result *= 10;                                               /* Completar los decimales que faltan */
	}
	*value = sign * result;
	return true;
}

/* Explicacion: strtol() solo lee enteros, y para mover 2,5 mm o poner 0,25
   mm/s hacen falta decimales. Esta funcion lee el texto letra por letra:
   cada digito se agrega multiplicando por 10, y al final se completan los
   decimales que falten. Asi "2.5" con 2 decimales da 250 (2,50 mm) sin usar
   float. El limite de 12 letras evita numeros que no caben en 32 bits. */

/*
 * commands_Temp: "temp". Temperatura del baño, objetivo, potencia y estado.
 */
static void commands_Temp(char *reply, size_t size)
{
	int32_t t = ds18b20_GetTempX10();   /* Temperatura en decimas */
	uint32_t t_abs = (uint32_t)((t < 0) ? -t : t);

	if (!ds18b20_IsStarted()) {
		(void)snprintf(reply, size, "error: bath sensor is not started in this stage");
	} else if (!ds18b20_IsOk()) {
		(void)snprintf(reply, size, "bath: no reading (check DS18B20 on PA4 and the 4.7k pull-up)");
	} else {
		(void)snprintf(reply, size, "bath %s%lu.%lu C, target %ld C, power %lu %% (max %ld), heater %s",
				(t < 0) ? "-" : "", (unsigned long)(t_abs / 10U), (unsigned long)(t_abs % 10U),
				(long)heater_GetTarget(), (unsigned long)heater_GetDuty(), (long)heater_GetMaxDuty(),
				heater_IsStarted() ? heater_GetStateText() : "not started");
	}
}

/*
 * commands_Heat: "heat <C>" pone el objetivo del baño (20 a 60 C) y
 * "heat off" (o "heat 0") apaga el calefactor y "heat max <%>" cambia el
 * tope de potencia (se puede tambien durante la corrida).
 */
static void commands_Heat(const cmd_t *cmd, char *reply, size_t size)
{
	int32_t celsius;                    /* Objetivo escrito */

	if (!heater_IsStarted()) {
		(void)snprintf(reply, size, "error: heater is not started in this stage");
	} else if (run_IsBusy() && !((cmd->argc == 2U) && (strcmp(cmd->argv[0], "max") == 0))) {
		(void)snprintf(reply, size, "error: running, the recipe controls the heater");
	} else if ((cmd->argc == 2U) && (strcmp(cmd->argv[0], "max") == 0)) {    /* "heat max <%>" */
		if (commands_ParseFixed(cmd->argv[1], 0U, &celsius) && heater_SetMaxDuty(celsius)) {
			(void)snprintf(reply, size, "ok: heater max power %ld %%", (long)celsius);
		} else {
			(void)snprintf(reply, size, "usage: heat max <10..60>");
		}
	} else if ((cmd->argc == 1U) && (strcmp(cmd->argv[0], "off") == 0)) {
		(void)heater_SetTarget(0);
		(void)snprintf(reply, size, "ok: heater off");
	} else if ((cmd->argc != 1U) || !commands_ParseFixed(cmd->argv[0], 0U, &celsius) ||
	           !heater_SetTarget(celsius)) {
		(void)snprintf(reply, size, "usage: heat <20..%d> | heat off | heat max <10..60>", HEATER_MAX_C);
	} else {
		(void)snprintf(reply, size, "ok: heating to %ld C", (long)celsius);
	}
}

/*
 * commands_Status: "status". Resumen de todo en una linea.
 */
static void commands_Status(char *reply, size_t size)
{
	int32_t um = axis_GetPositionUm();  /* Posicion de trabajo */
	uint32_t abs_um = (uint32_t)((um < 0) ? -um : um);
	int32_t t = ds18b20_GetTempX10();   /* Baño en decimas */
	uint32_t t_abs = (uint32_t)((t < 0) ? -t : t);
	uint32_t left = run_GetTotalRemainingS();

	(void)snprintf(reply, size,
			"run %s (cycle %lu/%ld, left %lu:%02lu) | z %s%lu.%02lu mm, %s, %s, motor %s | bath %s%lu.%lu C -> %ld C, power %lu %% | recipe %s",
			run_GetStateName(), (unsigned long)run_GetCycle(), (long)recipe_Get(RECIPE_CYCLES),
			(unsigned long)(left / 60U), (unsigned long)(left % 60U),
			(um < 0) ? "-" : "", (unsigned long)(abs_um / 1000U), (unsigned long)((abs_um % 1000U) / 10U),
			axis_GetHomeText(), axis_IsZeroed() ? "zero set" : "no zero", stepper_IsEnabled() ? "on" : "off",
			(t < 0) ? "-" : "", (unsigned long)(t_abs / 10U), (unsigned long)(t_abs % 10U),
			(long)heater_GetTarget(), (unsigned long)heater_GetDuty(),
			recipe_WasLoaded() ? "loaded from flash" : "default");
}
