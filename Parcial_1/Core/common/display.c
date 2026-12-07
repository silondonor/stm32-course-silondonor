/*
 * display.c — paginas de la OLED: reloj, LED RGB, acelerometro y bolita
 * Autor: Simon Londoño Restrepo
 *
 * Que hace: decide que se dibuja en la OLED. Hay 4 paginas y se cambian
 * con el comando "oled page <1..4>":
 *   1. Reloj: hora, fecha y alarma del Tiny RTC.
 *   2. LED RGB: % de cada color, barras, modo y velocidad del respiro.
 *   3. Acelerometro: X, Y, Z del ADXL345 en g.
 *   4. Bolita: una bolita que se mueve segun la inclinacion (nivel de burbuja).
 * Cada 200 ms se vuelve a dibujar la pagina actual y se manda a la OLED.
 * Cuando suena la alarma del RTC, un aviso tapa la pagina durante 5 s.
 */
#include <stdio.h>             // Para snprintf(): armar los textos
#include "stm32f4xx_hal.h"     // Para HAL_GetTick()
#include "display.h"           // Prototipos de este archivo
#include "oled.h"              // Para dibujar en la OLED
#include "rgb.h"               // Para leer el estado del LED RGB
#include "rtc.h"               // Para leer la hora del Tiny RTC
#include "accel.h"             // Para leer el acelerometro ADXL345

#define DISPLAY_REFRESH_MS  200U   // Cada cuanto se redibuja la pantalla
#define DISPLAY_BALL_MS     40U    // Refresco de la pagina de la bolita (25 imagenes por segundo)
#define BAR_X               24     // Donde empiezan las barras del RGB
#define BAR_W_MAX           100    // Largo de una barra al 100 %
#define DISPLAY_ALARM_MS    5000U  // Cuanto dura el aviso de alarma en pantalla
#define BALL_RADIUS         4      // Radio de la bolita
#define BALL_RANGE_X        58     // Cuanto se corre la bolita en X con 1 g (sin salirse del marco)
#define BALL_RANGE_Y        20     // Cuanto se corre la bolita en Y con 1 g

static uint32_t current_page = 1U;     // Pagina que se muestra
static uint32_t last_refresh = 0U;     // Ultima vez que se redibujo (ms)
static bool alarm_showing = false;     // true mientras se muestra el aviso de alarma
static uint32_t alarm_start = 0U;      // Cuando empezo el aviso (ms)

//cabeceras (prototipos) de funciones
static void display_DrawHeader(const char *title);
static void display_PageClock(void);
static void display_PageRgb(void);
static void display_PageAccel(void);
static void display_PageBall(void);
static void display_PageAlarm(void);
static void display_DrawG(int32_t y, const char *label, int32_t mg);
static int32_t display_Limit(int32_t value, int32_t min, int32_t max);
static void display_DrawBar(int32_t y, const char *label, uint32_t percent);

/*
 * display_Init: prende la OLED. Si no esta conectada, el resto del
 * programa sigue funcionando sin pantalla.
 */
void display_Init(void)
{
    (void)oled_Init();                 // Prender la OLED (false si no contesta)
    last_refresh = HAL_GetTick();      // Empezar a contar desde ahora
}

/*
 * display_Task: se llama una y otra vez desde app_loop(). Cada 200 ms
 * borra la imagen, dibuja la pagina actual y la manda a la OLED.
 */
void display_Task(void)
{
    uint32_t refresh_ms = DISPLAY_REFRESH_MS;                    // Normal: cada 200 ms

    if ((current_page == 4U) && !alarm_showing) {                // Verificamos si es la bolita
        refresh_ms = DISPLAY_BALL_MS;                            // La bolita: cada 40 ms
    }
    if ((HAL_GetTick() - last_refresh) < refresh_ms) {           // Verificamos si ya paso el tiempo
        return;                                                  // Todavia no: no hacer nada
    }
    last_refresh = HAL_GetTick();      // Guardar la hora de este refresco

    oled_Clear();                      // Imagen en blanco
    if (alarm_showing && ((HAL_GetTick() - alarm_start) >= DISPLAY_ALARM_MS)) {   // Verificamos si ya pasaron los 5 s
        alarm_showing = false;                                                   // Quitar el aviso
    }
    if (alarm_showing) {               // Verificamos si hay aviso de alarma
        display_PageAlarm();           // El aviso tapa la pagina actual
        (void)oled_Update();           // Mandar la imagen
        return;
    }
    switch (current_page) {            // Segun la pagina...
    case 2U:
        display_PageRgb();
        break;
    case 3U:
        display_PageAccel();
        break;
    case 4U:
        display_PageBall();
        break;
    case 1U:
    default:
        display_PageClock();
        break;
    }
    (void)oled_Update();               // Mandar la imagen (si no hay pantalla, no hace nada)
}

/* Explicacion: la pantalla no se redibuja en cada vuelta del loop sino
   cada 200 ms (5 veces por segundo), que es suficiente para numeros y
   texto. La bolita se mueve, y a 5 imagenes por segundo se ve a saltos;
   por eso en esa pagina se redibuja cada 40 ms (25 por segundo, como un
   video). No se puede mucho mas rapido: mandar la imagen completa (1024
   bytes) por el I2C a 400 kHz tarda unos 25 ms. Se compara HAL_GetTick() (los ms desde que prendio, que cuenta
   el SysTick) con la ultima vez que se dibujo; asi no se usa ningun
   HAL_Delay() y el loop nunca se queda esperando, salvo los ~25 ms que
   tarda mandar la imagen por el I2C. */

/*
 * display_SetPage: cambia de pagina. Devuelve false si no esta entre 1 y 4.
 */
bool display_SetPage(uint32_t page)
{
    if ((page < 1U) || (page > DISPLAY_PAGES)) {   // Verificamos el rango
        return false;                              // No se cambia nada
    }
    current_page = page;                           // Guardar la pagina nueva
    last_refresh = HAL_GetTick() - DISPLAY_REFRESH_MS;   // Redibujar en la siguiente vuelta del loop
    return true;
}

/*
 * display_GetPage: devuelve la pagina actual (la usa el comando "oled").
 */
uint32_t display_GetPage(void)
{
    return current_page;               // Pagina actual
}

/*
 * display_GetPageName: devuelve el nombre de la pagina actual.
 */
const char *display_GetPageName(void)
{
    const char *name;                  // Nombre de la pagina

    switch (current_page) {
    case 2U:
        name = "led rgb";
        break;
    case 3U:
        name = "acelerometro";
        break;
    case 4U:
        name = "bolita";
        break;
    case 1U:
    default:
        name = "reloj";
        break;
    }
    return name;
}

/*
 * display_ShowAlarm: muestra el aviso de alarma durante 5 s. Despues la
 * pantalla vuelve sola a la pagina que estaba.
 */
void display_ShowAlarm(void)
{
    alarm_showing = true;                                // Prender el aviso
    alarm_start = HAL_GetTick();                         // Empezar a contar los 5 s
    last_refresh = HAL_GetTick() - DISPLAY_REFRESH_MS;   // Redibujar en la siguiente vuelta del loop
}

/* ---- Paginas -------------------------------------------------------- */

/*
 * display_DrawHeader: titulo arriba, la hora del Tiny RTC a la derecha y
 * una linea debajo. Asi la hora se ve en todas las paginas.
 */
static void display_DrawHeader(const char *title)
{
    char text[12];                     // Texto "hh:mm:ss"
    rtc_time_t now;                    // Hora actual

    oled_DrawText(0, 0, title);                                         // Titulo
    if (rtc_IsPresent()) {                                              // Verificamos que el reloj conteste
        rtc_GetTime(&now);                                              // Copiar la ultima hora leida
        (void)snprintf(text, sizeof text, "%02u:%02u:%02u", now.hours, now.minutes, now.seconds);
    } else {
        (void)snprintf(text, sizeof text, "--:--:--");                  // Sin reloj
    }
    oled_DrawText((int32_t)OLED_WIDTH - (8 * (int32_t)OLED_CHAR_W), 0, text);   // A la derecha (8 letras)
    oled_FillRect(0, 10, (int32_t)OLED_WIDTH, 1);                       // Linea debajo del titulo
}

/*
 * display_PageClock: pagina 1, hora, fecha y alarma del Tiny RTC.
 */
static void display_PageClock(void)
{
    char text[22];                     // Una linea de texto (21 letras maximo)
    rtc_time_t now;                    // Hora actual
    rtc_time_t alarm;                  // Hora de la alarma

    display_DrawHeader("RELOJ");
    if (!rtc_IsPresent()) {                                        // Verificamos que el reloj conteste
        oled_DrawText(0, 28, "Tiny RTC no responde");
        return;
    }
    rtc_GetTime(&now);                                             // Copiar la ultima hora leida
    (void)snprintf(text, sizeof text, "Hora:  %02u:%02u:%02u", now.hours, now.minutes, now.seconds);
    oled_DrawText(8, 20, text);
    (void)snprintf(text, sizeof text, "Fecha: %02u/%02u/20%02u", now.day, now.month, now.year);
    oled_DrawText(8, 32, text);
    if (rtc_GetAlarm(&alarm)) {                                    // Verificamos si hay alarma
        (void)snprintf(text, sizeof text, "Alarma: %02u:%02u:%02u", alarm.hours, alarm.minutes, alarm.seconds);
    } else {
        (void)snprintf(text, sizeof text, "Alarma: no");
    }
    oled_DrawText(8, 48, text);
}

/*
 * display_PageRgb: pagina 2, el % de cada color con su barra, y si el LED
 * esta fijo o respirando.
 */
static void display_PageRgb(void)
{
    char text[22];                     // Una linea de texto (21 letras maximo)

    display_DrawHeader("LED RGB");
    display_DrawBar(16, "R", rgb_GetPercent(RGB_RED));     // Barra del rojo
    display_DrawBar(28, "G", rgb_GetPercent(RGB_GREEN));   // Barra del verde
    display_DrawBar(40, "B", rgb_GetPercent(RGB_BLUE));    // Barra del azul
    if (rgb_IsBreathing()) {                                          // Verificamos el modo
        (void)snprintf(text, sizeof text, "Respira: %lu ms", (unsigned long)rgb_GetSpeed());
    } else {
        (void)snprintf(text, sizeof text, "Fijo");
    }
    oled_DrawText(0, 54, text);                            // Modo abajo
}

/*
 * display_DrawBar: una fila con la letra del color, una barra proporcional
 * al % y el numero.
 */
static void display_DrawBar(int32_t y, const char *label, uint32_t percent)
{
    char text[6];                      // Texto "100%"
    int32_t width = ((int32_t)percent * (BAR_W_MAX - 30)) / 100;   // Largo de la barra (deja espacio al numero)

    oled_DrawText(0, y, label);                            // Letra del color
    oled_DrawRect(10, y, BAR_W_MAX - 28, 8);               // Borde de la barra
    oled_FillRect(11, y + 1, width, 6);                    // Relleno segun el %
    (void)snprintf(text, sizeof text, "%lu%%", (unsigned long)percent);
    oled_DrawText(BAR_W_MAX - 12, y, text);                // Numero a la derecha
}

/* Explicacion: cada barra es un rectangulo vacio (el 100 %) con otro lleno
   por dentro, tan largo como el % del color. Asi se ve de un vistazo la
   mezcla: por ejemplo un morado tiene llenas la R y la B. */

/*
 * display_PageAccel: pagina 3, valores X, Y, Z del ADXL345 en g.
 */
static void display_PageAccel(void)
{
    char text[22];                     // Una linea de texto (21 letras maximo)
    int32_t x;                         // X en mg
    int32_t y;                         // Y en mg
    int32_t z;                         // Z en mg

    display_DrawHeader("ACELEROMETRO");
    if (!accel_IsPresent()) {                              // Verificamos que el sensor conteste
        oled_DrawText(0, 28, "ADXL345 no responde");
        return;
    }
    accel_GetMg(&x, &y, &z);                               // Ultima lectura
    display_DrawG(16, "X", x);                             // Una fila por eje
    display_DrawG(28, "Y", y);
    display_DrawG(40, "Z", z);
    (void)snprintf(text, sizeof text, "%u Hz %s", ACCEL_RATE_HZ,
                   accel_HasCapture() ? "con captura" : "sin captura");
    oled_DrawText(0, 54, text);                            // Estado abajo
}

/*
 * display_DrawG: una fila "X: -0.98 g" a partir del valor en mg.
 */
static void display_DrawG(int32_t y, const char *label, int32_t mg)
{
    char text[22];                     // Texto de la fila
    int32_t value = (mg < 0) ? -mg : mg;   // Valor sin signo

    (void)snprintf(text, sizeof text, "%s: %c%ld.%02ld g", label, (mg < 0) ? '-' : '+',
                   (long)(value / 1000), (long)((value % 1000) / 10));
    oled_DrawText(16, y, text);
}

/* Explicacion: el sensor da mg (1000 mg = 1 g) y aqui se muestra en g con
   2 decimales, sin usar float: la parte entera es mg / 1000 y los
   decimales salen del resto. El signo se escribe aparte para que -0.50 no
   salga como 0.50. Quieto y plano, Z debe marcar cerca de +1.00 g (la
   gravedad) y X, Y cerca de 0. */

/*
 * display_PageBall: pagina 4, un marco con una bolita que se corre segun
 * la inclinacion, como un nivel de burbuja.
 */
static void display_PageBall(void)
{
    int32_t center_x = (int32_t)OLED_WIDTH / 2;          // Centro del marco en X
    int32_t center_y = 37;                               // Centro del marco en Y (debajo del titulo)
    int32_t x;                                           // X en mg
    int32_t y;                                           // Y en mg
    int32_t z;                                           // Z en mg (no se usa)
    int32_t ball_x;                                      // Donde se dibuja la bolita
    int32_t ball_y;

    display_DrawHeader("BOLITA");
    oled_DrawRect(0, 12, (int32_t)OLED_WIDTH, 52);       // Marco por donde se mueve la bolita
    oled_FillRect(center_x, 34, 1, 7);                   // Cruz pequeña en el centro
    oled_FillRect(center_x - 3, center_y, 7, 1);
    accel_GetMg(&x, &y, &z);                             // Ultima lectura
    ball_x = center_x - ((x * BALL_RANGE_X) / 1000);     // 1 g de inclinacion = hasta el borde
    ball_y = center_y + ((y * BALL_RANGE_Y) / 1000);
    ball_x = display_Limit(ball_x, center_x - BALL_RANGE_X, center_x + BALL_RANGE_X);   // Que no se salga
    ball_y = display_Limit(ball_y, center_y - BALL_RANGE_Y, center_y + BALL_RANGE_Y);
    oled_FillCircle(ball_x, ball_y, BALL_RADIUS);        // La bolita
}

/* Explicacion: es como un nivel de burbuja. Con el sensor plano, la
   gravedad cae toda en Z y X, Y valen 0: la bolita queda en el centro. Al
   inclinarlo, parte de la gravedad pasa a X o a Y (hasta 1 g si se pone
   de lado) y la bolita se corre hacia el lado que baja. 1 g equivale a
   llegar al borde del marco, y display_Limit() evita que se salga. Si en
   la placa se mueve al reves, se cambia el signo (- por +) de ese eje. */

/*
 * display_Limit: deja 'value' entre 'min' y 'max'.
 */
static int32_t display_Limit(int32_t value, int32_t min, int32_t max)
{
    if (value < min) {                 // Verificamos si se paso por abajo
        return min;
    }
    if (value > max) {                 // Verificamos si se paso por arriba
        return max;
    }
    return value;
}

/*
 * display_PageAlarm: aviso de alarma, un marco doble con "ALARMA" y la
 * hora en que sono. El marco de adentro titila en cada refresco.
 */
static void display_PageAlarm(void)
{
    char text[12];                     // Texto "hh:mm:ss"
    rtc_time_t alarm;                  // Hora de la alarma

    oled_DrawRect(0, 0, (int32_t)OLED_WIDTH, (int32_t)OLED_HEIGHT);   // Marco de afuera
    if ((((HAL_GetTick() - alarm_start) / DISPLAY_REFRESH_MS) % 2U) == 0U) {   // Verificamos si toca marco de adentro
        oled_DrawRect(3, 3, (int32_t)OLED_WIDTH - 6, (int32_t)OLED_HEIGHT - 6);   // Marco de adentro (titila)
    }
    oled_DrawText(46, 20, "ALARMA");                                  // 6 letras x 6 puntos = 36: centrado
    (void)rtc_GetAlarm(&alarm);                                       // Hora programada
    (void)snprintf(text, sizeof text, "%02u:%02u:%02u", alarm.hours, alarm.minutes, alarm.seconds);
    oled_DrawText(40, 36, text);                                      // 8 letras x 6 puntos = 48: centrado
}

/* Explicacion: el aviso no es una pagina mas, sino algo que "tapa" la
   pagina actual por 5 s. display_ShowAlarm() solo guarda cuando empezo;
   display_Task() compara con HAL_GetTick() y, cuando pasan los 5 s, vuelve
   sola a la pagina que estaba. El marco de adentro se dibuja una vez si y
   otra no (cada 200 ms), por eso titila y llama la atencion. */
