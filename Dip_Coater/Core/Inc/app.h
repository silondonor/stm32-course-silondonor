/*
 * app.h — las dos funciones que tiene cada etapa
 * Autor: Simon Londoño Restrepo
 */
#ifndef _APP_H_                  /* Evita incluir el archivo dos veces */
#define _APP_H_

void app_Init(void);   /* Se llama una vez, cuando el reloj y el LED ya funcionan */
void app_Loop(void);   /* Se llama siempre, desde el while (1) del main */

/* Explicacion: el main no sabe que etapa se compilo, solo llama a estas
   dos funciones. Cada etapa (app_0_base y las que se agreguen) tiene su propia version en
   su app.c, y en CMake se escoge cual se compila con la variable APP. Asi
   todas las etapas estan en el mismo proyecto sin que choquen. */

#endif /* _APP_H_ */
