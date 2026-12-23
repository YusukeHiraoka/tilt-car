// matrix_faces.h
// UNO R4 WiFi の基板にある LED マトリクス（横 12 × 縦 8）に出す絵柄。
//
// 絵柄は「車を後ろから見下ろしたとき」の向きで描いてある（上 = 車の前、左 = 車の左）。
// 縦 12 行 × 横 8 列。'#' が点灯。
// UNO は USB-C を後ろ（バッテリー側）に向けて載せる前提で、マトリクスの向きに変換して表示する。
// 矢印の向きが逆になる場合は rc_car.ino の MATRIX_USB_REAR を false にする。
#pragma once
#include <stdint.h>
#include "drive_logic.h"

namespace faces {

const int CAR_ROWS = 12, CAR_COLS = 8;
typedef const char* Pattern[CAR_ROWS];

// 接続待ち（Bluetooth のマーク）
const Pattern WAIT = {
  "...#....",
  "...##...",
  "...#.#..",
  "#..#..#.",
  ".#.#.#..",
  "..###...",
  "..###...",
  ".#.#.#..",
  "#..#..#.",
  "...#.#..",
  "...##...",
  "...#....",
};

// 接続中・停止（笑顔）
const Pattern SMILE = {
  "........",
  "........",
  "..#..#..",
  "..#..#..",
  "..#..#..",
  "........",
  "........",
  "#......#",
  ".#....#.",
  "..####..",
  "........",
  "........",
};

// 前進
const Pattern FWD = {
  "...##...",
  "..####..",
  ".######.",
  "########",
  "...##...",
  "...##...",
  "...##...",
  "...##...",
  "...##...",
  "...##...",
  "...##...",
  "........",
};

// 左へ
const Pattern LEFT = {
  "........",
  "........",
  "........",
  "...#....",
  "..##....",
  ".#######",
  "########",
  ".#######",
  "..##....",
  "...#....",
  "........",
  "........",
};

// 指令が届かず停止中（×）
const Pattern LOST = {
  "........",
  "........",
  "#......#",
  ".#....#.",
  "..#..#..",
  "...##...",
  "...##...",
  "..#..#..",
  ".#....#.",
  "#......#",
  "........",
  "........",
};

// 自動ブレーキ（！）
const Pattern BRAKE = {
  "...##...",
  "..####..",
  "..####..",
  "..####..",
  "...##...",
  "...##...",
  "...##...",
  "........",
  "........",
  "...##...",
  "..####..",
  "...##...",
};

// 絵柄を、マトリクスの並び（縦 8 × 横 12）に変換する。
// flipRows: 上下を逆に読む（後退 = 前進の上下逆）、flipCols: 左右を逆に読む（右 = 左の左右逆）
inline void toFrame(const Pattern& p, bool flipRows, bool flipCols, bool usbRear, uint8_t frame[8][12]) {
  for (int r = 0; r < CAR_ROWS; r++) {
    for (int c = 0; c < CAR_COLS; c++) {
      int pr = flipRows ? CAR_ROWS - 1 - r : r;
      int pc = flipCols ? CAR_COLS - 1 - c : c;
      uint8_t on = p[pr][pc] == '#' ? 1 : 0;
      // USB-C が後ろ: 車の前 = マトリクスの右端（列 11）、車の左 = マトリクスの上端（行 0）
      if (usbRear) frame[c][CAR_ROWS - 1 - r] = on;
      else frame[CAR_COLS - 1 - c][r] = on;
    }
  }
}

// 表示する絵柄を選んで frame に書く。blinkOff が true のときは消灯（点滅用）
inline void drawFace(drive::Face f, bool blinkOff, bool usbRear, uint8_t frame[8][12]) {
  if (blinkOff) {
    for (int r = 0; r < 8; r++)
      for (int c = 0; c < 12; c++) frame[r][c] = 0;
    return;
  }
  switch (f) {
    case drive::FACE_WAIT:  toFrame(WAIT, false, false, usbRear, frame); break;
    case drive::FACE_SMILE: toFrame(SMILE, false, false, usbRear, frame); break;
    case drive::FACE_FWD:   toFrame(FWD, false, false, usbRear, frame); break;
    case drive::FACE_BACK:  toFrame(FWD, true, false, usbRear, frame); break;
    case drive::FACE_LEFT:  toFrame(LEFT, false, false, usbRear, frame); break;
    case drive::FACE_RIGHT: toFrame(LEFT, false, true, usbRear, frame); break;
    case drive::FACE_LOST:  toFrame(LOST, false, false, usbRear, frame); break;
    case drive::FACE_BRAKE: toFrame(BRAKE, false, false, usbRear, frame); break;
  }
}

}  // namespace faces
