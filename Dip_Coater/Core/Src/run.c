/*
 * run.c — proceso de recubrimiento por ciclos (maquina de estados)
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: ejecuta la receta. Cada ciclo es: bajar hasta la profundidad,
 * esperar sumergido, subir hasta el cero y secar. Despues del ultimo ciclo
 * queda en TERMINADO. Los tiempos se miden con HAL_GetTick() y el
 * movimiento lo hace axis.c, asi esta funcion nunca se queda esperando.
 *
 * Si la receta pide temperatura, antes del primer ciclo calienta el baño
 * (heater.c) y espera a que llegue. Cada cambio de estado suma 1 a un
 * contador; asi la consola y la pantalla se enteran y avisan.
 */
#include "stm32f4xx_hal.h"     /* Para HAL_GetTick() */
#include "run.h"               /* Tipos y prototipos de este archivo */
#include "recipe.h"            /* Parametros de la corrida */
#include "axis.h"              /* Movimiento del eje Z */
#include "heater.h"            /* Temperatura del baño */

#define UM_PER_MM          1000     /* Micras en un milimetro */
#define SPEED_TO_UM_S      10       /* Centesimas de mm/s -> um/s */
#define RUN_RETRACT_UM_S   2000     /* Velocidad para sacar el sustrato al detener: 2 mm/s */

static run_state_t run_state = RUN_IDLE;   /* Estado actual */
static uint32_t run_cycle = 0U;            /* Ciclo actual */
static uint32_t run_step_tick = 0U;        /* Cuando empezo la espera actual (ms) */
static uint32_t run_wait_ms = 0U;          /* Cuanto dura la espera actual (ms) */
static uint32_t run_change_count = 0U;     /* Cuantas veces ha cambiado el estado */

/* cabeceras (prototipos) de funciones privadas */
static void run_GoDown(void);
static void run_StartWait(run_state_t next_state, recipe_param_t time_param);
static void run_SetState(run_state_t state);
static uint32_t run_MoveS(int32_t distance_um, recipe_param_t speed_param);

/*
 * run_Init: deja el proceso quieto.
 */
void run_Init(void)
{
	run_SetState(RUN_IDLE);
	run_cycle = 0U;
}

/*
 * run_Start: arranca una corrida si hay homing, hay cero, la profundidad
 * cabe en el recorrido y no esta corriendo.
 */
run_start_t run_Start(void)
{
	if (run_IsBusy()) {                 /* Verificamos que no este corriendo */
		return RUN_START_BUSY;
	}
	if (!axis_IsHomed()) {              /* Verificamos que ya se hizo homing */
		return RUN_START_NO_HOME;
	}
	if (!axis_IsZeroed()) {             /* Verificamos que ya haya cero */
		return RUN_START_NO_ZERO;
	}
	if (!axis_IsInRange(-(recipe_Get(RECIPE_DEPTH) * UM_PER_MM))) {   /* Verificamos que la profundidad quepa */
		return RUN_START_TOO_DEEP;
	}
	if ((recipe_Get(RECIPE_BATH_TEMP) != 0) && !heater_IsStarted()) {   /* Verificamos que haya calefactor */
		return RUN_START_NO_HEATER;
	}
	run_cycle = 1U;                     /* Primer ciclo */
	if (recipe_Get(RECIPE_BATH_TEMP) != 0) {
		(void)heater_SetTarget(recipe_Get(RECIPE_BATH_TEMP));   /* Prender el control del baño */
		run_SetState(RUN_HEAT);           /* Esperar a que llegue antes de bajar */
	} else {
		run_GoDown();                   /* Sin temperatura: empezar bajando */
	}
	return RUN_START_OK;
}

/*
 * run_Stop: detiene la corrida y sube el sustrato al cero.
 */
void run_Stop(void)
{
	if (run_IsBusy()) {                                 /* Verificamos que este corriendo */
		axis_MoveTo(0, RUN_RETRACT_UM_S);               /* Sacar el sustrato del liquido */
		(void)heater_SetTarget(0);                      /* Apagar el calefactor */
		run_SetState(RUN_STOPPED);                        /* Queda detenido */
	}
}

/*
 * run_Task: se llama sin parar desde el loop. Cada estado mira si ya
 * termino su parte (llego el eje o paso el tiempo) y pasa al siguiente.
 */
void run_Task(void)
{
	uint32_t elapsed = HAL_GetTick() - run_step_tick;  /* Tiempo de la espera actual */

	switch (run_state) {
	case RUN_HEAT:                                      /* Calentando */
		if (heater_IsAtTarget()) {                      /* Verificamos que el baño llego (+-1 C) */
			run_GoDown();                               /* Ya: empezar a bajar */
		}
		break;
	case RUN_DOWN:                                      /* Bajando */
		if (!axis_IsMoving()) {                         /* Verificamos si ya llego abajo */
			run_StartWait(RUN_DIP, RECIPE_DIP_TIME);    /* Esperar sumergido */
		}
		break;
	case RUN_DIP:                                       /* Sumergido */
		if (elapsed >= run_wait_ms) {                   /* Verificamos si ya paso el tiempo */
			axis_MoveTo(0, recipe_Get(RECIPE_UP_SPEED) * SPEED_TO_UM_S);   /* Subir con la velocidad de subida */
			run_SetState(RUN_UP);
		}
		break;
	case RUN_UP:                                        /* Subiendo */
		if (!axis_IsMoving()) {                         /* Verificamos si ya llego al cero */
			run_StartWait(RUN_DRY, RECIPE_DRY_TIME);    /* Secar */
		}
		break;
	case RUN_DRY:                                       /* Secando */
		if (elapsed >= run_wait_ms) {                   /* Verificamos si ya paso el tiempo */
			if (run_cycle < (uint32_t)recipe_Get(RECIPE_CYCLES)) {   /* Verificamos si faltan ciclos */
				run_cycle++;                            /* Siguiente ciclo */
				run_GoDown();
			} else {
				(void)heater_SetTarget(0);              /* Apagar el calefactor */
				run_SetState(RUN_DONE);                   /* Termino */
			}
		}
		break;
	case RUN_IDLE:
	case RUN_DONE:
	case RUN_STOPPED:
	default:
		break;                                          /* Quieto */
	}
}

/* Explicacion: es una maquina de estados como las de las tareas: cada
   estado tiene una condicion para salir (llegar a la posicion o que pase
   el tiempo) y un estado siguiente.

     DOWN --llego--> DIP --tiempo--> UP --llego--> DRY --tiempo--> DOWN
                                                    |  (ultimo ciclo)
                                                    +--> DONE

   Si la receta pide temperatura, antes del primer ciclo hay un estado mas,
   HEAT (calentando): el calefactor se prende y la corrida espera a que el
   baño este a +-1 C del objetivo antes de bajar. Al terminar o detener, el
   calefactor se apaga.
   La velocidad que importa para el espesor es la de subida (UP): mientras
   mas rapido sube, mas gruesa queda la pelicula. */

/*
 * run_IsBusy: true mientras la corrida esta en marcha.
 */
bool run_IsBusy(void)
{
	return (run_state == RUN_HEAT) || (run_state == RUN_DOWN) || (run_state == RUN_DIP) ||
	       (run_state == RUN_UP) || (run_state == RUN_DRY);
}

/*
 * run_GetState: estado actual.
 */
run_state_t run_GetState(void)
{
	return run_state;
}

/*
 * run_GetStateName: nombre del estado para la pantalla y el PC.
 */
const char *run_GetStateName(void)
{
	switch (run_state) {
	case RUN_HEAT:    return "Calentando";
	case RUN_DOWN:    return "Bajando";
	case RUN_DIP:     return "Sumergido";
	case RUN_UP:      return "Subiendo";
	case RUN_DRY:     return "Secando";
	case RUN_DONE:    return "Terminado";
	case RUN_STOPPED: return "Detenido";
	case RUN_IDLE:
	default:          return "Listo";
	}
}

/*
 * run_GetCycle: ciclo actual (0 si no ha corrido).
 */
uint32_t run_GetCycle(void)
{
	return run_cycle;
}

/*
 * run_GetRemainingS: segundos que faltan de la espera (sumergido o secado);
 * 0 en los otros estados.
 */
uint32_t run_GetRemainingS(void)
{
	uint32_t elapsed = HAL_GetTick() - run_step_tick;  /* Tiempo de la espera actual */

	if ((run_state != RUN_DIP) && (run_state != RUN_DRY)) {   /* Verificamos que sea una espera */
		return 0U;
	}
	if (elapsed >= run_wait_ms) {
		return 0U;
	}
	return ((run_wait_ms - elapsed) + 999U) / 1000U;   /* Redondeado hacia arriba */
}

/*
 * run_GetChangeCount: cuantas veces ha cambiado el estado. Quien quiera
 * enterarse de los cambios guarda el ultimo valor y lo compara.
 */
uint32_t run_GetChangeCount(void)
{
	return run_change_count;
}

/* Explicacion: la consola (app.c) y la pantalla (ui.c) quieren enterarse
   de cada cambio de estado. Con una bandera que se "toma" solo se
   enteraria el primero que la lea. Con un contador, cada uno guarda el
   ultimo valor que vio y, si el contador cambio, sabe que hay algo nuevo.
   Asi run.c no tiene que saber nada de la UART ni de la OLED. */

/*
 * run_GetTotalRemainingS: segundos que faltan para terminar la corrida,
 * calculados con la receta (sin contar el calentamiento).
 */
uint32_t run_GetTotalRemainingS(void)
{
	int32_t depth_um = recipe_Get(RECIPE_DEPTH) * UM_PER_MM;          /* Profundidad */
	int32_t pos_um = axis_GetPositionUm();                            /* Donde va el sustrato */
	uint32_t down_s = run_MoveS(depth_um, RECIPE_DOWN_SPEED);         /* Duracion de cada paso */
	uint32_t up_s = run_MoveS(depth_um, RECIPE_UP_SPEED);
	uint32_t dip_s = (uint32_t)recipe_Get(RECIPE_DIP_TIME);
	uint32_t dry_s = (uint32_t)recipe_Get(RECIPE_DRY_TIME);
	uint32_t cycles = (uint32_t)recipe_Get(RECIPE_CYCLES);
	uint32_t cycle_s = down_s + dip_s + up_s + dry_s;                 /* Un ciclo completo */
	uint32_t left = (cycles > run_cycle) ? (cycles - run_cycle) : 0U; /* Ciclos completos que faltan despues de este */
	uint32_t now_s;                                                   /* Lo que falta del ciclo actual */

	switch (run_state) {
	case RUN_HEAT:   return cycles * cycle_s;                          /* Todavia no empieza */
	case RUN_DOWN:   now_s = run_MoveS(pos_um + depth_um, RECIPE_DOWN_SPEED) + dip_s + up_s + dry_s; break;
	case RUN_DIP:    now_s = run_GetRemainingS() + up_s + dry_s; break;
	case RUN_UP:     now_s = run_MoveS(-pos_um, RECIPE_UP_SPEED) + dry_s; break;
	case RUN_DRY:    now_s = run_GetRemainingS(); break;
	default:         return 0U;                                        /* Quieto: no falta nada */
	}
	return now_s + (left * cycle_s);
}

/* Explicacion: cada ciclo dura lo mismo: bajar (profundidad / velocidad
   de bajada) + sumergido + subir (profundidad / velocidad de subida) +
   secado. Lo que falta es: lo que queda del paso actual, los pasos que
   siguen en este ciclo, y los ciclos completos que faltan. Por ejemplo, 20
   mm a 1 mm/s son 20 s; a 0,5 mm/s son 40 s. */

/*
 * run_GoDown: manda el eje a la profundidad con la velocidad de bajada.
 */
static void run_GoDown(void)
{
	axis_MoveTo(-(recipe_Get(RECIPE_DEPTH) * UM_PER_MM), recipe_Get(RECIPE_DOWN_SPEED) * SPEED_TO_UM_S);
	run_SetState(RUN_DOWN);
}

/*
 * run_StartWait: empieza una espera con el tiempo de la receta y pasa al
 * estado indicado.
 */
static void run_StartWait(run_state_t next_state, recipe_param_t time_param)
{
	run_step_tick = HAL_GetTick();                             /* Desde ahora se cuenta */
	run_wait_ms = (uint32_t)recipe_Get(time_param) * 1000U;    /* Segundos -> ms */
	run_SetState(next_state);
}

/*
 * run_SetState: cambia el estado y suma 1 al contador de cambios.
 */
static void run_SetState(run_state_t state)
{
	run_state = state;
	run_change_count++;                 /* Avisar que hubo un cambio */
}

/*
 * run_MoveS: segundos para recorrer 'distance_um' con la velocidad de la
 * receta (en centesimas de mm/s), redondeado hacia arriba.
 */
static uint32_t run_MoveS(int32_t distance_um, recipe_param_t speed_param)
{
	int32_t speed_um_s = recipe_Get(speed_param) * SPEED_TO_UM_S;    /* Velocidad en um/s */

	if ((distance_um <= 0) || (speed_um_s <= 0)) {
		return 0U;
	}
	return (uint32_t)((distance_um + speed_um_s - 1) / speed_um_s);
}
