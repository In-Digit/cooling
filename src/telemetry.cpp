#include "telemetry.h"
#include "config.h"
#include "fancontrol.h"
#include "sensors.h"
#include "network.h"

void sendTelemetry() {
    if (!tcpConnected || !moduleRegistered) return;

    // Пакет телеметрии: 1 байт заголовка (MAGIC_TELEMETRY) + 6 байт полезной нагрузки
    uint8_t packet[7];

    // Байт 0: Префикс пакета телеметрии (0xDD)
    packet[0] = MAGIC_TELEMETRY;

    // Байт 1: Текущий ШИМ первого вентилятора (0-180)
    packet[1] = appliedPWM1;

    // Байт 2: Текущий ШИМ второго вентилятора (0-180)
    packet[2] = appliedPWM2;

    // Байт 3: Влажность под капотом с DHT11 (0..100%)
    if (dhtSensorOK && !isnan(underhoodHumidity)) {
        float hum = constrain(underhoodHumidity, 0.0f, 100.0f);
        packet[3] = (uint8_t)hum;
    } else {
        packet[3] = 0; // 0, если датчик недоступен
    }

    // Байт 4: Температура радиатора с NTC (-40..125°C)
    if (localSensorOK) {
        float tempNtc = constrain(localTemp, -40.0f, 125.0f);
        packet[4] = (int8_t)tempNtc;
    } else {
        packet[4] = 0x7F; // Ошибка/нет данных
    }

    // Байт 5: Температура под капотом с DHT11 (-40..125°C)
    if (dhtSensorOK && !isnan(underhoodTemp)) {
        float tempDht = constrain(underhoodTemp, -40.0f, 125.0f);
        packet[5] = (int8_t)tempDht;
    } else {
        packet[5] = 0x7F; // Ошибка/нет данных
    }

    // Байт 6: Упакованные статусы и режим вентиляторов
    // Бит 0: Ошибка датчика NTC (радиатор)
    // Бит 1: Ошибка датчика DHT11 (подкапотня)
    // Бит 2: Автономный режим
    // Биты 3..4: Режим вентиляторов fanMode (1=NORMAL, 2=CITY, 3=HIGHWAY)
    uint8_t flags = 0;

    if (!localSensorOK)                   flags |= (1 << 0);
    if (!dhtSensorOK)                     flags |= (1 << 1);
    if (currentState == STATE_AUTONOMOUS) flags |= (1 << 2);

    flags |= ((fanMode & 0x03) << 3);

    packet[6] = flags;

    // Отправляем 7-байтовый пакет (заголовок + payload) на шлюз
    sendTCPPacket(packet, sizeof(packet));
}