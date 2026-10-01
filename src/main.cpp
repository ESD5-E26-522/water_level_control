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
constexpr float SPEED_OF_SOUND_AIR_MM_PER_SECOND = 343e3;
constexpr float ROUND_TRIP_CONST_MILLI_METER_PER_MICRO_SECOND =
    SPEED_OF_SOUND_AIR_MM_PER_SECOND / (1e6 * 2.0f);
constexpr int8_t NUM_MEASUREMENTS = 3;

volatile uint32_t echo_start_us;

// Tank
constexpr float TANK_HEIGHT_MILLI_METER = 180.0f;

// Motor
constexpr uint8_t PUMP_OFFSET_PWM = 76;

// attach pin D2 Arduino to pin Echo of HC-SR04 (Brown)
constexpr size_t ECHO_PIN = 2;
// attach pin D3 Arduino to pin Trig of HC-SR04 (Orange)
constexpr size_t TRIG_PIN = 3;

// Refernce
constexpr float REFERENCE_MILLI_METER = 100.0f;

typedef struct control_outputs {
    float outputPWM;
    uint8_t resultPWM;
} control_outputs;

static void printCol(float v, uint8_t width, uint8_t prec) {
    char buf[16];
    dtostrf(v, width, prec, buf);  // pads with leading spaces
    Serial.print(buf);
}

static void printCol(int v, uint8_t width) {
    char buf[8];
    snprintf(buf, sizeof(buf), "%*d", width, v);
    Serial.print(buf);
}

void echoIsr() {
    if (digitalRead(ECHO_PIN)) {
        echo_start_us = micros();
    } else {
        uint32_t width_us = micros() - echo_start_us;
        BaseType_t woken = pdFALSE;
        xQueueOverwriteFromISR(xEchoTimeQueueMicroSecond, &width_us, &woken);
    }
}

void vWaterLevelTask(void*) {
    pinMode(TRIG_PIN, OUTPUT);
    pinMode(ECHO_PIN, INPUT);
    attachInterrupt(digitalPinToInterrupt(ECHO_PIN), echoIsr, CHANGE);

    for (;;) {
        xTaskNotifyWait(NULL, NULL, NULL, portMAX_DELAY);

        xQueueReset(xEchoTimeQueueMicroSecond);  // drop any stale echo width

        digitalWrite(TRIG_PIN, LOW);
        delayMicroseconds(2);
        digitalWrite(TRIG_PIN, HIGH);
        delayMicroseconds(10);
        digitalWrite(TRIG_PIN, LOW);

        // Task sleeps here until the ISR signals the falling edge
        uint32_t echo_time_us = 0.0f;
        if (xQueueReceive(xEchoTimeQueueMicroSecond, &echo_time_us, pdMS_TO_TICKS(40)) != pdTRUE) {
            continue;  // timeout, no echo — skip this cycle
        }

        float distanceMilliMeter = echo_time_us * ROUND_TRIP_CONST_MILLI_METER_PER_MICRO_SECOND;
        float waterLevelMilliMeter = TANK_HEIGHT_MILLI_METER - distanceMilliMeter;

        xQueueOverwrite(xWaterLevelQueueMilliMeter, &waterLevelMilliMeter);
    }
}

static void vMotorTask(void*) {
    // Motor
    constexpr size_t APIN = 5;
    constexpr size_t BPIN = 6;

    pinMode(APIN, OUTPUT);
    pinMode(BPIN, OUTPUT);
    pinMode(13, OUTPUT);
    analogWrite(APIN, 0);
    analogWrite(BPIN, 0);

    for (;;) {
        uint32_t pwm;
        xTaskNotifyWait(0, 0, &pwm, portMAX_DELAY);  // command: 0 = off, 1 = on

        uint8_t motor_pwm = 0;
        if (pwm > 255) {
            motor_pwm = 255;
        } else if (pwm < PUMP_OFFSET_PWM) {
            motor_pwm = PUMP_OFFSET_PWM;
        } else {
            motor_pwm = pwm;
        }

        analogWrite(APIN, motor_pwm);
        analogWrite(BPIN, 0);
        digitalWrite(LED_BUILTIN, (motor_pwm == PUMP_OFFSET_PWM) ? LOW : HIGH);
    }
}

control_outputs xControlBlock(float outputMinus1PWM, float error0MilliMeter,
                              float errorMinus1MilliMeter) {
    // D(s) = Kp + 1/s * Ki

    // u[n] = u[n-1] + Kp*e[n] + (Ki * T - Kp) * e[n-1])
    // u[n] + offset = (u[n-1] + offset) + Kp*e[n] + (Ki * T - Kp) * e[n-1])

    // PID constants

    constexpr float Kp = 1.0f;
    constexpr float Ki = 0.02f;

    // Write diffence equation
    int16_t outputPWM =
        (int16_t)(outputMinus1PWM + Kp * error0MilliMeter - Kp * errorMinus1MilliMeter +
                  (Ki * (float)MAIN_PERIOD_MS) * errorMinus1MilliMeter);

    // Clamp
    control_outputs results;
    if (outputPWM > 255) {
        results.resultPWM = 255;
        // Reset intergration
        results.outputPWM = 255;
    } else if (outputPWM < 0) {
        results.resultPWM = 0;
        results.outputPWM = 0;
    } else {
        results.resultPWM = outputPWM;
        results.outputPWM = outputPWM;
    }

    // DOES not WORKY
    // constexpr float Kt = 1.0f;
    // float outputMinus1WithClamp = 0.0;
    // if (outputMinus1PWM > 255.0) {
    //     outputMinus1WithClamp = 255.0f;
    // } else if (outputMinus1PWM < 0.0) {
    //     outputMinus1WithClamp = 0.0;
    // } else {
    //     outputMinus1WithClamp = outputMinus1PWM;
    // }

    // int16_t outputWithClamp =
    //     (int16_t)(error0MilliMeter * Kp +
    //               errorMinus1MilliMeter * (-Kp + Ki * (float)MAIN_PERIOD_MS) +
    //               Ki * Kt * (float)MAIN_PERIOD_MS * (outputMinus1WithClamp - outputMinus1PWM) +
    //               outputMinus1PWM);

    // control_outputs results;
    // results.outputPWM = outputWithClamp;
    // if (outputWithClamp > 255) {
    //     results.resultPWM = 255;
    //     // Reset intergration
    // } else if (outputWithClamp < 0) {
    //     results.resultPWM = 0;
    // } else {
    //     results.resultPWM = outputWithClamp;
    // }

    return results;
}

void vMainTask(void* pvParameters) {
    // Phase length ( 60 ms )
    // What to do in a phase
    // 1. Wait with TaskDelay
    // 2. Ask a water level messure
    // 3. Wait for water level messurement
    // 4. Calc error signal
    // 5. Send error into Control block D(t)
    // 6 Send new pwm value for motor

    // log
    Serial.println(F("   level    out[n]  out[n-1]    err[n]  err[n-1]  pwm"));

    // Control Saveings
    float outputMinus1PWM = PUMP_OFFSET_PWM;
    float error0MilliMeter = 0;
    float errorMinus1MilliMeter = 0;

    // Wait vars
    TickType_t xLastWakeTime = xTaskGetTickCount();
    for (;;) {
        // 1. Wait
        vTaskDelayUntil(&xLastWakeTime, MAIN_PERIOD);

        // 2. Ask for water level
        // empty queue
        xQueueReset(xWaterLevelQueueMilliMeter);
        // Get new messurement from vWaterLevelTask
        xTaskNotifyGive(xWaterLevelHandle);

        // 3.Get water_level
        // reset distance
        float distanceMilliMeter;
        while (xQueueReceive(xWaterLevelQueueMilliMeter, &(distanceMilliMeter), portMAX_DELAY) !=
               pdPASS) {
        }

        // 4. Get Error
        errorMinus1MilliMeter = error0MilliMeter;
        error0MilliMeter = REFERENCE_MILLI_METER - distanceMilliMeter;

        // 5. Control
        control_outputs pwm =
            xControlBlock(outputMinus1PWM, error0MilliMeter, errorMinus1MilliMeter);
        outputMinus1PWM = pwm.outputPWM;

        // 5. Tell motor its state
        xTaskNotify(xMotorHandle, (uint32_t)pwm.resultPWM, eSetValueWithOverwrite);

        Serial.print(distanceMilliMeter);
        Serial.print(", ");
        Serial.print(pwm.outputPWM);
        Serial.print(", ");
        Serial.print(outputMinus1PWM);
        Serial.print(", ");
        Serial.print(error0MilliMeter);
        Serial.print(", ");
        Serial.print(errorMinus1MilliMeter);
        Serial.print(", ");
        Serial.print(pwm.resultPWM);
        Serial.println();
    };
};

// xTaskNotifyGive(xUltrasoundHandle); // every 10 ms

void setup() {
    Serial.begin(9600);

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
