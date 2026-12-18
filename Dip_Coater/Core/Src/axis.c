/*
 * axis.c — eje Z del dip-coater (motor NEMA17 + tornillo T8)
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: traduce milimetros a pasos del motor, cuida que el carro no se
 * salga del recorrido y hace el homing con el final de carrera de arriba.
 *
 * Cuentas: el tornillo T8 de 4 hilos avanza 8 mm por vuelta, y el motor con
 * 1/16 de paso da 200 x 16 = 3200 pasos por vuelta: 3200 / 8 = 400 pasos
 * por mm, o sea 2,5 um por paso.
 *
 * Dos posiciones:
 * - Maquina: medida desde el final de carrera (0 al tocarlo, negativo hacia
 *   abajo). Es la que cuenta stepper.c y la que usan los limites.
 * - Trabajo: medida desde el cero que fija el usuario (sustrato justo
 *   encima del liquido). Es la que usan la receta, la corrida y la pantalla.
 *   trabajo = maquina - cero.
 */
#include "axis.h"              /* Prototipos de este archivo */
#include "stepper.h"           /* Motor */
#include "limit.h"             /* Final de carrera */

#define STEPS_PER_MM        400        /* Pasos del motor por cada mm que sube el carro */
#define AXIS_TOP_UM         (-1000)    /* Lo mas arriba con homing: 1 mm debajo del final de carrera */
#define AXIS_BOTTOM_UM      (-146000)  /* Lo mas abajo con homing: 146 mm debajo del final de carrera (medido: punta a 1 mm del fondo del beaker) */
#define AXIS_FREE_UM        100000     /* Sin homing: +-100 mm desde donde prendio */
#define HOME_FAST_UM_S      5000       /* Homing: subida rapida a 5 mm/s */
#define HOME_SLOW_UM_S      500        /* Homing: subida lenta a 0,5 mm/s (mas precisa) */
#define HOME_BACKOFF_UM     3000       /* Homing: bajar 3 mm despues del primer toque */
#define HOME_SEARCH_UM      250000     /* Homing: maximo 250 mm buscando el final de carrera */

/* Pasos del homing (un valor por linea) */
typedef enum {
	HOME_IDLE,                 /* Sin homing */
	HOME_FAST,                 /* Subiendo rapido hasta tocar */
	HOME_BACKOFF,              /* Bajando 3 mm */
	HOME_SLOW,                 /* Subiendo lento hasta tocar otra vez */
	HOME_DONE,                 /* Listo: posicion de maquina conocida */
	HOME_FAIL                  /* No encontro el final de carrera o se cancelo */
} home_state_t;

static home_state_t home_state = HOME_IDLE;   /* Paso actual del homing */
static int32_t axis_target_um = 0;            /* Destino en posicion de trabajo (um) */
static int32_t axis_zero_um = 0;              /* Donde quedo el cero de trabajo, en posicion de maquina (um) */
static bool axis_zeroed = false;              /* true si ya se fijo el cero de trabajo */

/* cabeceras (prototipos) de funciones privadas */
static void axis_MoveMachine(int32_t machine_um, int32_t speed_um_s);
static int32_t axis_UmToSteps(int32_t um);
static int32_t axis_StepsToUm(int32_t steps);
static bool axis_Touched(void);

/*
 * axis_Init: prepara el motor (suelto) y el final de carrera, sin homing y
 * sin cero de trabajo.
 */
void axis_Init(void)
{
	stepper_Init();                     /* Pines, TIM2 y driver suelto */
	limit_Init();                       /* PB0 con EXTI0 */
	stepper_SetPosition(0);             /* Posicion en 0 (donde prendio) */
	home_state = HOME_IDLE;
	axis_target_um = 0;
	axis_zero_um = 0;
	axis_zeroed = false;                /* Falta fijar el cero */
}

/*
 * axis_StartHoming: empieza a buscar el final de carrera. Si ya esta
 * tocado, empieza bajando 3 mm.
 */
bool axis_StartHoming(void)
{
	if (axis_IsHoming()) {                                      /* Verificamos que no este en homing */
		return false;
	}
	stepper_Enable(true);                                       /* Motor firme */
	(void)limit_TakeEvent();                                    /* Borrar avisos viejos */
	if (limit_IsPressed()) {
		(void)stepper_Move(-axis_UmToSteps(HOME_BACKOFF_UM), (uint32_t)axis_UmToSteps(HOME_FAST_UM_S));   /* Ya tocado: bajar primero */
		home_state = HOME_BACKOFF;
	} else {
		(void)stepper_Move(axis_UmToSteps(HOME_SEARCH_UM), (uint32_t)axis_UmToSteps(HOME_FAST_UM_S));     /* Subir hasta tocar */
		home_state = HOME_FAST;
	}
	return true;
}

/*
 * axis_Task: se llama sin parar desde el loop. Avanza el homing: cada paso
 * espera a que el motor pare (por el final de carrera o porque llego).
 */
void axis_Task(void)
{
	if (axis_IsMoving()) {
		return;                                                 /* Todavia se mueve: esperar */
	}
	switch (home_state) {
	case HOME_FAST:                                             /* Termino la subida rapida */
		if (axis_Touched()) {                                   /* Verificamos que haya tocado */
			(void)stepper_Move(-axis_UmToSteps(HOME_BACKOFF_UM), (uint32_t)axis_UmToSteps(HOME_FAST_UM_S));   /* Bajar 3 mm */
			home_state = HOME_BACKOFF;
		} else {
			home_state = HOME_FAIL;                             /* Subio 250 mm sin tocar */
		}
		break;
	case HOME_BACKOFF:                                          /* Termino de bajar */
		if (limit_IsPressed()) {
			home_state = HOME_FAIL;                             /* Sigue tocado: switch pegado o cable suelto */
		} else {
			(void)limit_TakeEvent();                            /* Borrar los rebotes de cuando se solto */
			(void)stepper_Move(axis_UmToSteps(2 * HOME_BACKOFF_UM), (uint32_t)axis_UmToSteps(HOME_SLOW_UM_S));   /* Subir lento */
			home_state = HOME_SLOW;
		}
		break;
	case HOME_SLOW:                                             /* Termino la subida lenta */
		if (axis_Touched()) {                                   /* Verificamos que haya tocado */
			stepper_SetPosition(0);                             /* Aqui es el 0 de la maquina */
			axis_zeroed = false;                                /* El cero de trabajo viejo ya no sirve */
			axis_zero_um = 0;
			axis_target_um = AXIS_TOP_UM;
			home_state = HOME_DONE;
			axis_MoveMachine(AXIS_TOP_UM, AXIS_JOG_UM_S);       /* Despegarse 1 mm del switch (limite de arriba) */
		} else {
			home_state = HOME_FAIL;                             /* No volvio a tocar */
		}
		break;
	case HOME_IDLE:
	case HOME_DONE:
	case HOME_FAIL:
	default:
		break;                                                  /* Nada que hacer */
	}
}

/* Explicacion: el homing es otra maquina de estados:

     FAST --toco--> BACKOFF --solto--> SLOW --toco--> DONE
       |                |                 |
       +--no toco--+----+--sigue tocado---+--no toco--> FAIL

   Primero sube rapido hasta tocar (el freno lo hace la interrupcion del
   final de carrera), baja 3 mm y vuelve a subir despacio: a 0,5 mm/s el
   motor para mucho mas cerca del punto exacto donde se abre el switch, asi
   el 0 de la maquina queda igual cada vez. Al final se baja 1 mm para no
   dejar el switch apretado. */

/*
 * axis_MoveTo: ir a 'target_um' (posicion de trabajo) con 'speed_um_s'.
 * Habilita el driver si estaba suelto. El destino se limita al recorrido.
 */
void axis_MoveTo(int32_t target_um, int32_t speed_um_s)
{
	axis_target_um = target_um;
	axis_MoveMachine(target_um + axis_zero_um, speed_um_s);    /* Trabajo -> maquina */
}

/*
 * axis_Jog: mover a mano 'delta_um' desde el destino actual (cada clic del
 * encoder suma al destino, aunque todavia no haya llegado).
 */
void axis_Jog(int32_t delta_um)
{
	axis_MoveTo(axis_target_um + delta_um, AXIS_JOG_UM_S);
}

/*
 * axis_Stop: para el motor donde va (y cancela el homing si estaba en eso).
 */
void axis_Stop(void)
{
	stepper_Stop();
	if (axis_IsHoming()) {
		home_state = HOME_FAIL;                                 /* Homing cancelado */
	}
	axis_target_um = axis_GetPositionUm();
}

/*
 * axis_SetZero: la posicion actual pasa a ser el cero de trabajo.
 */
void axis_SetZero(void)
{
	stepper_Stop();                                     /* Quieto */
	axis_zero_um = axis_GetMachineUm();                 /* Recordar donde quedo el cero */
	axis_target_um = 0;
	axis_zeroed = true;                                 /* Ya hay cero */
}

/*
 * axis_IsInRange: true si ir a 'target_um' (posicion de trabajo) no se sale
 * del recorrido.
 */
bool axis_IsInRange(int32_t target_um)
{
	int32_t machine_um = target_um + axis_zero_um;      /* Trabajo -> maquina */

	if (axis_IsHomed()) {
		return (machine_um >= AXIS_BOTTOM_UM) && (machine_um <= AXIS_TOP_UM);
	}
	return (machine_um >= -AXIS_FREE_UM) && (machine_um <= AXIS_FREE_UM);
}

/*
 * axis_IsHoming: true mientras busca el final de carrera.
 */
bool axis_IsHoming(void)
{
	return (home_state == HOME_FAST) || (home_state == HOME_BACKOFF) || (home_state == HOME_SLOW);
}

/*
 * axis_IsHomed: true si el ultimo homing salio bien.
 */
bool axis_IsHomed(void)
{
	return home_state == HOME_DONE;
}

/*
 * axis_GetHomeText: estado del homing en palabras.
 */
const char *axis_GetHomeText(void)
{
	switch (home_state) {
	case HOME_FAST:
	case HOME_BACKOFF:
	case HOME_SLOW:  return "homing...";
	case HOME_DONE:  return "homed";
	case HOME_FAIL:  return "homing failed";
	case HOME_IDLE:
	default:         return "no homing";
	}
}

/*
 * axis_IsMoving: true mientras el motor no ha llegado.
 */
bool axis_IsMoving(void)
{
	return stepper_IsMoving();
}

/*
 * axis_IsZeroed: true si el usuario ya fijo el cero de trabajo.
 */
bool axis_IsZeroed(void)
{
	return axis_zeroed;
}

/*
 * axis_GetPositionUm: posicion de trabajo en micras (negativo = sumergido).
 */
int32_t axis_GetPositionUm(void)
{
	return axis_GetMachineUm() - axis_zero_um;
}

/*
 * axis_GetMachineUm: posicion de maquina en micras (desde el final de carrera).
 */
int32_t axis_GetMachineUm(void)
{
	return axis_StepsToUm(stepper_GetPosition());
}

/*
 * axis_MoveMachine: mover a una posicion de maquina, sin salirse del
 * recorrido. Si el final de carrera esta tocado, no deja subir.
 */
static void axis_MoveMachine(int32_t machine_um, int32_t speed_um_s)
{
	int32_t steps;                      /* Pasos que hay que dar */
	int32_t sps;                        /* Pasos por segundo */
	int32_t low = axis_IsHomed() ? AXIS_BOTTOM_UM : -AXIS_FREE_UM;   /* Limite de abajo */
	int32_t high = axis_IsHomed() ? AXIS_TOP_UM : AXIS_FREE_UM;      /* Limite de arriba */

	machine_um = (machine_um < low) ? low : ((machine_um > high) ? high : machine_um);   /* Dentro del recorrido */
	steps = axis_UmToSteps(machine_um) - stepper_GetPosition();      /* Lo que falta, en pasos */
	if ((steps > 0) && limit_IsPressed()) {
		return;                                                       /* Tocado: no subir */
	}
	sps = (speed_um_s * STEPS_PER_MM) / 1000;                         /* um/s -> pasos/s */
	if (!stepper_IsEnabled()) {
		stepper_Enable(true);                                         /* Motor firme para moverse */
	}
	(void)stepper_Move(steps, (sps > 0) ? (uint32_t)sps : 1U);       /* Arrancar */
}

/* Explicacion: la posicion siempre se calcula desde los pasos que conto la
   interrupcion, no desde el destino anterior. Asi, si un movimiento se
   interrumpe a la mitad (stop, final de carrera o cambio de destino), el
   siguiente parte de donde de verdad quedo el motor. Con homing el
   recorrido va de -146 mm a -1 mm (medido desde el final de carrera); sin
   homing no se sabe donde esta el carro y se deja +-100 mm desde donde
   prendio, con el final de carrera cuidando la parte de arriba. */

/*
 * axis_Touched: true si el final de carrera se toco durante el ultimo
 * movimiento (aviso de la interrupcion) o si sigue tocado ahora.
 */
static bool axis_Touched(void)
{
	bool event = limit_TakeEvent();     /* Hubo flanco de subida (se toco) */

	return event || limit_IsPressed();
}

/* Explicacion: a 0,5 mm/s el motor para justo en el punto donde el switch
   se abre. Ahi la palanca queda en el borde y el contacto puede volver a
   cerrarse solo, asi que al revisar despues el pin ya puede leerse en 0
   aunque si se toco. Por eso no basta con mirar el pin: tambien se mira el
   aviso que dejo la interrupcion (flag_limit). Antes de la subida lenta se
   borra ese aviso, porque al bajar y soltarse el switch tambien rebota y
   deja avisos que no son un toque nuevo. */

/*
 * axis_UmToSteps: micras -> pasos (400 pasos por mm).
 */
static int32_t axis_UmToSteps(int32_t um)
{
	return (um * STEPS_PER_MM) / 1000;
}

/*
 * axis_StepsToUm: pasos -> micras (1 paso = 2,5 um).
 */
static int32_t axis_StepsToUm(int32_t steps)
{
	return (steps * 1000) / STEPS_PER_MM;
}
