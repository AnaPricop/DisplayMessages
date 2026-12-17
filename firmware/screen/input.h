// Buttons, the encoder and the resistive touch (with the filtering that made drawing smooth).
#pragma once
#include <SPI.h>
#include <XPT2046_Touchscreen.h>
#include "config.h"

// ---- Buttons: 1 = short press (on release), 2 = held for 2 seconds ----
struct Button {
  int pin;
  bool down = false;
  unsigned long since = 0;
  bool longSent = false;
};
Button btnBlack{BTN_BLACK}, btnGreen{BTN_GREEN}, btnEnc{ENC_SW};

int readButton(Button &b) {
  bool low = digitalRead(b.pin) == LOW;
  unsigned long now = millis();
  if (low && !b.down && now - b.since > 30) {
    b.down = true;
    b.since = now;
    b.longSent = false;
  } else if (low && b.down && !b.longSent && now - b.since > 2000) {
    b.longSent = true;
    return 2;
  } else if (!low && b.down && now - b.since > 30) {
    b.down = false;
    bool wasLong = b.longSent;
    b.since = now;
    if (!wasLong) return 1;
  }
  return 0;
}

// ---- Encoder: both pins decoded in an interrupt (quadrature), one step per click ----
// Reading only one pin let contact bounce count steps the wrong way.
volatile int encSteps = 0;
volatile int8_t encAcc = 0;
volatile uint8_t encState = 3;
static const int8_t ENC_TABLE[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};

void IRAM_ATTR encoderTurned() {
  uint8_t now = (digitalRead(ENC_CLK) << 1) | digitalRead(ENC_DT);
  encState = ((encState << 2) | now) & 0x0F;
  encAcc += ENC_TABLE[encState];
  if (now == 3) {   // resting in a click: count it once
    if (encAcc >= 2) encSteps++;
    else if (encAcc <= -2) encSteps--;
    encAcc = 0;
  }
}

int takeEncoderSteps() {
  noInterrupts();
  int s = encSteps;
  encSteps = 0;
  interrupts();
  return s;
}

// ---- Touch ----
SPIClass touchSPI(HSPI);
XPT2046_Touchscreen ts(T_CS);

enum TouchType { TOUCH_NONE, TOUCH_DOWN, TOUCH_MOVE, TOUCH_UP, TOUCH_TAP };
struct TouchEvent {
  TouchType type = TOUCH_NONE;
  int x = 0, y = 0;
};

static void touchToScreen(const TS_Point &p, int &x, int &y) {
  float a = TOUCH_SWAP_AXES ? p.y : p.x;
  float b = TOUCH_SWAP_AXES ? p.x : p.y;
  x = constrain((int)(TOUCH_AX * a + TOUCH_BX), 0, SCREEN_W - 1);
  y = constrain((int)(TOUCH_AY * b + TOUCH_BY), 0, SCREEN_H - 1);
  if (ROTATION == 3) {
    x = SCREEN_W - 1 - x;
    y = SCREEN_H - 1 - y;
  }
}

// Read every 8 ms, ignore the first 4 readings of a press, median of 3,
// reject jumps, keep 2 points back and drop them on release (that is where the stray points were).
struct TouchFilter {
  unsigned long last = 0;
  int valid = 0, misses = 0;
  int rx[3], ry[3], rn = 0;
  int qx[3], qy[3], qn = 0;
  bool emitted = false, pressed = false, moved = false;
  int lastX = 0, lastY = 0, firstX = 0, firstY = 0, tapX = 0, tapY = 0;
  bool haveTap = false;
  unsigned long pressStart = 0;

  static int median3(int a, int b, int c) { return max(min(a, b), min(max(a, b), c)); }

  void reset() {
    valid = 0; rn = 0; qn = 0;
    emitted = false; pressed = false; moved = false; haveTap = false;
  }

  TouchEvent poll() {
    TouchEvent e;
    if (millis() - last < 8) return e;
    last = millis();
    TS_Point p = ts.getPoint();
    bool ok = !(p.x == 0 && p.y == 0) && p.z > TOUCH_MIN_PRESSURE && p.z < 4000;
    if (!ok) {
      if (pressed && ++misses > 3) {
        if (emitted) { e.type = TOUCH_UP; e.x = lastX; e.y = lastY; }
        else if (haveTap) { e.type = TOUCH_TAP; e.x = tapX; e.y = tapY; }
        if (emitted && !moved && millis() - pressStart < 700) { e.type = TOUCH_TAP; e.x = firstX; e.y = firstY; }
        reset();
      }
      return e;
    }
    misses = 0;
    if (!pressed) { pressed = true; pressStart = millis(); }
    if (++valid <= 4) return e;

    int x, y;
    touchToScreen(p, x, y);
    rx[rn % 3] = x; ry[rn % 3] = y; rn++;
    if (rn < 3) return e;
    int mx = median3(rx[0], rx[1], rx[2]);
    int my = median3(ry[0], ry[1], ry[2]);
    if (!haveTap) { tapX = mx; tapY = my; haveTap = true; }

    if (qn > 0) {
      int px = qx[qn - 1], py = qy[qn - 1];
      if (abs(mx - px) > 35 || abs(my - py) > 35) return e;   // a spike, not a finger
    }
    qx[qn] = mx; qy[qn] = my; qn++;
    if (qn <= 2) return e;
    // the oldest of 3 is safe to use
    int ox = qx[0], oy = qy[0];
    qx[0] = qx[1]; qy[0] = qy[1];
    qx[1] = qx[2]; qy[1] = qy[2];
    qn = 2;
    if (!emitted) {
      emitted = true;
      firstX = ox; firstY = oy;
      e.type = TOUCH_DOWN;
    } else {
      if (abs(ox - firstX) > 8 || abs(oy - firstY) > 8) moved = true;
      e.type = TOUCH_MOVE;
    }
    lastX = ox; lastY = oy;
    e.x = ox; e.y = oy;
    return e;
  }
};
TouchFilter touch;

void startInput() {
  pinMode(BTN_BLACK, INPUT_PULLUP);
  pinMode(BTN_GREEN, INPUT_PULLUP);
  pinMode(ENC_SW, INPUT_PULLUP);
  pinMode(ENC_CLK, INPUT_PULLUP);
  pinMode(ENC_DT, INPUT_PULLUP);
  pinMode(T_IRQ, INPUT);
  attachInterrupt(digitalPinToInterrupt(ENC_CLK), encoderTurned, CHANGE);
  attachInterrupt(digitalPinToInterrupt(ENC_DT), encoderTurned, CHANGE);
  touchSPI.begin(T_CLK, T_DO, T_DIN, T_CS);
  ts.begin(touchSPI);
  ts.setRotation(1);
}
