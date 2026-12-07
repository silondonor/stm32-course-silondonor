/*
 * app.h — las dos funciones del programa principal (app.c)
 * Autor: Simon Londoño Restrepo
 */
#ifndef APP_H                  // Evita incluir el archivo dos veces
#define APP_H

void app_init(void);   // Se llama una vez, cuando el reloj y el LED ya funcionan
void app_loop(void);   // Se llama siempre, desde el while (1) del main

/* Explicacion: el main no sabe que hay dentro de app.c, solo llama a estas
   dos funciones: app_init() prepara la UART y app_loop() hace el trabajo
   de cada vuelta. */

#endif
