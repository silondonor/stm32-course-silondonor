/*
 * commands.h — lo que hace cada comando
 * Autor: Simon Londoño Restrepo
 */
#ifndef _COMMANDS_H_             /* Evita incluir el archivo dos veces */
#define _COMMANDS_H_

#include <stddef.h>            /* Para usar size_t */
#include "cmd_parser.h"        /* Para el tipo cmd_t */

/* Ejecuta el comando y escribe la respuesta (una linea) en 'reply' */
void commands_Execute(const cmd_t *cmd, char *reply, size_t reply_size);

#endif /* _COMMANDS_H_ */
