#include "network.h"
#include "fancontrol.h"
#include "config.h"
#include "telemetry.h"
#include <ESP8266WiFi.h>

// =========== Глобальные переменные =====================
WiFiClient tcpClient;
ESP8266WebServer httpServer(80);

bool tcpConnected = false;
bool moduleRegistered = false;
bool isOtaUpdating = false;
uint32_t lastReconnectAttempt = 0;

// =========== Локальные переменные ======================
static bool wifiConnected = false;

// Буфер для разбора входящих пакетов
#define RX_BUFFER_SIZE 32
static uint8_t rxBuf[RX_BUFFER_SIZE];
static size_t  rxLen = 0;

// =========== Локальная CRC8 (полином 0x8C) =============
static uint8_t crc8(const uint8_t* data, size_t len) {
    uint8_t crc = 0;
    while (len--) {
        crc ^= *data++;
        for (uint8_t i = 0; i < 8; i++) {
            if (crc & 0x01) crc = (crc >> 1) ^ 0x8C;
            else crc >>= 1;
        }
    }
    return crc;
}

// =========== Принудительное отключение TCP ===============
void disconnectTCP() {
    if (tcpClient.connected()) {
        tcpClient.stop();
    }
    tcpConnected = false;
    moduleRegistered = false;
    rxLen = 0;
}

// =========== Инициализация Wi-Fi и Web-OTA ==============
void initNetwork() {
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    Serial.print(F("Connecting to Wi-Fi: "));
    Serial.println(WIFI_SSID);
    lastReconnectAttempt = millis();

    // 1. Форма загрузки Web-OTA (GET /update)
    httpServer.on("/update", HTTP_GET, []() {
        bool engineRunning = streamValid && (obdRPM > 600);
        
        if (engineRunning) {
            httpServer.send(403, "text/html; charset=utf-8", 
                "<h2>Запрещено!</h2><p>Обновление ПО возможно только при заглушенном двигателе.</p>");
            return;
        }

        String html = F(
            "<!DOCTYPE html><html><head><meta charset='utf-8'>"
            "<meta name='viewport' content='width=device-width, initial-scale=1'>"
            "<title>Fiona Cooling OTA</title></head><body>"
            "<h2>Модуль охлаждения — Обновление ПО</h2>"
            "<form method='POST' action='/update' enctype='multipart/form-data'>"
            "<input type='file' name='update' accept='.bin' required><br><br>"
            "<input type='submit' value='Загрузить прошивку'>"
            "</form></body></html>"
        );
        httpServer.send(200, "text/html; charset=utf-8", html);
    });

    // 2. Приём прошивки (POST /update)
    httpServer.on("/update", HTTP_POST, []() {
        if (Update.hasError()) {
            httpServer.send(500, "text/plain; charset=utf-8", "Ошибка прошивки!");
        } else {
            httpServer.send(200, "text/plain; charset=utf-8", "Успешно! Перезагрузка...");
            delay(1000);
            ESP.restart();
        }
    }, []() {
        HTTPUpload& upload = httpServer.upload();
        
        if (upload.status == UPLOAD_FILE_START) {
            if (streamValid && (obdRPM > 600)) {
                return; // Защита: отмена загрузки на работающем мотере
            }
            
            isOtaUpdating = true;
            disconnectTCP(); // Отключаем сокет связи со шлюзом
            
            Serial.println(F("[Web-OTA] Начало загрузки прошивки. TCP остановлен."));
            uint32_t maxSpace = (ESP.getFreeSketchSpace() - 0x1000) & ~0xFFF;
            if (!Update.begin(maxSpace)) {
                Update.printError(Serial);
            }
        } else if (upload.status == UPLOAD_FILE_WRITE) {
            if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
                Update.printError(Serial);
            }
        } else if (upload.status == UPLOAD_FILE_END) {
            if (Update.end(true)) {
                Serial.println(F("[Web-OTA] Прошивка успешно принята!"));
            } else {
                Update.printError(Serial);
            }
        }
    });

    httpServer.begin();
}

// =========== Одна синхронная попытка подключения ======
bool tryConnectToGateway() {
    uint32_t startAttempt = millis();

    // 1. Ожидание Wi-Fi подключения (до 5 секунд)
    Serial.println(F("[NET] Sync attempt: waiting for Wi-Fi..."));
    while (WiFi.status() != WL_CONNECTED) {
        if (millis() - startAttempt >= 5000) {
            Serial.println(F("[NET] Wi-Fi timeout (5s)"));
            return false;
        }
        delay(100);
        yield();
    }
    Serial.print(F("[NET] Wi-Fi connected. IP: "));
    Serial.println(WiFi.localIP());

    // 2. TCP подключение (до 3 секунд)
    Serial.print(F("[NET] Connecting to gateway "));
    Serial.print(GATEWAY_IP);
    Serial.print(F(":"));
    Serial.print(GATEWAY_PORT);
    Serial.println(F("..."));
    startAttempt = millis();
    while (!tcpClient.connect(GATEWAY_IP, GATEWAY_PORT)) {
        if (millis() - startAttempt >= 3000) {
            Serial.println(F("[NET] TCP timeout (3s)"));
            return false;
        }
        delay(100);
        yield();
    }
    tcpConnected = true;
    Serial.println(F("[NET] TCP connected"));

    // 3. Регистрация (до 2 секунд на ответ)
    sendRegistration();
    startAttempt = millis();
    while (!moduleRegistered) {
        if (millis() - startAttempt >= 2000) {
            Serial.println(F("[NET] Registration timeout (2s)"));
            disconnectTCP();
            return false;
        }
        if (tcpClient.available()) {
            handleIncomingData();
        }
        delay(50);
        yield();
    }

    Serial.println(F("[NET] Module registered successfully!"));
    return true;
}

// =========== Основной цикл сети ========================
void processNetwork() {
    // 1. Всегда обслуживаем Web-OTA сервер
    httpServer.handleClient();

    // 2. Если идет процесс прошивки, работа с TCP замораживается
    if (isOtaUpdating) return;

    uint32_t now = millis();

    // Проверка состояния Wi-Fi
    if (WiFi.status() != WL_CONNECTED) {
        if (wifiConnected) {
            Serial.println(F("[NET] Wi-Fi lost!"));
            wifiConnected = false;
        }
        tcpConnected = false;
        moduleRegistered = false;
        if (tcpClient.connected()) {
            tcpClient.stop();
        }
        if (now - lastReconnectAttempt >= RECONNECT_DELAY_MS) {
            lastReconnectAttempt = now;
            Serial.println(F("[NET] Attempting Wi-Fi reconnect..."));
            WiFi.disconnect();
            WiFi.begin(WIFI_SSID, WIFI_PASS);
        }
        return;
    } else {
        if (!wifiConnected) {
            wifiConnected = true;
            Serial.print(F("[NET] Wi-Fi connected. IP: "));
            Serial.println(WiFi.localIP());
        }
    }

    // Wi-Fi есть, работаем с TCP
    if (!tcpClient.connected()) {
        if (tcpConnected) {
            Serial.println(F("[NET] TCP disconnected!"));
        }
        tcpConnected = false;
        moduleRegistered = false;
        rxLen = 0;
        if (now - lastReconnectAttempt >= RECONNECT_DELAY_MS) {
            lastReconnectAttempt = now;
            tcpClient.stop();
            Serial.print(F("[NET] Connecting to gateway "));
            Serial.print(GATEWAY_IP);
            Serial.print(F(":"));
            Serial.print(GATEWAY_PORT);
            Serial.println(F("..."));
            if (tcpClient.connect(GATEWAY_IP, GATEWAY_PORT)) {
                tcpConnected = true;
                Serial.println(F("[NET] TCP connected. Sending registration..."));
                sendRegistration();
            } else {
                Serial.println(F("[NET] TCP connection failed!"));
            }
        }
    } else {
        tcpConnected = true;
        handleIncomingData();
    }
}

// =========== Отправка регистрации ======================
void sendRegistration() {
    uint8_t packet[4] = { MAGIC_REGISTER, MODULE_ID, 0x00 };
    packet[3] = crc8(packet, 3);
    Serial.print(F("[NET] Registration packet: "));
    for (int i = 0; i < 4; i++) {
        Serial.print(packet[i], HEX);
        Serial.print(' ');
    }
    Serial.println();
    tcpClient.write(packet, 4);
    tcpClient.flush();
}

// =========== Чтение и разбор входящих данных ===========
void handleIncomingData() {
    while (tcpClient.available()) {
        uint8_t b = tcpClient.read();
        if (rxLen == 0) {
            if (b == 0xAA || b == 0xCC) {
                rxBuf[rxLen++] = b;
            }
        } else {
            rxBuf[rxLen++] = b;
            if (rxBuf[0] == 0xAA) {
                if (rxLen >= 8) {
                    handleStreamPacket(rxBuf, 8);
                    rxLen = 0;
                }
            } else if (rxBuf[0] == 0xCC) {
                if (rxLen >= 5) {
                    uint8_t calcCrc = crc8(rxBuf, 4);
                    if (calcCrc == rxBuf[4]) {
                        uint8_t status = rxBuf[3];
                        if (status == 0x00) {
                            moduleRegistered = true;
                            Serial.println(F("[NET] Module registered successfully!"));
                        } else {
                            Serial.print(F("[NET] Registration failed, status="));
                            Serial.println(status);
                        }
                    }
                    rxLen = 0;
                }
            } else {
                rxLen = 0;
            }
        }
    }
}

// =========== Отправка данных в TCP =====================
bool sendTCPPacket(const uint8_t* data, size_t len) {
    if (!tcpClient.connected() || isOtaUpdating) return false;
    size_t written = tcpClient.write(data, len);
    tcpClient.flush();
    return (written == len);
}