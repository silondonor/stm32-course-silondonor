/*
 * axis.h — eje Z del dip-coater (motor NEMA17 + tornillo T8, 400 pasos/mm)
 * Autor: Simon Londoño Restrepo
 */
#ifndef _AXIS_H_               /* Evita incluir el archivo dos veces */
#define _AXIS_H_

#include <stdbool.h>           /* Para usar bool */
#include <stdint.h>            /* Para usar int32_t */

#define AXIS_JOG_UM_S   2000        /* Velocidad para mover a mano: 2 mm/s */

void    axis_Init(void);                               /* Motor suelto, final de carrera listo, sin homing ni cero */
void    axis_Task(void);                               /* Avanza el homing (va en el loop) */
void    axis_MoveTo(int32_t target_um, int32_t speed_um_s);   /* Ir a una posicion (desde el cero de trabajo) */
void    axis_Jog(int32_t delta_um);                    /* Mover a mano desde el destino actual */
void    axis_Stop(void);                               /* Parar donde va (tambien cancela el homing) */
void    axis_SetZero(void);                            /* La posicion actual pasa a ser el cero de trabajo */
bool    axis_StartHoming(void);                        /* Buscar el final de carrera; false si ya estaba en homing */
bool    axis_IsHoming(void);                           /* true mientras busca el final de carrera */
bool    axis_IsHomed(void);                            /* true si ya se hizo homing */
const char *axis_GetHomeText(void);                    /* Estado del homing para la pantalla y el PC */
bool    axis_IsInRange(int32_t target_um);             /* true si ese destino esta dentro del recorrido */
bool    axis_IsMoving(void);                           /* true mientras no ha llegado */
bool    axis_IsZeroed(void);                           /* true si ya se fijo el cero de trabajo */
int32_t axis_GetPositionUm(void);                      /* Posicion desde el cero de trabajo (um) */
int32_t axis_GetMachineUm(void);                       /* Posicion desde el final de carrera (um) */

#endif /* _AXIS_H_ */
