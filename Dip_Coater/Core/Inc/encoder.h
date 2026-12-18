/*
 * encoder.h — encoder rotatorio (KY-040) con TIM1 y su boton con EXTI10
 * Autor: Simon Londoño Restrepo
 */
#ifndef _ENCODER_H_            /* Evita incluir el archivo dos veces */
#define _ENCODER_H_

#include <stdbool.h>           /* Para usar bool */
#include <stdint.h>            /* Para usar int32_t y uint32_t */

void     encoder_Init(void);             /* Configura PA8/PA9 (TIM1) y el boton PA10 (EXTI10) */
void     encoder_Task(void);             /* Antirrebote del boton (va en el loop) */
bool     encoder_IsStarted(void);        /* true si la etapa arranco el encoder */
int32_t  encoder_GetPosition(void);      /* Clics girados desde que prendio */
uint32_t encoder_GetPresses(void);       /* Presiones del boton */
bool     encoder_TakeButtonEvent(void);  /* true una vez por cada presion */

#endif /* _ENCODER_H_ */
