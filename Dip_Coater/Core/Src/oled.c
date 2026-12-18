/*
 * oled.c — pantalla OLED 0,96" SSD1306 (128 x 64) por I2C1
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: maneja la pantalla OLED. En memoria se guarda una "imagen" de
 * 128 x 64 puntos (1024 bytes). Las funciones de dibujo (texto, puntos,
 * rectangulos) solo cambian esa imagen; oled_Update() la manda
 * completa a la pantalla por el I2C1. La pantalla esta en la direccion 0x3C.
 */
#include "stm32f4xx_hal.h"     /* Para HAL_GetTick() */
#include "oled.h"              /* Prototipos de este archivo */
#include "i2c1.h"              /* Para hablar por el bus I2C1 */

#define OLED_ADDRESS     0x3CU     /* Direccion I2C de la OLED (7 bits) */
#define OLED_CONTROL_CMD 0x00U     /* Byte de control: lo que sigue son comandos */
#define OLED_CONTROL_DAT 0x40U     /* Byte de control: lo que sigue son puntos de la imagen */
#define OLED_PAGES       8U        /* La pantalla se divide en 8 franjas de 8 puntos de alto */
#define OLED_BUFFER_SIZE (OLED_WIDTH * OLED_PAGES)   /* 128 x 8 = 1024 bytes */
#define FONT_FIRST       32U       /* Primera letra de la tabla (espacio) */
#define FONT_LAST        126U      /* Ultima letra de la tabla (~) */

static uint8_t oled_buffer[OLED_BUFFER_SIZE];   /* Imagen en memoria: 1 bit por punto */
#define OLED_RETRY_MS    1000U     /* Cada cuanto se reintenta si la pantalla dejo de contestar */

static bool oled_present = false;               /* true mientras la pantalla contesta bien */
static uint32_t oled_retry_tick = 0U;           /* Ultimo reintento (ms) */
static uint32_t oled_error_count = 0U;          /* Cuantas veces fallo el envio */
static uint32_t oled_recover_count = 0U;        /* Cuantas veces se recupero */

/* Letras de 5 x 7 puntos, del espacio (32) a la ~ (126). Cada letra son 5
   columnas; en cada byte el bit 0 es el punto de arriba. */
static const uint8_t font5x7[FONT_LAST - FONT_FIRST + 1U][5] = {
	{0x00,0x00,0x00,0x00,0x00}, {0x00,0x00,0x5F,0x00,0x00}, {0x00,0x07,0x00,0x07,0x00}, {0x14,0x7F,0x14,0x7F,0x14}, /*   ! " # */
	{0x24,0x2A,0x7F,0x2A,0x12}, {0x23,0x13,0x08,0x64,0x62}, {0x36,0x49,0x55,0x22,0x50}, {0x00,0x05,0x03,0x00,0x00}, /* $ % & ' */
	{0x00,0x1C,0x22,0x41,0x00}, {0x00,0x41,0x22,0x1C,0x00}, {0x14,0x08,0x3E,0x08,0x14}, {0x08,0x08,0x3E,0x08,0x08}, /* ( ) * + */
	{0x00,0x50,0x30,0x00,0x00}, {0x08,0x08,0x08,0x08,0x08}, {0x00,0x60,0x60,0x00,0x00}, {0x20,0x10,0x08,0x04,0x02}, /* , - . / */
	{0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00}, {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4B,0x31}, /* 0 1 2 3 */
	{0x18,0x14,0x12,0x7F,0x10}, {0x27,0x45,0x45,0x45,0x39}, {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03}, /* 4 5 6 7 */
	{0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1E}, {0x00,0x36,0x36,0x00,0x00}, {0x00,0x56,0x36,0x00,0x00}, /* 8 9 : ; */
	{0x08,0x14,0x22,0x41,0x00}, {0x14,0x14,0x14,0x14,0x14}, {0x00,0x41,0x22,0x14,0x08}, {0x02,0x01,0x51,0x09,0x06}, /* < = > ? */
	{0x32,0x49,0x79,0x41,0x3E}, {0x7E,0x11,0x11,0x11,0x7E}, {0x7F,0x49,0x49,0x49,0x36}, {0x3E,0x41,0x41,0x41,0x22}, /* @ A B C */
	{0x7F,0x41,0x41,0x22,0x1C}, {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x09,0x09,0x01}, {0x3E,0x41,0x49,0x49,0x7A}, /* D E F G */
	{0x7F,0x08,0x08,0x08,0x7F}, {0x00,0x41,0x7F,0x41,0x00}, {0x20,0x40,0x41,0x3F,0x01}, {0x7F,0x08,0x14,0x22,0x41}, /* H I J K */
	{0x7F,0x40,0x40,0x40,0x40}, {0x7F,0x02,0x0C,0x02,0x7F}, {0x7F,0x04,0x08,0x10,0x7F}, {0x3E,0x41,0x41,0x41,0x3E}, /* L M N O */
	{0x7F,0x09,0x09,0x09,0x06}, {0x3E,0x41,0x51,0x21,0x5E}, {0x7F,0x09,0x19,0x29,0x46}, {0x46,0x49,0x49,0x49,0x31}, /* P Q R S */
	{0x01,0x01,0x7F,0x01,0x01}, {0x3F,0x40,0x40,0x40,0x3F}, {0x1F,0x20,0x40,0x20,0x1F}, {0x3F,0x40,0x38,0x40,0x3F}, /* T U V W */
	{0x63,0x14,0x08,0x14,0x63}, {0x07,0x08,0x70,0x08,0x07}, {0x61,0x51,0x49,0x45,0x43}, {0x00,0x7F,0x41,0x41,0x00}, /* X Y Z [ */
	{0x02,0x04,0x08,0x10,0x20}, {0x00,0x41,0x41,0x7F,0x00}, {0x04,0x02,0x01,0x02,0x04}, {0x40,0x40,0x40,0x40,0x40}, /* \ ] ^ _ */
	{0x00,0x01,0x02,0x04,0x00}, {0x20,0x54,0x54,0x54,0x78}, {0x7F,0x48,0x44,0x44,0x38}, {0x38,0x44,0x44,0x44,0x20}, /* ` a b c */
	{0x38,0x44,0x44,0x48,0x7F}, {0x38,0x54,0x54,0x54,0x18}, {0x08,0x7E,0x09,0x01,0x02}, {0x0C,0x52,0x52,0x52,0x3E}, /* d e f g */
	{0x7F,0x08,0x04,0x04,0x78}, {0x00,0x44,0x7D,0x40,0x00}, {0x20,0x40,0x44,0x3D,0x00}, {0x7F,0x10,0x28,0x44,0x00}, /* h i j k */
	{0x00,0x41,0x7F,0x40,0x00}, {0x7C,0x04,0x18,0x04,0x78}, {0x7C,0x08,0x04,0x04,0x78}, {0x38,0x44,0x44,0x44,0x38}, /* l m n o */
	{0x7C,0x14,0x14,0x14,0x08}, {0x08,0x14,0x14,0x18,0x7C}, {0x7C,0x08,0x04,0x04,0x08}, {0x48,0x54,0x54,0x54,0x20}, /* p q r s */
	{0x04,0x3F,0x44,0x40,0x20}, {0x3C,0x40,0x40,0x20,0x7C}, {0x1C,0x20,0x40,0x20,0x1C}, {0x3C,0x40,0x30,0x40,0x3C}, /* t u v w */
	{0x44,0x28,0x10,0x28,0x44}, {0x0C,0x50,0x50,0x50,0x3C}, {0x44,0x64,0x54,0x4C,0x44}, {0x00,0x08,0x36,0x41,0x00}, /* x y z { */
	{0x00,0x00,0x7F,0x00,0x00}, {0x00,0x41,0x36,0x08,0x00}, {0x10,0x08,0x08,0x10,0x08}                               /* | } ~   */
};

/* Explicacion: la pantalla no sabe dibujar letras, solo prende puntos. Por
   eso cada letra se guarda como un dibujo de 5 columnas por 7 filas: cada
   byte es una columna y cada bit un punto (bit 0 arriba, bit 6 abajo). Por
   ejemplo la 'I' es {0x00,0x41,0x7F,0x41,0x00}: la columna del medio
   (0x7F) tiene los 7 puntos prendidos. La tabla es "const" para que quede
   en la flash y no gaste RAM. */

/* cabeceras (prototipos) de funciones */
static bool oled_Command(const uint8_t *cmds, uint16_t length);
static bool oled_Start(void);
static void oled_DrawChar(int32_t x, int32_t y, char c, int32_t scale, bool invert);
static void oled_DrawString(int32_t x, int32_t y, const char *text, int32_t scale, bool invert);

/* Comandos de arranque del SSD1306 */
static const uint8_t oled_init_cmds[] = {
		0xAE,             /* Apagar la pantalla mientras se configura */
		0xD5, 0x80,       /* Velocidad interna de refresco (valor normal) */
		0xA8, 0x3F,       /* 64 filas */
		0xD3, 0x00,       /* Sin corrimiento vertical */
		0x40,             /* La imagen empieza en la fila 0 */
		0x8D, 0x14,       /* Prender la fuente interna de voltaje (charge pump) */
		0x20, 0x00,       /* Modo horizontal: los datos llenan fila por fila */
		0xA1,             /* Voltear columnas (para que no salga al espejo) */
		0xC8,             /* Voltear filas (para que no salga de cabeza) */
		0xDA, 0x12,       /* Conexion de las filas para 128 x 64 */
		0x81, 0xCF,       /* Contraste (brillo) */
		0xD9, 0xF1,       /* Tiempos de carga de los puntos */
		0xDB, 0x40,       /* Voltaje de "apagado" de los puntos */
		0xA4,             /* Mostrar lo que hay en memoria */
		0xA6,             /* Normal: 1 = punto prendido */
		0xAF              /* Prender la pantalla */
};

/*
 * oled_Init: revisa que la pantalla conteste, le manda los comandos de
 * arranque y la deja en blanco. Devuelve false si no contesta.
 */
bool oled_Init(void)
{
	oled_retry_tick = HAL_GetTick();                               /* Desde aqui se cuentan los reintentos */
	oled_present = oled_Start();                                   /* Verificar y mandar comandos de arranque */
	oled_Clear();                                                  /* Imagen en blanco */
	(void)oled_Update();                                           /* Borrar lo que tuviera la pantalla */
	return oled_present;
}

/* Explicacion: el SSD1306 es el chip que maneja los puntos de la
   pantalla. Al prender no muestra nada: hay que mandarle esta lista de
   comandos, que es la que trae su hoja de datos para una pantalla de
   128 x 64. Lo mas importante es el 0x8D 0x14: la OLED necesita unos 7 V
   para prender los puntos y los fabrica ella misma con una "bomba de
   carga" a partir de los 3,3 V; sin ese comando la pantalla se queda
   negra. Si la OLED no contesta (cable suelto), no se llama a
   Error_Handler(): el resto de la placa sigue funcionando sin pantalla. */

/*
 * oled_IsPresent: dice si la pantalla contesto al arrancar.
 */
bool oled_IsPresent(void)
{
	return oled_present;               /* true = hay pantalla */
}

/*
 * oled_Clear: apaga todos los puntos de la imagen en memoria.
 */
void oled_Clear(void)
{
	for (uint32_t i = 0U; i < OLED_BUFFER_SIZE; i++) {   /* Recorrer los 1024 bytes */
		oled_buffer[i] = 0x00U;                          /* Todo apagado */
	}
}

/*
 * oled_DrawPixel: prende (on = true) o apaga un punto de la imagen.
 * Si el punto queda fuera de la pantalla, no hace nada.
 */
void oled_DrawPixel(int32_t x, int32_t y, bool on)
{
	uint32_t index;                    /* Byte donde esta el punto */
	uint8_t mask;                      /* Bit del punto dentro del byte */

	if ((x < 0) || (y < 0) || (x >= (int32_t)OLED_WIDTH) || (y >= (int32_t)OLED_HEIGHT)) {   /* Verificamos que este dentro */
		return;
	}
	index = (uint32_t)x + (((uint32_t)y / 8U) * OLED_WIDTH);   /* Franja (y / 8) y columna x */
	mask = (uint8_t)(1U << ((uint32_t)y % 8U));                /* Bit dentro de la franja */
	if (on) {
		oled_buffer[index] |= mask;                           /* Prender el punto */
	} else {
		oled_buffer[index] &= (uint8_t)~mask;                 /* Apagar el punto */
	}
}

/* Explicacion: la memoria del SSD1306 no va fila por fila sino en 8
   "franjas" horizontales de 8 puntos de alto. Cada byte es una columnita
   de 8 puntos dentro de una franja. Para el punto (x, y): la franja es
   y / 8, el byte es x + franja x 128, y el bit dentro del byte es y % 8.
   Se usa |= para prender y &= ~ para apagar, igual que con los registros. */

/*
 * oled_DrawText: escribe un texto desde (x, y). Cada letra ocupa 6 x 8 puntos.
 */
void oled_DrawText(int32_t x, int32_t y, const char *text)
{
	oled_DrawString(x, y, text, 1, false);          /* Tamaño normal, puntos prendidos */
}

/*
 * oled_DrawTextInverse: escribe un texto "en negativo": fondo prendido y
 * letras apagadas. Sirve para titulos y para resaltar la opcion escogida.
 */
void oled_DrawTextInverse(int32_t x, int32_t y, const char *text)
{
	oled_DrawString(x, y, text, 1, true);           /* Tamaño normal, en negativo */
}

/*
 * oled_DrawTextBig: escribe un texto al doble de tamaño (12 x 16 por letra).
 * Sirve para los numeros importantes (temperatura, posicion).
 */
void oled_DrawTextBig(int32_t x, int32_t y, const char *text)
{
	oled_DrawString(x, y, text, 2, false);          /* Doble tamaño */
}

/* Explicacion: las tres funciones usan la misma tabla de letras de 5 x 7.
   Para el doble de tamaño cada punto de la letra se dibuja como un
   cuadrito de 2 x 2. Para el negativo se dibuja cada punto al reves
   (prendido donde la letra esta apagada), incluyendo la columna y la fila
   de espacio, asi queda un fondo blanco continuo con las letras negras. */

/*
 * oled_ClearRect: apaga todos los puntos de un rectangulo de w x h.
 */
void oled_ClearRect(int32_t x, int32_t y, int32_t w, int32_t h)
{
	for (int32_t j = 0; j < h; j++) {              /* Cada fila */
		for (int32_t i = 0; i < w; i++) {          /* Cada columna */
			oled_DrawPixel(x + i, y + j, false);   /* Apagar el punto */
		}
	}
}

/*
 * oled_DrawRect: dibuja solo el borde de un rectangulo de w x h puntos.
 */
void oled_DrawRect(int32_t x, int32_t y, int32_t w, int32_t h)
{
	for (int32_t i = 0; i < w; i++) {              /* Lados de arriba y de abajo */
		oled_DrawPixel(x + i, y, true);
		oled_DrawPixel(x + i, (y + h) - 1, true);
	}
	for (int32_t j = 0; j < h; j++) {              /* Lados izquierdo y derecho */
		oled_DrawPixel(x, y + j, true);
		oled_DrawPixel((x + w) - 1, y + j, true);
	}
}

/*
 * oled_FillRect: dibuja un rectangulo lleno de w x h puntos (sirve para barras).
 */
void oled_FillRect(int32_t x, int32_t y, int32_t w, int32_t h)
{
	for (int32_t j = 0; j < h; j++) {              /* Cada fila */
		for (int32_t i = 0; i < w; i++) {          /* Cada columna */
			oled_DrawPixel(x + i, y + j, true);    /* Prender el punto */
		}
	}
}

/*
 * oled_Update: manda la imagen completa (1024 bytes) a la pantalla.
 * Devuelve false si no hay pantalla o si no contesto.
 */
bool oled_Update(void)
{
	static const uint8_t window_cmds[] = {
		0x21, 0x00, 0x7F,      /* Columnas de la 0 a la 127 */
		0x22, 0x00, 0x07       /* Franjas de la 0 a la 7 */
	};

	if (!oled_present) {                                               /* Verificamos que la pantalla este bien */
		if ((HAL_GetTick() - oled_retry_tick) < OLED_RETRY_MS) {
			return false;                                              /* Todavia no toca reintentar */
		}
		oled_retry_tick = HAL_GetTick();
		i2c1_Recover();                                                /* Destrabar el bus I2C */
		oled_present = oled_Start();                                   /* Volver a arrancar la pantalla */
		if (!oled_present) {
			return false;                                              /* Sigue sin contestar: cable */
		}
		oled_recover_count++;                                          /* Se recupero */
	}
	if (!oled_Command(window_cmds, (uint16_t)sizeof window_cmds) ||    /* Volver al punto (0, 0) */
	    !i2c1_Write(OLED_ADDRESS, OLED_CONTROL_DAT, oled_buffer, (uint16_t)OLED_BUFFER_SIZE)) {   /* Mandar los 1024 bytes */
		oled_present = false;                                          /* Fallo: reintentar despues */
		oled_error_count++;
		return false;
	}
	return true;
}

/* Explicacion: si un envio a la OLED falla (por ruido, un cable flojo o
   el bus trabado), la pantalla se queda con la ultima imagen y parece
   congelada aunque el micro siga bien (el LED parpadea y la consola
   responde). Por eso, cuando falla, se marca la pantalla como "no
   presente" y cada segundo se intenta destrabar el bus y volver a
   arrancarla. Asi se recupera sola sin reiniciar la placa. */

/*
 * oled_GetErrorCount: cuantas veces fallo el envio (lo muestra "i2c").
 */
uint32_t oled_GetErrorCount(void)
{
	return oled_error_count;
}

/*
 * oled_GetRecoverCount: cuantas veces se recupero la pantalla.
 */
uint32_t oled_GetRecoverCount(void)
{
	return oled_recover_count;
}

/* Explicacion: dibujar en la memoria del micro es muy rapido; lo lento es
   mandarlo por el I2C: 1024 bytes a 400 kHz tardan unos 25 ms. Por eso se
   dibuja todo primero en oled_buffer y se manda de una sola vez. Antes de
   mandar se le dice a la pantalla que empiece en la columna 0 y la franja
   0, y el byte de control 0x40 le avisa que lo que sigue son puntos y no
   comandos. */

/*
 * oled_Start: pregunta si la OLED contesta y le manda los comandos de
 * arranque. Devuelve true si todo salio bien.
 */
static bool oled_Start(void)
{
	if (!i2c1_IsReady(OLED_ADDRESS)) {                             /* Verificamos que la OLED conteste */
		return false;                                              /* No esta conectada */
	}
	return oled_Command(oled_init_cmds, (uint16_t)sizeof oled_init_cmds);   /* Mandar los comandos de arranque */
}

/*
 * oled_Command: manda una lista de comandos al SSD1306 (byte de control 0x00).
 */
static bool oled_Command(const uint8_t *cmds, uint16_t length)
{
	return i2c1_Write(OLED_ADDRESS, OLED_CONTROL_CMD, cmds, length);   /* true si contesto */
}

/*
 * oled_DrawString: dibuja un texto letra por letra con el tamaño (scale) y
 * el modo (invert) pedidos. Para cuando se sale de la pantalla.
 */
static void oled_DrawString(int32_t x, int32_t y, const char *text, int32_t scale, bool invert)
{
	uint32_t i = 0U;                                   /* Letra que se esta dibujando */
	int32_t step = (int32_t)OLED_CHAR_W * scale;       /* Ancho de cada letra */

	while ((text[i] != '\0') && (i < (OLED_WIDTH / OLED_CHAR_W))) {   /* Hasta el fin del texto (maximo 21 letras) */
		oled_DrawChar(x + ((int32_t)i * step), y, text[i], scale, invert);   /* Dibujar la letra en su lugar */
		i++;                                                          /* Siguiente letra */
	}
}

/*
 * oled_DrawChar: dibuja una letra de 5 x 7 (mas su espacio, 6 x 8) desde
 * (x, y), con cada punto de scale x scale. Con invert = true queda en
 * negativo. Las letras que no estan en la tabla se dibujan como '?'.
 */
static void oled_DrawChar(int32_t x, int32_t y, char c, int32_t scale, bool invert)
{
	uint32_t code = (uint32_t)(uint8_t)c;             /* Numero ASCII de la letra */
	uint8_t bits;                                     /* Puntos de una columna */
	bool on;                                          /* Si el punto va prendido */

	if ((code < FONT_FIRST) || (code > FONT_LAST)) {  /* Verificamos que este en la tabla */
		code = (uint32_t)'?';                         /* Si no esta, se dibuja '?' */
	}
	for (int32_t col = 0; col < (int32_t)OLED_CHAR_W; col++) {               /* 5 columnas + 1 de espacio */
		bits = (col < 5) ? font5x7[code - FONT_FIRST][col] : 0x00U;          /* La de espacio va vacia */
		for (int32_t row = 0; row < (int32_t)OLED_CHAR_H; row++) {           /* 7 filas + 1 de espacio */
			on = (((uint32_t)bits >> (uint32_t)row) & 1U) != 0U;              /* Punto de la letra */
			if (invert) {
				on = !on;                                                     /* En negativo: al reves */
			}
			for (int32_t dy = 0; dy < scale; dy++) {                          /* Cuadrito de scale x scale */
				for (int32_t dx = 0; dx < scale; dx++) {
					oled_DrawPixel(x + (col * scale) + dx, y + (row * scale) + dy, on);
				}
			}
		}
	}
}
