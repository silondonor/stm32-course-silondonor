/*
 * app.c — Etapa 0 (base): LED de estado y consola serie
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: es la base del dip-coater. El LED de estado (PH1) lo maneja
 * heartbeat.c desde el main, y aqui solo se arranca la consola serie
 * (uart2.c) con los comandos help e info.
 *
 * Hardware: ninguno nuevo. Solo la Nucleo en la adaptadora y el USB.
 */
#include "app.h"               /* Prototipos de app_Init() y app_Loop() */
#include "uart2.h"             /* Consola serie por USART2 */

/*
 * app_Init: se ejecuta una vez al prender.
 * Arranca la consola serie y deja listo el mensaje de inicio.
 */
void app_Init(void)
{
	uart2_Init();                                      /* Configurar el USART2 y sus DMA */
	uart2_SendText("\r\nDip coater: base.\r\n> ");   /* Dejar listo el mensaje de inicio */
}

/*
 * app_Loop: el main la llama sin parar.
 * Atiende la consola serie.
 */
void app_Loop(void)
{
	uart2_Task();                       /* Recibir, ejecutar comandos y enviar */
}

/* Explicacion: toda la parte del USART2 esta en uart2.c, asi cada etapa
   nueva solo agrega lo suyo (pantalla, sensores, motor) sin repetir el
   codigo de la consola. */
