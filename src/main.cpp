#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ArduinoOTA.h>

#include "config.h"
#include "sensors.h"
#include "fancontrol.h"
#include "network.h"
#include "telemetry.h"

// =========== Тестовый режим =========================
static void enterTestMode() {
    Serial.println("Enter target temp:");
    while (!Serial.available()) { yield(); }
    float target = Serial.readStringUntil('\n').toFloat();
    float offset = target - localTemp;
    Serial.print("Offset: "); Serial.println(offset);

    while (true) {
        readLocalSensors();
        float virtualTemp = localTemp + offset;
        Serial.print("NTC:"); Serial.print(localTemp, 1);
        Serial.print(" Virtual:"); Serial.print(virtualTemp, 1);
        Serial.print(" PWM1:"); Serial.print(appliedPWM1);
        Serial.print(" PWM2:"); Serial.println(appliedPWM2);
        delay(500);
    }
}

// =========== Отладочный лог (раз в секунду) ==========
#if DEBUG_SERIAL_LOG
static void debugPrintStatus() {
    static unsigned long lastLog = 0;
    if (millis() - lastLog >= 1000) {
        lastLog = millis();

        Serial.print("FANS: PWM1="); Serial.print(appliedPWM1);
        Serial.print(" PWM2="); Serial.print(appliedPWM2);
        Serial.print(" target1="); Serial.print(targetPWM1);
        Serial.print(" target2="); Serial.print(targetPWM2);

        Serial.print(" State=");
        switch (currentState) {
            case STATE_NORMAL:    Serial.print("NORM"); break;
            case STATE_AUTONOMOUS:Serial.print("AUTO"); break;
            case STATE_EMERGENCY: Serial.print("EMERG"); break;
        }
        Serial.print(" FanMode=");
        switch (fanMode) {
            case FAN_MODE_NORMAL: Serial.print("NORM"); break;
            case FAN_MODE_CITY:   Serial.print("CITY"); break;
            case FAN_MODE_HIGHWAY:Serial.print("HW"); break;
        }
        Serial.print(" Hold="); Serial.print(holdPending ? "Y" : "N");

        Serial.print(" OBDtemp=");
        if (streamValid) {
            Serial.print(obdCoolantTemp, 1);
        } else {
            Serial.print("N/A");
        }
        Serial.print(" NTC="); Serial.print(localTemp, 1);
        Serial.print(" DHT_T="); Serial.print(underhoodTemp, 1);
        Serial.print(" DHT_H="); Serial.print(underhoodHumidity, 0);

        Serial.print(" WiFi="); Serial.print(WiFi.status() == WL_CONNECTED ? "OK" : "NO");
        Serial.print(" TCP="); Serial.print(tcpConnected ? "Y" : "N");
        Serial.print(" Reg="); Serial.println(moduleRegistered ? "Y" : "N");
    }
}

static void debugPrintStream() {
    if (newStreamReceived) {
        newStreamReceived = false;
        Serial.print("OBD: RPM="); Serial.print(obdRPM);
        Serial.print(" Speed="); Serial.print(obdSpeed);
        Serial.print(" Coolant="); Serial.print(obdCoolantTemp, 1);
        Serial.print("°C Engine="); Serial.print((obdRPM > 600) ? "ON" : "OFF");
        Serial.print(" Flags="); Serial.print(obdFlags, BIN);
        Serial.print(" Overheat="); Serial.print((obdFlags & 0x02) ? "YES" : "NO");
        Serial.print(" OBDerr="); Serial.println((obdFlags & 0x04) ? "YES" : "NO");
    }
}
#endif

// =========== SETUP ===================================
void setup() {
    Serial.begin(DEBUG_BAUD);
    delay(100);
    Serial.println();
    Serial.println(F("=== CoolingModule starting ==="));

    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, HIGH);
    pinMode(TEST_PIN, INPUT_PULLUP);

    // 1. Инициализация: сначала реле выключены, потом сервы в 0°
    initFanControl();
    Serial.println(F("[INIT] Relays off, servos parked at 0°"));

    // 2. Проверка NTC и DHT11
    initSensors();
    Serial.print(F("[INIT] NTC temp: "));
    Serial.println(localTemp, 1);

    // 3. Wi-Fi инициализация и Web-OTA
    initNetwork();

    // 4. Три синхронные попытки подключения к шлюзу
    bool connected = false;
    for (int attempt = 1; attempt <= 3; attempt++) {
        Serial.print(F("[INIT] Connection attempt "));
        Serial.print(attempt);
        Serial.println(F(" of 3..."));
        if (tryConnectToGateway()) {
            connected = true;
            break;
        }
        if (attempt < 3) {
            Serial.println(F("[INIT] Retrying in 2 seconds..."));
            delay(2000);
        }
    }

    if (connected) {
        Serial.println(F("[INIT] Gateway connected!"));
    } else {
        Serial.println(F("[INIT] Gateway not connected. Will retry in background."));
    }

    // 5. Тестовый режим (если активирован)
    if (digitalRead(TEST_PIN) == LOW) {
        Serial.println(F("Test mode activated"));
        enterTestMode();
    }

    // 6. ArduinoOTA (фоновое прямое OTA)
    ArduinoOTA.setHostname("cooling-module");
    ArduinoOTA.setPassword("fiona-ota");
    ArduinoOTA.begin();
    Serial.println(F("[OTA ready]"));

    digitalWrite(LED_PIN, LOW);
    delay(500);
    digitalWrite(LED_PIN, HIGH);

    Serial.println(F("=== Setup complete ==="));
}

// =========== LOOP ====================================
void loop() {
    ArduinoOTA.handle();
    processNetwork(); // Всегда обслуживает Web-OTA веб-сервер и TCP

    // Защитная пауза: если идёт процесс заливки прошивки по Web-OTA
    if (isOtaUpdating) {
        yield();
        return;
    }

    readLocalSensors();
    processFanControl();
    updateMinTempEEPROM();

    static unsigned long lastTelem = 0;
    if (millis() - lastTelem >= TELEMETRY_INTERVAL) {
        lastTelem = millis();
        sendTelemetry();
    }

    // Светодиодная индикация
    static unsigned long lastLedToggle = 0;
    if (currentState == STATE_EMERGENCY) {
        if (millis() - lastLedToggle >= 200) {
            lastLedToggle = millis();
            digitalWrite(LED_PIN, !digitalRead(LED_PIN));
        }
    } else if (!streamValid && localSensorOK) {
        if (millis() - lastLedToggle >= 1000) {
            lastLedToggle = millis();
            digitalWrite(LED_PIN, !digitalRead(LED_PIN));
        }
    } else if (streamValid && moduleRegistered) {
        digitalWrite(LED_PIN, LOW);
    } else {
        if (millis() - lastLedToggle >= 2000) {
            lastLedToggle = millis();
            digitalWrite(LED_PIN, !digitalRead(LED_PIN));
        }
    }

    #if DEBUG_SERIAL_LOG
        debugPrintStream();
        debugPrintStatus();
    #endif
}