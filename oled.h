#pragma once
#include <U8g2lib.h>
#include <math.h>
#include <stdint.h>
#include <stddef.h>

#define OLED_SCL_PIN 30
#define OLED_SDA_PIN 31
#define OLED_CS_PIN 43
#define OLED_DC_PIN 42
#define OLED_RST_PIN 9

extern int16_t* samples;
extern volatile uint32_t sampleCount;
extern volatile uint32_t wavSampleRate;
extern volatile uint16_t wavChannels;
extern volatile bool wavReady;
extern char activeWavName[64];
extern volatile size_t currentPlaylistIndex;
extern const size_t WAV_PLAYLIST_COUNT;
extern volatile float sv;

// Zhongjingyuan 128x64 logical / 256x64 physical SSD1322 over 4-wire HW SPI
// Note: SSD1322 128x64 panels often shift horizontally by 64 columns in 256x64 RAM;
// adjust xOffset (e.g., 0, 32, or 64) if your panel clips on the left or right.
// U8G2_SSD1322_NHD_128X64_F_4W_SW_SPI u8g2(U8G2_R0, OLED_SCL_PIN, OLED_SDA_PIN, OLED_CS_PIN, OLED_DC_PIN, OLED_RST_PIN);
U8G2_SSD1322_NHD_128X64_F_2ND_4W_HW_SPI u8g2(U8G2_R0, OLED_CS_PIN, OLED_DC_PIN, OLED_RST_PIN);

constexpr uint8_t VIEW_W = 128;
constexpr uint8_t VIEW_H = 64;
constexpr uint8_t X_OFFSET = 0;

uint32_t lastOledMs = 0;

static uint8_t peakMonoAmpPx(int64_t centerFrame, int64_t windowFrames, uint32_t totalFrames) {
  if (!wavReady || samples == nullptr || totalFrames == 0) {
    return 0;
  }

  int64_t halfWin = (windowFrames > 1) ? (windowFrames / 2) : 1;
  int64_t startF = centerFrame - halfWin;
  int64_t endF   = centerFrame + halfWin;

  int64_t span = endF - startF;
  int64_t step = (span > 16) ? (span / 16) : 1;
  int32_t maxAbs = 0;

  for (int64_t f = startF; f <= endF; f += step) {
    int64_t wrapped = f % (int64_t)totalFrames;
    if (wrapped < 0) {
      wrapped += (int64_t)totalFrames;
    }
    uint32_t idx = (wavChannels == 2) ? (uint32_t)(wrapped * 2) : (uint32_t)wrapped;
    int32_t val = samples[idx];
    if (wavChannels == 2 && (idx + 1) < sampleCount) {
      val = (val + (int32_t)samples[idx + 1]) / 2;
    }
    int32_t absVal = (val < 0) ? -val : val;
    if (absVal > maxAbs) {
      maxAbs = absVal;
    }
  }

  // Max half-amplitude of 20 px inside the waveform band
  return (uint8_t)((maxAbs * 20) / 32768);
}

void setupOled() {
  SPI1.setMOSI(OLED_SDA_PIN);
  SPI1.setSCK(OLED_SCL_PIN);

  u8g2.begin();
  u8g2.setContrast(255);
  u8g2.setFont(u8g2_font_6x10_tf);
}

void updateOledPlaylistAndWaveform(float playheadSec) {
  u8g2.clearBuffer();

  // Top band: active track + direction tag
  char lineBuf[32];
  const char* dirTag = (fabsf(sv) < 0.05f) ? "PAU" : (sv > 0.0f ? "FWD" : "REV");
  snprintf(lineBuf, sizeof(lineBuf), "%u/%u %s",
           (unsigned)(currentPlaylistIndex + 1),
           (unsigned)WAV_PLAYLIST_COUNT,
           activeWavName);
  u8g2.setCursor(X_OFFSET + 1, 10);
  u8g2.print(lineBuf);

  u8g2.setCursor(X_OFFSET + VIEW_W - 22, 10);
  u8g2.print(dirTag);
  u8g2.drawHLine(X_OFFSET, 13, VIEW_W);

  // Waveform band centered at y = 38, playhead cursor at x = 64
  constexpr uint8_t waveMidY = 38;
  constexpr uint8_t playX    = VIEW_W / 2;

  if (wavReady && samples != nullptr && sampleCount > 0) {
    uint32_t totalFrames = (wavChannels == 2) ? (sampleCount / 2) : sampleCount;
    if (totalFrames > 0) {
      int64_t framesPerPixel = (int64_t)((1.0f / (float)VIEW_W) * (float)wavSampleRate);
      if (framesPerPixel < 1) {
        framesPerPixel = 1;
      }

      double exactFrame = (double)playheadSec * (double)wavSampleRate;
      int64_t centerFrame = (int64_t)llround(exactFrame);

      for (uint8_t x = 0; x < VIEW_W; x++) {
        int16_t dx = (int16_t)x - (int16_t)playX;
        int64_t binCenter = centerFrame + (int64_t)dx * framesPerPixel;
        uint8_t amp = peakMonoAmpPx(binCenter, framesPerPixel, totalFrames);

        uint8_t topY = (waveMidY > amp) ? (waveMidY - amp) : 14;
        uint8_t h    = (uint8_t)(amp * 2) + 1;
        u8g2.drawVLine(X_OFFSET + x, topY, h);
      }

      // Highlight center playhead marker
      u8g2.drawVLine(X_OFFSET + playX, 15, 46);

      // Bottom track progress bar
      double wrappedFrame = fmod(exactFrame, (double)totalFrames);
      if (wrappedFrame < 0.0) {
        wrappedFrame += (double)totalFrames;
      }
      uint8_t progW = (uint8_t)((wrappedFrame * VIEW_W) / (double)totalFrames);
      u8g2.drawHLine(X_OFFSET, 63, progW);
    }
  } else {
    u8g2.setCursor(X_OFFSET + 20, 38);
    u8g2.print("NO WAV LOADED");
  }

  u8g2.sendBuffer();
}