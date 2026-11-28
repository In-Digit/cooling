#ifndef FANCONTROL_H
#define FANCONTROL_H

#include <Arduino.h>
#include "config.h"

// =========== Состояния конечного автомата ==============
enum FanState : uint8_t {
    STATE_NORMAL = 0,      // есть стрим от шлюза
    STATE_AUTONOMOUS,      // стрима нет, работаем от локального NTC
    STATE_EMERGENCY        // нет ни стрима, ни датчика
};

// =========== Режимы работы вентиляторов ================
enum FanControlMode : uint8_t {
    FAN_MODE_NORMAL = 1,   // обычный режим, "догонялки" с порогом 25
    FAN_MODE_CITY   = 2,   // пробка, оба вентилятора синхронно (второй +20%)
    FAN_MODE_HIGHWAY = 3   // трасса, "догонялки" с порогом 64 (зеркально)
};

// =========== Глобальные переменные =====================
extern uint8_t appliedPWM1;    // текущее значение сервы 1 (0-180)
extern uint8_t appliedPWM2;    // текущее значение сервы 2 (0-180)
extern uint8_t targetPWM1;     // целевое значение сервы 1 (0-180)
extern uint8_t targetPWM2;     // целевое значение сервы 2 (0-180)
extern FanState currentState;  // текущее состояние конечного автомата
extern uint8_t fanMode;        // результирующий режим (FAN_MODE_*)
extern bool holdPending;       // флаг удержания (запрет увеличения оборотов)

// =========== Данные OBD-стрима =========================
extern bool streamValid;       // валидность стрима (не протух)
extern float obdCoolantTemp;   // температура ОЖ из стрима (°C)
extern uint16_t obdRPM;        // обороты двигателя из стрима
extern uint8_t obdSpeed;       // скорость автомобиля (км/ч)
extern uint8_t obdFlags;       // флаги состояния
extern uint8_t streamFanMode;  // режим движения, полученный из OBD-стрима (1, 2, 3)
extern uint32_t lastStreamTime; // время последнего стрим-пакета

// =========== Флаг нового стрима (для отладки) ==========
extern bool newStreamReceived;

// =========== Функции ===================================
void initFanControl();                          // инициализация серв и реле
void processFanControl();                       // главный цикл управления
void handleStreamPacket(const uint8_t* data, size_t len); // приём стрим-пакета

#endif