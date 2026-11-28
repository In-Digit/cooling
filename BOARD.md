# Модуль: NodeMCU_ESP8266_Lua_V3_CH340

## 1. Аппаратная платформа и чип
- **Чип:** ESP8266EX
- **Модуль:** ESP-12E / ESP-12F на плате NodeMCU V3 (LoLin / CH340G)
- **Архитектура:** Tensilica L106 32-bit Single-Core (80 МГц / 160 МГц)
- **Flash:** 4MB Quad SPI (режим DOUT или DIO)
- **PSRAM:** Отсутствует
- **Среда сборки:** ESP8266 RTOS SDK v3.x / Arduino Core for ESP8266 v3.x / PlatformIO
- **Питание:** 5V через Micro-USB (USB-UART CH340G) или вывод VIN (LDO AMS1117-3.3V, вход 5V–9V) / 3.3V напрямую

## 2. Карта пинов (Pinout & Interfaces)
> Соответствие обозначений на плате (D0–D8, A0) реальным номерам GPIO микроконтроллера.

| GPIO | Маркировка на плате | Направление / Функция | Периферия / Сигнал | Особенности схемотехники / Примечание |
| :--- | :--- | :--- | :--- | :--- |
| GPIO 16 | D0 | Bi-directional | Deep Sleep Wake | Соединен с пином RST для выхода из спида. Встроенный Pull-down. Нет ШИМ и прерываний |
| GPIO 5  | D1 | Bi-directional | I2C0_SCL | Стандартный программный SCL (Software I2C). Требуется подтяжка к 3.3V |
| GPIO 4  | D2 | Bi-directional | I2C0_SDA | Стандартный программный SDA (Software I2C). Требуется подтяжка к 3.3V |
| GPIO 0  | D3 | Input (Strapping) | BOOT / Flash Button | Strapping-пин. Должен быть HIGH при старте. Кнопка FLASH замыкает на GND |
| GPIO 2  | D4 | Output (Strapping)| Onboard LED / TXD1 | Strapping-пин (HIGH при старте). Встроенный синий светодиод на модуле ESP-12 (LOW = горит) |
| GPIO 14 | D5 | Bi-directional | HSPI_CLK | Аппаратная шина SPI (Clock) |
| GPIO 12 | D6 | Input/Output | HSPI_MISO | Аппаратная шина SPI (MISO) |
| GPIO 13 | D7 | Bi-directional | HSPI_MOSI | Аппаратная шина SPI (MOSI) / UART2_RXD |
| GPIO 15 | D8 | Output (Strapping)| HSPI_CS | Strapping-пин (СТРОГО LOW при старте!). На плате притянут резистором 10k к GND |
| GPIO 1  | TX | Output | UART0_TXD | Вывод логов и прошивка (подключен к CH340G) |
| GPIO 3  | RX | Input | UART0_RXD | Прием данных и прошивка (подключен к CH340G) |
| ADC0    | A0 | Input (Analog) | ADC / TOUT | Единственный АЦП (0–1.0V на чипе, но на плате делитель 220k/100k расширяет вход до 0–3.3V) |

## 3. Критические аппаратные ограничения (Hardware Gotchas)
- **Flash SPI Пины (СТРОГО ЗАПРЕЩЕНО ИСПОЛЬЗОВАТЬ):** GPIO 6, 7, 8, 9, 10, 11 задействованы под внешнюю Flash-память. Назначение функций на эти пины приводит к немедленной перезагрузке и сбою прошивки.
- **Strapping-пины при загрузке:**
  - `GPIO 15 (D8)`: Должен быть СТРОГО LOW при подаче питания. Если внешний модуль подтянет его к 3.3V, чип не загрузится с Flash.
  - `GPIO 0 (D3)`: Должен быть HIGH при загрузке (LOW переводит чип в режим UART Download).
  - `GPIO 2 (D4)`: Должен быть HIGH при загрузке.
- **Отсутствие аппаратного I2C:** У ESP8266 нет аппаратного контроллера I2C. Шина реализуется программно (bit-banging) через библиотеки на любых свободных GPIO (по умолчанию GPIO 4 / GPIO 5).
- **Ограничения GPIO 16 (D0):** Управляется из RTC-блока. У него нет поддержки аппаратных прерываний (External Interrupts), нет аппаратного ШИМ (PWM) и подтяжки к 3.3V (только встроенный pull-down).
- **Крайне ограниченная память:** ОЗУ чипа составляет всего ~80 КБ, из которых под приложение пользователя доступно около 30–50 КБ free heap. Большие буферы, массивные структуры данных или длинные строки вызывают Crash (Fatal exception / OOM).
- **Одноядерная архитектура:** Одно ядро Tensilica L106 совмещает выполнение пользовательского кода и обработку Wi-Fi стека. Длительные блокирующие циклы (`while(1)` без `vTaskDelay` или `yield()`) приводят к срабатыванию Hardware Watchdog Timer (WDT Reboot).

## 4. Архитектура драйверной системы и фреймворка**
- **I2C:** Программная эмуляция (`driver/i2c.h` в RTOS SDK или `Wire.h` в Arduino)
- **SPI:** `driver/spi.h` (использование аппаратного блока HSPI)
- **Таймеры:** `hw_timer.h` или программные таймеры FreeRTOS (`os_timer_t`)
- **ADC:** `adc.h` / `analogRead(A0)` (диапазон 0–1023 соответствует 0–3.3V)
- **Задачи:** FreeRTOS (в ESP8266 RTOS SDK stack size для задач делать минимальным: 2048–3072 байт)
- **Память:** Использовать строго внутреннюю память `malloc()`, минимизировать динамическое выделение в рантайме.

## 5. Взаимодействие и протоколы (Inter-Board Comms)
- **Связь с другими платами:** Wi-Fi 802.11 b/g/n (2.4 GHz), ESP-NOW, UART (Software/Hardware Serial), I2C
- **Роль платы:** Сенсорный узел / Простой Wi-Fi реле-контроллер / Исполнительный модуль
- **Формат пакетов:** Компактный JSON / Бинарные структуры (`struct __attribute__((packed))`) / MQTT
- **Документация и ссылки:**
  - Даташит ESP8266EX: `https://www.espressif.com/sites/default/files/documentation/0a-esp8266ex_datasheet_en.pdf`
  - Документация ESP8266 RTOS SDK: `https://docs.espressif.com/projects/esp8266-rtos-sdk/en/latest/`