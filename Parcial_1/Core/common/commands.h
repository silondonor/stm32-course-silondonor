/*
 * commands.h — lo que hace cada comando
 * Autor: Simon Londoño Restrepo
 */
#ifndef COMMANDS_H             // Evita incluir el archivo dos veces
#define COMMANDS_H

#include <stddef.h>            // Para usar size_t
#include "cmd_parser.h"        // Para el tipo cmd_t

// Ejecuta el comando y escribe la respuesta (una linea) en 'reply'
void commands_execute(const cmd_t *cmd, char *reply, size_t reply_size);

#endif
