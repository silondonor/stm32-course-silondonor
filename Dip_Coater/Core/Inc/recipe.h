/*
 * recipe.h — receta del proceso de recubrimiento (parametros que edita el usuario)
 * Autor: Simon Londoño Restrepo
 */
#ifndef _RECIPE_H_             /* Evita incluir el archivo dos veces */
#define _RECIPE_H_

#include <stdbool.h>           /* Para usar bool */
#include <stddef.h>            /* Para usar size_t */
#include <stdint.h>            /* Para usar int32_t */

/* Parametros de la receta (un valor por linea) */
typedef enum {
	RECIPE_DOWN_SPEED,         /* Velocidad de bajada, en centesimas de mm/s */
	RECIPE_UP_SPEED,           /* Velocidad de subida, en centesimas de mm/s (define el espesor) */
	RECIPE_DEPTH,              /* Profundidad de inmersion, en mm */
	RECIPE_DIP_TIME,           /* Tiempo sumergido, en s */
	RECIPE_DRY_TIME,           /* Tiempo de secado entre ciclos, en s */
	RECIPE_CYCLES,             /* Numero de ciclos */
	RECIPE_BATH_TEMP,          /* Temperatura del baño, en C (0 = apagado) */
	RECIPE_PARAM_COUNT         /* Cuantos parametros hay */
} recipe_param_t;

void        recipe_Init(void);                                   /* Carga la receta guardada en la flash (o la de defecto) */
bool        recipe_WasLoaded(void);                              /* true si al prender se cargo de la flash */
void        recipe_Defaults(void);                               /* Volver a los valores por defecto */
bool        recipe_Save(void);                                   /* Guarda la receta en la flash (1-2 s, motor quieto) */
int32_t     recipe_Get(recipe_param_t param);                    /* Valor actual de un parametro */
void        recipe_Change(recipe_param_t param, int32_t steps);  /* Sube o baja un parametro (sin salirse del rango) */
bool        recipe_Set(recipe_param_t param, int32_t value);     /* Valor exacto; false si esta fuera de rango */
recipe_param_t recipe_FindKey(const char *key);                  /* Parametro por su nombre del comando "set" */
uint8_t     recipe_GetDecimals(recipe_param_t param);            /* Decimales del parametro (2 en velocidades) */
const char *recipe_GetName(recipe_param_t param);                /* Nombre corto para la pantalla */
void        recipe_Format(recipe_param_t param, char *text, size_t size);   /* Valor con su unidad, listo para mostrar */

#endif /* _RECIPE_H_ */
