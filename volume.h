#define POT_PIN A4  // Adjust to a free ADC-capable pin on your board

float masterVol = 0.5f;         // Smoothed volume in [0.0, 1.0]
uint32_t lastPotReadMs = 0;
constexpr uint32_t POT_READ_INTERVAL_MS = 15;

void updatePotVolume() {
  uint32_t now = millis();
  if ((now - lastPotReadMs) < POT_READ_INTERVAL_MS) {
    return;
  }
  lastPotReadMs = now;

  // Default analogRead resolution on RP2040/RP2350 Arduino core is 10-bit (0..1023)
  // or 12-bit if analogReadResolution(12) is set. Normalize dynamically:
  int raw = analogRead(POT_PIN);
  float targetVol = (float)raw / 1023.0f; // Change 1023.0f to 4095.0f if using 12-bit ADC
  if (targetVol < 0.0f) targetVol = 0.0f;
  if (targetVol > 1.0f) targetVol = 1.0f;

  // Gentle smoothing to prevent ADC jitter / zipper noise
  masterVol += (targetVol - masterVol) * 0.1f;
}

static inline int16_t scaleSampleInt16(int16_t s, float gain) {
  float scaled = (float)s * gain;
  if (scaled > 32767.0f) scaled = 32767.0f;
  if (scaled < -32768.0f) scaled = -32768.0f;
  return (int16_t)scaled;
}