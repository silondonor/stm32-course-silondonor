/*
 * cmd_parser.h — separa una linea de texto en comando y argumentos
 * Autor: Simon Londoño Restrepo
 */
#ifndef _CMD_PARSER_H_           /* Evita incluir el archivo dos veces */
#define _CMD_PARSER_H_

#include <stdbool.h>           /* Para usar bool */
#include <stdint.h>            /* Para usar uint8_t */

#define CMD_MAX_ARGS  4U       /* Maximo de palabras que se aceptan despues del comando */

/* Lista de comandos (cada uno con su propio valor) */
typedef enum {
	CMD_HELP,                  /* "help" */
	CMD_INFO,                  /* "info" */
	CMD_I2C,                   /* "i2c": busca dispositivos en el bus */
	CMD_AMB,                   /* "amb": temperatura y humedad */
	CMD_ENC,                   /* "enc": posicion y presiones del encoder */
	CMD_PAGE,                  /* "page [1..4]": ver o cambiar la pantalla */
	CMD_RECIPE,                /* "recipe": ver la receta y el estado */
	CMD_MOTOR,                 /* "motor [on|off]": habilitar o soltar el motor */
	CMD_MOVE,                  /* "move <mm> [mm/s]": mover relativo */
	CMD_GOTO,                  /* "goto <mm> [mm/s]": ir a una posicion desde el cero */
	CMD_STOP,                  /* "stop": parar el motor y la corrida */
	CMD_ZERO,                  /* "zero": la posicion actual pasa a ser el cero */
	CMD_POS,                   /* "pos": posicion y estado del eje */
	CMD_SET,                   /* "set <parametro> <valor>": cambiar la receta */
	CMD_RUN,                   /* "run": arrancar la corrida */
	CMD_HOME,                  /* "home": buscar el final de carrera */
	CMD_LIMIT,                 /* "limit": estado del final de carrera */
	CMD_TEMP,                  /* "temp": temperatura del baño y calefactor */
	CMD_HEAT,                  /* "heat <C>|off": objetivo del calefactor */
	CMD_SAVE,                  /* "save": guardar la receta en la flash */
	CMD_STATUS,                /* "status": todo el estado en una linea */
	CMD_DEFAULTS,              /* "defaults": receta por defecto */
	CMD_UNKNOWN                /* Cualquier palabra que no este en la lista */
} cmd_id_t;

/* Lo que sale de separar una linea */
typedef struct {
	cmd_id_t    id;                       /* Que comando es (CMD_UNKNOWN si no esta en la lista) */
	const char *name;                     /* La primera palabra, tal como se escribio */
	uint8_t     argc;                     /* Cuantas palabras hay despues del comando */
	const char *argv[CMD_MAX_ARGS];       /* Esas palabras (argumentos) */
	bool        too_many_args;            /* true si escribieron demasiadas palabras */
} cmd_t;

/* Separa 'line' en palabras y dice que comando es. Devuelve false si la linea esta vacia. */
bool cmdParser_Parse(char *line, cmd_t *cmd);

#endif /* _CMD_PARSER_H_ */
