/*
 * cmd_parser.c — separa una linea de texto en comando y argumentos
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: recibe una linea como "blink 500", la parte en palabras y busca
 * la primera en una tabla para saber que comando es. Aqui no hay nada del
 * micro, asi que tambien se podria probar en el PC.
 */
#include <string.h>            // Para strcmp(): comparar dos textos
#include "cmd_parser.h"        // Tipos y prototipos de este archivo

// Una fila de la tabla: la palabra que se escribe y su comando
typedef struct {
    const char *name;          // Palabra que se escribe
    cmd_id_t    id;            // Comando que le corresponde
} cmd_entry_t;

// Tabla de comandos: palabra escrita -> comando
static const cmd_entry_t cmd_table[] = {
    { "help",  CMD_HELP  },
    { "info",  CMD_INFO  },
    { "blink", CMD_BLINK },
    { "mco",   CMD_MCO   },    // Salida de reloj MCO1
    { "rgb",   CMD_RGB   },    // LED RGB y su respiro
    { "oled",  CMD_OLED  },    // Pagina de la pantalla OLED
    { "rtc",   CMD_RTC   },    // Reloj Tiny RTC (DS1307)
    { "acc",   CMD_ACC   },    // Acelerometro ADXL345
};

#define CMD_TABLE_LEN  (sizeof cmd_table / sizeof cmd_table[0])   // Cuantas filas tiene la tabla

//cabeceras (prototipos) de funciones
static bool is_separator(char c);

/* Explicacion: esto cuenta cuantos comandos hay en la tabla dividiendo el
   tamaño de toda la tabla entre el tamaño de una fila. Asi, si se agrega
   un comando nuevo, no hay que cambiar el numero a mano. */

/*
 * cmd_parse: parte la linea en palabras y llena 'cmd'.
 * La primera palabra es el comando; las demas son los argumentos.
 * Devuelve false si la linea estaba vacia.
 */
bool cmd_parse(char *line, cmd_t *cmd)
{
    const char *words[CMD_MAX_ARGS + 1U];   // Donde empieza cada palabra (comando + argumentos)
    uint8_t word_count = 0U;                // Cuantas palabras van
    char *cursor = line;                    // Va recorriendo la linea letra por letra

    cmd->too_many_args = false;             // Por ahora no sobran palabras

    // 1. Partir la linea en palabras: cada espacio se vuelve '\0'
    while (*cursor != '\0') {                              // Hasta llegar al final de la linea
        if (is_separator(*cursor)) {                       // Verificamos si es espacio, tab o Enter
            *cursor = '\0';                                // Cambiarlo por "fin de texto"
            cursor++;                                      // Pasar a la siguiente letra
        } else if (word_count == (CMD_MAX_ARGS + 1U)) {    // Verificamos si ya no caben mas palabras
            cmd->too_many_args = true;                     // Marcar que sobran
            break;                                         // Dejar de leer
        } else {
            words[word_count] = cursor;                    // Aqui empieza una palabra
            word_count++;                                  // Una palabra mas
            while ((*cursor != '\0') && !is_separator(*cursor)) {   // Saltar las letras de la palabra
                cursor++;
            }
        }
    }
    if (word_count == 0U) {                 // Verificamos si no habia ninguna palabra
        return false;                       // Linea vacia
    }

    // 2. Buscar la primera palabra en la tabla
    cmd->name = words[0];                   // Guardar el comando tal como se escribio
    cmd->id = CMD_UNKNOWN;                  // Por defecto: desconocido
    for (size_t i = 0U; i < CMD_TABLE_LEN; i++) {          // Revisar cada fila de la tabla
        if (strcmp(words[0], cmd_table[i].name) == 0) {   // Verificamos si la palabra es igual
            cmd->id = cmd_table[i].id;                     // Se encontro
            break;                                         // Ya no buscar mas
        }
    }

    // 3. Las palabras que quedan son los argumentos
    cmd->argc = (uint8_t)(word_count - 1U);                // Todas menos el comando
    for (uint8_t i = 0U; i < cmd->argc; i++) {             // Recorrer los argumentos
        cmd->argv[i] = words[i + 1U];                      // Guardar donde empieza cada uno
    }
    return true;                            // La linea tenia algo
}

/* Explicacion: el parser no copia nada, solo cambia los espacios por '\0'
   (fin de texto) y anota donde empieza cada palabra. Asi "blink 500" queda
   como dos palabras separadas: "blink" y "500". Despues se busca la
   primera en la tabla para saber que comando es, y las demas quedan como
   argumentos. */

/*
 * is_separator: dice si una letra separa palabras (espacio, tab o Enter).
 */
static bool is_separator(char c)
{
    return (c == ' ') || (c == '\t') || (c == '\r') || (c == '\n');   // true si es un separador
}
