#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

// ===================== ПИНЫ ============================
// Сервы (управление резисторами контроллеров вентиляторов)
#define SERVO1_PIN          14   // D5
#define SERVO2_PIN          12   // D6

// Реле (подача питания на вентиляторы)
// Инверсная логика: HIGH = реле выключено, LOW = реле включено
#define RELAY1_PIN          5    // D1 (GPIO5, без подтяжек)
#define RELAY2_PIN          4    // D2 (GPIO4, без подтяжек)

// LED (встроенный, активный LOW)
#define LED_PIN             2    // D4

// Датчик температуры NTC (термостат)
#define TEMP_PIN            A0

// Тестовый пин (активный LOW — подтяжка к VCC, замыкание на GND активирует тест)
#define TEST_PIN            0    // D3 (Flash)

// Датчик температуры и влажности DHT11 (подкапотное пространство)
#define DHT_PIN             13   // D7 (GPIO13)

// ===================== ПАРАМЕТРЫ NTC ===================
#define NTC_SERIES_RESISTOR 10000.0f
#define NTC_REF_RESISTOR    10000.0f
#define NTC_REF_TEMP        298.15f
#define NTC_BETA            3950.0f
#define NTC_STATIC_OFFSET   5.0f

// ==================== ЦЕЛЕВАЯ ТЕМПЕРАТУРА ==============
#define TARGET_TEMP         97.0f
#define TEMP_OVERHEAT       110.0f

// ==================== ЗОНА ГИСТЕРЕЗИСА =================
#define PRE_START_TEMP      95.0f   // нижняя граница зоны удержания
#define HOLD_LOW_TEMP       95.0f   // ниже 95°C разрешаем снижение оборотов
#define HOLD_HIGH_TEMP      99.0f   // выше 99°C применяем накопленный ШИМ

// ==================== СЕРВОПРИВОДЫ =====================
#define SERVO_UPDATE_INTERVAL  100   // мс, период обновления серв (плавность)

// ==================== ТРЕНДЫ ===========================
#define TREND_WINDOW_SEC    10
#define TREND_SAMPLE_INTERVAL 200   // мс, опрос датчика термостата

// ==================== РЕЖИМЫ ===========================
#define CITY_SPEED_THRESHOLD 10     // км/ч, ниже — пробка
#define MIN_PWM_WINTER       0
#define MIN_PWM_MILD         33
#define MIN_PWM_HOT          51
#define CITY_MIN_PWM_BOOST   38

// ==================== ТЕЛЕМЕТРИЯ =======================
#define TELEMETRY_INTERVAL  300     // мс

// ==================== СВЯЗЬ ============================
#define WIFI_SSID           "Gateway"
#define WIFI_PASS           "Ford-Fiona"
#define GATEWAY_IP          IPAddress(192, 168, 4, 1)
#define GATEWAY_PORT        5556
#define MODULE_ID           0x01
#define STREAM_TIMEOUT_MS   3000
#define RECONNECT_DELAY_MS  5000

// ==================== EEPROM ===========================
#define EEPROM_MAGIC        0xA5
#define EEPROM_ADDR         0

// ==================== ПРОТОКОЛ =========================
#define SYNC_CMD_TO_ARDUINO 0xAA
#define MAGIC_REGISTER      0xCC
#define MAGIC_TELEMETRY     0xDD

// ==================== АДАПТИВНЫЙ РЕГУЛЯТОР =============
#define REGULATOR_INTERVAL_LOW   500   // RPM < 1500
#define REGULATOR_INTERVAL_MID   350   // 1500..1999
#define REGULATOR_INTERVAL_HIGH  250   // RPM >= 2000
#define REGULATOR_INTERVAL_AUTO  500   // автономный режим
#define REGULATOR_FAST_INTERVAL  100   // авария/перегрев

// ==================== ПРОЧЕЕ ===========================
#define DEBUG_BAUD          115200

// Флаг отладочного лога (1 – включить, 0 – выключить)
#define DEBUG_SERIAL_LOG    1

#endif