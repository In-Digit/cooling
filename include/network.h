#ifndef NETWORK_H
#define NETWORK_H

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <Updater.h>
#include "config.h"

// =========== Глобальные переменные =====================
extern WiFiClient tcpClient;
extern bool tcpConnected;
extern bool moduleRegistered;
extern uint32_t lastReconnectAttempt;
extern bool isOtaUpdating;      // Флаг активного процесса Web-OTA

// =========== Функции ================================
void initNetwork();             
void processNetwork();          
bool tryConnectToGateway();     
void sendRegistration();
void handleIncomingData();
bool sendTCPPacket(const uint8_t* data, size_t len); 
void disconnectTCP();           // Отключение TCP-сокета

#endif