#include "./drivers.h"

void soc_i2c()
{
  Wire.begin();
  Serial.println("Scanning I2C devices...");
  for (uint8_t addr = 1; addr < 127; addr++)
  {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0)
    {
      Serial.print("Device found at address 0x");
      Serial.println(addr, HEX);
    }
  }
}

void hardware_detect()
{
  Serial.println("Detecting hardware...");
  soc_i2c();
}