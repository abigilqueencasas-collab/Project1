# Smart Plant Monitoring System

**BCA152 Microcontrollers - Project 1**


This ESP32 plant-monitoring project reads temperature and humidity with a DHT11 and uses a potentiometer to estimate soil moisture. The ESP32 identifies plant conditions and can send notifications through Gmail, Telegram, Discord, and WhatsApp when each service is configured.

The firmware has been built and uploaded successfully to an ESP32. The notification screenshots below show received messages from WhatsApp, Gmail, Discord, and Telegram during project testing.



## Project overview

| Item | Project setup |
|---|---|
| Controller | ESP32 development board (`esp32dev` PlatformIO target) |
| Firmware | C with ESP-IDF 5.1.1 and integrated FreeRTOS |
| Build system | PlatformIO Core / PlatformIO extension for Visual Studio Code |
| Temperature and humidity | DHT11 on GPIO13 |
| Soil-moisture input | Potentiometer wiper on GPIO34 (ADC1 channel 6) |
| Notification services | Gmail SMTP, Telegram Bot API, Discord webhook, WhatsApp Cloud API |
| Network | 2.4 GHz Wi-Fi and Internet connection |

The brief specifies a DHT22 and capacitive soil-moisture sensor. I use the DHT11 and potentiometer available for the project. The potentiometer gives a repeatable soil-moisture estimate for testing; it does not directly measure water in soil. I use Discord in place of the brief's X channel. WhatsApp Cloud API support is also included and is optional in the example configuration.

The project reports plant conditions. It does not switch a pump or perform automatic irrigation, and it does not require a cloud database or mobile application.

## Features

- Periodic readings of temperature, relative humidity, and the potentiometer-derived soil-moisture estimate.
- DHT11 frame timing and checksum validation, retries, and reading validity flags.
- Burst sampling and filtering of ADC values to reject unstable or spiky potentiometer readings.
- Calibrated 0-100% conversion with configurable dry and wet endpoints.
- DRY, NORMAL, WET, and SENSOR FAULT conditions.
- Hysteresis and consecutive-reading confirmation to prevent notification spam from small fluctuations.
- Event-based notifications with temperature, humidity, soil moisture, condition reason, device label, and timestamp where available.
- Separate FreeRTOS tasks and queues for sensor acquisition and outbound notification services.
- Wi-Fi reconnect handling, SNTP time synchronization, TLS certificate validation, and bounded retries.
- Native Unity unit tests for monitoring and potentiometer conversion logic.

## Hardware and wiring

| ESP32 pin | Connect to | Function |
|---|---|---|
| 3V3 | DHT11 VCC | DHT11 power |
| GND | DHT11 GND and one potentiometer outer pin | Shared ground |
| GPIO13 | DHT11 DATA/S | Temperature and humidity data |
| 3V3 | Other potentiometer outer pin | Potentiometer reference |
| GPIO34 / ADC1_CH6 | Potentiometer centre pin / wiper | Analog reading |

![ESP32 sensor pin map](docs/architecture/wiring-diagram.svg)

Wiring notes:

- Keep the potentiometer wiper between 0 and 3.3 V. Do not connect 5 V to GPIO34.
- GPIO34 is input-only; the firmware uses it only for ADC input.
- Connect all grounds together.
- Check the pin order of your DHT11 module. A bare DHT11 may need an external DATA pull-up; many breakout modules include one.
- If turning the potentiometer clockwise makes the displayed percentage decrease, either reverse its two outer wires or swap the calibration endpoints.

## Firmware design

```text
DHT11 (GPIO13) ─┐
                ├─> ESP32 sensor tasks ─> validate/filter ─> classify condition
Potentiometer ──┘                                         │
                                                          v
                                 event queues ─> Gmail / Telegram / Discord / WhatsApp
```

| Module | Responsibility |
|---|---|
| `src/main.c` | Initializes shared notification synchronization, sensors, Wi-Fi/time, enabled channels, and the monitor task |
| `src/sensor_task.c` | Reads the latest sensor values every 5 seconds, evaluates state, and queues generated events |
| `components/sensors` | DHT11 acquisition/validation, potentiometer ADC filtering, calibration conversion, and timestamps |
| `components/monitoring` | Plant-state transitions, hysteresis, confirmation count, initial report, cooldown, and recovery events |
| `components/wifi_mgr` | Wi-Fi station connection/reconnection and SNTP time synchronization |
| `components/email_mgr` | Gmail SMTP notification task |
| `components/telegram_mgr` | Telegram Bot API notification task |
| `components/discord_mgr` | Discord webhook notification task |
| `components/whatsapp_mgr` | WhatsApp Cloud API notification task |
| `components/notification_sync` | Mutex for coordinating outbound notification sessions |

The monitor runs on ESP32 Core 1 at priority 5. The DHT11 reader and notification clients run in separate FreeRTOS tasks. Each notification client uses a queue and retries a failed delivery up to three times with increasing short delays. Sensor sampling does not wait for an email or HTTP response.

## Sensor readings and calibration

### Potentiometer conversion

The firmware reads 31 ADC samples in a short burst. It sorts them, finds the median, and accepts the average of samples within 64 ADC counts of the median only when at least 24 samples agree. If too few samples agree, the potentiometer reading is invalid instead of being reported as a plausible moisture value.

The default mapping is:

| Potentiometer ADC | Soil-moisture estimate |
|---:|---:|
| `4095` (`POT_DRY_ADC`) | `0%` |
| `0` (`POT_WET_ADC`) | `100%` |

The conversion is linear between those endpoints and clamped to 0-100%:

```text
moisture_percent = 100 * (POT_DRY_ADC - adc_value)
                         / (POT_DRY_ADC - POT_WET_ADC)
```

To calibrate your board:

1. Open the serial monitor at 115200 baud.
2. Turn the potentiometer to one endpoint and record its stable raw ADC value.
3. Turn it to the other endpoint and record that value.
4. Set `POT_DRY_ADC` and `POT_WET_ADC` in `components/sensors/include/soil_logic.h` to match the two endpoints.
5. Rebuild and upload the firmware, then turn the potentiometer slowly through its range and check that the percentage changes smoothly.

The labels “dry” and “wet” describe the ends of the demonstration scale. Since the input is a potentiometer, use these readings to demonstrate logic, not to make real plant-watering decisions.

### DHT11 reading validation

The firmware reads the DHT11 signal on GPIO13, checks the data checksum, rejects empty or out-of-range frames, and retries a failed read up to three times. A separate DHT task updates the cached temperature and humidity so a slow or failed DHT read does not stop potentiometer sampling. A reading is valid for plant classification only when both the DHT11 and potentiometer values are valid.

## Plant-condition and notification rules

The sensor task samples every 5 seconds. The monitor requires three consecutive readings of a new condition to confirm a transition, which takes about 15 seconds. It uses 5 percentage points of hysteresis so the state does not bounce near a boundary.

| Current condition | Transition rule |
|---|---|
| Unknown at startup | Below 30% becomes DRY; above 75% becomes WET; otherwise NORMAL |
| NORMAL | Below 25% becomes DRY; above 80% becomes WET |
| DRY | Above 35% returns to NORMAL; above 80% becomes WET |
| WET | Below 70% returns to NORMAL; below 25% becomes DRY |
| Any state | Invalid DHT11 or potentiometer data becomes SENSOR FAULT |

The events are:

| Notification | When it is generated |
|---|---|
| Initial Status Report | Once per boot after the first valid condition is confirmed; it may report DRY, NORMAL, or WET |
| Soil is too DRY | A confirmed transition into DRY |
| Soil is too WET | A confirmed transition into WET |
| Sensor Fault Detected | A confirmed transition to invalid sensor state |
| Recovery to NORMAL | A confirmed return from DRY, WET, or SENSOR FAULT to NORMAL |

Alerts are event-based; the firmware does **not** send a notification every 5 seconds. Repeated DRY, WET, and fault alerts each have a 15-minute cooldown. The state continues to be evaluated during cooldown, and a recovery message is immediate after a confirmed recovery. Cooldown and state are held in RAM and reset when the ESP32 restarts.

Notifications include the event reason, temperature in °C, relative humidity, soil-moisture estimate, device label, and local timestamp when time synchronization is available. Without synchronized time the notification may show that time is unavailable.

## Notification service setup

Copy `config.example.h` to `config.h` in the project root. Put your own credentials in `config.h`; do not put real credentials in `config.example.h`. The `.gitignore` excludes `config.h` from Git.

| Service | Configuration in `config.h` | Important setup details |
|---|---|---|
| Gmail | `CONFIG_GMAIL_ENABLED`, `CONFIG_GMAIL_SMTP_HOST`, `CONFIG_GMAIL_SMTP_PORT`, `SECRET_GMAIL_USER`, `SECRET_GMAIL_APP_PASS`, `SECRET_GMAIL_TO` | Uses SMTP over TLS on port 465. Create a Google App Password with 2-Step Verification enabled; do not use your normal account password. |
| Telegram | `CONFIG_TELEGRAM_ENABLED`, `SECRET_TG_BOT_TOKEN`, `SECRET_TG_CHAT_ID` | Start the bot from the recipient account, then use the chat ID for that exact private chat or group. |
| Discord | `CONFIG_DISCORD_ENABLED`, `SECRET_DISCORD_WEBHOOK_URL` | Create a webhook in the destination channel. The complete webhook URL is secret. |
| WhatsApp | `CONFIG_WHATSAPP_ENABLED`, `CONFIG_WA_GRAPH_API_VERSION`, `SECRET_WA_ACCESS_TOKEN`, `SECRET_WA_PHONE_NUMBER_ID`, `SECRET_WA_RECIPIENT_PHONE` | Optional in `config.example.h`; enable it only after entering the Meta token, Phone Number ID, and recipient. |

WhatsApp details:

- This firmware sends a free-form text message using the WhatsApp Cloud API.
- With a test sender, add the recipient to the allowed test recipients and send a WhatsApp message from the recipient to the test number to open the 24-hour messaging window before testing free-form alerts.
- A temporary Meta token expires according to the expiry shown in Meta. If it expires, replace it in local `config.h`, rebuild, and upload again. Changing a token does not require changing the Phone Number ID.
- The current source sends a plain text message, not an approved template message. Sending outside the 24-hour window requires a template implementation and an approved template.

When credentials change, the ESP32 must receive a new firmware build:

```text
edit config.h -> build -> upload -> open serial monitor -> verify delivery
```

Never commit or share Wi-Fi passwords, Gmail App Passwords, bot tokens, access tokens, recipient information, or webhook URLs. Replace a credential if it is accidentally exposed.

## Build, test, upload, and serial monitor

### Requirements

- Visual Studio Code with PlatformIO, or PlatformIO Core installed.
- ESP32 development board supported by the `esp32dev` PlatformIO target and a USB data cable.
- A 2.4 GHz Wi-Fi network with Internet access.
- Local `config.h` configured for the notification services you want to use.

### Commands

Run these commands from the repository root in PowerShell or the PlatformIO terminal:

```powershell
# Build the firmware for the ESP32
pio run -e esp32dev

# Run native monitoring and soil-conversion unit tests
pio test -e native_tests

# Upload to the ESP32 (PlatformIO normally detects the COM port)
pio run -e esp32dev -t upload

# Open the serial monitor
pio device monitor -b 115200
```

The PlatformIO environment uses Espressif32 platform 6.4.0, ESP-IDF framework, and an ESP32 DevKit board definition. The firmware build and upload were completed successfully in this project workspace; PlatformIO reported about 10.1% RAM use and 94.6% of the configured application flash partition.

Close the serial monitor before uploading because it holds the COM port. If the port is not detected, check Windows Device Manager, reconnect the data cable, close other serial applications, and specify the correct `upload_port` in `platformio.ini` if needed. Restarting or unplugging the ESP32 does not refresh a changed token; rebuild and upload after editing `config.h`.

### Unit test coverage

The native test suite in `test/test_monitoring/test_main.c` checks:

- The initial report is generated once.
- DRY alerts and recovery transitions require confirmation.
- Potentiometer readings produce the expected DRY state.
- Fast changes between extremes are handled as confirmed transitions.
- ADC spike filtering rejects outliers and unstable input becomes a fault.
- Potentiometer conversion reaches both endpoints and is continuous and monotonic.

The native test environment uses Unity and host stubs. It tests monitoring and conversion logic; it does not replace a physical end-to-end test with the actual DHT11, Wi-Fi network, and notification accounts.

### Serial monitor signals

At 115200 baud, look for lines such as:

```text
DHT11: 29.9 C | RH: 83.0 % | Pot ADC: 249 | Soil moisture: 6.1%
PLANT EVENT: Type=... | Moisture=...
Email sent successfully
Telegram result: ESP_OK, HTTP 200
Discord message accepted. HTTP status: 204
WhatsApp notification accepted by Meta (HTTP 200).
```

Exact values and wording vary with the sensor readings and API response. A message being queued is not the same as an external service accepting or delivering it. Confirm the service response and recipient inbox/chat.

## Demonstration procedure

1. Connect the DHT11 and potentiometer using the wiring table.
2. Copy `config.example.h` to local `config.h`, add Wi-Fi and service credentials, and enable the services being demonstrated.
3. Build and upload the firmware.
4. Open the serial monitor at 115200 baud and wait for Wi-Fi connection and initial sensor readings.
5. Keep the potentiometer in the NORMAL range for the first report.
6. Change the potentiometer to each target condition and hold it there for at least 15 seconds so three readings can confirm each state.
7. Save the actual recipient messages and serial results for evidence. Redact all credentials, personal recipient addresses, tokens, and webhook URLs before sharing screenshots.

To produce five Gmail event messages in one demonstration, use this sequence:

1. Boot in NORMAL: receive the Initial Status Report.
2. Turn below 25%: receive the DRY alert.
3. Return above 35% while staying below the WET range: receive the recovery notice.
4. Turn above 80%: receive the WET alert.
5. Return below 70% while staying above the DRY range: receive another recovery notice.

Wait at least three samples (about 15 seconds) after each potentiometer adjustment. This sequence uses one DRY and one WET alert, so the 15-minute same-type alert cooldown does not block it.

## Notification results

These screenshots show the notifications received during testing. Sensor readings and timestamps differ between runs.

### WhatsApp - initial status report

![WhatsApp initial status report](docs/results/whatsapp_initial_report.png)

### Gmail - dry-soil alert

![Gmail dry-soil alert](docs/results/gmail_dry_alert.png)

### Discord - initial status reports

![Discord initial status reports](docs/results/discord_initial_report.png)

### Telegram - initial report, dry alerts, and recovery

![Telegram notification sequence](docs/results/telegram_state_alerts.png)

## Troubleshooting

| Symptom | What to check |
|---|---|
| No initial notification | Wait for three valid samples; check Wi-Fi, enabled service macros, serial errors, and the first confirmed state. Initial report is sent once per boot. |
| No notification after moving the knob | Hold the knob steady for about 15 seconds; confirm the new value crossed the transition threshold; check the 15-minute alert cooldown for repeated same-type alerts. |
| `GPIO34 unstable` or ADC jumps with a still knob | Check the wiper connection, shared ground, and 3.3 V supply. Recalibrate the endpoint values after wiring is stable. |
| DHT11 invalid or fault event | Check GPIO13 DATA, sensor pin order, 3.3 V, ground, and any required DATA pull-up. DHT11 values are sampled in their own task and failed frames are retried. |
| Telegram `chat not found` | Send `/start` to the correct bot, retrieve the chat ID from updates for that bot, and check that the configured ID is not from another bot or conversation. |
| Gmail authentication or send error | Confirm SMTP host `smtp.gmail.com`, port 465, sender account, Google App Password, recipient address, internet connection, and synchronized system time. |
| Discord response is not HTTP 204 | Check that the webhook URL is complete and current, that it belongs to the intended server/channel, and that the network can reach Discord. |
| WhatsApp error code 190 / authentication error | Generate a valid token in Meta, update only the access-token value in local `config.h`, rebuild and upload. Never post the token in chat or screenshots. |
| WhatsApp re-engagement error 131047 | The free-form message is outside the 24-hour window. Send a message from the recipient account to the test/business number, then retry; use an approved template for messages outside the window. |
| Upload says the COM port does not exist | Reconnect the ESP32, use the port shown in Device Manager, and close the serial monitor or other application that may be using that port. |

Each service reports its own result. An HTTP/API acceptance response confirms that the provider accepted the request; also verify receipt in the actual email inbox, Telegram chat, Discord channel, or WhatsApp conversation.

## Repository structure

```text
.
├── platformio.ini
├── CMakeLists.txt
├── sdkconfig.defaults
├── dependencies.lock
├── config.example.h            # Placeholder values only
├── config.h                    # Local credentials; ignored by Git
├── src/                        # Application startup and sensor-monitor task
├── components/
│   ├── sensors/                # DHT11 and potentiometer/ADC
│   ├── monitoring/             # Thresholds and event generation
│   ├── wifi_mgr/               # Wi-Fi and SNTP
│   ├── email_mgr/              # Gmail SMTP
│   ├── telegram_mgr/           # Telegram Bot API
│   ├── discord_mgr/            # Discord webhook
│   ├── whatsapp_mgr/           # WhatsApp Cloud API
│   └── notification_sync/      # Shared outbound-request mutex
├── test/test_monitoring/       # Native Unity tests
└── docs/
    ├── architecture/           # Wiring and system diagrams
    └── results/                # Notification result examples
```

Build output, local credentials, and editor-specific files are excluded from the source repository. Keep `config.h` private and commit only the safe placeholder template.

## Project substitutions and scope

| Project brief item | My implementation |
|---|---|
| DHT22 temperature/humidity sensor | DHT11 on GPIO13 |
| Capacitive soil-moisture sensor | Potentiometer on GPIO34, converted to a demonstration estimate |
| Gmail | Gmail SMTP over TLS, port 465 |
| WhatsApp | Optional WhatsApp Cloud API text notification |
| Telegram | Telegram Bot API notification |
| X | Discord webhook notification |

The project demonstrates sensor acquisition, calibration, FreeRTOS tasks and queues, Wi-Fi/TLS, event generation, notification integrations, native unit tests, and a live ESP32 demonstration. The DHT11 and potentiometer are hardware substitutions; the moisture percentage is not a direct soil-water measurement.

---
