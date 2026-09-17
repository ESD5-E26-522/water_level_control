
// ---------------------------------------------------------------- //
// Arduino Ultrasoninc Sensor HC-SR04
// Re-writed by Arbi Abdul Jabbaar
// Using Arduino IDE 1.8.7
// Using HC-SR04 Module
// Tested on 17 September 2019
// ---------------------------------------------------------------- //

// HEIGHT MEASUREMENT
#define echoPin 2 // attach pin D2 Arduino to pin Echo of HC-SR04  brun
#define trigPin 3 // attach pin D3 Arduino to pin Trig of HC-SR04  orange

#define APIN 5

#define BPIN 6

byte speed =
    40; // change this (0-255) to control the speed of the motors (Voltage)

unsigned long tOld;

void waitUntilReturnPressed() {
  while (!Serial.available())
    ;
  while (0 < Serial.read())
    ;
}

void setup() {
  pinMode(trigPin, OUTPUT); // Sets the trigPin as an OUTPUT
  pinMode(echoPin, INPUT);  // Sets the echoPin as an INPUT
  pinMode(APIN, OUTPUT);    // set pins to output to HBridge
  pinMode(BPIN, OUTPUT);
  digitalWrite(APIN, 0);
  digitalWrite(BPIN, 0);

  Serial.begin(
      9600); // // Serial Communication is starting with 9600 of baudrate speed
  // Serial.println("Ultrasonic Sensor HC-SR04 Test"); // print some text in
  // Serial Monitor Serial.println("with Arduino MEGA R3");
  Serial.println("level u levelRef");

  tOld = millis() + 100;
}

float measureLevel() {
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

// test variables
#define VOLTAGESTEPS 2

float reference, // all variables here is in mm
    measuredLevel,
    pumpOffset = 0.0, // 0.5,  // motor voltage to start the pump
    u = 0,            // voltage to pump
    levelRef = 100,   // mm
    voltageRefSteps[VOLTAGESTEPS] = {0.0, 4.0}, deltaVoltage,
    tankheight = 200; // hight of the water tank in mm

void motorVelocity(float velocity) // converts the motor voltage u to PWM
                                   // velocity integer 0-255
{
  int pwmValue; // 0-255
  // limit and clip signal

  velocity = (velocity * (255.0 / 5.0));

  // klipper velocity til mellem 0 og 255
  if (255.0 < velocity)
    velocity = 255.0;
  if (velocity < 0.0)
    velocity = 0.0;

  pwmValue = velocity;
  analogWrite(APIN, pwmValue);
  analogWrite(BPIN, 0);

  // Taender led paa pin 13 hvis motor korer
  if (0 < pwmValue)
    digitalWrite(13, HIGH);
  else
    digitalWrite(13, LOW);
}

unsigned int taeller = 0;
void outputspanding() {
  u = pumpOffset + deltaVoltage;

  if (u < 0.0)
    u = 0.0; // clip to 0 to 5 volt
  if (5.0 < u)
    u = 5.0;
  motorVelocity(u);

  measuredLevel = measureLevel();

  // Serial.print("Level: ");
  Serial.print(taeller++);
  Serial.print(" ");
  Serial.print((tankheight - measuredLevel) /
               10); // level in tank in centimeters for plotting
  Serial.print(" ");
  Serial.print(u); // voltage  without off-set for plotting
  Serial.println();
}

int loopCount = 0;

void loop() {
  if (tOld <= millis()) {
    outputspanding();
    loopCount++;
    tOld = tOld + 100;
    if (loopCount < 100)
      deltaVoltage = voltageRefSteps[0];
    else if (loopCount < 200)
      deltaVoltage = voltageRefSteps[1];
    else {
      loopCount = 0;
    }
  }
}
