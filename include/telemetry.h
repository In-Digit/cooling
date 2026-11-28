#ifndef TELEMETRY_H
#define TELEMETRY_H

#include <Arduino.h>
#include "config.h"

// ======================== Функции ============================

// Инициализация (если потребуется)
void initTelemetry();

// Формирование и отправка телеметрического пакета 0xDD
// Вызывать с периодом TELEMETRY_INTERVAL (если tcpConnected и moduleRegistered)
void sendTelemetry();

#endif