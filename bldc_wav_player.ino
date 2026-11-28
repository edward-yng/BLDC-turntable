#include <SimpleFOC.h>
#include <Adafruit_TLV320DAC3100.h>
#include <I2S.h>
#include <math.h>
#include <SPI.h>
#include "SdFat.h"
#include "oled.h"
#include "volume.h"

Adafruit_TLV320DAC3100 codec;  // Create codec object

#define pBCLK       26  // BITCLOCK - I2S clock
#define pWS         27  // LRCLOCK - Word select
#define pDOUT       24  // DATA - I2S data
#define pRESET      22  // RST - hardware reset (required for Pico 2W / RP2350)
#define SD_CS_PIN   39
#define WAV_BTN_PIN A5  // Hardware button to GND (uses internal pull-up)
#define I2S_SR      48000


// Create I2S port
I2S i2s(OUTPUT);

// SD card (FAT32)
SdFat sd;
SdFile wavFile;
bool sdInitialized = false;

volatile bool isLoadingWav = false;

// WAV playlist
const char* const wavPlaylist[] = {
  "dh.wav",
  "aroundTheWorld.wav",
  "nova.wav",
  "raindance.wav",
  "notAlone.wav",
  "crescendolls.wav",
};
constexpr size_t WAV_PLAYLIST_COUNT = sizeof(wavPlaylist) / sizeof(wavPlaylist[0]);
volatile size_t currentPlaylistIndex = 0;

// Debounced button polling state (Core 1)
constexpr uint32_t DEBOUNCE_MS = 60;
volatile uint32_t lastButtonChangeMs = 0;
volatile uint32_t lastCycleMs = 0;
volatile int lastStableButtonState = HIGH;
volatile int lastRawButtonState = HIGH;
volatile bool armedForNextPress = true;

// WAV buffer in PSRAM (managed on Core 1)
int16_t* samples = nullptr;
volatile uint32_t sampleCount = 0;
volatile uint32_t wavSampleRate = 48000;
volatile uint16_t wavChannels = 1;
volatile bool wavReady = false;
char activeWavName[64] = "aroundTheWorld.wav";

// Motor instance
BLDCMotor motor = BLDCMotor(7);
// Driver instance
BLDCDriver3PWM driver = BLDCDriver3PWM(6, 7, 10, 41);
// Magnetic sensor instance
MagneticSensorI2C sensor = MagneticSensorI2C(AS5600_I2C);

// Commander (Core 0)
Commander command = Commander(Serial);
void onPID(char* cmd)    { command.pid(&motor.PID_velocity, cmd); }
void onLPF(char* cmd)    { command.lpf(&motor.LPF_velocity, cmd); }
void onMotion(char* cmd) { command.motion(&motor, cmd); }

#pragma pack(push, 1)
struct WavHeader {
  char riffId[4];
  uint32_t chunkSize;
  char waveId[4];
};

struct WavChunkHeader {
  char id[4];
  uint32_t size;
};

struct WavFmtChunk {
  uint16_t audioFormat; // 1 = PCM
  uint16_t numChannels; // 1 = Mono, 2 = Stereo
  uint32_t sampleRate;
  uint32_t byteRate;
  uint16_t blockAlign;
  uint16_t bitsPerSample;
};
#pragma pack(pop)

bool initSdOnce() {
  if (sdInitialized) {
    return true;
  }
  if (!sd.begin(SD_CS_PIN, SD_SCK_MHZ(20))) {
    Serial.println("SD card initialization failed!");
    return false;
  }
  sdInitialized = true;
  return true;
}

bool loadWavToPSRAM(const char* filename) {
  isLoadingWav = true;
  if (rp2040.getPSRAMSize() <= 0) {
    Serial.println("No PSRAM detected on board!");
    return false;
  }

  if (!initSdOnce()) {
    return false;
  }

  if (!wavFile.open(filename, O_RDONLY)) {
    Serial.print("Failed to open WAV file: ");
    Serial.println(filename);
    return false;
  }

  WavHeader hdr;
  if (wavFile.read(&hdr, sizeof(hdr)) != sizeof(hdr) ||
      strncmp(hdr.riffId, "RIFF", 4) != 0 ||
      strncmp(hdr.waveId, "WAVE", 4) != 0) {
    Serial.println("Invalid RIFF/WAVE header.");
    wavFile.close();
    return false;
  }

  bool foundFmt = false;
  bool foundData = false;
  uint32_t dataBytes = 0;
  WavFmtChunk fmt{};

  while (wavFile.available() >= (int)sizeof(WavChunkHeader)) {
    WavChunkHeader chunk;
    if (wavFile.read(&chunk, sizeof(chunk)) != sizeof(chunk)) {
      break;
    }

    if (strncmp(chunk.id, "fmt ", 4) == 0 && chunk.size >= sizeof(WavFmtChunk)) {
      wavFile.read(&fmt, sizeof(WavFmtChunk));
      foundFmt = true;
      uint32_t remaining = chunk.size - sizeof(WavFmtChunk);
      if (remaining > 0) {
        wavFile.seekCur(remaining);
      }
    } else if (strncmp(chunk.id, "data", 4) == 0) {
      dataBytes = chunk.size;
      foundData = true;
      break;
    } else {
      wavFile.seekCur(chunk.size);
    }
  }

  if (!foundFmt || !foundData || dataBytes == 0) {
    Serial.println("Missing fmt or data chunk in WAV file.");
    wavFile.close();
    return false;
  }

  if (fmt.audioFormat != 1 || fmt.bitsPerSample != 16) {
    Serial.print("Unsupported WAV format. Expected 16-bit PCM, got format=");
    Serial.print(fmt.audioFormat);
    Serial.print(" bits=");
    Serial.println(fmt.bitsPerSample);
    wavFile.close();
    return false;
  }

  // Pause playback and free old PSRAM buffer before allocating the next one
  wavReady = false;
  if (samples != nullptr) {
    free(samples);
    samples = nullptr;
    sampleCount = 0;
  }

  Serial.print("Free PSRAM before pmalloc (");
  Serial.print(filename);
  Serial.print("): ");
  Serial.println(rp2040.getFreePSRAMHeap());

  Serial.println(1);

  int16_t* newBuffer = static_cast<int16_t*>(pmalloc(dataBytes));
  if (newBuffer == nullptr) {
    wavFile.close();
    Serial.print("pmalloc failed for bytes: ");
    Serial.print(dataBytes);
    Serial.print(" | Free PSRAM: ");
    Serial.println(rp2040.getFreePSRAMHeap());
    return false;
  }

  Serial.println(2);

  uint32_t bytesRead = wavFile.read(newBuffer, dataBytes);
  Serial.println(3);
  wavFile.close();
  Serial.println(4);

  if (bytesRead == 0) {
    Serial.println("Failed to read WAV sample data.");
    free(newBuffer);
    return false;
  }

  Serial.println(5);

  samples = newBuffer;
  sampleCount = bytesRead / sizeof(int16_t);
  wavSampleRate = fmt.sampleRate;
  wavChannels = fmt.numChannels;
  strncpy(activeWavName, filename, sizeof(activeWavName) - 1);
  activeWavName[sizeof(activeWavName) - 1] = '\0';

  Serial.println(6);

  wavReady = (sampleCount > 0);

  Serial.print("Loaded WAV -> ");
  Serial.print(activeWavName);
  Serial.print(" | ");
  Serial.print(bytesRead);
  Serial.print(" bytes | SR: ");
  Serial.print(wavSampleRate);
  Serial.print(" Hz | Ch: ");
  Serial.print(wavChannels);
  Serial.print(" | Free PSRAM after: ");
  Serial.println(rp2040.getFreePSRAMHeap());
  isLoadingWav = false;
  return wavReady;
}
// Example fix for active-LOW button (WAV_BTN_PIN -> GND with INPUT_PULLUP)
volatile bool pendingWavLoad = false;
volatile bool buttonInitDone = false;

void serviceWavButtonCycle() {
  uint32_t now = millis();
  if (now < 250) {
    return; // Let pin and pull-up settle after upload/reset
  }

  int rawState = digitalRead(WAV_BTN_PIN);

  if (!buttonInitDone) {
    lastRawButtonState = rawState;
    lastStableButtonState = rawState;
    lastButtonChangeMs = now;
    armedForNextPress = (rawState == HIGH); // Only arm if resting HIGH
    buttonInitDone = true;
    return;
  }

  if (rawState != lastRawButtonState) {
    lastRawButtonState = rawState;
    lastButtonChangeMs = now;
  }

  if ((now - lastButtonChangeMs) >= DEBOUNCE_MS) {
    if (rawState != lastStableButtonState) {
      lastStableButtonState = rawState;
      if (lastStableButtonState == HIGH) {
        armedForNextPress = true;
      }
    }

    if (lastStableButtonState == LOW && armedForNextPress && (now - lastCycleMs) >= DEBOUNCE_MS) {
      armedForNextPress = false;
      lastCycleMs = now;
      Serial.println("Button pressed");

      if (WAV_PLAYLIST_COUNT > 0) {
        currentPlaylistIndex = (currentPlaylistIndex + 1) % WAV_PLAYLIST_COUNT;
        pendingWavLoad = true;
      }
    }
  }
}

void setupDac() {
  pinMode(pRESET, OUTPUT);
  digitalWrite(pRESET, LOW);
  delay(100);
  digitalWrite(pRESET, HIGH);
  delay(100);

  Serial.println("Initializing codec...");
  if (!codec.begin()) {
    Serial.println("Failed to initialize codec!");
  }
  codec.reset();

  Serial.println("Configuring codec interface...");
  if (!codec.setCodecInterface(TLV320DAC3100_FORMAT_I2S, TLV320DAC3100_DATA_LEN_16)) {
    Serial.println("Failed to configure codec interface!");
  }

  Serial.println("Configuring codec clocks...");
  if (!codec.setCodecClockInput(TLV320DAC3100_CODEC_CLKIN_PLL) ||
      !codec.setPLLClockInput(TLV320DAC3100_PLL_CLKIN_BCLK)) {
    Serial.println("Failed to configure codec clocks!");
  }

  if (!codec.setPLLValues(1, 2, 32, 0)) {
    Serial.println("Failed to configure PLL values!");
  }

  if (!codec.setNDAC(true, 8) ||
      !codec.setMDAC(true, 2) ||
      !codec.setDOSR(128)) {
    Serial.println("Failed to configure DAC dividers!");
  }

  if (!codec.powerPLL(true)) {
    Serial.println("Failed to power up PLL!");
  }

  Serial.println("Configuring DAC path...");
  if (!codec.setDACDataPath(true, true,
                           TLV320_DAC_PATH_NORMAL,
                           TLV320_DAC_PATH_NORMAL,
                           TLV320_VOLUME_STEP_1SAMPLE)) {
    Serial.println("Failed to configure DAC data path!");
  }

  if (!codec.configureAnalogInputs(TLV320_DAC_ROUTE_MIXER,
                                   TLV320_DAC_ROUTE_MIXER,
                                   false, false, false,
                                   false)) {
    Serial.println("Failed to configure DAC routing!");
  }

  Serial.println("Setting DAC volume...");
  if (!codec.setDACVolumeControl(false, false, TLV320_VOL_INDEPENDENT) ||
      !codec.setChannelVolume(false, -6.0) ||
      !codec.setChannelVolume(true, -6.0)) {
    Serial.println("Failed to configure DAC volume control!");
  }

  if (!codec.enableSpeaker(true) ||
      !codec.configureSPK_PGA(TLV320_SPK_GAIN_6DB, true) ||
      !codec.setSPKVolume(true, -6)) {
    Serial.println("Failed to configure speaker output!");
  }

  codec.configureHeadphoneDriver(true, true, TLV320_HP_COMMON_1_35V, false);
  codec.setHPLVolume(true, 0);
  codec.setHPRVolume(true, 0);
  codec.configureHPL_PGA(0, true);
  codec.configureHPR_PGA(0, true);

  Serial.println("Initializing I2S...");
  i2s.setBCLK(pBCLK);
  i2s.setDATA(pDOUT);
  i2s.setBitsPerSample(16);

  if (!i2s.begin(I2S_SR)) {
    Serial.println("Failed to initialize I2S!");
  }

  pinMode(D8, OUTPUT);
}

void setup() {
  Serial.begin(115200);
  SimpleFOCDebug::enable(&Serial);

  sensor.init();
  motor.linkSensor(&sensor);

  driver.voltage_power_supply = 12;
  driver.init();
  motor.linkDriver(&driver);
  driver.pwm_frequency = 100000;

  motor.controller = MotionControlType::torque;
  motor.torque_controller = TorqueControlType::voltage;

  motor.PID_velocity.P = 0.1;
  motor.PID_velocity.I = 1;
  motor.PID_velocity.D = 0.001;

  float max_velocity = 10.0;
  float motor_frequency_hz = max_velocity / (2 * PI);
  motor.LPF_velocity.Tf = 1.0 / (2.0 * PI * motor_frequency_hz * 5);

  motor.useMonitoring(Serial);
  motor.init();
  motor.initFOC();

  command.add('V', onPID, "pid");
  command.add('L', onLPF, "lpf");
  command.add('M', onMotion, "motion");
  command.decimal_places = 5;

  _delay(100);
}

float last_closest = 0;

template<typename T>
int sgn(T val) {
  return (T(0) < val) - (val < T(0));
}

volatile float sv = 0;
volatile float sp = 0;
volatile float ap = 0;

volatile float target_velocity = 5.0;
volatile float k = 0.20;

void loop() {
  motor.loopFOC();

  float dv = motor.shaft_velocity - target_velocity;
  motor.move(-k * dv);

  sv += (motor.shaft_velocity - sv) * 0.01;

}


#include "hardware/pwm.h"
#include "hardware/irq.h"
#include "hardware/clocks.h"

volatile uint32_t base_cycles;
volatile uint32_t remainder_cycles;
volatile uint32_t accumulator = 0;
constexpr uint PWM_SLICE = 0;

volatile uint i2s_cycle = 0;
volatile float at = 0;
volatile float tt = 0;
volatile float ott = 0;

void setupAudioInterrupt() {
  uint32_t sys_clock = clock_get_hz(clk_sys);

  base_cycles = sys_clock / I2S_SR;
  remainder_cycles = sys_clock % I2S_SR;

  pwm_config config = pwm_get_default_config();
  pwm_config_set_clkdiv(&config, 1.0f);
  pwm_config_set_wrap(&config, base_cycles - 1);

  pwm_init(PWM_SLICE, &config, false);

  pwm_clear_irq(PWM_SLICE);
  pwm_set_irq_enabled(PWM_SLICE, true);

  irq_set_exclusive_handler(PWM_IRQ_WRAP, audio_isr);
  irq_set_enabled(PWM_IRQ_WRAP, true);

  pwm_set_enabled(PWM_SLICE, true);
}

void audio_write_sample() {
  i2s_cycle++;

  float tt = (float)i2s_cycle / I2S_SR;
  float dt = tt - ott;
  ott = tt;

  at += sv / (target_velocity * 0.8) * dt;

  int16_t leftSample = 0;
  int16_t rightSample = 0;

  if (wavReady && samples != nullptr && sampleCount > 0) {
    uint32_t frameCount = (wavChannels == 2) ? (sampleCount / 2) : sampleCount;
    if (frameCount > 0) {
      float wrappedPos = fmodf(at * (float)wavSampleRate, (float)frameCount);
      if (wrappedPos < 0.0f) {
        wrappedPos += (float)frameCount;
      }
      uint32_t frameIdx = static_cast<uint32_t>(wrappedPos);

      if (wavChannels == 2) {
        uint32_t baseIdx = frameIdx * 2;
        leftSample = samples[baseIdx];
        rightSample = samples[baseIdx + 1];
      } else {
        int16_t mono = samples[frameIdx];
        leftSample = mono;
        rightSample = mono;
      }
    }
  }

  updatePotVolume();
  leftSample  = scaleSampleInt16(leftSample, masterVol);
  rightSample = scaleSampleInt16(rightSample, masterVol);

  i2s.write(leftSample);
  i2s.write(rightSample);
}

void audio_isr() {
    if (pwm_get_irq_status_mask() & (1u << PWM_SLICE)) {
        pwm_clear_irq(PWM_SLICE);

        audio_write_sample();

        // Fractional clock divider using alternating TOP values.
        accumulator += remainder_cycles;

        uint32_t cycles = base_cycles;

        if (accumulator >= I2S_SR) {
            accumulator -= I2S_SR;
            cycles++;
        }

        pwm_set_wrap(PWM_SLICE, cycles - 1);
    }
}

void setup1() {
  pinMode(WAV_BTN_PIN, INPUT_PULLUP);
  lastRawButtonState = digitalRead(WAV_BTN_PIN);
  lastStableButtonState = lastRawButtonState;
  armedForNextPress = (lastStableButtonState == HIGH);

  Serial.print("Total PSRAM: ");
  Serial.println(rp2040.getPSRAMSize());
  setupDac();
  loadWavToPSRAM(wavPlaylist[currentPlaylistIndex]);
  
  
  i2s_cycle = (float)micros() / 1000000.0 * I2S_SR;
  setupOled();

  setupAudioInterrupt();
}

void loop1() {
  serviceWavButtonCycle();
  if (pendingWavLoad) {
    pwm_set_irq_enabled(PWM_SLICE, false);
    pendingWavLoad = false;
    isLoadingWav = true;
    if (WAV_PLAYLIST_COUNT > 0) {
      loadWavToPSRAM(wavPlaylist[currentPlaylistIndex]);
    }
    isLoadingWav = false;
    pwm_set_irq_enabled(PWM_SLICE, true);
  }

  // uint current_cycle;
  // do {
  //   current_cycle = (float)micros() / 1000000.0 * I2S_SR;
  // } while (current_cycle < i2s_cycle);
  
  if (!isLoadingWav) {
    updateOledPlaylistAndWaveform(at);
  }
}