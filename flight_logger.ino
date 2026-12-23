#include <Wire.h>
#include <Adafruit_BMP280.h>
#include <SdFat.h>

// My SD wiring needs SdFat's software SPI driver, which is off by default.
// I stop the compile here so I don't forget to turn it on in the library config.
#if SPI_DRIVER_SELECT != 2
#error "Set SPI_DRIVER_SELECT to 2 in Documents/Arduino/libraries/SdFat/src/SdFatConfig.h"
#endif

// Pressure and temperature sensor, on I2C
Adafruit_BMP280 bmp;

// I crossed MOSI and MISO on my PCB. Hardware SPI on the Nano is fixed to 11 = MOSI
// and 12 = MISO, so SD.begin() kept failing. I swap the two pins here and use software SPI.
const uint8_t SOFT_MISO_PIN = 11;
const uint8_t SOFT_MOSI_PIN = 12;
const uint8_t SOFT_SCK_PIN  = 13;
const uint8_t SD_CS_PIN     = 4;

// Software SPI driver using the swapped pins
SoftSpiDriver<SOFT_MISO_PIN, SOFT_MOSI_PIN, SOFT_SCK_PIN> softSpi;
SdFat SD;

bool sdReady = false;
char currentFileName[15];

// Takeoff altitude, plus the last reading so I can work out velocity
float baselineAltitude = 0.0;
float previousAltitude = 0.0;
unsigned long previousTime = 0;

void setup() {
  Serial.begin(9600);
  
  // Give the battery 3 seconds to settle. I don't wait for Serial because
  // there's no computer connected in flight.
  delay(3000);

  Serial.println(F("\nFlight logger starting"));

  // If the sensor doesn't respond I stop here, since there's nothing to log without it
  Serial.print(F("Starting BMP280... "));
  if (!bmp.begin(0x76)) {
    Serial.println(F("not found. Check the wiring."));
    while (1);
  }
  Serial.println(F("OK"));

  // 16x pressure oversampling and the x16 filter to cut down noise in the altitude
  bmp.setSampling(Adafruit_BMP280::MODE_NORMAL,
                  Adafruit_BMP280::SAMPLING_X2,
                  Adafruit_BMP280::SAMPLING_X16,
                  Adafruit_BMP280::FILTER_X16,
                  Adafruit_BMP280::STANDBY_MS_500);

  // I try the SD card up to 5 times before giving up on it
  Serial.print(F("Starting SD card... "));
  for (int attempt = 1; attempt <= 5; attempt++) {
    if (SD.begin(SdSpiConfig(SD_CS_PIN, DEDICATED_SPI, SD_SCK_MHZ(0), &softSpi))) {
      sdReady = true;
      Serial.println(F("OK"));
      break;
    }
    Serial.print(F("failed try "));
    Serial.print(attempt);
    Serial.println(F("..."));
    delay(500);
  }

  if (!sdReady) {
    Serial.println(F("SD card not found. Running without saving data."));
  } else {
    // Use the first unused name from log1.csv to log99.csv so I don't write over an old flight
    for (int i = 1; i <= 99; i++) {
      sprintf(currentFileName, "log%d.csv", i);
      if (!SD.exists(currentFileName)) {
        break;
      }
    }

    // Create the file and write the column headers
    File dataFile = SD.open(currentFileName, FILE_WRITE);
    if (dataFile) {
      dataFile.println(F("--- NEW FLIGHT LOG ---"));
      dataFile.println(F("Time(ms),Altitude(m),Velocity(m/s),Temperature(C),Pressure(hPa)"));
      dataFile.close();
      Serial.print(F("Saving to '"));
      Serial.print(currentFileName);
      Serial.println(F("'"));
    } else {
      Serial.println(F("Could not create the log file. Running without saving data."));
      sdReady = false;
    }
  }

  // Average 10 readings on the ground and call that zero, so altitude is height above takeoff
  Serial.print(F("Zeroing altitude at takeoff point... "));
  float altSum = 0.0;
  for (int i = 0; i < 10; i++) {
    altSum += bmp.readAltitude(1013.25);
    delay(50);
  }
  baselineAltitude = altSum / 10.0;
  previousAltitude = 0.0;
  previousTime = millis();
  Serial.println(F("done"));

  Serial.println(F("Ready, starting readings\n"));
}

void loop() {
  // Read the sensor. Altitude is relative to the takeoff point.
  unsigned long currentTime = millis();
  float currentAltitude = bmp.readAltitude(1013.25) - baselineAltitude;
  float currentTemp = bmp.readTemperature();
  float currentPressure = bmp.readPressure() / 100.0F; // Pa to hPa

  // Vertical velocity is the change in altitude over the time since the last reading
  float deltaTime = (currentTime - previousTime) / 1000.0;
  float verticalVelocity = 0.0;
  if (deltaTime > 0) {
    verticalVelocity = (currentAltitude - previousAltitude) / deltaTime;
  }

  // Save these for the next pass through the loop
  previousAltitude = currentAltitude;
  previousTime = currentTime;

  // Add one row to the CSV
  if (sdReady) {
    File dataFile = SD.open(currentFileName, FILE_WRITE);
    if (dataFile) {
      dataFile.print(currentTime);
      dataFile.print(F(","));
      dataFile.print(currentAltitude);
      dataFile.print(F(","));
      dataFile.print(verticalVelocity);
      dataFile.print(F(","));
      dataFile.print(currentTemp);
      dataFile.print(F(","));
      dataFile.println(currentPressure);
      dataFile.close();
    } else {
      Serial.println(F("Could not write to the SD card"));
    }
  }

  // Print the same values over Serial so I can see them when it is plugged in
  Serial.print(F("Time: "));
  Serial.print(currentTime);
  Serial.print(F(" ms | Alt: "));
  Serial.print(currentAltitude);
  Serial.print(F(" m | Vel: "));
  Serial.print(verticalVelocity);
  Serial.print(F(" m/s | Temp: "));
  Serial.print(currentTemp);
  Serial.print(F(" C | Press: "));
  Serial.print(currentPressure);
  Serial.println(F(" hPa"));

  // I was aiming for about 10 Hz, but this delay is added on top of the time it takes to
  // read, save and print, so it really runs slower (about 7 Hz in my flight log).
  delay(100);
}
