#include <Arduino.h>
#include <Arduino_FreeRTOS.h>
#include <semphr.h>

// https://github.com/feilipu/Arduino_FreeRTOS_Library/blob/master/doc/tick_sources.md

extern "C" void prvSetupTimerInterrupt(void) {
    TIMSK1 = 0;

    TCCR1A = 0;
    TCCR1B = (1 << WGM12) | (1 << CS11);
    OCR1A = 1999;

    TCNT1 = 0;
    TIMSK1 = (1 << OCIE1A);
}

extern "C" void vPortYieldFromTick(void);

ISR(TIMER1_COMPA_vect, ISR_NAKED) __attribute__((hot, flatten));
ISR(TIMER1_COMPA_vect) {
    vPortYieldFromTick();
    __asm__ __volatile__("reti");
}

SemaphoreHandle_t serial_mutex;
SemaphoreHandle_t echo_done;

QueueHandle_t xWaterLevelQueueMilliMeter;
QueueHandle_t xEchoTimeQueueMicroSecond;

static TaskHandle_t xWaterLevelHandle;
static TaskHandle_t xMotorHandle;

// Periode
constexpr uint8_t MAIN_PERIOD_MS = 60;
static_assert(pdMS_TO_TICKS(MAIN_PERIOD_MS) > 0, "The periode is shorter than one tick");
constexpr TickType_t MAIN_PERIOD = pdMS_TO_TICKS(MAIN_PERIOD_MS);

// Ultrasound
// attach pin D2 Arduino to pin Echo of HC-SR04 (Brown)
constexpr size_t ECHO_PIN = 2;
// attach pin D3 Arduino to pin Trig of HC-SR04 (Orange)
constexpr size_t TRIG_PIN = 3;

constexpr float SPEED_OF_SOUND_AIR_MM_PER_SECOND = 343e3;
constexpr float ROUND_TRIP_CONST_MILLI_METER_PER_MICRO_SECOND =
    SPEED_OF_SOUND_AIR_MM_PER_SECOND / (1e6 * 2.0f);
constexpr int8_t NUM_MEASUREMENTS = 3;

volatile uint32_t echo_start_us;

// Tank
constexpr float TANK_HEIGHT_MILLI_METER = 180.0f;

// Log
typedef struct log_t {
    uint32_t time;
    float water_level_milli_meter;
    uint8_t motor_state;
} log_t;

void echoIsr() {
    if (digitalRead(ECHO_PIN)) {
        echo_start_us = micros();
    } else {
        uint32_t width_us = micros() - echo_start_us;
        BaseType_t woken = pdFALSE;
        xQueueOverwriteFromISR(xEchoTimeQueueMicroSecond, &width_us, &woken);
    }
}

float measure_water_level_once_mm() {
    xQueueReset(xEchoTimeQueueMicroSecond);  // drop any stale echo width

    digitalWrite(TRIG_PIN, LOW);
    delayMicroseconds(2);
    digitalWrite(TRIG_PIN, HIGH);
    delayMicroseconds(10);
    digitalWrite(TRIG_PIN, LOW);

    // Task sleeps here until the ISR signals the falling edge
    uint32_t echo_time_us = 0.0f;
    if (xQueueReceive(xEchoTimeQueueMicroSecond, &echo_time_us, pdMS_TO_TICKS(40)) != pdTRUE) {
        // continue;  // timeout, no echo — skip this cycle
    }

    float distanceMilliMeter = echo_time_us * ROUND_TRIP_CONST_MILLI_METER_PER_MICRO_SECOND;
    float waterLevelMilliMeter = TANK_HEIGHT_MILLI_METER - distanceMilliMeter;
    return waterLevelMilliMeter;
}

void vWaterLevelTask(void*) {
    pinMode(TRIG_PIN, OUTPUT);
    pinMode(ECHO_PIN, INPUT);
    attachInterrupt(digitalPinToInterrupt(ECHO_PIN), echoIsr, CHANGE);

    for (;;) {
        xTaskNotifyWait(NULL, NULL, NULL, portMAX_DELAY);

        // uint32_t start_water = micros();

        float sum = 0;
        constexpr uint8_t samples = 1;
        for (uint8_t i = 0; i < samples; i++) {
            sum += measure_water_level_once_mm();
        }
        float waterLevelMilliMeter = sum / (float)samples;

        xQueueOverwrite(xWaterLevelQueueMilliMeter, &waterLevelMilliMeter);

        // Serial.print("Delta water: ");
        // Serial.println(micros() - start_water);
    }
}

static void vMotorTask(void*) {
    // Motor
    constexpr size_t APIN = 5;
    constexpr size_t BPIN = 6;
    constexpr float PUMP_OFFSET_VOLTAGE = 0.0f;
    constexpr float REF_STEPS_VOLTAGE[] = {0.0, 4.0};
    constexpr float INPUT_VOLTAGE[] = {REF_STEPS_VOLTAGE[0] + PUMP_OFFSET_VOLTAGE,
                                       REF_STEPS_VOLTAGE[1] + PUMP_OFFSET_VOLTAGE};
    constexpr uint8_t INPUT_PWM[] = {(uint8_t)((INPUT_VOLTAGE[0] * 255.0) / 5.0),
                                     (uint8_t)((INPUT_VOLTAGE[1] * 255.0) / 5.0)};

    pinMode(APIN, OUTPUT);
    pinMode(BPIN, OUTPUT);
    pinMode(13, OUTPUT);
    analogWrite(APIN, 0);
    analogWrite(BPIN, 0);

    for (;;) {
        uint32_t on;
        xTaskNotifyWait(0, 0, &on, portMAX_DELAY);  // command: 0 = off, 1 = on
        analogWrite(APIN, on ? INPUT_PWM[1] : INPUT_PWM[0]);
        analogWrite(BPIN, 0);
        digitalWrite(13, on);
    }
}

void vMainTask(void* pvParameters) {
    // Phases
    // 1: Base line ( 2 s )
    // 2: Step ( - )

    // Phase length ( 100 ms )
    // What to do in a phase
    // 1. Wait with TaskDelay
    // 2. Ask a water level messure
    // 3. Get time
    // 4. Calc phase
    // 5. Tell the motor its state
    // 6. Wait for water level messurement
    // 7. Log CSV

    // log with CSV
    //
    // ```CSV
    // time, water_level, motor_state
    // 0,200,0
    // 100,200,0
    // 200,220,1
    // 300,240,1
    // ```

    // Phases
    enum systemPhase {
        BASE_LINE,
        STEP,
    };

    systemPhase systemPhase = BASE_LINE;
    constexpr uint32_t base_line_durations_milli_second = 2 * 1000;

    // Wait vars
    TickType_t xLastWakeTime = xTaskGetTickCount();

    // Log
    Serial.println("time, water_level, motor_state");
    for (;;) {
        // 1. Wait
        vTaskDelayUntil(&xLastWakeTime, MAIN_PERIOD);

        // 2. Ask for water level
        // empty queue
        xQueueReset(xWaterLevelQueueMilliMeter);
        // Get new messurement from vWaterLevelTask
        xTaskNotifyGive(xWaterLevelHandle);

        // 3. get time
        log_t systemLog;
        systemLog.time = millis();

        // 4. Calc phase
        if (millis() > base_line_durations_milli_second) {
            systemPhase = STEP;
        }

        // 5. Tell motor its state
        uint8_t on;
        switch (systemPhase) {
            case BASE_LINE:
                on = 0;
                break;
            case STEP:
                on = 1;
                break;
            default:
                on = 0;
                break;
        };
        systemLog.motor_state = on;
        xTaskNotify(xMotorHandle, (uint32_t)on, eSetValueWithOverwrite);

        // 6.
        // reset distance
        float distanceMilliSecond;
        while (xQueueReceive(xWaterLevelQueueMilliMeter, &(distanceMilliSecond), portMAX_DELAY) !=
               pdPASS) {
        }
        systemLog.water_level_milli_meter = distanceMilliSecond;

        systemLog.motor_state = on;

        // 7. Serial print log
        Serial.print(systemLog.time);
        Serial.print(", ");
        Serial.print(systemLog.water_level_milli_meter);
        Serial.print(", ");
        Serial.println(systemLog.motor_state);
    };
};

// xTaskNotifyGive(xUltrasoundHandle); // every 10 ms

void setup() {
    Serial.begin(9600);
    Serial.print("configTICK_RATE_HZ = ");
    Serial.println(configTICK_RATE_HZ);
    Serial.print("portTICK_PERIOD_MS = ");
    Serial.println(portTICK_PERIOD_MS);
    Serial.print("MAIN_PERIOD (ticks) = ");
    Serial.println(MAIN_PERIOD);

    serial_mutex = xSemaphoreCreateMutex();
    echo_done = xSemaphoreCreateBinary();

    xWaterLevelQueueMilliMeter = xQueueCreate(1, sizeof(float));
    xEchoTimeQueueMicroSecond = xQueueCreate(1, sizeof(uint32_t));

    xTaskCreate(vMainTask, "main", 128, NULL, 1, NULL);
    xTaskCreate(vWaterLevelTask, "water_level", 128, nullptr, 3, &xWaterLevelHandle);
    xTaskCreate(vMotorTask, "unit_step_motor", 128, nullptr, 2, &xMotorHandle);
}

void loop() {
    // Runs as the idle task; keep it empty or non-blocking.
}
