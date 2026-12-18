/*
 * stepper.h — motor paso a paso con driver A4988 (STEP PA0 / TIM2, DIR PA1, ENABLE PB5)
 * Autor: Simon Londoño Restrepo
 */
#ifndef _STEPPER_H_            /* Evita incluir el archivo dos veces */
#define _STEPPER_H_

#include <stdbool.h>           /* Para usar bool */
#include <stdint.h>            /* Para usar int32_t y uint32_t */

#define STEPPER_MIN_SPS    1U      /* Velocidad minima: 1 paso por segundo */
#define STEPPER_MAX_SPS    4000U   /* Velocidad maxima: 4000 pasos/s = 10 mm/s con el T8 */

void    stepper_Init(void);                                /* Pines, TIM2 y driver deshabilitado */
void    stepper_Enable(bool on);                           /* Habilita (true) o suelta (false) el motor */
bool    stepper_IsEnabled(void);                           /* true si el driver esta habilitado */
bool    stepper_Move(int32_t steps, uint32_t steps_per_s); /* Da 'steps' pasos (negativo = baja); false si no se pudo */
void    stepper_Stop(void);                                /* Para enseguida */
bool    stepper_IsMoving(void);                            /* true mientras faltan pasos */
bool    stepper_IsMovingUp(void);                          /* true si se esta moviendo hacia arriba */
int32_t stepper_GetPosition(void);                         /* Posicion en pasos */
void    stepper_SetPosition(int32_t steps);                /* Cambia la posicion guardada (para fijar el cero) */

#endif /* _STEPPER_H_ */
