// ---------------------------------------------------------------- //
// Arduino Ultrasoninc Sensor HC-SR04
// Re-writed by Arbi Abdul Jabbaar
// Using Arduino IDE 1.8.7
// Using HC-SR04 Module
// Tested on 04 May 2025
// ---------------------------------------------------------------- //

// HEIGHT MEASUREMENT
#define echoPin 2 // attach pin D2 Arduino to pin Echo of HC-SR04
#define trigPin 3 // attach pin D3 Arduino to pin Trig of HC-SR04

#define APIN 5

#define BPIN 6

int loopCount = 0;

byte speed =
    40; // change this (0-255) to control the speed of the motors (Voltage)

unsigned long tOld;

#define LEVELSTEPS 3
float reference, // all variables here is in mm
    error = 0, measuredLevel,
    pumpOffset = 0.5,     // offset to start the motor
    controllerGain = 0.3, // KMN 0.7,
    // controllerZero = 1,  //for PI control
    Ts = 100, // sample time
    olddeltaVoltage = 0, u = 0,
    levelRef = 100, // mm
    levelRefSteps[LEVELSTEPS] = {120, 160},
    deltaVoltage,     // calculated voltage
    tankheight = 155; // error * controllerGain;hight of the water tank in mm

void setup() {
  pinMode(trigPin, OUTPUT); // Sets the trigPin as an OUTPUT
  pinMode(echoPin, INPUT);  // Sets the echoPin as an INPUT

  pinMode(APIN, OUTPUT); // set pins to output to HBridge
  pinMode(BPIN, OUTPUT);

  pinMode(13, OUTPUT); // LED DER LYSER NAAR MOTOR KORER

  Serial.begin(
      9600); // // Serial Communication is starting with 9600 of baudrate speed
  delay(100);
  // Serial.println("Ultrasonic Sensor HC-SR04 Test"); // print some text in
  // Serial Monitor Serial.println("with Arduino MEGA R3");
  Serial.println("level  deltaV u levelRef");
  tOld = millis() + 100;
}

void pumpVelocity(float velocity) // converts the motor voltage u to PWM
                                  // velocity integer 0-255
{
  int pwmValue; // 0-255
  // limit and clip signal

  velocity = (velocity * (255.0 / 5.0));

  // cuts velocity to between 0 og 255
  if (255.0 < velocity)
    velocity = 255.0;
  if (velocity < 0.0)
    velocity = 0.0;

  pwmValue = velocity;
  analogWrite(APIN, pwmValue);
  analogWrite(BPIN, 0);

  // Turns on the led on pin 13 if motor on
  if (0 < pwmValue)
    digitalWrite(13, HIGH);
  else
    digitalWrite(13, LOW);
}

void outputspanding() // calculates the output voltage
{
  u = pumpOffset + deltaVoltage;

  if (u < 0.0)
    u = 0.0; // for plotting the voltage to the pump
  if (5.0 < u)
    u = 5.0;
  pumpVelocity(u);
}

float measureLevel() // measures the distance to the water
{
  unsigned long duration;
  float distance;
  // Clears the trigPin condition
  digitalWrite(trigPin, LOW);
  delayMicroseconds(2);
  // Sets the trigPin HIGH (ACTIVE) for 10 microseconds
  digitalWrite(trigPin, HIGH);
  delayMicroseconds(10);
  digitalWrite(trigPin, LOW);
  // Reads the echoPin, returns the sound wave travel time in microseconds
  duration = pulseIn(echoPin, HIGH); // time up and down in microseconds
  // Calculating the distance
  distance =
      (duration * 0.34) /
      2.0; // Speed of sound wave divided by 2 (go and back) in millimeter

  return distance;
}

// regulator

void regulator() {
  measuredLevel = measureLevel();
  error =
      levelRef -
      (tankheight - measuredLevel); // calculates the error in the control loop
  deltaVoltage = error * controllerGain; // P control , output from controller
  // deltaVoltage = error * controllerGain-controllerZero*olddeltaVoltage;
  // //code for  PI control is insterted here olddeltaVoltage = deltaVoltage;
  outputspanding();

  // Serial.print("Level: ");
  // Serial.print(loopCount);
  // Serial.print(" ");
  // Serial.print(distance);  // measured distance
  // serial.print("    ")
  Serial.print((tankheight - measuredLevel) /
               10); // level in tank in cm for plotting
  Serial.print("    ");
  Serial.print(deltaVoltage); // calculated voltage
  Serial.print("   ");
  Serial.print(u); // voltage to motor
  Serial.print(" ");
  Serial.println(levelRef / 10); // level reference in cm for plotting
  pumpVelocity(deltaVoltage);
}

void loop() {
  if (200 <= (tOld - millis())) {
    regulator();
    loopCount++;
    tOld = tOld + 200;
    if (loopCount < 300)
      levelRef = levelRefSteps[0];
    else if (loopCount < 600)
      levelRef = levelRefSteps[1];
    else {
      loopCount = 0;
    }
  }
}
