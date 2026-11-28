#include "fancontrol.h"
#include "sensors.h"
#include <Arduino.h>
#include <Servo.h>

// =========== Объекты сервоприводов =====================
Servo servo1;
Servo servo2;

// =========== Глобальные переменные =====================
uint8_t appliedPWM1 = 0;
uint8_t appliedPWM2 = 0;
uint8_t targetPWM1 = 0;
uint8_t targetPWM2 = 0;

FanState currentState = STATE_AUTONOMOUS;
uint8_t fanMode = FAN_MODE_NORMAL;
bool holdPending = false;

bool streamValid = false;
float obdCoolantTemp = 0.0f;
uint16_t obdRPM = 0;
uint8_t obdSpeed = 0;
uint8_t obdFlags = 0;
uint8_t streamFanMode = FAN_MODE_NORMAL;
uint32_t lastStreamTime = 0;
bool newStreamReceived = false;

// =========== Локальные данные ==========================
static const float EMA_ALPHA = 0.1818f;
static float emaTemperature = 0.0f;
static float previousEmaTemperature = 0.0f;

static size_t trendCount = 0;
static bool trendBufferFilled = false;

static constexpr size_t SPEED_HISTORY_SIZE = 240;
static uint8_t speedHistory[SPEED_HISTORY_SIZE];
static size_t speedIdx = 0;
static float cityAvgSpeed = 100.0f;

static unsigned long lastFanUpdate = 0;
static unsigned long lastRegulatorUpdate = 0;
static unsigned long lastModeUpdate = 0;

static const uint8_t NORMAL_THRESHOLD = 25;
static const uint8_t HIGHWAY_THRESHOLD = 64;
static const float HIGHWAY_HOT_TEMP = 103.0f;

static const unsigned long RELAY_MIN_TOGGLE_INTERVAL = 5000;

static bool relay1Active = false;
static bool relay2Active = false;
static unsigned long lastRelay1Toggle = 0;
static unsigned long lastRelay2Toggle = 0;

static float lastTrendDelta = 0.0f;

// --- Параметры форсажа ---
static const float FORCE_TEMP_HIGH = 105.0f;
static const float FORCE_TEMP_OFF = 100.0f;
static const unsigned long FORCE_DELAY_MS = 60000;
static const unsigned long FORCE_EMERGENCY_DELAY_MS = 3000;

static bool force1Active = false;
static bool force2Active = false;

static unsigned long force1TimerStart = 0;
static unsigned long force2TimerStart = 0;
static bool force1Condition = false;
static bool force2Condition = false;

static unsigned long emergencyForceStart = 0;
static bool emergencyForceSequence = false;

// =========== Прототипы ==============
static void applyFanControl(uint8_t fan, uint8_t target);
static void updateStateMachine();
static int8_t computeRegulatorRequest();
static void applyModeRules(int8_t request);
static void updateFanMode();
static void updateTrend(float temp);
static unsigned long getRegulatorInterval();
static unsigned long getTrendInterval();
static bool shouldFansRun();
static int8_t calculateStep(float trendDelta);
static float getHeatingRate(uint16_t rpm);
static bool canToggleRelay(uint8_t fan);
static void updateForceControl();

// =========== Инициализация ============================
void initFanControl() {
    pinMode(RELAY1_PIN, OUTPUT);
    pinMode(RELAY2_PIN, OUTPUT);
    digitalWrite(RELAY1_PIN, HIGH);
    digitalWrite(RELAY2_PIN, HIGH);
    relay1Active = false;
    relay2Active = false;
    lastRelay1Toggle = millis() - RELAY_MIN_TOGGLE_INTERVAL;
    lastRelay2Toggle = millis() - RELAY_MIN_TOGGLE_INTERVAL;

    servo1.attach(SERVO1_PIN, 500, 2500);
    servo2.attach(SERVO2_PIN, 500, 2500);
    servo1.write(0);
    servo2.write(0);

    float initTemp = localTemp;
    emaTemperature = initTemp;
    previousEmaTemperature = initTemp;
    lastTrendDelta = 0.0f;
    trendCount = 0;
    trendBufferFilled = false;

    memset(speedHistory, 0, sizeof(speedHistory));

    force1Active = false;
    force2Active = false;
    force1Condition = false;
    force2Condition = false;
    emergencyForceSequence = false;
}

// =========== Приём стрим-пакета =======================
void handleStreamPacket(const uint8_t* data, size_t len) {
    if (len < 8 || data[0] != 0xAA) return;

    uint16_t newRPM = data[3] | (data[4] << 8);
    uint8_t newSpeed = data[5];
    float newCoolant = (float)(data[6]) - 40.0f;

    static uint8_t tempGlitchCounter = 0;

    if (trendBufferFilled && fabs(newCoolant - obdCoolantTemp) >= 3.0f) {
        tempGlitchCounter++;
        if (tempGlitchCounter < 3) {
            return;
        }
    }

    tempGlitchCounter = 0;

    obdRPM = newRPM;
    obdSpeed = newSpeed;
    obdCoolantTemp = newCoolant;
    obdFlags = data[7];

    // Извлекаем режим движения от шлюза (старшие 4 бита байта флагов data[7])
    uint8_t modeFromStream = (data[7] >> 4) & 0x0F;
    if (modeFromStream >= FAN_MODE_NORMAL && modeFromStream <= FAN_MODE_HIGHWAY) {
        streamFanMode = modeFromStream;
    } else {
        streamFanMode = 0; // Режим от шлюза не задан
    }

    lastStreamTime = millis();
    streamValid = true;

    static unsigned long lastSpeedSample = 0;
    if (millis() - lastSpeedSample >= 500) {
        speedHistory[speedIdx] = obdSpeed;
        speedIdx = (speedIdx + 1) % SPEED_HISTORY_SIZE;
        lastSpeedSample = millis();
    }
    newStreamReceived = true;
}

// =========== Главный цикл =============================
void processFanControl() {
    unsigned long now = millis();

    static unsigned long lastTrendSample = 0;
    if (currentState == STATE_NORMAL && streamValid) {
        if (now - lastTrendSample >= getTrendInterval()) {
            updateTrend(obdCoolantTemp);
            lastTrendSample = now;
        }
    } else if (currentState == STATE_AUTONOMOUS && localSensorOK) {
        if (now - lastTrendSample >= TREND_SAMPLE_INTERVAL) {
            updateTrend(localTemp);
            lastTrendSample = now;
        }
    }

    updateStateMachine();

    if (now - lastModeUpdate >= 10000) {
        lastModeUpdate = now;
        updateFanMode();
    }

    updateForceControl();

    unsigned long regInterval = getRegulatorInterval();
    if (now - lastRegulatorUpdate >= regInterval) {
        lastRegulatorUpdate = now;
        if (currentState != STATE_EMERGENCY) {
            int8_t request = computeRegulatorRequest();
            if (request != 0) applyModeRules(request);
        } else {
            holdPending = false;
        }
    }

    if (now - lastFanUpdate >= SERVO_UPDATE_INTERVAL) {
        lastFanUpdate = now;
        uint8_t effectiveTarget1 = targetPWM1;
        uint8_t effectiveTarget2 = targetPWM2;
        if (holdPending) {
            if (targetPWM1 > appliedPWM1) effectiveTarget1 = appliedPWM1;
            if (targetPWM2 > appliedPWM2) effectiveTarget2 = appliedPWM2;
        }
        applyFanControl(1, effectiveTarget1);
        applyFanControl(2, effectiveTarget2);
    }
}

// =========== Скорость нагрева по RPM ==================
static float getHeatingRate(uint16_t rpm) {
    static const uint16_t rpmTable[] = {800, 1000, 1500, 2000, 2500, 3000, 3500, 4000, 4500, 5000, 5500};
    static const float heatRate[]   = {0.017f, 0.06f, 0.16f, 0.27f, 0.37f, 0.48f, 0.58f, 0.69f, 0.79f, 0.90f, 1.00f};
    const size_t n = sizeof(rpmTable) / sizeof(rpmTable[0]);

    if (rpm <= rpmTable[0]) return heatRate[0];
    if (rpm >= rpmTable[n-1]) return heatRate[n-1];

    for (size_t i = 0; i < n - 1; i++) {
        if (rpm >= rpmTable[i] && rpm <= rpmTable[i+1]) {
            float t = (float)(rpm - rpmTable[i]) / (rpmTable[i+1] - rpmTable[i]);
            return heatRate[i] + t * (heatRate[i+1] - heatRate[i]);
        }
    }
    return heatRate[n-1];
}

// =========== Адаптивные интервалы =====================
static unsigned long getRegulatorInterval() {
    if (currentState == STATE_EMERGENCY) return 100;
    if (currentState == STATE_NORMAL && obdCoolantTemp >= TEMP_OVERHEAT) return 100;

    if (currentState == STATE_NORMAL) {
        float rate = getHeatingRate(obdRPM);
        unsigned long interval = (unsigned long)(0.1f / rate * 1000.0f);
        return constrain(interval, 100UL, 10000UL);
    }
    return 5000UL;
}

static unsigned long getTrendInterval() {
    if (currentState == STATE_EMERGENCY) return 100;
    if (currentState == STATE_NORMAL) {
        float rate = getHeatingRate(obdRPM);
        unsigned long interval = (unsigned long)(0.1f / rate * 1000.0f);
        return constrain(interval, 100UL, 10000UL);
    }
    return TREND_SAMPLE_INTERVAL;
}

// =========== Конечный автомат =========================
static void updateStateMachine() {
    bool haveStream = streamValid && (millis() - lastStreamTime < STREAM_TIMEOUT_MS);
    bool haveSensor = localSensorOK;

    if (!haveStream && !haveSensor) {
        currentState = STATE_EMERGENCY;
        return;
    }
    currentState = haveStream ? STATE_NORMAL : STATE_AUTONOMOUS;
}

// =========== Обновление тренда (EMA) ==================
static void updateTrend(float temp) {
    previousEmaTemperature = emaTemperature;
    emaTemperature = EMA_ALPHA * temp + (1.0f - EMA_ALPHA) * emaTemperature;
    lastTrendDelta = emaTemperature - previousEmaTemperature;

    trendCount++;
    if (trendCount >= 10) {
        trendBufferFilled = true;
    }
}

// =========== Определение режима движения ==============
static void updateFanMode() {
    // В нормальном режиме отдаем приоритет значению со шлюза
    if (currentState == STATE_NORMAL) {
        if (streamFanMode >= FAN_MODE_NORMAL && streamFanMode <= FAN_MODE_HIGHWAY) {
            fanMode = streamFanMode;
            return;
        }
    }

    // Если мы в автономном режиме или шлюз не прислал режим — считаем сами
    float sum = 0;
    size_t count = 0;
    for (size_t i = 0; i < SPEED_HISTORY_SIZE; i++) {
        sum += speedHistory[i];
        if (speedHistory[i] > 0) count++;
    }
    cityAvgSpeed = (count > 0) ? (sum / count) : 100.0f;

    if (currentState == STATE_NORMAL) {
        if (cityAvgSpeed < CITY_SPEED_THRESHOLD && (obdFlags & 0x01))
            fanMode = FAN_MODE_CITY;
        else if (obdSpeed >= 90)
            fanMode = FAN_MODE_HIGHWAY;
        else
            fanMode = FAN_MODE_NORMAL;
    } else {
        fanMode = FAN_MODE_NORMAL;
    }
}

// =========== Логика принятия решений ==================
static int8_t computeRegulatorRequest() {
    float currentTemp = (currentState == STATE_NORMAL) ? obdCoolantTemp : localTemp;
    bool engineRunning = (currentState == STATE_NORMAL) ? (obdRPM > 600) : true;

    if (!engineRunning) {
        holdPending = false;
        return 0;
    }

    if (currentTemp >= TEMP_OVERHEAT) {
        holdPending = false;
        return 0;
    }

    float trendDelta = lastTrendDelta;

    if (currentTemp >= TARGET_TEMP - 1.0f && currentTemp <= TARGET_TEMP + 1.0f) {
        if (fabs(trendDelta) < 0.1f) {
            holdPending = false;
            return 0;
        }
    }

    if (currentTemp < HOLD_LOW_TEMP && trendDelta <= 0) {
        holdPending = false;
        return 0;
    }

    if (currentTemp >= PRE_START_TEMP && currentTemp < TARGET_TEMP) {
        if (trendDelta > 0.1f) {
            holdPending = true;
            return 1;
        } else if (trendDelta < -0.05f) {
            holdPending = false;
            return -1;
        }
    } else if (currentTemp >= TARGET_TEMP && currentTemp < HOLD_HIGH_TEMP) {
        if (trendDelta > 0.1f) {
            holdPending = true;
            return 1;
        } else if (trendDelta < -0.05f) {
            holdPending = false;
            return -1;
        }
    } else if (currentTemp >= HOLD_HIGH_TEMP) {
        holdPending = false;
        if (trendDelta > 0.1f || currentTemp > TARGET_TEMP + 0.5f) return 1;
        else if (trendDelta < -0.05f) return -1;
    } else if (currentTemp < HOLD_LOW_TEMP) {
        holdPending = false;
        if (trendDelta < -0.05f && currentTemp < TARGET_TEMP - 1.0f) return -1;
    }
    return 0;
}

// =========== Правила "Догонялок" (ограничение 180) ====
static void applyModeRules(int8_t request) {
    bool isWinter = isWinterMode();

    if (fanMode == FAN_MODE_NORMAL) {
        if (request > 0) {
            if (targetPWM1 - targetPWM2 >= NORMAL_THRESHOLD)
                targetPWM2 = (targetPWM2 < 180) ? (targetPWM2 + 1) : 180;
            else
                targetPWM1 = (targetPWM1 < 180) ? (targetPWM1 + 1) : 180;
        } else {
            if (targetPWM1 - targetPWM2 >= NORMAL_THRESHOLD)
                targetPWM2 = (targetPWM2 > 0) ? (targetPWM2 - 1) : 0;
            else
                targetPWM1 = (targetPWM1 > 0) ? (targetPWM1 - 1) : 0;
        }
    } else if (fanMode == FAN_MODE_HIGHWAY) {
        if (request > 0) {
            if (targetPWM2 - targetPWM1 >= HIGHWAY_THRESHOLD)
                targetPWM1 = (targetPWM1 < 180) ? (targetPWM1 + 1) : 180;
            else
                targetPWM2 = (targetPWM2 < 180) ? (targetPWM2 + 1) : 180;
            if (obdCoolantTemp >= HIGHWAY_HOT_TEMP && targetPWM1 < targetPWM2)
                targetPWM1 = (targetPWM1 < 180) ? (targetPWM1 + 1) : 180;
        } else {
            if (targetPWM2 - targetPWM1 >= HIGHWAY_THRESHOLD)
                targetPWM1 = (targetPWM1 > 0) ? (targetPWM1 - 1) : 0;
            else
                targetPWM2 = (targetPWM2 > 0) ? (targetPWM2 - 1) : 0;
        }
    } else if (fanMode == FAN_MODE_CITY) {
        uint8_t minPWM = isWinter ? 0 : CITY_MIN_PWM_BOOST;
        if (request > 0) {
            if (targetPWM1 < 180) targetPWM1++;
        } else {
            if (targetPWM1 > minPWM) targetPWM1--;
        }
        uint16_t newFan2 = (uint16_t)targetPWM1 + (uint16_t)(targetPWM1 * 20 / 100);
        targetPWM2 = (newFan2 > 180) ? 180 : (uint8_t)newFan2;
    }
}

// =========== Разрешение работы вентиляторов ===========
static bool shouldFansRun() {
    if (currentState == STATE_EMERGENCY) return false;
    bool engineRunning = (currentState == STATE_NORMAL) ? (obdRPM > 600) : true;
    if (!engineRunning) return false;

    float currentTemp = (currentState == STATE_NORMAL) ? obdCoolantTemp : localTemp;
    if (currentTemp < HOLD_LOW_TEMP && lastTrendDelta <= 0) return false;

    return true;
}

// =========== Расчёт шага изменения ====================
static int8_t calculateStep(float trendDelta) {
    float absTrend = fabs(trendDelta);
    if (absTrend <= 0.1f) return 1;
    if (absTrend >= 0.5f) return 6;
    return (int8_t)(1 + (absTrend - 0.1f) / 0.4f * 5);
}

// =========== Защита от дребезга реле ==================
static bool canToggleRelay(uint8_t fan) {
    unsigned long lastToggle = (fan == 1) ? lastRelay1Toggle : lastRelay2Toggle;
    return (millis() - lastToggle >= RELAY_MIN_TOGGLE_INTERVAL);
}

// =========== Управление форсажем =====================
static void updateForceControl() {
    uint32_t now = millis();
    float currentTemp = (currentState == STATE_NORMAL) ? obdCoolantTemp : localTemp;
    bool engineRunning = (currentState == STATE_NORMAL) ? (obdRPM > 600) : true;

    if (!engineRunning || currentState == STATE_EMERGENCY) {
        force1Condition = false;
        force2Condition = false;
        if (force1Active && canToggleRelay(1)) {
            digitalWrite(RELAY1_PIN, HIGH);
            relay1Active = false;
            force1Active = false;
            lastRelay1Toggle = now;
        }
        if (force2Active && canToggleRelay(2)) {
            digitalWrite(RELAY2_PIN, HIGH);
            relay2Active = false;
            force2Active = false;
            lastRelay2Toggle = now;
        }
        emergencyForceSequence = false;
        return;
    }

    if (currentTemp >= TEMP_OVERHEAT) {
        if (!emergencyForceSequence) {
            if (!force1Active && canToggleRelay(1)) {
                digitalWrite(RELAY1_PIN, LOW);
                relay1Active = true;
                force1Active = true;
                lastRelay1Toggle = now;
                emergencyForceStart = now;
                emergencyForceSequence = true;
            }
            if (!force2Active && force1Active && (now - emergencyForceStart >= FORCE_EMERGENCY_DELAY_MS) && canToggleRelay(2)) {
                digitalWrite(RELAY2_PIN, LOW);
                relay2Active = true;
                force2Active = true;
                lastRelay2Toggle = now;
                emergencyForceSequence = false;
            }
        }
        return;
    } else {
        emergencyForceSequence = false;
    }

    bool forceCondition = (currentTemp > FORCE_TEMP_HIGH) && (lastTrendDelta > 0.0f);

    if (forceCondition && !force1Active) {
        if (!force1Condition) {
            force1Condition = true;
            force1TimerStart = now;
        }
        if (now - force1TimerStart >= FORCE_DELAY_MS) {
            if (canToggleRelay(1)) {
                digitalWrite(RELAY1_PIN, LOW);
                relay1Active = true;
                force1Active = true;
                lastRelay1Toggle = now;
                force1Condition = false;
                force2TimerStart = now;
                force2Condition = true;
            }
        }
    } else if (!forceCondition) {
        force1Condition = false;
        force2Condition = false;
    }

    if (force1Active && !force2Active) {
        if (forceCondition) {
            if (!force2Condition) {
                force2Condition = true;
                force2TimerStart = now;
            }
            if (now - force2TimerStart >= FORCE_DELAY_MS) {
                if (canToggleRelay(2)) {
                    digitalWrite(RELAY2_PIN, LOW);
                    relay2Active = true;
                    force2Active = true;
                    lastRelay2Toggle = now;
                    force2Condition = false;
                }
            }
        } else {
            force2Condition = false;
        }
    }

    if (currentTemp < FORCE_TEMP_OFF) {
        if (force1Active && canToggleRelay(1)) {
            digitalWrite(RELAY1_PIN, HIGH);
            relay1Active = false;
            force1Active = false;
            lastRelay1Toggle = now;
        }
        if (force2Active && canToggleRelay(2)) {
            digitalWrite(RELAY2_PIN, HIGH);
            relay2Active = false;
            force2Active = false;
            lastRelay2Toggle = now;
        }
    }
}

// =========== Физическое управление (Серво + Реле) =====
static void applyFanControl(uint8_t fan, uint8_t target) {
    uint8_t &applied = (fan == 1) ? appliedPWM1 : appliedPWM2;
    uint8_t relayPin = (fan == 1) ? RELAY1_PIN : RELAY2_PIN;
    bool &relayActive = (fan == 1) ? relay1Active : relay2Active;
    Servo &servo = (fan == 1) ? servo1 : servo2;
    unsigned long &lastToggle = (fan == 1) ? lastRelay1Toggle : lastRelay2Toggle;

    bool fansShouldRun = shouldFansRun();
    bool forceActive = (fan == 1) ? force1Active : force2Active;

    if (forceActive) {
        target = 180;
    }

    if (fansShouldRun || forceActive) {
        if (applied < target) {
            int step = calculateStep(lastTrendDelta);
            if (step < 1) step = 1;
            int newVal = applied + step;
            applied = (newVal > 180) ? 180 : (uint8_t)newVal;
            if (applied > target) applied = target;
        } else if (applied > target) {
            int step = calculateStep(lastTrendDelta);
            if (step < 1) step = 1;
            int newVal = applied - step;
            applied = (newVal < 0) ? 0 : (uint8_t)newVal;
            if (applied < target) applied = target;
        }
    } else {
        if (applied > 0) {
            uint8_t step = (applied < 6) ? applied : 6;
            applied -= step;
        }
    }

    if (forceActive) {
        if (!relayActive && canToggleRelay(fan)) {
            digitalWrite(relayPin, LOW);
            relayActive = true;
            lastToggle = millis();
        }
    } else {
        if (relayActive && canToggleRelay(fan)) {
            digitalWrite(relayPin, HIGH);
            relayActive = false;
            lastToggle = millis();
        }
    }

    int angle = constrain(applied, 0, 180);
    servo.write(angle);
}