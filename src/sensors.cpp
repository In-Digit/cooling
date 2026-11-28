#include "sensors.h"

// =========== Глобальные переменные =============
float localTemp = 0.0f;
bool localSensorOK = false;
int8_t minRecordedTemp = 127;

float underhoodTemp = NAN;
float underhoodHumidity = NAN;
bool dhtSensorOK = false;

// =========== Локальные переменные ==============
static DHTesp dht;
static uint32_t lastSensorRead = 0;
static uint32_t lastDhtRead = 0;
static uint32_t lastMinTempSave = 0;

// =========== Чтение NTC =========================
static float readNTC() {
    int raw = analogRead(TEMP_PIN);
    float vout = raw * (3.3f / 1023.0f);
    if (vout <= 0.01f) return -999.0f;   // обрыв или КЗ
    float r = NTC_SERIES_RESISTOR * ((3.3f / vout) - 1.0f);
    if (r <= 0) return -999.0f;
    float tempK = 1.0f / ((1.0f / NTC_REF_TEMP) + (1.0f / NTC_BETA) * log(r / NTC_REF_RESISTOR));
    return (tempK - 273.15f) + NTC_STATIC_OFFSET;
}

// =========== Инициализация =====================
void initSensors() {
    pinMode(TEMP_PIN, INPUT);
    
    // Инициализация DHT11 на пине D7 (GPIO13)
    dht.setup(DHT_PIN, DHTesp::DHT11);

    // Загружаем минимальную температуру из EEPROM
    EEPROM.begin(512);
    uint8_t magic = EEPROM.read(EEPROM_ADDR);
    if (magic == EEPROM_MAGIC) {
        int8_t savedTemp = EEPROM.read(EEPROM_ADDR + 1);
        if (savedTemp >= -40 && savedTemp <= 125) {
            minRecordedTemp = savedTemp;
        }
    } else {
        EEPROM.write(EEPROM_ADDR, EEPROM_MAGIC);
        EEPROM.write(EEPROM_ADDR + 1, minRecordedTemp);
        EEPROM.commit();
    }
    
    // Первичное чтение
    readLocalSensors();
}

// =========== Периодическое чтение ================
void readLocalSensors() {
    uint32_t now = millis();

    // 1. Опрос NTC каждые TREND_SAMPLE_INTERVAL (200 мс)
    if (now - lastSensorRead >= TREND_SAMPLE_INTERVAL) {
        lastSensorRead = now;

        float temp = readNTC();
        if (temp > -200 && temp < 200) {
            localTemp = temp;
            localSensorOK = true;
            if ((int8_t)localTemp < minRecordedTemp) {
                minRecordedTemp = (int8_t)localTemp;
            }
        } else {
            localSensorOK = false;
        }
    }

    // 2. Неблокирующий опрос DHT11 каждые 2.5 секунды (2500 мс)
    if (now - lastDhtRead >= 2500) {
        lastDhtRead = now;

        TempAndHumidity th = dht.getTempAndHumidity();
        if (dht.getStatus() == DHTesp::ERROR_NONE) {
            underhoodTemp = th.temperature;
            underhoodHumidity = th.humidity;
            dhtSensorOK = true;
        } else {
            dhtSensorOK = false;
        }
    }
}

// =========== Сохранение минимума в EEPROM =========
void updateMinTempEEPROM() {
    uint32_t now = millis();
    if (now - lastMinTempSave >= 600000UL) { // раз в 10 минут
        lastMinTempSave = now;
        int8_t currentMin = minRecordedTemp;
        int8_t storedMin = EEPROM.read(EEPROM_ADDR + 1);
        if (currentMin < storedMin) {
            EEPROM.write(EEPROM_ADDR + 1, currentMin);
            EEPROM.commit();
        }
    }
}

// =========== Проверка зимы =======================
bool isWinterMode() {
    return (minRecordedTemp < 0);
}