/*
 * cmd_parser.h — separa una linea de texto en comando y argumentos
 * Autor: Simon Londoño Restrepo
 */
#ifndef CMD_PARSER_H           // Evita incluir el archivo dos veces
#define CMD_PARSER_H

#include <stdbool.h>           // Para usar bool
#include <stdint.h>            // Para usar uint8_t

#define CMD_MAX_ARGS  4U       // Maximo de palabras que se aceptan despues del comando

// Lista de comandos (cada uno con su propio valor)
typedef enum {
    CMD_HELP,                  // "help"
    CMD_INFO,                  // "info"
    CMD_BLINK,                 // "blink <ms>"
    CMD_MCO,                   // "mco", "mco src <hsi|lse|pll>", "mco div <1..5>"
    CMD_RTC,                   // "rtc", "rtc time <hh> <mm> <ss>", "rtc date <dd> <mm> <aa>", "rtc alarm <hh> <mm> <ss>|off"
    CMD_OLED,                  // "oled", "oled page <1..4>"
    CMD_RGB,                   // "rgb", "rgb color <r> <g> <b>", "rgb breath <on|off>", "rgb speed <ms>"
    CMD_ACC,                   // "acc", "acc capture", "acc data"
    CMD_UNKNOWN                // Cualquier palabra que no este en la lista
} cmd_id_t;

// Lo que sale de separar una linea
typedef struct {
    cmd_id_t    id;                       // Que comando es (CMD_UNKNOWN si no esta en la lista)
    const char *name;                     // La primera palabra, tal como se escribio
    uint8_t     argc;                     // Cuantas palabras hay despues del comando
    const char *argv[CMD_MAX_ARGS];       // Esas palabras (argumentos)
    bool        too_many_args;            // true si escribieron demasiadas palabras
} cmd_t;

// Separa 'line' en palabras y dice que comando es. Devuelve false si la linea esta vacia.
bool cmd_parse(char *line, cmd_t *cmd);

#endif
