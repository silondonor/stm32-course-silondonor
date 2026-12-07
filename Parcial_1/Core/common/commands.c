/*
 * commands.c — lo que hace cada comando
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: recibe un comando ya separado por el parser, lo ejecuta y arma
 * la respuesta. Aqui no hay nada del UART: solo se decide que hacer.
 */
#include <stdio.h>             // Para snprintf(): armar la respuesta
#include <stdlib.h>            // Para strtol(): pasar texto a numero
#include <string.h>            // Para strcmp(): comparar dos textos
#include "stm32f4xx_hal.h"     // Para HAL_GetTick()
#include "commands.h"          // Prototipos de este archivo
#include "heartbeat.h"         // Para cambiar y leer la velocidad del LED
#include "rgb.h"               // Para el LED RGB y su respiro
#include "display.h"           // Para cambiar la pagina de la OLED
#include "oled.h"              // Para saber si la OLED esta conectada
#include "rtc.h"               // Para el reloj Tiny RTC
#include "mco.h"               // Para cambiar y leer el MCO1
#include "accel.h"             // Para el acelerometro ADXL345

//cabeceras (prototipos) de funciones
static void cmd_blink(const cmd_t *cmd, char *reply, size_t size);
static void cmd_mco(const cmd_t *cmd, char *reply, size_t size);
static void cmd_mco_src(const char *name, char *reply, size_t size);
static void cmd_mco_div(const char *text, char *reply, size_t size);
static const char *cmd_mco_name(mco_source_t source);
static void cmd_rgb(const cmd_t *cmd, char *reply, size_t size);
static void cmd_rgb_color(const cmd_t *cmd, char *reply, size_t size);
static void cmd_rgb_breath(const char *name, char *reply, size_t size);
static void cmd_rgb_speed(const char *text, char *reply, size_t size);
static bool cmd_to_number(const char *text, long *value);
static void cmd_oled(const cmd_t *cmd, char *reply, size_t size);
static void cmd_rtc(const cmd_t *cmd, char *reply, size_t size);
static void cmd_rtc_show(char *reply, size_t size);
static void cmd_rtc_alarm(const cmd_t *cmd, char *reply, size_t size);
static bool cmd_three_numbers(const cmd_t *cmd, long *a, long *b, long *c);
static void cmd_acc(const cmd_t *cmd, char *reply, size_t size);
static void cmd_acc_show(char *reply, size_t size);

/*
 * commands_execute: mira que comando es y hace lo que corresponde.
 * La respuesta queda escrita en 'reply'.
 */
void commands_execute(const cmd_t *cmd, char *reply, size_t size)
{
    if (cmd->too_many_args) {                                       // Verificamos si sobran palabras
        (void)snprintf(reply, size, "error: sobran palabras");   // Responder el error
        return;                                                     // No hacer nada mas
    }
    switch (cmd->id) {                                              // Segun el comando...
    case CMD_HELP:                                                  // "help": lista de comandos
        (void)snprintf(reply, size,
                       "comandos (sin argumentos muestran el estado):\r\n"
                       "  help                      esta lista\r\n"
                       "  info                      tiempo encendida y LED de estado\r\n"
                       "  blink <ms>                velocidad del LED de estado (50 a 5000)\r\n"
                       "  mco                       fuente y divisor del MCO1 (PA8)\r\n"
                       "  mco src <hsi|lse|pll>     fuente del MCO1\r\n"
                       "  mco div <1..5>            divisor del MCO1\r\n"
                       "  rtc                       fecha, hora y alarma\r\n"
                       "  rtc time <hh> <mm> <ss>   poner la hora\r\n"
                       "  rtc date <dd> <mm> <aa>   poner la fecha\r\n"
                       "  rtc alarm <hh> <mm> <ss>  alarma (rtc alarm off la quita)\r\n"
                       "  acc                       aceleracion actual en mg\r\n"
                       "  acc capture               512 datos por eje a 800 Hz\r\n"
                       "  acc data                  mostrar los datos capturados\r\n"
                       "  rgb                       color y modo del LED RGB\r\n"
                       "  rgb color <r> <g> <b>     color, cada uno de 0 a 100 %%\r\n"
                       "  rgb breath <on|off>       respiro\r\n"
                       "  rgb speed <ms>            duracion del respiro (500 a 8000)\r\n"
                       "  oled                      pagina actual de la OLED\r\n"
                       "  oled page <1..4>          1 reloj, 2 rgb, 3 acelerometro, 4 bolita");
        break;
    case CMD_INFO:                                                  // "info": tiempo prendida y velocidad del LED
        (void)snprintf(reply, size, "encendida hace %lu ms, LED de estado cada %lu ms",
                       (unsigned long)HAL_GetTick(), (unsigned long)heartbeat_get_period());
        break;
    case CMD_BLINK:                                                 // "blink": cambiar la velocidad del LED
        cmd_blink(cmd, reply, size);
        break;
    case CMD_MCO:                                                   // "mco": salida de reloj en PA8
        cmd_mco(cmd, reply, size);
        break;
    case CMD_RGB:                                                   // "rgb": LED RGB y su respiro
        cmd_rgb(cmd, reply, size);
        break;
    case CMD_OLED:                                                  // "oled": pagina de la pantalla
        cmd_oled(cmd, reply, size);
        break;
    case CMD_RTC:                                                   // "rtc": reloj Tiny RTC
        cmd_rtc(cmd, reply, size);
        break;
    case CMD_ACC:                                                   // "acc": acelerometro ADXL345
        cmd_acc(cmd, reply, size);
        break;
    case CMD_UNKNOWN:
    default:                                                        // Palabra desconocida
        (void)snprintf(reply, size, "error: el comando '%s' no existe (escriba help)", cmd->name);
        break;
    }
}

/* Explicacion: el help muestra un comando por linea, con lo que hay que
   escribir a la izquierda y para que sirve a la derecha. Los nombres de los
   comandos quedan en ingles y las explicaciones en español. Como el texto
   es largo (unas 1100 letras), en app.c la respuesta y el buffer de envio
   son de 1536. */

/* Explicacion: el programa esta dividido en tres partes: app.c recibe las
   letras por el UART, cmd_parser.c separa las palabras y commands.c decide
   que hacer con el comando. Cada parte se puede cambiar sin tocar las
   otras. El switch llama a la funcion de cada comando segun su id. */

/*
 * cmd_blink: "blink <ms>". Revisa que el numero sea valido y cambia la
 * velocidad del LED.
 */
static void cmd_blink(const cmd_t *cmd, char *reply, size_t size)
{
    char *end = NULL;                       // strtol() deja aqui hasta donde pudo leer
    long period_ms;                         // El numero que escribieron

    if (cmd->argc != 1U) {                                          // Verificamos que haya un solo numero
        (void)snprintf(reply, size, "uso: blink <ms>");           // Decir como se usa
        return;
    }
    period_ms = strtol(cmd->argv[0], &end, 10);                     // Pasar el texto a numero
    if ((end == cmd->argv[0]) || (*end != '\0')) {                  // Verificamos que todo sea numero
        (void)snprintf(reply, size, "error: '%s' no es un numero", cmd->argv[0]);
    } else if ((period_ms < 0L) || !heartbeat_set_period((uint32_t)period_ms)) {   // Verificamos el rango
        (void)snprintf(reply, size, "error: blink acepta de %u a %u ms",
                       HEARTBEAT_MIN_MS, HEARTBEAT_MAX_MS);
    } else {
        (void)snprintf(reply, size, "ok: LED de estado cada %ld ms", period_ms); // Cambio hecho
    }
}

/* Explicacion: strtol() pasa el texto a numero y dice hasta donde pudo
   leer. Si no leyo nada, era algo como "abc"; si sobro texto, era algo
   como "12x". Asi se revisa que todo el argumento sea un numero antes de
   cambiar la velocidad del LED. */

/*
 * cmd_mco: "mco" solo muestra la configuracion; "mco src <hsi|lse|pll>"
 * cambia el reloj y "mco div <1..5>" cambia el prescaler.
 */
static void cmd_mco(const cmd_t *cmd, char *reply, size_t size)
{
    if (cmd->argc == 0U) {                                          // Verificamos si es "mco" solo
        (void)snprintf(reply, size, "mco: por PA8 sale %s / %lu = %lu Hz (mco src <hsi|lse|pll>, mco div <1..5>)",
                       cmd_mco_name(mco_GetSource()),
                       (unsigned long)mco_GetDiv(),
                       (unsigned long)mco_GetFreqHz());             // Mostrar reloj, prescaler y frecuencia
    } else if ((cmd->argc == 2U) && (strcmp(cmd->argv[0], "src") == 0)) {   // Verificamos si es "mco src ..."
        cmd_mco_src(cmd->argv[1], reply, size);
    } else if ((cmd->argc == 2U) && (strcmp(cmd->argv[0], "div") == 0)) {   // Verificamos si es "mco div ..."
        cmd_mco_div(cmd->argv[1], reply, size);
    } else {
        (void)snprintf(reply, size, "uso: mco | mco src <hsi|lse|pll> | mco div <1..5>");   // Decir como se usa
    }
}

/* Explicacion: "mco" es un solo comando en la tabla del parser, pero tiene
   dos formas segun la segunda palabra: "src" cambia el reloj y "div" el
   prescaler. Asi la tabla del parser no se llena de palabras parecidas.
   Si se escribe "mco" solo, responde como esta configurado, y eso sirve
   para comprobarlo aunque no haya osciloscopio. */

/*
 * cmd_mco_src: "mco src <hsi|lse|pll>". Revisa el nombre y cambia el reloj de PA8.
 */
static void cmd_mco_src(const char *name, char *reply, size_t size)
{
    mco_source_t source;                    // Reloj que se pidio

    if (strcmp(name, "hsi") == 0) {                                 // Verificamos cada nombre
        source = MCO_SRC_HSI;
    } else if (strcmp(name, "lse") == 0) {
        source = MCO_SRC_LSE;
    } else if (strcmp(name, "pll") == 0) {
        source = MCO_SRC_PLL;
    } else {
        (void)snprintf(reply, size, "error: mco src acepta hsi, lse o pll");   // Nombre desconocido
        return;
    }
    (void)mco_SetSource(source);                                    // Cambiar el reloj (siempre es valido aqui)
    (void)snprintf(reply, size, "ok: por PA8 sale %s / %lu = %lu Hz", cmd_mco_name(source),
                   (unsigned long)mco_GetDiv(), (unsigned long)mco_GetFreqHz());   // Cambio hecho
}

/*
 * cmd_mco_div: "mco div <1..5>". Revisa el numero y cambia el prescaler.
 */
static void cmd_mco_div(const char *text, char *reply, size_t size)
{
    char *end = NULL;                       // strtol() deja aqui hasta donde pudo leer
    long div;                               // El numero que escribieron

    div = strtol(text, &end, 10);                                   // Pasar el texto a numero
    if ((end == text) || (*end != '\0')) {                          // Verificamos que todo sea numero
        (void)snprintf(reply, size, "error: '%s' no es un numero", text);
    } else if ((div < 0L) || !mco_SetDiv((uint32_t)div)) {          // Verificamos el rango y cambiar
        (void)snprintf(reply, size, "error: mco div acepta de %u a %u", MCO_DIV_MIN, MCO_DIV_MAX);
    } else {
        (void)snprintf(reply, size, "ok: por PA8 sale %s / %ld = %lu Hz", cmd_mco_name(mco_GetSource()),
                       div, (unsigned long)mco_GetFreqHz());        // Cambio hecho
    }
}

/*
 * cmd_mco_name: devuelve el nombre del reloj para escribirlo en la respuesta.
 */
static const char *cmd_mco_name(mco_source_t source)
{
    const char *name;                       // Nombre del reloj

    switch (source) {                                               // Segun el reloj...
    case MCO_SRC_LSE:
        name = "lse";
        break;
    case MCO_SRC_PLL:
        name = "pll";
        break;
    case MCO_SRC_HSI:
    default:
        name = "hsi";
        break;
    }
    return name;
}

/*
 * cmd_rgb: "rgb" solo muestra el color y el modo; "rgb color <r> <g> <b>"
 * escoge el color; "rgb breath <on|off>" prende o apaga el respiro y
 * "rgb speed <ms>" cambia cuanto dura una respiracion.
 */
static void cmd_rgb(const cmd_t *cmd, char *reply, size_t size)
{
    if (cmd->argc == 0U) {                                          // Verificamos si es "rgb" solo
        (void)snprintf(reply, size, "rgb: rojo %lu %%, verde %lu %%, azul %lu %%, %s (%lu ms)",
                       (unsigned long)rgb_GetPercent(RGB_RED),
                       (unsigned long)rgb_GetPercent(RGB_GREEN),
                       (unsigned long)rgb_GetPercent(RGB_BLUE),
                       rgb_IsBreathing() ? "respirando" : "fijo",
                       (unsigned long)rgb_GetSpeed());              // Mostrar color, modo y velocidad
    } else if ((cmd->argc == 4U) && (strcmp(cmd->argv[0], "color") == 0)) {   // Verificamos si es "rgb color ..."
        cmd_rgb_color(cmd, reply, size);
    } else if ((cmd->argc == 2U) && (strcmp(cmd->argv[0], "breath") == 0)) {  // Verificamos si es "rgb breath ..."
        cmd_rgb_breath(cmd->argv[1], reply, size);
    } else if ((cmd->argc == 2U) && (strcmp(cmd->argv[0], "speed") == 0)) {   // Verificamos si es "rgb speed ..."
        cmd_rgb_speed(cmd->argv[1], reply, size);
    } else {
        (void)snprintf(reply, size, "uso: rgb | rgb color <r> <g> <b> | rgb breath <on|off> | rgb speed <ms>");
    }
}

/* Explicacion: igual que "mco", es un solo comando con varias formas segun
   la segunda palabra. Para agregarlo se tocaron las mismas 4 partes de
   siempre: el enum en cmd_parser.h, la tabla en cmd_parser.c, el case
   aqui y el texto de help. commands.c no toca el TIM3 ni el DMA: le pide
   todo a rgb.c, igual que "blink" se lo pide a heartbeat.c. */

/*
 * cmd_rgb_color: "rgb color <r> <g> <b>". Revisa los 3 numeros y deja el color fijo.
 */
static void cmd_rgb_color(const cmd_t *cmd, char *reply, size_t size)
{
    long red;                               // % del rojo
    long green;                             // % del verde
    long blue;                              // % del azul

    if (!cmd_to_number(cmd->argv[1], &red) || !cmd_to_number(cmd->argv[2], &green) ||
        !cmd_to_number(cmd->argv[3], &blue)) {                      // Verificamos que sean numeros
        (void)snprintf(reply, size, "error: rgb color necesita 3 numeros de 0 a 100");
    } else if ((red < 0L) || (green < 0L) || (blue < 0L) ||
               !rgb_SetColor((uint32_t)red, (uint32_t)green, (uint32_t)blue)) {   // Verificamos el rango y cambiar
        (void)snprintf(reply, size, "error: cada color va de 0 a 100 %%");
    } else {
        (void)snprintf(reply, size, "ok: rojo %ld %%, verde %ld %%, azul %ld %%, %s", red, green, blue,
                       rgb_IsBreathing() ? "respirando" : "fijo");
    }
}

/*
 * cmd_rgb_breath: "rgb breath <on|off>". Prende o apaga el respiro del color escogido.
 */
static void cmd_rgb_breath(const char *name, char *reply, size_t size)
{
    if (strcmp(name, "on") == 0) {                                  // Verificamos si es "on"
        if (rgb_BreathOn()) {                                       // Arrancar el respiro
            (void)snprintf(reply, size, "ok: respirando, una respiracion cada %lu ms",
                           (unsigned long)rgb_GetSpeed());
        } else {
            (void)snprintf(reply, size, "error: el DMA del respiro no arranco");
        }
    } else if (strcmp(name, "off") == 0) {                          // Verificamos si es "off"
        rgb_BreathOff();                                            // Dejar el color fijo
        (void)snprintf(reply, size, "ok: color fijo, sin respiro");
    } else {
        (void)snprintf(reply, size, "error: rgb breath acepta on u off");   // Palabra desconocida
    }
}

/*
 * cmd_rgb_speed: "rgb speed <ms>". Revisa el numero y cambia la duracion de una respiracion.
 */
static void cmd_rgb_speed(const char *text, char *reply, size_t size)
{
    long breath_ms;                         // Duracion que se pidio

    if (!cmd_to_number(text, &breath_ms)) {                         // Verificamos que sea numero
        (void)snprintf(reply, size, "error: '%s' no es un numero", text);
    } else if ((breath_ms < 0L) || !rgb_SetSpeed((uint32_t)breath_ms)) {   // Verificamos el rango y cambiar
        (void)snprintf(reply, size, "error: rgb speed acepta de %u a %u ms",
                       RGB_SPEED_MIN_MS, RGB_SPEED_MAX_MS);
    } else {
        (void)snprintf(reply, size, "ok: una respiracion cada %ld ms", breath_ms);
    }
}

/*
 * cmd_to_number: pasa un texto a numero. Devuelve false si el texto no es
 * un numero completo (por ejemplo "abc" o "12x").
 */
static bool cmd_to_number(const char *text, long *value)
{
    char *end = NULL;                       // strtol() deja aqui hasta donde pudo leer

    *value = strtol(text, &end, 10);                                // Pasar el texto a numero
    return (end != text) && (*end == '\0');                         // true si todo el texto era numero
}

/* Explicacion: "rgb color" necesita revisar 3 numeros, por eso se saco la
   revision a esta funcion en vez de repetir lo de strtol() tres veces. Es
   la misma idea que en "blink": si no leyo nada o sobro texto, no era un
   numero. */

/*
 * cmd_oled: "oled" solo muestra la pagina actual; "oled page <1..4>" cambia de pagina.
 */
static void cmd_oled(const cmd_t *cmd, char *reply, size_t size)
{
    long page;                              // Pagina que se pidio

    if (cmd->argc == 0U) {                                          // Verificamos si es "oled" solo
        (void)snprintf(reply, size, "oled: pagina %lu de %u (%s), %s (oled page <1..4>)",
                       (unsigned long)display_GetPage(), DISPLAY_PAGES, display_GetPageName(),
                       oled_IsPresent() ? "conectada" : "no responde");
    } else if ((cmd->argc == 2U) && (strcmp(cmd->argv[0], "page") == 0)) {   // Verificamos si es "oled page ..."
        if (!cmd_to_number(cmd->argv[1], &page)) {                  // Verificamos que sea numero
            (void)snprintf(reply, size, "error: '%s' no es un numero", cmd->argv[1]);
        } else if ((page < 0L) || !display_SetPage((uint32_t)page)) {   // Verificamos el rango y cambiar
            (void)snprintf(reply, size, "error: oled page acepta de 1 a %u", DISPLAY_PAGES);
        } else {
            (void)snprintf(reply, size, "ok: pagina %ld (%s)", page, display_GetPageName());
        }
    } else {
        (void)snprintf(reply, size, "uso: oled | oled page <1..4>");
    }
}

/*
 * cmd_rtc: "rtc" solo muestra fecha, hora y alarma; "rtc time <hh> <mm> <ss>"
 * pone la hora; "rtc date <dd> <mm> <aa>" pone la fecha y
 * "rtc alarm <hh> <mm> <ss>" (o "rtc alarm off") programa la alarma.
 */
static void cmd_rtc(const cmd_t *cmd, char *reply, size_t size)
{
    long a;                                 // Primer numero (horas o dia)
    long b;                                 // Segundo numero (minutos o mes)
    long c;                                 // Tercer numero (segundos o año)

    if (!rtc_IsPresent()) {                                         // Verificamos que el reloj conteste
        (void)snprintf(reply, size, "error: el Tiny RTC no responde (revise VCC a 5V, SCL a PB10, SDA a PB9)");
    } else if (cmd->argc == 0U) {                                   // "rtc" solo
        cmd_rtc_show(reply, size);
    } else if ((cmd->argc == 4U) && (strcmp(cmd->argv[0], "time") == 0)) {    // "rtc time hh mm ss"
        if (!cmd_three_numbers(cmd, &a, &b, &c) ||
            !rtc_SetTime((uint8_t)a, (uint8_t)b, (uint8_t)c)) {     // Verificamos y poner la hora
            (void)snprintf(reply, size, "error: hora no valida (hh 0-23, mm 0-59, ss 0-59)");
        } else {
            cmd_rtc_show(reply, size);                              // Responder con la hora nueva
        }
    } else if ((cmd->argc == 4U) && (strcmp(cmd->argv[0], "date") == 0)) {    // "rtc date dd mm aa"
        if (!cmd_three_numbers(cmd, &a, &b, &c) ||
            !rtc_SetDate((uint8_t)a, (uint8_t)b, (uint8_t)c)) {     // Verificamos y poner la fecha
            (void)snprintf(reply, size, "error: fecha no valida (dd 1-31 segun el mes, mm 1-12, aa 0-99)");
        } else {
            cmd_rtc_show(reply, size);                              // Responder con la fecha nueva
        }
    } else if (strcmp(cmd->argv[0], "alarm") == 0) {                // "rtc alarm ..."
        cmd_rtc_alarm(cmd, reply, size);
    } else {
        (void)snprintf(reply, size, "uso: rtc | rtc time hh mm ss | rtc date dd mm aa | rtc alarm hh mm ss|off");
    }
}

/* Explicacion: son 4 comandos: ver la hora (rtc), poner la hora (rtc
   time), poner la fecha (rtc date) y la alarma (rtc alarm). La alarma
   sirve para verificar que el reloj cuenta bien: se programa para dentro
   de un minuto y la placa avisa sola cuando llega. */

/*
 * cmd_rtc_show: arma la respuesta con fecha, hora y alarma.
 */
static void cmd_rtc_show(char *reply, size_t size)
{
    rtc_time_t now;                         // Hora actual
    rtc_time_t alarm;                       // Hora de la alarma

    rtc_GetTime(&now);                                              // Copiar la ultima hora leida
    if (rtc_GetAlarm(&alarm)) {                                     // Verificamos si hay alarma
        (void)snprintf(reply, size, "fecha %02u/%02u/20%02u, hora %02u:%02u:%02u, alarma %02u:%02u:%02u",
                       now.day, now.month, now.year, now.hours, now.minutes, now.seconds,
                       alarm.hours, alarm.minutes, alarm.seconds);
    } else {
        (void)snprintf(reply, size, "fecha %02u/%02u/20%02u, hora %02u:%02u:%02u, sin alarma",
                       now.day, now.month, now.year, now.hours, now.minutes, now.seconds);
    }
}

/*
 * cmd_rtc_alarm: "rtc alarm hh mm ss" programa la alarma; "rtc alarm off" la quita.
 */
static void cmd_rtc_alarm(const cmd_t *cmd, char *reply, size_t size)
{
    long h;                                 // Horas
    long m;                                 // Minutos
    long s;                                 // Segundos

    if ((cmd->argc == 2U) && (strcmp(cmd->argv[1], "off") == 0)) {     // Verificamos si es "off"
        rtc_ClearAlarm();                                               // Quitar la alarma
        (void)snprintf(reply, size, "ok: sin alarma");
    } else if ((cmd->argc == 4U) && cmd_three_numbers(cmd, &h, &m, &s) &&
               rtc_SetAlarm((uint8_t)h, (uint8_t)m, (uint8_t)s)) {      // Verificamos y programar
        (void)snprintf(reply, size, "ok: alarma a las %02ld:%02ld:%02ld", h, m, s);
    } else {
        (void)snprintf(reply, size, "uso: rtc alarm hh mm ss | rtc alarm off");
    }
}

/*
 * cmd_three_numbers: lee los argumentos 1, 2 y 3 como numeros de 0 a 99.
 * Devuelve false si alguno no es numero o esta fuera de 0..99.
 */
static bool cmd_three_numbers(const cmd_t *cmd, long *a, long *b, long *c)
{
    if (!cmd_to_number(cmd->argv[1], a) || !cmd_to_number(cmd->argv[2], b) ||
        !cmd_to_number(cmd->argv[3], c)) {                          // Verificamos que sean numeros
        return false;
    }
    return (*a >= 0L) && (*a <= 99L) && (*b >= 0L) && (*b <= 99L) &&
           (*c >= 0L) && (*c <= 99L);                               // Verificamos 0..99 (el resto lo revisa rtc.c)
}

/*
 * cmd_acc: "acc" muestra la aceleracion actual; "acc capture" toma 512
 * datos por eje a 800 Hz y "acc data" los manda por la UART.
 */
static void cmd_acc(const cmd_t *cmd, char *reply, size_t size)
{
    if (!accel_IsPresent()) {                                       // Verificamos que el sensor conteste
        (void)snprintf(reply, size, "error: el ADXL345 no responde (revise VCC, CS a 3V3, SDO a GND, PB6/PB7)");
    } else if (cmd->argc == 0U) {                                   // "acc" solo
        cmd_acc_show(reply, size);
    } else if ((cmd->argc == 1U) && (strcmp(cmd->argv[0], "capture") == 0)) {   // "acc capture"
        if (accel_StartCapture()) {                                 // Verificamos que pudo empezar
            (void)snprintf(reply, size, "capturando %u datos por eje a %u Hz...", ACCEL_SAMPLES, ACCEL_RATE_HZ);
        } else {
            (void)snprintf(reply, size, "error: ya hay una captura o un envio en curso");
        }
    } else if ((cmd->argc == 1U) && (strcmp(cmd->argv[0], "data") == 0)) {      // "acc data"
        if (accel_StartDump()) {                                    // Verificamos que haya captura
            (void)snprintf(reply, size, "enviando la captura...");
        } else {
            (void)snprintf(reply, size, "error: no hay captura (escriba acc capture primero)");
        }
    } else {
        (void)snprintf(reply, size, "uso: acc | acc capture | acc data");
    }
}

/* Explicacion: "acc capture" llena los arreglos de 512 datos por eje usando la
   interrupcion del sensor, y "acc data" los presenta por la UART. "acc"
   solo sirve para revisar rapido que el sensor esta midiendo. La captura
   no se hace aqui: aqui solo se arranca, y accel_Task() la llena desde el
   loop; cuando termina, app_loop() avisa. */

/*
 * cmd_acc_show: arma la respuesta con X, Y, Z en mg.
 */
static void cmd_acc_show(char *reply, size_t size)
{
    int32_t x;                              // X en mg
    int32_t y;                              // Y en mg
    int32_t z;                              // Z en mg

    accel_GetMg(&x, &y, &z);                                        // Ultima lectura
    (void)snprintf(reply, size, "acc: x=%ld mg, y=%ld mg, z=%ld mg (1000 mg = 1 g)%s",
                   (long)x, (long)y, (long)z, accel_HasCapture() ? ", hay captura" : "");
}
