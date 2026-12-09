# Прошивка ESP32-S2

[← Главная](../README.md) · [Электроника и номера](../hardware/electronics/README.md) · [Диагностика](../docs/troubleshooting.md)

Прошивка управляет диском, трубкой, подсветкой, аудиокодеком и связью с сервером. Это проект ESP-IDF, не Arduino.

## Требования

- ESP32-S2 на плате проекта, flash 4 МБ и распиновка из [pinout.h](main/hw/pinout.h).
- **ESP-IDF 6.0.2**: эта версия записана в [dependencies.lock](dependencies.lock). [Официальная установка для Windows, Linux и macOS](https://docs.espressif.com/projects/esp-idf/en/v6.0.2/esp32s2/get-started/index.html).
- USB-кабель с передачей данных.
- Wi-Fi 2,4 ГГц с WPA2-PSK и работающий [сервер](../server/README.md).
- Доступ в интернет на компьютере при первой сборке для загрузки компонентов ESP-IDF.

Откройте терминал с активированной средой ESP-IDF и проверьте `idf.py --version`. На Windows используйте терминал установленного ESP-IDF. Команды ниже выполняются внутри `firmware/`.

## 1. Настроить Wi-Fi

Из корня репозитория:

Windows PowerShell:

```powershell
cd firmware
Copy-Item examples/wifi_list.example.csv spiffs/wifi_list.csv
```

Linux / macOS:

```sh
cd firmware
cp examples/wifi_list.example.csv spiffs/wifi_list.csv
```

Если файл уже есть, сначала сохраните его содержимое: копирование заменяет настройки. Отредактируйте `spiffs/wifi_list.csv`:

```text
MyWiFi,my-password
BackupWiFi,backup-password
```

Одна сеть на строку, **без заголовка, комментариев, кавычек и пробелов вокруг запятой**. Код читает максимум 8 сетей; запятые внутри SSID или пароля не поддерживаются. Сохраните UTF-8 без BOM. Реальные данные Wi-Fi исключены из Git.

Файл попадёт внутрь образа SPIFFS, поэтому собранный образ тоже содержит пароль. Для распространения используйте исходники без персонального `wifi_list.csv`.

## 2. Указать сервер

Откройте [main/comms/udp.c](main/comms/udp.c), замените заглушку:

```c
#define SERVER_IP   "192.168.1.100"
#define SERVER_PORT 4911
```

Адрес выше — пример: нужен IPv4 компьютера, на котором запущен сервер. Доменное имя, URL, `localhost` и `127.0.0.1` здесь не подходят. На Windows адрес можно посмотреть через `ipconfig`, на Linux — `ip address`.

Рекомендуется закрепить IP сервера в DHCP-настройках роутера. Порт должен совпадать с `UDP_PORT` в [server/src/config.js](../server/src/config.js). После изменения IP нужна пересборка и прошивка.

## 3. Задать номер устройства

Номер задаётся **перемычками на плате**, а не Wi-Fi-файлом или `config.txt`. См. [таблицу и примеры 101/102](../hardware/electronics/README.md#номер-телефона). В журнале загрузки должно появиться `READING NUMBER: 101` (либо выбранный номер).

## 4. Собрать

В активированной среде ESP-IDF, из `firmware/`:

```sh
idf.py set-target esp32s2
idf.py build
```

`set-target` нужен при первой настройке или смене чипа; он пересоздаёт конфигурацию сборки. Не выполняйте его после каждого изменения настроек.

В проекте используется собственная [таблица разделов](partitions.csv): приложение 1 МиБ, SPIFFS 1 МиБ, служебные разделы. Flash 4 МБ закреплена в [sdkconfig.defaults](sdkconfig.defaults). Если ранее созданный локальный `sdkconfig` содержит другие значения, проверьте их через `idf.py menuconfig`: Serial flasher config → Flash size и Partition Table → Custom partition table CSV.

Файлы из `spiffs/` включаются в сборку автоматически. `sdkconfig`, `build/` и `managed_components/` локальные; `dependencies.lock` и `sdkconfig.defaults*` входят в репозиторий.

## 5. Прошить и открыть журнал

Подключите телефон по USB. Примеры, где имя порта нужно заменить своим:

Windows:

```powershell
idf.py -p COM5 flash monitor
```

Linux:

```sh
idf.py -p /dev/ttyACM0 flash monitor
```

macOS: используйте фактический порт вида `/dev/cu.usbmodem...`.

Если загрузчик не определяется, удерживайте BOOT (SW3), нажмите и отпустите RESET (SW2), затем отпустите BOOT и повторите прошивку. После перехода в загрузчик USB-порт может измениться.

`flash` прошивает приложение, таблицу разделов и SPIFFS: локальные файлы устройства будут заменены содержимым вашей сборки. Выход из монитора: **Ctrl+]**.

Ожидаемые признаки запуска:

- `READING NUMBER: ...` — номер считывается;
- Wi-Fi получает IP;
- `Normal server communication` — сервер отвечает;
- номер появляется в веб-панели сервера.

Если native USB-порт не выводит журнал приложения, проверьте выбранный канал console в `menuconfig`; порт загрузчика и консоль приложения не обязательно совпадают.

## 6. Проверить телефон

Положите трубку, дождитесь регистрации в сервере, затем выполните [проверку с одним или двумя телефонами](../server/README.md#проверка-с-одним-телефоном). Набор состоит из трёх цифр; вызов отправляется автоматически после третьей.

## Настройки звука и подсветки

Файл [spiffs/config.txt](spiffs/config.txt) задаёт поведение устройства:

| Ключ | Допустимые значения |
|---|---|
| config_version | 1 |
| standby_effect | none, breathe_forever, rainbow_run |
| standby_color | RRGGBB, например f212ff |
| standby_speed | 0–10 |
| standby_brightness | 0–100 |
| default_volume | 0–100 |
| mic_gain | 0–23 |
| ring_volume | 0–100 |

После изменения файлов SPIFFS выполните `idf.py build`, затем `idf.py -p ВАШ_ПОРТ flash`. Поддерживаются комментарии с `#` в `config.txt`, но не в файле Wi-Fi.

Файлы `welcome.wav`, `bye.wav`, `click.wav`, `ringtone.wav` уже включены. Текущий загрузчик предполагает WAV с 44-байтовым заголовком; для собственных записей нужен PCM 16 кГц, mono, signed 16-bit little-endian без дополнительных WAV-чанков.

## Структура исходников

| Папка | Назначение |
|---|---|
| main/hw | GPIO, AS5600, ES8374 и питание |
| main/encoder | Распознавание набранных цифр |
| main/comms | Wi-Fi и UDP |
| main/protocol | Форматы и обработка сообщений |
| main/call | Звонок и аудиообмен |
| main/state_machine | Состояние и аппаратный номер |
| main/config | Чтение config.txt |
| main/effects | Подсветка и звуковые эффекты |

## Dev Container

В `.devcontainer/` закреплён образ ESP-IDF 6.0.2. Чтобы использовать его, откройте именно папку `firmware` в VS Code и выполните Reopen in Container. Для первой настройки проще использовать нативную среду ESP-IDF: проброс USB в контейнер, особенно на Windows, требует отдельной настройки.

[Если что-то не работает →](../docs/troubleshooting.md)
