// ===== 74HC595 (2 con nối tiếp) =====
// IC thứ 1 (gần Arduino): lái LED 7 đoạn
// IC thứ 2 (phía sau)   : lái 8 LED đơn
const byte DATA_PIN  = 2;  // DS    : dữ liệu nối tiếp
const byte LATCH_PIN = 3;  // ST_CP : chốt dữ liệu ra các chân Q
const byte CLOCK_PIN = 4;  // SH_CP : xung dịch từng bit

// Thứ tự: BTN1, BTN2, BTN3, BTN4 (nhấn = LOW)
const byte btnPins[4] = {5, 9, 7, 8};

// Mã các số 0-9. Bit 0..6 tương ứng đoạn a..g, 1 = đoạn sáng
const byte digitCode[10] = {
  0b0111111, 0b0000110, 0b1011011, 0b1001111, 0b1100110,
  0b1101101, 0b1111101, 0b0000111, 0b1111111, 0b1101111
};

// Đoạn a..g nối vào chân Q nào của 74HC595
// a->Q5, b->Q4, c->Q3, d->Q1, e->Q2, f->Q6, g->Q7
const byte segBit[7] = { 5, 4, 3, 1, 2, 6, 7 };

// ===== Trạng thái =====
int number = 0;       // số đang hiển thị (0-9)
byte ledState = 0;    // trạng thái 8 LED đơn, mỗi bit là 1 LED

// chaseMode: 0 tắt | 1 đuổi thuận | 2 đuổi nghịch
//            3 nảy ping-pong | 4 chớp xen kẽ chẵn/lẻ
int chaseMode = 0;
int chaseIndex = 0;   // vị trí LED sẽ sáng ở bước kế tiếp
int chaseDir = 1;     // hướng chạy của ping-pong: 1 tiến, -1 lùi
unsigned long lastChase = 0;           // thời điểm chạy bước hiệu ứng gần nhất
const unsigned long chaseDelay = 150;  // ms giữa 2 bước hiệu ứng

// autoMode: 0 tắt | 1 tự tăng | 2 tự giảm
int autoMode = 0;
unsigned long lastAuto = 0;
const unsigned long autoDelay = 350;   // ms giữa 2 lần tự đếm

// ===== Chống dội + phân biệt 1 click / 2 click =====
// Mỗi mảng có 4 phần tử, mỗi nút một phần tử
bool lastReading[4]  = {HIGH, HIGH, HIGH, HIGH};  // mức đã ghi nhận lần trước
unsigned long lastDebounce[4] = {0, 0, 0, 0};     // lúc mức thay đổi gần nhất
bool pendingClick[4] = {false, false, false, false};  // đang chờ click thứ 2?
unsigned long firstClickTime[4] = {0, 0, 0, 0};   // lúc nhấn click thứ 1
const unsigned long DOUBLE_CLICK_MS = 300;        // thời gian chờ click thứ 2

// ===== Helper =====

// Đổi số n (0-9) thành byte gửi ra 74HC595.
// LED 7 đoạn anode chung: bit 0 = sáng, bit 1 = tắt.
byte makeSegByte(int n) {
  byte out = 0xFF;  // ban đầu tắt tất cả
  for (int i = 0; i < 7; i++)
    // Nếu đoạn thứ i cần sáng thì xóa bit của chân Q tương ứng về 0
    if ((digitCode[n] >> i) & 1) out &= ~(1 << segBit[i]);
  return out;
}

// Gửi trạng thái LED đơn và LED 7 đoạn ra 2 IC.
void updateOutputs() {
  digitalWrite(LATCH_PIN, LOW);  // giữ nguyên ngõ ra trong lúc dịch dữ liệu
  // Byte gửi trước bị đẩy sang IC thứ 2, byte gửi sau nằm lại IC thứ 1
  shiftOut(DATA_PIN, CLOCK_PIN, MSBFIRST, ledState);
  shiftOut(DATA_PIN, CLOCK_PIN, MSBFIRST, makeSegByte(number));
  digitalWrite(LATCH_PIN, HIGH); // cạnh lên: cập nhật cả 2 IC cùng lúc
}

// Đọc nút thứ i, phải được gọi liên tục trong loop().
// Trả về: 0 = không có gì | 1 = 1 click | 2 = 2 click liên tiếp
int checkClick(int i) {
  bool reading = digitalRead(btnPins[i]);

  // Chỉ nhận thay đổi nếu đã qua 30ms từ lần trước (chống dội phím)
  if (reading != lastReading[i] && millis() - lastDebounce[i] > 30) {
    lastDebounce[i] = millis();
    lastReading[i]  = reading;
    if (reading == LOW) {  // sườn nhấn
      // Đang chờ và còn trong 300ms => đây là click thứ 2
      if (pendingClick[i] && millis() - firstClickTime[i] < DOUBLE_CLICK_MS) {
        pendingClick[i] = false;
        return 2;         // DOUBLE CLICK
      } else {
        // Click thứ 1: chưa báo ngay, chờ xem có click thứ 2 không
        pendingClick[i] = true;
        firstClickTime[i] = millis();
      }
    }
  }

  // Hết 300ms mà không có click thứ 2 => xác nhận là click đơn
  if (pendingClick[i] && millis() - firstClickTime[i] >= DOUBLE_CLICK_MS) {
    pendingClick[i] = false;
    return 1;             // SINGLE CLICK
  }
  return 0;
}

// Khởi động lại hiệu ứng từ đầu, gọi mỗi khi đổi chaseMode.
void resetChase() {
  ledState  = 0;          // tắt hết LED đơn
  chaseDir  = 1;
  // Đuổi nghịch bắt đầu từ LED 7, các chế độ khác từ LED 0
  if (chaseMode == 2) chaseIndex = 7;
  else                chaseIndex = 0;
  lastChase = millis();
  updateOutputs();
}

// Cấu hình chân và xuất trạng thái ban đầu (hiện số 0, LED đơn tắt).
void setup() {
  pinMode(DATA_PIN, OUTPUT);
  pinMode(LATCH_PIN, OUTPUT);
  pinMode(CLOCK_PIN, OUTPUT);
  // Dùng điện trở kéo lên bên trong: thả = HIGH, nhấn = LOW
  for (int i = 0; i < 4; i++) pinMode(btnPins[i], INPUT_PULLUP);
  lastChase = millis();
  lastAuto  = millis();
  updateOutputs();
}

// Vòng lặp chính, không dùng delay():
// đọc nút -> tự đếm số -> chạy hiệu ứng LED
void loop() {
  int c;

  // BTN1: 1 click = tăng 1 | 2 click = bật/tắt tự tăng
  c = checkClick(0);
  if (c == 1) { number = (number + 1) % 10; updateOutputs(); }
  if (c == 2) { autoMode = (autoMode == 1) ? 0 : 1; lastAuto = millis(); }

  // BTN2: 1 click = giảm 1 | 2 click = bật/tắt tự giảm
  // (number + 9) % 10 tương đương giảm 1 mà không bị âm: 0 -> 9
  c = checkClick(1);
  if (c == 1) { number = (number + 9) % 10; updateOutputs(); }
  if (c == 2) { autoMode = (autoMode == 2) ? 0 : 2; lastAuto = millis(); }

  // BTN3: 1 click = đuổi thuận | 2 click = ping-pong
  // Chọn lại đúng chế độ đang chạy thì tắt (về 0)
  c = checkClick(2);
  if (c == 1) { chaseMode = (chaseMode == 1) ? 0 : 1; resetChase(); }
  if (c == 2) { chaseMode = (chaseMode == 3) ? 0 : 3; resetChase(); }

  // BTN4: 1 click = đuổi nghịch | 2 click = chớp xen kẽ
  c = checkClick(3);
  if (c == 1) { chaseMode = (chaseMode == 2) ? 0 : 2; resetChase(); }
  if (c == 2) { chaseMode = (chaseMode == 4) ? 0 : 4; resetChase(); }

  // Tự tăng/giảm số
  if (autoMode != 0 && millis() - lastAuto >= autoDelay) {
    lastAuto = millis();
    if (autoMode == 1) number = (number + 1) % 10;
    else               number = (number + 9) % 10;
    updateOutputs();
  }

  // Hiệu ứng LED
  if (chaseMode != 0 && millis() - lastChase >= chaseDelay) {
    lastChase = millis();
    switch (chaseMode) {
      case 1:  // đuổi thuận
        ledState = 1 << chaseIndex;           // chỉ 1 LED sáng
        chaseIndex = (chaseIndex + 1) % 8;    // 7 -> 0
        break;
      case 2:  // đuổi nghịch
        ledState = 1 << chaseIndex;
        chaseIndex = (chaseIndex + 7) % 8;    // lùi 1, 0 -> 7
        break;
      case 3:  // nảy ping-pong 0↔7
        ledState = 1 << chaseIndex;
        chaseIndex += chaseDir;
        // Chạm đầu nào thì đổi hướng ở đầu đó
        if (chaseIndex >= 7)      { chaseIndex = 7; chaseDir = -1; }
        else if (chaseIndex <= 0) { chaseIndex = 0; chaseDir =  1; }
        break;
      case 4:  // chớp xen kẽ: 10101010 ↔ 01010101
        ledState = (ledState == 0xAA) ? 0x55 : 0xAA;
        break;
    }
    updateOutputs();
  }
}
