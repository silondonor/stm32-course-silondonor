/*
 * uart2.h — consola serie por USART2 (PA2 = TX, PA3 = RX) con DMA
 * Autor: Simon Londoño Restrepo
 */
#ifndef _UART2_H_              /* Evita incluir el archivo dos veces */
#define _UART2_H_

void uart2_Init(void);                     /* Prepara el USART2 con sus DMA y arranca la recepcion */
void uart2_Task(void);                     /* Atiende lo recibido y manda lo pendiente (va en el loop) */
void uart2_SendText(const char *text);     /* Deja un texto listo para enviar */

#endif /* _UART2_H_ */
