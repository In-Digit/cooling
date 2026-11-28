#ifndef SENSORS_H
#define SENSORS_H

#include <Arduino.h>
#include <EEPROM.h>
#include <DHTesp.h>
#include "config.h"

// =========== Глобальные переменные модуля сенсоров =============
extern float localTemp;        // текущая температура с датчика термостата (°C)
extern bool localSensorOK;     // флаг валидности NTC-датчика
extern int8_t minRecordedTemp; // минимальная зафиксированная температура (для определения зимы)

// --- Данные с датчика DHT11 (подкапотное пространство) ---
extern float underhoodTemp;    // температура под капотом (°C)
extern float underhoodHumidity;// влажность под капотом (%)
extern bool dhtSensorOK;       // флаг валидности DHT11

// ======================== ФУНКЦИИ ============================

// Инициализация датчиков (NTC, EEPROM, DHT11)
void initSensors();

// Периодическое чтение NTC и DHT11
void readLocalSensors();

// Сохранение минимальной температуры в EEPROM
void updateMinTempEEPROM();

// Проверка, зима ли сейчас (по сохранённому минимуму)
bool isWinterMode();

#endif