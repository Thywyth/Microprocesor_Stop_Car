#include "project.h"
#include <stdio.h>

#define TASK                 (4u)      /* 1-UART, 2-мотори, 3-HC-SR04, 4-основна */

/* ---- Параметри руху та датчика ---- */
#define PWM_PERIOD_VAL       (1000u)   /* період PWM (такти 1 МГц) -> ~1 кГц */
#define PWM_DUTY_VAL         (700u)    /* фіксована шпаруватість 70% */

#define STOP_CM              (20u)     /* d <= 20 см -> STOP */
#define GO_CM                (25u)     /* d >= 25 см -> рух; 20..25 -> гістерезис */

#define PING_PERIOD_MS       (60u)
#define ECHO_TIMEOUT_MS      (40u)     /* немає Echo -> відмова сенсора */
#define HEARTBEAT_MS         (1000u)

#define DIST_MAX_CM          (400u)
#define US_PER_CM            (58u)

/* ---- Маневр у режимі PATROL ---- */
#define REVERSE_MS           (800u)    /* довше здаємо назад, щоб помітно відʼїхати */
#define TURN_MS              (450u)

/* ---- Стани AUTO ---- */
#define ST_MOVING            (0u)
#define ST_STOPPED           (1u)
#define ST_SENSOR_FAIL       (2u)

/* ---- Режими ---- */
#define MODE_AUTO            (0u)
#define MODE_PATROL          (1u)

/* ---- Під-стани PATROL ---- */
#define P_FORWARD            (0u)
#define P_REVERSE            (1u)
#define P_TURN               (2u)
#define P_FAIL               (3u)

#define SYSTICK_RELOAD       ((CYDEV_BCLK__SYSCLK__HZ / 1000u) - 1u)

volatile uint32 msTicks = 0u;

/* ---- Вимір Echo (isr_Echo) ---- */
volatile uint16 echoStart = 0u;
volatile uint16 echoEnd   = 0u;
volatile uint8  echoDone  = 0u;

void SysTick_Callback(void) { msTicks++; }

uint32 Millis(void)
{
    uint32 t;
    uint8  ints = CyEnterCriticalSection();
    t = msTicks;
    CyExitCriticalSection(ints);
    return t;
}

/* Echo: фронт вгору -> старт, фронт вниз -> кінець. TCPWM рахує ВГОРУ (1 такт = 1 мкс). */
CY_ISR(isr_Echo_Handler)
{
    uint8 level = Pin_Echo_Read();
    Pin_Echo_ClearInterrupt();

    if (level != 0u) { echoStart = (uint16)Timer_us_ReadCounter(); echoDone = 0u; }
    else             { echoEnd   = (uint16)Timer_us_ReadCounter(); echoDone = 1u; }
}

/* ================= Керування моторами (входи INA/INB/INC/IND) =================
   PWM_A -> INA (мотор A вперед),  PWM_B -> INC (мотор B вперед)
   INB, IND -> цифрові (реверс).  Швидкість у форварді = PWM; реверс = повна. */

/* Обидва вперед на фіксованій швидкості */
void Motors_Forward(void)
{
    PWM_A_WriteCompare(PWM_DUTY_VAL);  Pin_INB_Write(0u);   /* ліве вперед 70% */
    PWM_B_WriteCompare(PWM_DUTY_VAL);  Pin_IND_Write(0u);   /* праве вперед 70% */
}

/* Стоп (вибіг) */
void Motors_Stop(void)
{
    PWM_A_WriteCompare(0u);  PWM_B_WriteCompare(0u);
    Pin_INB_Write(0u);       Pin_IND_Write(0u);
}

/* Обидва назад (повна швидкість) */
void Motors_Reverse(void)
{
    PWM_A_WriteCompare(0u);  PWM_B_WriteCompare(0u);  /* передні входи = 0 */
    Pin_INB_Write(1u);       Pin_IND_Write(1u);       /* реверс обох */
}

/* Поворот на місці: A вперед, B назад */
void Motors_SpinRight(void)
{
    PWM_A_WriteCompare(PWM_DUTY_VAL);  Pin_INB_Write(0u);   /* A вперед */
    PWM_B_WriteCompare(0u);            Pin_IND_Write(1u);   /* B назад  */
}

/* ---- HC-SR04: відстань у см (1..DIST_MAX_CM) або 0 = відмова сенсора ---- */
uint16 HCSR04_ReadDistance(void)
{
    uint32 startMs;
    uint16 widthUs, distCm;

    echoDone = 0u;
    Pin_Trig_Write(1u);  CyDelayUs(10u);  Pin_Trig_Write(0u);

    startMs = Millis();
    while (echoDone == 0u)
    {
        if ((Millis() - startMs) > ECHO_TIMEOUT_MS) { return 0u; }
    }

    widthUs = (uint16)(echoEnd - echoStart);
    distCm  = (uint16)(widthUs / US_PER_CM);

    if (distCm > DIST_MAX_CM) { distCm = DIST_MAX_CM; }
    if (distCm == 0u)         { distCm = 1u; }
    return distCm;
}

void SysTick_Init(void)
{
    CySysTickStart();
    CySysTickSetReload(SYSTICK_RELOAD);
    CySysTickClear();
    (void)CySysTickSetCallback(0u, SysTick_Callback);
}

/* Запуск обох PWM-каналів моторів */
void Motors_Init(void)
{
    PWM_A_Start();
    PWM_B_Start();
    Motors_Stop();
}


/* ================================================================== */
#if (TASK == 1u)
/* ---- TASK 1: тест UART + LED ---- */
int main(void)
{
    uint8  ch, led = 0u;
    uint32 lastBlink = 0u;

    CyGlobalIntEnable;
    UART_Start();
    SysTick_Init();

    UART_UartPutString("\r\nTASK1: UART + LED. Type chars (echo), LED blinks 1 Hz.\r\n");

    for (;;)
    {
        ch = (uint8)UART_UartGetChar();
        if (ch != 0u) { UART_UartPutChar(ch); }

        if ((Millis() - lastBlink) >= 500u)
        {
            lastBlink = Millis();  led ^= 1u;  Pin_LED_Write(led);
        }
    }
}

/* ================================================================== */
#elif (TASK == 2u)
/* ---- TASK 2: тест моторів (вперед 2 с / стоп 2 с) ----
   Якщо колесо крутиться назад — поміняй МІСЦЯМИ 2 дроти ЦЬОГО мотора на клемі. */
int main(void)
{
    uint8  phase = 0u;
    uint32 last  = 0u;

    CyGlobalIntEnable;
    UART_Start();
    Motors_Init();
    SysTick_Init();

    UART_UartPutString("\r\nTASK2: motor test (FORWARD 2s / STOP 2s)\r\n");

    for (;;)
    {
        if ((Millis() - last) >= 2000u)
        {
            last = Millis();  phase ^= 1u;
            if (phase != 0u) { Motors_Forward(); UART_UartPutString("motors: FORWARD\r\n"); }
            else             { Motors_Stop();    UART_UartPutString("motors: STOP\r\n"); }
        }
    }
}

/* ================================================================== */
#elif (TASK == 3u)
/* ---- TASK 3: тест HC-SR04 (друк відстані кожні 200 мс) ---- */
int main(void)
{
    char   buf[48];
    uint16 d;
    uint32 last = 0u;

    CyGlobalIntEnable;
    UART_Start();
    Timer_us_Start();
    SysTick_Init();
    isr_Echo_StartEx(isr_Echo_Handler);

    UART_UartPutString("\r\nTASK3: HC-SR04 test (every 200 ms)\r\n");

    for (;;)
    {
        if ((Millis() - last) >= 200u)
        {
            last = Millis();
            d = HCSR04_ReadDistance();
            if (d == 0u) { UART_UartPutString("distance: NO ECHO (sensor/divider/5V?)\r\n"); }
            else { sprintf(buf, "distance: %3u cm\r\n", (unsigned)d); UART_UartPutString(buf); }
        }
    }
}

/* ================================================================== */
#else
/* ---- TASK 4: основна програма (AUTO + PATROL) ---- */
int main(void)
{
    char   buf[64];
    uint8  mode      = MODE_AUTO;
    uint8  state     = ST_STOPPED;
    uint8  prevState = 0xFFu;
    uint8  pstate    = P_FORWARD;
    uint32 maneuver  = 0u;
    uint16 dist      = 0u;
    uint32 lastPing  = 0u;
    uint32 lastBeat  = 0u;
    uint8  ch;

    CyGlobalIntEnable;
    UART_Start();
    Motors_Init();
    Timer_us_Start();
    SysTick_Init();
    isr_Echo_StartEx(isr_Echo_Handler);

    Pin_LED_Write(0u);

    UART_UartPutString("\r\n=== Project 07: Collision-avoidance robot (PSoC 4000S) ===\r\n");
    sprintf(buf, "Keys: '1'=AUTO  '2'=PATROL   STOP<=%u GO>=%u PWM=%u%%\r\n",
            (unsigned)STOP_CM, (unsigned)GO_CM, (unsigned)(PWM_DUTY_VAL / 10u));
    UART_UartPutString(buf);
    UART_UartPutString("MODE: AUTO\r\n");

    for (;;)
    {
        /* --- Перемикання режиму символом з UART --- */
        ch = (uint8)UART_UartGetChar();
        if (ch == '1')
        {
            mode = MODE_AUTO;  state = ST_STOPPED;  prevState = 0xFFu;
            Motors_Stop();  Pin_LED_Write(0u);
            UART_UartPutString(">> MODE AUTO\r\n");
        }
        else if (ch == '2')
        {
            mode = MODE_PATROL;  pstate = P_FORWARD;
            Motors_Forward();  Pin_LED_Write(0u);
            UART_UartPutString(">> MODE PATROL\r\n");
        }

        /* --- Опитування HC-SR04 --- */
        if ((Millis() - lastPing) >= PING_PERIOD_MS)
        {
            lastPing = Millis();
            dist = HCSR04_ReadDistance();

            if (mode == MODE_AUTO)
            {
                if (dist == 0u)                    { state = ST_SENSOR_FAIL; }
                else if (state == ST_SENSOR_FAIL)  { state = (dist >= GO_CM) ? ST_MOVING : ST_STOPPED; }
                else if (dist <= STOP_CM)          { state = ST_STOPPED; }
                else if (dist >= GO_CM)            { state = ST_MOVING; }
                /* 20..25 см -> без змін */

                if (state == ST_MOVING) { Motors_Forward(); Pin_LED_Write(0u); }
                else { Motors_Stop(); if (state == ST_STOPPED) { Pin_LED_Write(1u); } }

                if (state != prevState)
                {
                    prevState = state;
                    if (state == ST_MOVING)       { sprintf(buf, "MOVING  d=%3u cm\r\n", (unsigned)dist); }
                    else if (state == ST_STOPPED) { sprintf(buf, "STOP    d=%3u cm (obstacle)\r\n", (unsigned)dist); }
                    else                          { sprintf(buf, "SENSOR ERROR (no echo)\r\n"); }
                    UART_UartPutString(buf);
                }
            }
            else /* MODE_PATROL */
            {
                /* Сенсор впливає лише коли їдемо вперед. Під час маневру
                   (REVERSE/TURN) ехо ігноруємо, щоб маневр завершився за таймером. */
                if (pstate == P_FORWARD || pstate == P_FAIL)
                {
                    if (dist == 0u)
                    {
                        if (pstate != P_FAIL) { UART_UartPutString("PATROL: SENSOR ERROR\r\n"); }
                        pstate = P_FAIL;  Motors_Stop();
                    }
                    else if (pstate == P_FAIL) { pstate = P_FORWARD;  Motors_Forward(); }
                }

                switch (pstate)
                {
                    case P_FORWARD:
                        Motors_Forward();  Pin_LED_Write(0u);
                        if (dist <= STOP_CM)
                        {
                            Motors_Reverse();  maneuver = Millis();  pstate = P_REVERSE;  Pin_LED_Write(1u);
                            sprintf(buf, "PATROL: obstacle d=%3u -> reverse\r\n", (unsigned)dist);
                            UART_UartPutString(buf);
                        }
                        break;
                    case P_REVERSE:
                        if ((Millis() - maneuver) >= REVERSE_MS)
                        { Motors_SpinRight();  maneuver = Millis();  pstate = P_TURN;  UART_UartPutString("PATROL: turn\r\n"); }
                        break;
                    case P_TURN:
                        if ((Millis() - maneuver) >= TURN_MS)
                        { Motors_Forward();  pstate = P_FORWARD;  Pin_LED_Write(0u);  UART_UartPutString("PATROL: forward\r\n"); }
                        break;
                    default: break;
                }
            }
        }

        /* --- Heartbeat раз на секунду --- */
        if ((Millis() - lastBeat) >= HEARTBEAT_MS)
        {
            lastBeat = Millis();
            if ((mode == MODE_AUTO   && state  == ST_SENSOR_FAIL) ||
                (mode == MODE_PATROL && pstate == P_FAIL))
            {
                Pin_LED_Write(Pin_LED_Read() ^ 1u);
                UART_UartPutString("[hb] SENSOR ERROR\r\n");
            }
            else
            {
                sprintf(buf, "[hb] %s d=%3u cm\r\n",
                        (mode == MODE_AUTO) ? "AUTO  " : "PATROL", (unsigned)dist);
                UART_UartPutString(buf);
            }
        }
    }
}
#endif

/* [] END OF FILE */
