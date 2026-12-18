/*
 * limit.h — final de carrera de arriba (PB0, EXTI0)
 * Autor: Simon Londoño Restrepo
 */
#ifndef _LIMIT_H_              /* Evita incluir el archivo dos veces */
#define _LIMIT_H_

#include <stdbool.h>           /* Para usar bool */

void limit_Init(void);             /* PB0 con pull-up e interrupcion en el flanco de subida */
bool limit_IsPressed(void);        /* true si esta tocado (o si se solto un cable) */
bool limit_TakeEvent(void);        /* true una vez por cada vez que se toco */

#endif /* _LIMIT_H_ */
