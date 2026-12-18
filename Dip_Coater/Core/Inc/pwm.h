/*
 * pwm.h — una salida PWM (brillo de un LED)
 * Autor: Simon Londoño Restrepo
 */
#ifndef _PWM_H_                  /* Evita incluir el archivo dos veces */
#define _PWM_H_

#include <stdbool.h>           /* Para usar bool */
#include <stdint.h>            /* Para usar uint32_t */

void     pwm_Init(void);                     /* Prende la salida PWM en 0 % */
bool     pwm_SetDuty(uint32_t percent);     /* Cambia el % (0..100); false si no se puede */
uint32_t pwm_GetDuty(void);                 /* Devuelve el ultimo % que se puso */

#endif /* _PWM_H_ */
