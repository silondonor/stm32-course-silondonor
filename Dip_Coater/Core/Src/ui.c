/*
 * ui.c — interfaz de usuario: 4 pantallas en la OLED manejadas con el encoder
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: maneja las 4 pantallas del dip-coater:
 *   1. Reposo: ambiente, posicion del eje y resumen de la receta.
 *   2. Receta: editar los 7 parametros de la corrida y guardarlos en la flash.
 *   3. Mover/cero: mover el eje a mano, fijar el cero e ir al cero.
 *   4. Corriendo: arrancar o detener la corrida y ver su avance.
 *
 * Como se usa el encoder (tres modos):
 *   - NAV (navegar): girar cambia de pantalla; clic entra a la pantalla.
 *   - SELECT (escoger): girar mueve el cursor ">"; clic hace la opcion.
 *     La ultima opcion de cada pantalla es "Volver", que regresa a NAV.
 *   - EDIT (editar): girar cambia el valor (cursor "="); clic lo deja fijo.
 *
 * La pantalla se redibuja cada 200 ms, o enseguida si se movio el encoder.
 *
 * Diseño (128 x 64 puntos): arriba una barra en negativo con el titulo y
 * 4 puntos que dicen en que pantalla se esta; abajo maximo 4 lineas con
 * aire entre ellas. La opcion escogida se resalta en negativo, y el valor
 * que se edita queda en una cajita blanca dentro de la barra. Los numeros
 * importantes (temperatura, posicion) van al doble de tamaño.
 */
#include <stdio.h>             /* Para snprintf(): armar textos con numeros */
#include "stm32f4xx_hal.h"     /* Para HAL_GetTick() */
#include "ui.h"                /* Tipos y prototipos de este archivo */
#include "oled.h"              /* Pantalla */
#include "encoder.h"           /* Perilla y boton */
#include "aht20.h"             /* Ambiente */
#include "recipe.h"            /* Parametros de la corrida */
#include "axis.h"              /* Eje Z */
#include "run.h"               /* Proceso por ciclos */
#include "ds18b20.h"           /* Temperatura del baño */
#include "heater.h"            /* Calefactor */

#define UI_REFRESH_MS      200U    /* Cada cuanto se redibuja sin tocar nada */
#define UI_MSG_MS          2000U   /* Cuanto dura un aviso en pantalla */
#define UI_MSG_LONG_MS     6000U   /* Cuanto dura el aviso de fin de corrida */
#define UI_FAST_DELTA      2       /* Si se giran 2 clics o mas de una vez, es giro rapido */
#define UI_FAST_FACTOR     5       /* En giro rapido el valor cambia 5 veces mas */
#define UI_LIST_ROWS       4       /* Lineas de la lista que caben debajo del titulo */
#define UI_LINE_LEN        22U     /* 21 letras por linea + '\0' */
#define UI_TEXT_LEN        48U     /* Texto armado: si pasa de 21 letras, lo de mas no se ve */
#define UI_HEADER_H        16      /* Franja amarilla de la OLED bicolor: filas 0 a 15 */
#define UI_ROW_H           12      /* Alto de cada linea (8 de letra + 4 de aire) */
#define UI_ROW_Y(row)      (UI_HEADER_H + 2 + ((row) * UI_ROW_H))   /* Altura de la letra en cada linea */

/* Modos del encoder (un valor por linea) */
typedef enum {
	UI_MODE_NAV,               /* Girar cambia de pantalla */
	UI_MODE_SELECT,            /* Girar mueve el cursor */
	UI_MODE_EDIT               /* Girar cambia el valor */
} ui_mode_t;

/* Opciones de la pantalla Mover/cero (un valor por linea) */
typedef enum {
	UI_MOVE_JOG,               /* Mover el eje con la perilla */
	UI_MOVE_STEP,              /* Cambiar el paso de la perilla (0,1 / 1 / 10 mm) */
	UI_MOVE_SET_ZERO,          /* Fijar el cero aqui */
	UI_MOVE_GO_ZERO,           /* Ir al cero */
	UI_MOVE_HOME,              /* Homing: buscar el final de carrera */
	UI_MOVE_BACK,              /* Volver */
	UI_MOVE_COUNT              /* Cuantas opciones hay */
} ui_move_item_t;

/* Opciones de la pantalla Corriendo (un valor por linea) */
typedef enum {
	UI_RUN_START_STOP,         /* Iniciar o detener */
	UI_RUN_PREHEAT,            /* Precalentar el baño sin correr (o apagarlo) */
	UI_RUN_BACK,               /* Volver */
	UI_RUN_COUNT               /* Cuantas opciones hay */
} ui_run_item_t;

static ui_page_t ui_page = UI_PAGE_IDLE;   /* Pantalla actual */
static ui_mode_t ui_mode = UI_MODE_NAV;    /* Modo del encoder */
static int32_t ui_cursor = 0;              /* Opcion escogida dentro de la pantalla */
static int32_t ui_last_position = 0;       /* Ultima posicion leida del encoder */
static uint32_t ui_last_draw = 0U;         /* Ultima vez que se dibujo (ms) */
static char ui_msg[UI_LINE_LEN];           /* Aviso corto (por ejemplo "Falta fijar cero") */
static uint32_t ui_msg_tick = 0U;          /* Cuando se puso el aviso (ms) */
static uint32_t ui_msg_ms = UI_MSG_MS;     /* Cuanto dura el aviso actual (ms) */
static uint32_t ui_run_changes = 0U;       /* Ultimo contador de cambios de la corrida que se vio */
static bool ui_started = false;            /* true cuando ya se llamo ui_Init() */
static int32_t ui_jog_um = 1000;           /* Paso de la perilla en Mover: 100, 1000 o 10000 um */

/* Nombres de las pantallas, en el orden de ui_page_t */
static const char *const ui_page_name[UI_PAGE_COUNT] = {
	"REPOSO", "RECETA", "MOVER / CERO", "CORRIENDO"
};

/* cabeceras (prototipos) de funciones privadas */
static void ui_HandleTurn(int32_t delta);
static void ui_HandleClick(void);
static int32_t ui_ItemCount(void);
static void ui_ShowMsg(const char *text);
static void ui_Draw(void);
static void ui_DrawHeader(void);
static void ui_DrawMessage(void);
static void ui_DrawIdle(void);
static void ui_DrawRecipe(void);
static void ui_DrawMove(void);
static void ui_DrawRun(void);
static void ui_DrawRow(int32_t row, int32_t item, const char *label, const char *value);
static void ui_DrawChoice(int32_t row, const char *label);
static void ui_DrawRight(int32_t y, const char *text);
static void ui_FormatMm(int32_t um, char *text, size_t size);
static void ui_FormatBath(char *text, size_t size);

/*
 * ui_Init: arranca en Reposo, modo navegar.
 */
void ui_Init(void)
{
	ui_page = UI_PAGE_IDLE;                         /* Primera pantalla */
	ui_mode = UI_MODE_NAV;                          /* Girar cambia de pantalla */
	ui_cursor = 0;
	ui_last_position = encoder_GetPosition();       /* Desde aqui se cuentan los giros */
	ui_msg[0] = '\0';                               /* Sin aviso */
	ui_started = true;
}

/*
 * ui_Task: se llama sin parar desde el loop. Atiende el giro y el clic, y
 * redibuja cuando toca.
 */
void ui_Task(void)
{
	int32_t position = encoder_GetPosition();       /* Posicion actual del encoder */
	int32_t delta = position - ui_last_position;    /* Clics girados desde la ultima vez */
	bool changed = false;                           /* true si hay que redibujar ya */

	ui_last_position = position;
	if (delta != 0) {                               /* Verificamos si se giro */
		ui_HandleTurn(delta);
		changed = true;
	}
	if (encoder_TakeButtonEvent()) {                /* Verificamos si se presiono */
		ui_HandleClick();
		changed = true;
	}
	if (run_GetChangeCount() != ui_run_changes) {   /* Verificamos si la corrida cambio de estado */
		ui_run_changes = run_GetChangeCount();
		if ((run_GetState() == RUN_DONE) || (run_GetState() == RUN_STOPPED)) {
			ui_ShowMsg((run_GetState() == RUN_DONE) ? "Corrida terminada" : "Corrida detenida");
			ui_msg_ms = UI_MSG_LONG_MS;             /* Este aviso dura mas */
			ui_page = UI_PAGE_RUN;                  /* Mostrar la pantalla Corriendo */
			ui_mode = UI_MODE_NAV;                  /* Navegando, sin opcion escogida */
			ui_cursor = 0;
		}
		changed = true;
	}
	if (changed || ((HAL_GetTick() - ui_last_draw) >= UI_REFRESH_MS)) {   /* Verificamos si toca dibujar */
		ui_last_draw = HAL_GetTick();
		ui_Draw();
	}
}

/* Explicacion: el encoder no avisa cuando se gira; aqui se compara su
   posicion con la de la vuelta anterior y la diferencia (delta) son los
   clics girados, positivos en un sentido y negativos en el otro. El boton
   llega como un "evento" que se toma una sola vez. Si hubo giro o clic se
   redibuja enseguida, para que la pantalla responda rapido a la mano. */

/*
 * ui_IsStarted: true si la etapa arranco la interfaz.
 */
bool ui_IsStarted(void)
{
	return ui_started;
}

/*
 * ui_SetPage: cambia de pantalla desde el PC (comando "page") y vuelve a NAV.
 */
bool ui_SetPage(uint32_t page)
{
	if (page >= (uint32_t)UI_PAGE_COUNT) {          /* Verificamos que exista */
		return false;
	}
	ui_page = (ui_page_t)page;
	ui_mode = UI_MODE_NAV;
	ui_cursor = 0;
	return true;
}

/*
 * ui_GetPage: pantalla actual.
 */
ui_page_t ui_GetPage(void)
{
	return ui_page;
}

/*
 * ui_GetPageName: nombre de la pantalla actual.
 */
const char *ui_GetPageName(void)
{
	return ui_page_name[ui_page];
}

/* ---- Entrada: giro y clic ---- */

/*
 * ui_HandleTurn: segun el modo, el giro cambia de pantalla, mueve el cursor
 * o cambia el valor que se esta editando.
 */
static void ui_HandleTurn(int32_t delta)
{
	int32_t count = ui_ItemCount();                 /* Opciones de la pantalla actual */
	int32_t page;                                   /* Pantalla nueva */

	if (ui_mode == UI_MODE_NAV) {                                       /* Cambiar de pantalla */
		page = ((int32_t)ui_page + delta) % (int32_t)UI_PAGE_COUNT;     /* Avanzar o retroceder */
		if (page < 0) {
			page += (int32_t)UI_PAGE_COUNT;                             /* De la primera salta a la ultima */
		}
		ui_page = (ui_page_t)page;
		ui_cursor = 0;                                                  /* Cursor al inicio en la pantalla nueva */
	} else if (ui_mode == UI_MODE_SELECT) {                             /* Mover el cursor */
		ui_cursor += delta;
		ui_cursor = (ui_cursor < 0) ? 0 : ui_cursor;                    /* No pasar de la primera */
		ui_cursor = (ui_cursor >= count) ? (count - 1) : ui_cursor;     /* Ni de la ultima */
	} else if (ui_page == UI_PAGE_RECIPE) {                             /* Editar un parametro */
		if ((delta >= UI_FAST_DELTA) || (delta <= -UI_FAST_DELTA)) {
			delta *= UI_FAST_FACTOR;                                    /* Giro rapido: pasos grandes */
		}
		recipe_Change((recipe_param_t)ui_cursor, delta);
	} else if (ui_page == UI_PAGE_MOVE) {                               /* Mover el eje a mano */
		axis_Jog(delta * ui_jog_um);                                    /* Paso escogido por clic */
	} else {
		ui_mode = UI_MODE_SELECT;                                       /* No deberia pasar: volver a escoger */
	}
}

/* Explicacion: el operador % deja el resto de la division, asi al pasar de
   la pantalla 4 se vuelve a la 1. En C el resto de un numero negativo sale
   negativo (por ejemplo -1 % 4 = -1), por eso se le suma 4 para que de la
   pantalla 1 hacia atras se llegue a la 4. El giro rapido sirve para las
   velocidades: van de 0,01 a 10 mm/s y paso a paso serian muchos clics. */

/*
 * ui_HandleClick: segun el modo y la pantalla, el clic entra, hace la opcion
 * escogida o termina de editar.
 */
static void ui_HandleClick(void)
{
	if (ui_mode == UI_MODE_NAV) {                                   /* Entrar a la pantalla */
		ui_mode = (ui_page == UI_PAGE_IDLE) ? UI_MODE_NAV : UI_MODE_SELECT;   /* Reposo no tiene opciones */
		ui_cursor = 0;
	} else if (ui_mode == UI_MODE_EDIT) {                           /* Terminar de editar */
		if (ui_page == UI_PAGE_MOVE) {
			axis_Stop();                                            /* Quedarse donde va */
		}
		ui_mode = UI_MODE_SELECT;
	} else if (ui_cursor == (ui_ItemCount() - 1)) {                 /* La ultima opcion es "Volver" */
		ui_mode = UI_MODE_NAV;
		ui_cursor = 0;                                              /* Que no quede apuntando a "Volver" */
	} else if (ui_page == UI_PAGE_RECIPE) {                         /* Editar un parametro o guardar */
		if (run_IsBusy() || axis_IsMoving()) {
			ui_ShowMsg("Ocupado: esperar");                        /* No cambiar la receta a mitad */
		} else if (ui_cursor == (int32_t)RECIPE_PARAM_COUNT) {      /* "Guardar" */
			ui_ShowMsg(recipe_Save() ? "Receta guardada" : "Error al guardar");
		} else {
			ui_mode = UI_MODE_EDIT;
		}
	} else if ((run_IsBusy() || axis_IsHoming()) && (ui_page == UI_PAGE_MOVE)) {   /* No mover a mano mientras corre */
		ui_ShowMsg(run_IsBusy() ? "Corriendo: no mover" : "Haciendo homing...");
	} else if (ui_page == UI_PAGE_MOVE) {                           /* Opciones de Mover/cero */
		if (ui_cursor == (int32_t)UI_MOVE_JOG) {
			ui_mode = UI_MODE_EDIT;                                 /* Girar mueve el eje */
		} else if (ui_cursor == (int32_t)UI_MOVE_STEP) {
			ui_jog_um = (ui_jog_um == 1000) ? 100 : ((ui_jog_um == 100) ? 10000 : 1000);   /* 1 -> 0,1 -> 10 -> 1 mm */
		} else if (ui_cursor == (int32_t)UI_MOVE_SET_ZERO) {
			axis_SetZero();
			ui_ShowMsg("Cero fijado");
		} else if (ui_cursor == (int32_t)UI_MOVE_HOME) {
			(void)axis_StartHoming();                               /* Subir hasta el final de carrera */
			ui_ShowMsg("Homing...");
		} else {
			axis_MoveTo(0, AXIS_JOG_UM_S);                          /* Ir al cero */
		}
	} else if ((ui_page == UI_PAGE_RUN) && (ui_cursor == (int32_t)UI_RUN_PREHEAT)) {   /* Precalentar */
		if (run_IsBusy()) {
			ui_ShowMsg("La receta controla");                      /* Mientras corre, el calor es de la receta */
		} else if (heater_GetTarget() != 0) {
			(void)heater_SetTarget(0);                              /* Ya calentaba: apagar */
			ui_ShowMsg("Calor apagado");
		} else if (heater_SetTarget(recipe_Get(RECIPE_BATH_TEMP)) && (recipe_Get(RECIPE_BATH_TEMP) != 0)) {
			ui_ShowMsg("Precalentando...");
		} else {
			ui_ShowMsg("Receta sin temp");                          /* T bano = 0 en la receta */
		}
	} else if (ui_page == UI_PAGE_RUN) {                            /* Iniciar o detener */
		if (run_IsBusy()) {
			run_Stop();
			ui_ShowMsg("Detenido");
		} else {
			switch (run_Start()) {                                  /* Intentar arrancar */
			case RUN_START_NO_HOME:  ui_ShowMsg("Falta hacer homing"); break;
			case RUN_START_NO_ZERO:  ui_ShowMsg("Falta fijar cero"); break;
			case RUN_START_TOO_DEEP: ui_ShowMsg("Muy profundo"); break;
			case RUN_START_BUSY:     ui_ShowMsg("Ya esta corriendo"); break;
			case RUN_START_NO_HEATER: ui_ShowMsg("Sin calefactor"); break;
			case RUN_START_OK:
			default:
				ui_ShowMsg((recipe_Get(RECIPE_BATH_TEMP) != 0) ? "Calentando bano..." : "Corrida iniciada");
				break;
			}
		}
	} else {
		ui_mode = UI_MODE_NAV;                                      /* No deberia pasar */
	}
}

/*
 * ui_ItemCount: cuantas opciones tiene la pantalla actual (con "Volver").
 */
static int32_t ui_ItemCount(void)
{
	switch (ui_page) {
	case UI_PAGE_RECIPE: return (int32_t)RECIPE_PARAM_COUNT + 2;   /* 7 parametros + Guardar + Volver */
	case UI_PAGE_MOVE:   return (int32_t)UI_MOVE_COUNT;
	case UI_PAGE_RUN:    return (int32_t)UI_RUN_COUNT;
	case UI_PAGE_IDLE:
	default:             return 1;
	}
}

/*
 * ui_ShowMsg: pone un aviso corto que se ve 2 s abajo de la pantalla.
 */
static void ui_ShowMsg(const char *text)
{
	(void)snprintf(ui_msg, sizeof ui_msg, "%s", text);
	ui_msg_tick = HAL_GetTick();
	ui_msg_ms = UI_MSG_MS;
}

/* ---- Dibujo ---- */

/*
 * ui_Draw: borra la imagen, dibuja la pantalla actual y la manda a la OLED.
 */
static void ui_Draw(void)
{
	oled_Clear();                                   /* Imagen en blanco */
	ui_DrawHeader();                                /* Barra del titulo */
	switch (ui_page) {
	case UI_PAGE_RECIPE: ui_DrawRecipe(); break;
	case UI_PAGE_MOVE:   ui_DrawMove();   break;
	case UI_PAGE_RUN:    ui_DrawRun();    break;
	case UI_PAGE_IDLE:
	default:             ui_DrawIdle();   break;
	}
	ui_DrawMessage();                               /* Aviso encima, si hay */
	(void)oled_Update();                            /* Mandar por I2C */
}

/*
 * ui_DrawHeader: barra prendida con el titulo en negativo y 4 puntos a la
 * derecha: el cuadrito grande es la pantalla actual.
 */
static void ui_DrawHeader(void)
{
	int32_t x;                                      /* Columna de cada punto */

	oled_FillRect(0, 0, (int32_t)OLED_WIDTH, UI_HEADER_H - 2);      /* Barra prendida (sin tocar la division) */
	oled_DrawTextInverse(3, 3, ui_page_name[ui_page]);               /* Titulo en negativo */
	for (int32_t i = 0; i < (int32_t)UI_PAGE_COUNT; i++) {           /* Un punto por pantalla */
		x = 100 + (i * 7);
		if (i == (int32_t)ui_page) {
			oled_ClearRect(x, 4, 5, 5);                              /* Pantalla actual: cuadrito */
		} else {
			oled_ClearRect(x + 2, 6, 1, 1);                          /* Las otras: puntico */
		}
	}
}

/* Explicacion: la OLED es bicolor: las primeras 16 filas se ven
   amarillas y las otras 48 azules (es la misma pantalla con dos colores de
   puntos, el programa no escoge el color). Por eso el titulo va en la
   franja amarilla y todo lo demas en la azul, sin cruzar la division.
   La barra se prende entera y el titulo y los puntos se
   "apagan" encima, asi se ven negros sobre blanco. Los 4 puntos son como
   los de las fotos en un celular: dicen cuantas pantallas hay y en cual se
   esta. Mientras se navega no hay nada resaltado abajo; cuando se entra a
   una pantalla aparece la barra resaltada de la opcion escogida. */

/*
 * ui_DrawMessage: si hay un aviso reciente, lo muestra en una cajita en el
 * centro de la pantalla, encima de todo.
 */
static void ui_DrawMessage(void)
{
	int32_t width;                                  /* Ancho del texto en puntos */
	uint32_t len = 0U;                              /* Letras del aviso */

	if ((ui_msg[0] == '\0') || ((HAL_GetTick() - ui_msg_tick) >= ui_msg_ms)) {   /* Verificamos si hay aviso */
		return;
	}
	while ((ui_msg[len] != '\0') && (len < (UI_LINE_LEN - 1U))) {   /* Contar letras */
		len++;
	}
	width = (int32_t)len * (int32_t)OLED_CHAR_W;
	oled_ClearRect(4, 28, (int32_t)OLED_WIDTH - 8, 20);              /* Fondo apagado */
	oled_DrawRect(4, 28, (int32_t)OLED_WIDTH - 8, 20);               /* Borde */
	oled_DrawText(((int32_t)OLED_WIDTH - width) / 2, 34, ui_msg);    /* Texto centrado */
}

/*
 * ui_DrawIdle: reposo. Temperatura del ambiente en grande, humedad al lado,
 * y abajo la posicion del eje y la receta (o el estado si esta corriendo).
 */
static void ui_DrawIdle(void)
{
	char text[UI_LINE_LEN];
	char value[UI_TEXT_LEN];
	int32_t temp_x10 = aht20_GetTempX10();          /* Temperatura en decimas */
	uint32_t temp_abs = (uint32_t)((temp_x10 < 0) ? -temp_x10 : temp_x10);

	if (aht20_HasData()) {                                                   /* Temperatura grande */
		(void)snprintf(text, sizeof text, "%s%lu.%lu", (temp_x10 < 0) ? "-" : "",
				(unsigned long)(temp_abs / 10U), (unsigned long)(temp_abs % 10U));
		oled_DrawTextBig(4, 18, text);
		(void)snprintf(text, sizeof text, "HR %lu%%", (unsigned long)(aht20_GetHumX10() / 10U));
	} else {
		oled_DrawTextBig(4, 18, "--.-");
		(void)snprintf(text, sizeof text, "HR --%%");
	}
	oled_DrawText(56, 18, "C");                                              /* Unidad pequeña */
	ui_DrawRight(18, text);                                                  /* Humedad a la derecha */
	ui_DrawRight(27, "ambiente");

	if (axis_IsZeroed()) {                                                   /* Posicion del eje */
		ui_FormatMm(axis_GetPositionUm(), value, sizeof value);
	} else {
		(void)snprintf(value, sizeof value, "%s", axis_IsHomed() ? "sin cero" : axis_GetHomeText());
	}
	ui_DrawRow(2, -1, "Eje Z", value);
	if (run_IsBusy()) {                                                      /* Corriendo: mostrar estado */
		(void)snprintf(value, sizeof value, "%s %lu/%ld", run_GetStateName(),
				(unsigned long)run_GetCycle(), (long)recipe_Get(RECIPE_CYCLES));
		ui_DrawRow(3, -1, "", value);
	} else if (ds18b20_IsStarted()) {                                        /* Quieto: temperatura del baño */
		ui_FormatBath(value, sizeof value);
		ui_DrawRow(3, -1, "Bano", value);
	} else {                                                                 /* Sin sensor: resumen de la receta */
		recipe_Format(RECIPE_UP_SPEED, text, sizeof text);
		(void)snprintf(value, sizeof value, "%ldx %s", (long)recipe_Get(RECIPE_CYCLES), text);
		ui_DrawRow(3, -1, "Receta", value);
	}
}

/*
 * ui_DrawRecipe: lista de parametros, nombre a la izquierda y valor a la
 * derecha; se ven 4 a la vez y la lista se corre con el cursor.
 */
static void ui_DrawRecipe(void)
{
	char value[UI_LINE_LEN];
	int32_t count = ui_ItemCount();                  /* 7 parametros + Guardar + Volver */
	int32_t first = ui_cursor - (UI_LIST_ROWS - 1);  /* Primera linea visible */
	int32_t item;                                    /* Opcion de cada linea */

	first = (first < 0) ? 0 : first;                 /* La lista empieza arriba */
	for (int32_t row = 0; (row < UI_LIST_ROWS) && ((first + row) < count); row++) {
		item = first + row;
		if (item == (int32_t)RECIPE_PARAM_COUNT) {
			ui_DrawRow(row, item, "Guardar", "");
		} else if (item == ((int32_t)RECIPE_PARAM_COUNT + 1)) {
			ui_DrawRow(row, item, "Volver", "");
		} else {
			recipe_Format((recipe_param_t)item, value, sizeof value);
			ui_DrawRow(row, item, recipe_GetName((recipe_param_t)item), value);
		}
	}
	if (first > 0) {
		oled_DrawPixel(126, UI_HEADER_H + 1, true);   /* Puntico arriba: hay mas opciones arriba */
	}
	if ((first + UI_LIST_ROWS) < count) {
		oled_DrawPixel(126, 62, true);                /* Puntico abajo: hay mas opciones abajo */
	}
}

/* Explicacion: en la pantalla caben 4 lineas comodas debajo del titulo,
   pero la receta tiene 9 opciones. Por eso se dibuja una "ventana" de 4
   lineas que empieza en 'first' y se corre hacia abajo cuando el cursor
   pasa de la cuarta, como una lista en un celular. */

/*
 * ui_DrawMove: posicion del eje en grande y abajo una sola opcion a la vez
 * ("< Fijar cero >"): girar cambia de opcion.
 */
static void ui_DrawMove(void)
{
	static const char *const labels[UI_MOVE_COUNT] = {
		"", "", "Fijar cero aqui", "Ir al cero", "Homing", "Volver"
	};
	static const char *const steps[3] = { "0.1", "1", "10" };          /* Textos del paso */
	char value[UI_LINE_LEN];
	char label[UI_LINE_LEN];                                            /* Opcion escogida */
	const char *step = steps[(ui_jog_um == 100) ? 0 : ((ui_jog_um == 1000) ? 1 : 2)];
	int32_t um = axis_GetPositionUm();               /* Posicion actual */
	uint32_t abs_um = (uint32_t)((um < 0) ? -um : um);

	(void)snprintf(value, sizeof value, "%s%lu.%02lu", (um < 0) ? "-" : "",
			(unsigned long)(abs_um / 1000U), (unsigned long)((abs_um % 1000U) / 10U));
	oled_DrawTextBig(4, 18, value);                                          /* Posicion grande */
	ui_DrawRight(18, "mm");
	ui_DrawRight(27, !axis_IsHomed() ? "sin homing" : (axis_IsZeroed() ? "desde 0" : "sin cero"));
	if (ui_cursor == (int32_t)UI_MOVE_JOG) {
		(void)snprintf(label, sizeof label, "Mover %s mm/clic", step);
	} else if (ui_cursor == (int32_t)UI_MOVE_STEP) {
		(void)snprintf(label, sizeof label, "Paso: %s mm", step);
	} else if ((ui_cursor > 0) && (ui_cursor < (int32_t)UI_MOVE_COUNT)) {   /* Verificamos que exista */
		(void)snprintf(label, sizeof label, "%s", labels[ui_cursor]);
	} else {
		label[0] = '\0';
	}
	ui_DrawChoice(3, (ui_mode == UI_MODE_NAV) ? "" : label);
	if (ui_mode == UI_MODE_NAV) {
		oled_DrawText(4, UI_ROW_Y(3), "Clic para entrar");
	}
}

/* Explicacion: antes de leer labels[ui_cursor] se revisa que el cursor
   este dentro de la tabla. Si no se revisara y el cursor viniera de otra
   pantalla (por ejemplo la opcion 8 de la receta), se leeria memoria que no
   es de la tabla y el micro caeria en HardFault (Default_Handler, el
   "Infinite_Loop" del startup). Por eso tambien el cursor vuelve a 0 al
   cambiar de pantalla y al salir con "Volver".
   Para fijar el cero hay que dejar la punta justo encima del
   liquido, y con 1 mm por clic es dificil. La opcion "Paso" cambia cuanto
   mueve cada clic: 1 mm, 0,1 mm (fino, para el ultimo ajuste) o 10 mm
   (rapido, para bajar desde arriba). */

/*
 * ui_DrawRun: estado y ciclo, una barra con la profundidad, la posicion y
 * el tiempo que falta, y abajo la opcion Iniciar/Detener o Volver.
 */
static void ui_DrawRun(void)
{
	char text[UI_TEXT_LEN];
	char value[UI_LINE_LEN];
	int32_t depth_um = recipe_Get(RECIPE_DEPTH) * 1000;     /* Profundidad de la receta */
	int32_t down_um = -axis_GetPositionUm();                /* Cuanto esta sumergido */
	int32_t bar_w;                                          /* Largo de la barra llena */

	(void)snprintf(text, sizeof text, "%lu/%ld", (unsigned long)run_GetCycle(), (long)recipe_Get(RECIPE_CYCLES));
	ui_DrawRow(0, -1, run_GetStateName(), text);            /* Estado y ciclo */

	down_um = (down_um < 0) ? 0 : ((down_um > depth_um) ? depth_um : down_um);
	bar_w = (depth_um > 0) ? ((down_um * ((int32_t)OLED_WIDTH - 8)) / depth_um) : 0;
	oled_DrawRect(3, UI_ROW_Y(1), (int32_t)OLED_WIDTH - 6, 7);   /* Marco de la barra */
	oled_FillRect(4, UI_ROW_Y(1) + 1, bar_w, 5);                 /* Parte llena: que tan abajo va */

	ui_FormatMm(axis_GetPositionUm(), value, sizeof value);
	if (run_IsBusy()) {                                      /* Tiempo total que falta (m:ss) */
		(void)snprintf(text, sizeof text, "%lu:%02lu", (unsigned long)(run_GetTotalRemainingS() / 60U),
				(unsigned long)(run_GetTotalRemainingS() % 60U));
	} else {
		text[0] = '\0';
	}
	if ((run_GetState() == RUN_HEAT) || (!run_IsBusy() && (heater_GetTarget() != 0))) {   /* Calentando: mostrar el baño */
		ui_FormatBath(value, sizeof value);
		ui_DrawRow(2, -1, "Bano", value);
	} else if (!run_IsBusy() && !axis_IsHomed()) {
		ui_DrawRow(2, -1, "Falta:", "homing");               /* Lo que falta para poder correr */
	} else if (!run_IsBusy() && !axis_IsZeroed()) {
		ui_DrawRow(2, -1, "Falta:", "fijar cero");
	} else {
		ui_DrawRow(2, -1, value, text);                      /* Posicion y tiempo que falta */
	}
	if (ui_mode == UI_MODE_NAV) {
		oled_DrawText(4, UI_ROW_Y(3), "Clic para entrar");
	} else if (ui_cursor == (int32_t)UI_RUN_START_STOP) {
		ui_DrawChoice(3, run_IsBusy() ? "Detener" : "Iniciar");
	} else if (ui_cursor == (int32_t)UI_RUN_PREHEAT) {
		ui_DrawChoice(3, (heater_GetTarget() != 0) ? "Apagar calor" : "Precalentar");
	} else {
		ui_DrawChoice(3, "Volver");
	}
}

/* Explicacion: la barra muestra que tan sumergido esta el sustrato: vacia
   arriba (en el cero) y llena en la profundidad de la receta. El largo se
   calcula con una regla de tres en enteros: posicion x ancho / profundidad. */

/*
 * ui_DrawRow: una linea con nombre a la izquierda y valor a la derecha.
 * Si es la opcion escogida, va en negativo; si se esta editando, el valor
 * queda en una cajita blanca. item = -1 para lineas que no se escogen.
 */
static void ui_DrawRow(int32_t row, int32_t item, const char *label, const char *value)
{
	int32_t y = UI_ROW_Y(row);                       /* Altura de la letra */
	int32_t value_x;                                 /* Donde empieza el valor */
	uint32_t len = 0U;                               /* Letras del valor */
	bool selected = (ui_mode != UI_MODE_NAV) && (item == ui_cursor);

	while ((value[len] != '\0') && (len < (UI_LINE_LEN - 1U))) {   /* Contar letras del valor */
		len++;
	}
	value_x = (int32_t)OLED_WIDTH - 3 - ((int32_t)len * (int32_t)OLED_CHAR_W);
	if (!selected) {
		oled_DrawText(3, y, label);                                 /* Normal */
		oled_DrawText(value_x, y, value);
		return;
	}
	oled_FillRect(0, y - 2, (int32_t)OLED_WIDTH, UI_ROW_H - 1);     /* Barra resaltada */
	oled_DrawTextInverse(3, y, label);
	if (ui_mode == UI_MODE_EDIT) {
		oled_ClearRect(value_x - 3, y - 1, ((int32_t)len * (int32_t)OLED_CHAR_W) + 4, 9);   /* Cajita del valor */
		oled_DrawText(value_x, y, value);
	} else {
		oled_DrawTextInverse(value_x, y, value);
	}
}

/*
 * ui_DrawChoice: una opcion centrada con "<" y ">" a los lados, resaltada.
 * Se usa cuando solo se muestra una opcion a la vez.
 */
static void ui_DrawChoice(int32_t row, const char *label)
{
	int32_t y = UI_ROW_Y(row);                       /* Altura de la letra */
	uint32_t len = 0U;                               /* Letras del texto */

	if (label[0] == '\0') {
		return;                                      /* Nada que dibujar */
	}
	while ((label[len] != '\0') && (len < (UI_LINE_LEN - 1U))) {
		len++;
	}
	oled_FillRect(0, y - 2, (int32_t)OLED_WIDTH, UI_ROW_H - 1);              /* Barra resaltada */
	if (ui_mode == UI_MODE_EDIT) {
		oled_DrawTextInverse(3, y, "Gira: mover");                          /* Ayuda mientras se mueve */
		oled_DrawTextInverse((int32_t)OLED_WIDTH - 45, y, "Clic:ok");
		return;
	}
	oled_DrawTextInverse(3, y, "<");                                         /* Se puede girar */
	oled_DrawTextInverse((int32_t)OLED_WIDTH - 9, y, ">");
	oled_DrawTextInverse(((int32_t)OLED_WIDTH - ((int32_t)len * (int32_t)OLED_CHAR_W)) / 2, y, label);
}

/*
 * ui_DrawRight: escribe un texto pegado al borde derecho.
 */
static void ui_DrawRight(int32_t y, const char *text)
{
	uint32_t len = 0U;                               /* Letras del texto */

	while ((text[len] != '\0') && (len < (UI_LINE_LEN - 1U))) {
		len++;
	}
	oled_DrawText((int32_t)OLED_WIDTH - 3 - ((int32_t)len * (int32_t)OLED_CHAR_W), y, text);
}

/*
 * ui_FormatMm: pasa micras a texto en mm con dos decimales ("-12.50 mm").
 */
static void ui_FormatMm(int32_t um, char *text, size_t size)
{
	uint32_t abs_um = (uint32_t)((um < 0) ? -um : um);   /* Sin signo para separar decimales */

	(void)snprintf(text, size, "%s%lu.%02lu mm", (um < 0) ? "-" : "",
			(unsigned long)(abs_um / 1000U), (unsigned long)((abs_um % 1000U) / 10U));
}

/*
 * ui_FormatBath: temperatura del baño, y el objetivo si el calefactor esta
 * prendido ("25.3 C", "38.1>40 C" o "sin sensor").
 */
static void ui_FormatBath(char *text, size_t size)
{
	int32_t t = ds18b20_GetTempX10();                    /* Temperatura en decimas */
	uint32_t t_abs = (uint32_t)((t < 0) ? -t : t);

	if (!ds18b20_IsOk()) {
		(void)snprintf(text, size, "sin sensor");
	} else if (heater_GetTarget() != 0) {
		(void)snprintf(text, size, "%s%lu.%lu>%ld C", (t < 0) ? "-" : "",
				(unsigned long)(t_abs / 10U), (unsigned long)(t_abs % 10U), (long)heater_GetTarget());
	} else {
		(void)snprintf(text, size, "%s%lu.%lu C", (t < 0) ? "-" : "",
				(unsigned long)(t_abs / 10U), (unsigned long)(t_abs % 10U));
	}
}
