/*
 * run.h — proceso de recubrimiento por ciclos (maquina de estados)
 * Autor: Simon Londoño Restrepo
 */
#ifndef _RUN_H_                /* Evita incluir el archivo dos veces */
#define _RUN_H_

#include <stdbool.h>           /* Para usar bool */
#include <stdint.h>            /* Para usar uint32_t */

/* Estados del proceso (un valor por linea) */
typedef enum {
	RUN_IDLE,                  /* Sin correr */
	RUN_HEAT,                  /* Calentando el baño antes de empezar */
	RUN_DOWN,                  /* Bajando al liquido */
	RUN_DIP,                   /* Sumergido, esperando */
	RUN_UP,                    /* Subiendo (aqui se forma la pelicula) */
	RUN_DRY,                   /* Secando entre ciclos */
	RUN_DONE,                  /* Termino todos los ciclos */
	RUN_STOPPED                /* El usuario lo detuvo */
} run_state_t;

/* Resultado de intentar arrancar (un valor por linea) */
typedef enum {
	RUN_START_OK,              /* Arranco */
	RUN_START_BUSY,            /* Ya estaba corriendo */
	RUN_START_NO_ZERO,         /* Falta fijar el cero */
	RUN_START_NO_HOME,         /* Falta hacer homing */
	RUN_START_TOO_DEEP,        /* La profundidad se sale del recorrido */
	RUN_START_NO_HEATER        /* La receta pide temperatura y la etapa no tiene calefactor */
} run_start_t;

void         run_Init(void);               /* Proceso quieto */
void         run_Task(void);               /* Avanza la maquina de estados (va en el loop) */
run_start_t  run_Start(void);              /* Arranca una corrida con la receta actual */
void         run_Stop(void);               /* Detiene y saca el sustrato al cero */
bool         run_IsBusy(void);             /* true mientras esta corriendo */
run_state_t  run_GetState(void);           /* Estado actual */
const char  *run_GetStateName(void);       /* Nombre del estado para la pantalla */
uint32_t     run_GetCycle(void);           /* Ciclo actual (1, 2, ...) */
uint32_t     run_GetChangeCount(void);     /* Cuantas veces ha cambiado el estado (para enterarse de cambios) */
uint32_t     run_GetTotalRemainingS(void); /* Segundos que faltan para terminar la corrida */
uint32_t     run_GetRemainingS(void);      /* Segundos que faltan del paso actual (sumergido o secado) */

#endif /* _RUN_H_ */
