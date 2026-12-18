/*
 * recipe.c — receta del proceso de recubrimiento (parametros que edita el usuario)
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: guarda los 7 parametros de una corrida (velocidades, profundidad,
 * tiempos, ciclos y temperatura del baño) y no deja que se salgan de su
 * rango. Los valores son enteros: las velocidades van en centesimas de mm/s
 * (50 = 0,50 mm/s) para no usar float.
 * Por ahora la receta vive en RAM: al reiniciar vuelve a los valores por
 * defecto.
 */
#include <stdio.h>             /* Para snprintf(): armar el texto del valor */
#include <string.h>            /* Para strcmp(): comparar nombres */
#include "stm32f4xx_hal.h"     /* Para escribir la flash */
#include "recipe.h"            /* Tipos y prototipos de este archivo */

/* Datos fijos de cada parametro */
typedef struct {
	const char *name;          /* Nombre corto para la pantalla */
	const char *key;           /* Nombre para el comando "set" */
	const char *unit;          /* Unidad */
	uint8_t     decimals;      /* 2 = se muestra con dos decimales */
	int32_t     min;           /* Valor minimo */
	int32_t     max;           /* Valor maximo */
	int32_t     step;          /* Cuanto cambia por cada clic del encoder */
	int32_t     def;           /* Valor por defecto */
} recipe_info_t;

/* Tabla de parametros, en el mismo orden que recipe_param_t */
static const recipe_info_t recipe_info[RECIPE_PARAM_COUNT] = {
	{ "V bajada", "vdown",  "mm/s", 2U,  1, 1000,  5, 100 },   /* 0,01 a 10 mm/s, defecto 1,00 */
	{ "V subida", "vup",    "mm/s", 2U,  1, 1000,  1,  50 },   /* 0,01 a 10 mm/s, defecto 0,50 */
	{ "Profund.", "depth",  "mm",   0U,  1,   60,  1,  20 },   /* 1 a 60 mm, defecto 20 */
	{ "T inmers", "dip",    "s",    0U,  0,  600,  5,  30 },   /* 0 a 10 min, defecto 30 s */
	{ "Secado",   "dry",    "s",    0U,  0,  600,  5,  60 },   /* 0 a 10 min, defecto 60 s */
	{ "Ciclos",   "cycles", "",     0U,  1,   20,  1,   3 },   /* 1 a 20, defecto 3 */
	{ "T bano",   "temp",   "C",    0U,  0,   60,  1,   0 },   /* 0 (apagado) o de 20 a 60 C */
};

static int32_t recipe_value[RECIPE_PARAM_COUNT];     /* Valores actuales */
static bool recipe_loaded = false;                   /* true si al prender se cargo de la flash */

#define BATH_MIN_C          20             /* Temperatura minima del baño si esta prendido */
#define RECIPE_FLASH_ADDR   0x08060000U    /* Sector 7 de la flash (128 KB al final; el programa no llega ahi) */
#define RECIPE_FLASH_SECTOR FLASH_SECTOR_7
#define RECIPE_MAGIC        0xD1C0A7E5U    /* Marca de "aqui hay una receta guardada" */

/* Lo que se guarda en la flash */
typedef struct {
	uint32_t magic;                        /* RECIPE_MAGIC si hay receta */
	int32_t  value[RECIPE_PARAM_COUNT];    /* Los 7 parametros */
	uint32_t check;                        /* Suma de verificacion */
} recipe_stored_t;

/* cabeceras (prototipos) de funciones privadas */
static uint32_t recipe_Checksum(const int32_t *values);

/* Explicacion: en vez de un if por cada parametro se usa una tabla: cada
   fila dice el nombre, la unidad, el rango y el paso. Asi recipe_Change()
   y recipe_Format() son una sola funcion para los 7 parametros, y agregar
   uno nuevo es agregar una fila (y su nombre en el enum de recipe.h). */

/*
 * recipe_Init: carga los valores por defecto en los 7 parametros.
 */
void recipe_Init(void)
{
	const recipe_stored_t *stored = (const recipe_stored_t *)RECIPE_FLASH_ADDR;   /* Lo que hay en la flash */
	bool valid = (stored->magic == RECIPE_MAGIC) && (stored->check == recipe_Checksum(stored->value));

	for (uint8_t i = 0U; i < (uint8_t)RECIPE_PARAM_COUNT; i++) {   /* Recorrer cada parametro */
		if (valid && (stored->value[i] < recipe_info[i].min || stored->value[i] > recipe_info[i].max)) {
			valid = false;                                          /* Un valor fuera de rango: no se usa */
		}
	}
	for (uint8_t i = 0U; i < (uint8_t)RECIPE_PARAM_COUNT; i++) {
		recipe_value[i] = valid ? stored->value[i] : recipe_info[i].def;   /* Guardada o por defecto */
	}
	recipe_loaded = valid;
}

/*
 * recipe_WasLoaded: true si al prender se cargo una receta guardada.
 */
bool recipe_WasLoaded(void)
{
	return recipe_loaded;
}

/*
 * recipe_Defaults: vuelve a los valores por defecto (no toca la flash
 * hasta que se haga "save").
 */
void recipe_Defaults(void)
{
	for (uint8_t i = 0U; i < (uint8_t)RECIPE_PARAM_COUNT; i++) {
		recipe_value[i] = recipe_info[i].def;
	}
}

/*
 * recipe_Save: guarda la receta actual en el sector 7 de la flash. Tarda
 * 1 a 2 s (borrar el sector) y en ese tiempo el micro no atiende nada, por
 * eso solo se debe llamar con el motor quieto. Devuelve false si fallo.
 */
bool recipe_Save(void)
{
	FLASH_EraseInitTypeDef erase = {0};   /* Que borrar */
	uint32_t sector_error = 0U;           /* HAL deja aqui el sector que fallo */
	recipe_stored_t data;                 /* Lo que se va a escribir */
	const uint32_t *words = (const uint32_t *)&data;   /* Lo mismo, de a 32 bits */
	bool ok = true;

	data.magic = RECIPE_MAGIC;
	for (uint8_t i = 0U; i < (uint8_t)RECIPE_PARAM_COUNT; i++) {
		data.value[i] = recipe_value[i];
	}
	data.check = recipe_Checksum(data.value);

	if (HAL_FLASH_Unlock() != HAL_OK) {                             /* Quitar el seguro de escritura */
		return false;
	}
	erase.TypeErase    = FLASH_TYPEERASE_SECTORS;                   /* Borrar por sectores */
	erase.Sector       = RECIPE_FLASH_SECTOR;                       /* Solo el 7 */
	erase.NbSectors    = 1U;
	erase.VoltageRange = FLASH_VOLTAGE_RANGE_3;                     /* 2,7 a 3,6 V: de a 32 bits */
	if (HAL_FLASHEx_Erase(&erase, &sector_error) != HAL_OK) {       /* Verificamos que borro */
		ok = false;
	}
	for (uint32_t i = 0U; ok && (i < (sizeof data / 4U)); i++) {    /* Escribir palabra por palabra */
		if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, RECIPE_FLASH_ADDR + (4U * i), words[i]) != HAL_OK) {
			ok = false;
		}
	}
	(void)HAL_FLASH_Lock();                                         /* Poner el seguro otra vez */
	return ok;
}

/* Explicacion: la RAM se borra al apagar, pero la flash no. Por eso la
   receta se copia al ultimo sector de la flash (sector 7, desde
   0x08060000), que el programa no usa (ocupa menos de 100 KB desde
   0x08000000). La flash solo se puede escribir si antes se borra el sector
   entero (queda todo en 1), y eso tarda 1 a 2 s con el micro detenido. Al
   prender, recipe_Init() mira si ahi hay una receta: la marca (magic), la
   suma de verificacion y que cada valor este en su rango. Si algo no
   cuadra (nunca se guardo o se daño), usa los valores por defecto. */

/*
 * recipe_Checksum: suma de verificacion de los 7 valores.
 */
static uint32_t recipe_Checksum(const int32_t *values)
{
	uint32_t sum = RECIPE_MAGIC;            /* Empezar con la marca */

	for (uint8_t i = 0U; i < (uint8_t)RECIPE_PARAM_COUNT; i++) {
		sum = (sum * 31U) + (uint32_t)values[i];   /* Mezclar cada valor */
	}
	return sum;
}

/*
 * recipe_Get: devuelve el valor actual de un parametro.
 */
int32_t recipe_Get(recipe_param_t param)
{
	if (param >= RECIPE_PARAM_COUNT) {  /* Verificamos que el parametro exista */
		return 0;
	}
	return recipe_value[param];
}

/*
 * recipe_Change: suma 'steps' pasos al parametro (negativo = baja) y lo deja
 * dentro de su rango.
 */
void recipe_Change(recipe_param_t param, int32_t steps)
{
	int32_t value;                      /* Valor nuevo */

	if (param >= RECIPE_PARAM_COUNT) {  /* Verificamos que el parametro exista */
		return;
	}
	value = recipe_value[param] + (steps * recipe_info[param].step);   /* Mover el valor */
	if (value < recipe_info[param].min) {                              /* Verificamos el minimo */
		value = recipe_info[param].min;
	}
	if (value > recipe_info[param].max) {                              /* Verificamos el maximo */
		value = recipe_info[param].max;
	}
	if ((param == RECIPE_BATH_TEMP) && (value > 0) && (value < BATH_MIN_C)) {   /* Entre 1 y 19 C no vale */
		value = (steps > 0) ? BATH_MIN_C : 0;                          /* Subiendo salta a 20; bajando, a OFF */
	}
	recipe_value[param] = value;                                       /* Guardar */
}

/* Explicacion: la temperatura del baño es 0 (apagado) o de 20 a 60 C,
   porque el calefactor solo calienta: no tiene sentido pedir menos que la
   temperatura de un cuarto. Al girar el encoder desde OFF salta directo a
   20 C, y bajando desde 20 C vuelve a OFF. */

/*
 * recipe_Set: pone un valor exacto (en las mismas unidades internas: las
 * velocidades en centesimas). Devuelve false si esta fuera del rango.
 */
bool recipe_Set(recipe_param_t param, int32_t value)
{
	if (param >= RECIPE_PARAM_COUNT) {                                  /* Verificamos que el parametro exista */
		return false;
	}
	if ((value < recipe_info[param].min) || (value > recipe_info[param].max)) {   /* Verificamos el rango */
		return false;
	}
	if ((param == RECIPE_BATH_TEMP) && (value > 0) && (value < BATH_MIN_C)) {   /* Entre 1 y 19 C no vale */
		return false;
	}
	recipe_value[param] = value;
	return true;
}

/*
 * recipe_FindKey: busca un parametro por su nombre del comando "set"
 * (vdown, vup, depth, dip, dry, cycles, temp). Devuelve RECIPE_PARAM_COUNT
 * si no existe.
 */
recipe_param_t recipe_FindKey(const char *key)
{
	for (uint8_t i = 0U; i < (uint8_t)RECIPE_PARAM_COUNT; i++) {   /* Revisar cada parametro */
		if (strcmp(key, recipe_info[i].key) == 0) {
			return (recipe_param_t)i;
		}
	}
	return RECIPE_PARAM_COUNT;
}

/*
 * recipe_GetDecimals: cuantos decimales tiene el parametro (2 en las velocidades).
 */
uint8_t recipe_GetDecimals(recipe_param_t param)
{
	return (param < RECIPE_PARAM_COUNT) ? recipe_info[param].decimals : 0U;
}

/*
 * recipe_GetName: nombre corto del parametro para la pantalla.
 */
const char *recipe_GetName(recipe_param_t param)
{
	if (param >= RECIPE_PARAM_COUNT) {  /* Verificamos que el parametro exista */
		return "?";
	}
	return recipe_info[param].name;
}

/*
 * recipe_Format: escribe el valor con su unidad, por ejemplo "0.50 mm/s",
 * "20 mm" u "OFF" (temperatura del baño en 0).
 */
void recipe_Format(recipe_param_t param, char *text, size_t size)
{
	int32_t value;                      /* Valor a mostrar */

	if (param >= RECIPE_PARAM_COUNT) {  /* Verificamos que el parametro exista */
		(void)snprintf(text, size, "?");
		return;
	}
	value = recipe_value[param];
	if ((param == RECIPE_BATH_TEMP) && (value == 0)) {                 /* Baño apagado */
		(void)snprintf(text, size, "OFF");
	} else if (recipe_info[param].decimals == 2U) {                     /* Con dos decimales */
		(void)snprintf(text, size, "%ld.%02ld %s", (long)(value / 100), (long)(value % 100),
				recipe_info[param].unit);
	} else {                                                            /* Entero */
		(void)snprintf(text, size, "%ld %s", (long)value, recipe_info[param].unit);
	}
}
