/*
  ESP32-DIV — SD "/APPS" loader
  ------------------------------------------------------------------
  Parses Flipper Zero's open DATA formats (.sub / .ir / .nfc) off the
  SD card and replays/reads them with this board's own CC1101, IR,
  and PN5180 hardware.

  This does NOT run Flipper .fap binaries — those are compiled
  ARM Cortex-M4 ELF files built against Flipper's FURI HAL and cannot
  execute on an ESP32-S3 (Xtensa). Instead it reimplements the loader
  against Flipper's plain-text capture formats, which is what actually
  gets used 95% of the time (replay a sub-ghz capture, fire an IR code,
  load/compare an NFC dump).

  Folder layout on the SD card (mirrors Flipper's own /ext layout, so
  you can drop files straight off a real Flipper's SD card):
    /APPS/SubGHz/*.sub
    /APPS/IR/*.ir
    /APPS/NFC/*.nfc        (13.56MHz only — see note below)

  NOT supported: Flipper's 125kHz RFID (.rfid, EM4100/HID Prox).
  PN5180 is HF (13.56MHz) only; 125kHz needs separate LF coil hardware
  (e.g. RDM6300) not in this build's BOM.

  Pins used here match the wiring map already built for this project:
    SD CS        18
    CC1101 CS     7   GDO0  42
    PN5180 NSS   17   BUSY  1   RST 3
    Shared SPI2  SCK 4 / MOSI 5 / MISO 6
    IR TX        21        IR RX 13
    Buttons      Up 47 / Down 48 / Select 2
    Display SPI1 SCK12/MOSI11/CS10/DC9/RST8/BLK14  (menu drawing calls
                 are left as stubs — hook into your LovyanGFX/TFT_eSPI
                 instance where marked)
*/

#include <SPI.h>
#include <SD.h>

// ---------------- Pin map ----------------
#define PIN_SD_CS     18
#define PIN_CC_CS      7
#define PIN_CC_GDO0   42
#define PIN_PN_NSS    17
#define PIN_PN_BUSY    1
#define PIN_PN_RST     3
#define PIN_IR_TX     21
#define PIN_IR_RX     13
#define PIN_BTN_UP    47
#define PIN_BTN_DOWN  48
#define PIN_BTN_SEL    2

SPIClass sharedSPI(HSPI); // SCK4 / MOSI5 / MISO6, remapped in begin()

// =====================================================================
//  Generic file-browser menu (SD card -> list -> select)
// =====================================================================

struct AppEntry {
  String path;
  String category; // "SubGHz" | "IR" | "NFC"
};

std::vector<AppEntry> scanApps() {
  std::vector<AppEntry> out;
  const char* dirs[] = { "/APPS/SubGHz", "/APPS/IR", "/APPS/NFC" };
  for (auto base : dirs) {
    File dir = SD.open(base);
    if (!dir) continue;
    File f;
    while ((f = dir.openNextFile())) {
      String name = f.name();
      if (name.endsWith(".sub") || name.endsWith(".ir") || name.endsWith(".nfc")) {
        AppEntry e;
        e.path = String(base) + "/" + name;
        e.category = String(base).substring(6); // strip "/APPS/"
        out.push_back(e);
      }
      f.close();
    }
  }
  return out;
}

// Call this from your main menu loop. Replace drawFileList()/waitForSelect()
// with calls into your existing ST7789 menu code.
void runAppBrowser() {
  auto apps = scanApps();
  if (apps.empty()) { /* drawMessage("No files in /APPS"); */ return; }

  int idx = 0;
  // drawFileList(apps, idx);  // <-- hook into your display code
  // int chosen = waitForSelect(apps, &idx, PIN_BTN_UP, PIN_BTN_DOWN, PIN_BTN_SEL);
  int chosen = 0; // stand-in for the real button-driven selection

  AppEntry& chosenApp = apps[chosen];
  if (chosenApp.category == "SubGHz")      loadAndPlaySubGhz(chosenApp.path);
  else if (chosenApp.category == "IR")     loadAndPlayIr(chosenApp.path);
  else if (chosenApp.category == "NFC")    loadNfc(chosenApp.path);
}

// Small helper: read a "Key: value" line's value after the first colon.
String valueOf(const String& line) {
  int c = line.indexOf(':');
  if (c < 0) return "";
  String v = line.substring(c + 1);
  v.trim();
  return v;
}

// =====================================================================
//  Sub-GHz (.sub) — CC1101 raw OOK replay
// =====================================================================
/*
  Flipper .sub (RAW variant) looks like:
    Filetype: Flipper SubGhz Key File
    Version: 1
    Frequency: 433920000
    Preset: FuriHalSubGhzPresetOok650Async
    Protocol: RAW
    RAW_Data: 320 -640 320 -1280 320 -640 ...

  RAW_Data is a signed microsecond timing array: positive = carrier on,
  negative = carrier off (magnitude = duration). This is protocol-agnostic
  and covers the large majority of captured garage doors, gate remotes,
  doorbells, etc. — exactly what most people actually want sub-ghz replay
  for. Named-protocol (Key:) files are read for metadata but are not yet
  bit-encoded here; add a per-protocol encoder (Princeton, etc.) if you
  need those specifically.
*/

void cc1101SetFrequency(uint32_t hz);     // from your CC1101 driver
void cc1101EnterAsyncOokTx();             // puts CC1101 in direct/async OOK mode
void cc1101ExitTx();

void cc1101TxRaw(int32_t* timings, size_t count) {
  cc1101EnterAsyncOokTx();
  for (size_t i = 0; i < count; i++) {
    bool on = timings[i] > 0;
    uint32_t us = abs(timings[i]);
    digitalWrite(PIN_CC_GDO0, on ? HIGH : LOW); // bit-banged OOK gate
    delayMicroseconds(us);
  }
  digitalWrite(PIN_CC_GDO0, LOW);
  cc1101ExitTx();
}

void loadAndPlaySubGhz(const String& path) {
  File f = SD.open(path);
  if (!f) return;

  uint32_t freq = 433920000;
  bool isRaw = false;
  std::vector<int32_t> timings;

  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.startsWith("Frequency:")) {
      freq = valueOf(line).toInt();
    } else if (line.startsWith("Protocol:")) {
      isRaw = (valueOf(line) == "RAW");
    } else if (line.startsWith("RAW_Data:")) {
      String data = valueOf(line);
      int start = 0;
      while (start < (int)data.length()) {
        int sp = data.indexOf(' ', start);
        if (sp < 0) sp = data.length();
        String tok = data.substring(start, sp);
        if (tok.length()) timings.push_back(tok.toInt());
        start = sp + 1;
      }
    }
  }
  f.close();

  if (!isRaw || timings.empty()) {
    // Named-protocol file: metadata parsed, encoder not implemented here.
    return;
  }

  cc1101SetFrequency(freq);
  cc1101TxRaw(timings.data(), timings.size());
}

// =====================================================================
//  Infrared (.ir) — RMT replay on PIN_IR_TX
// =====================================================================
/*
  Flipper .ir entries are blocks like:
    #
    name: Power
    type: parsed
    protocol: NEC
    address: 00 00 00 00
    command: 12 00 00 00
  or:
    #
    name: Vol+
    type: raw
    frequency: 38000
    duty_cycle: 0.330000
    data: 9000 4500 560 560 560 1690 ...

  "raw" entries are universal (any remote, any protocol) and are the
  most reliable target — they're just a duration array, same idea as
  sub-ghz RAW_Data but through the IR LED. "parsed" entries decode into
  a known protocol's address/command and can be sent with a library
  like IRremoteESP8266 if you want named-protocol support too.
*/

void irSendRaw(uint16_t* data, size_t count, uint16_t freqHz); // RMT-backed TX
void irSendNEC(uint32_t address, uint32_t command);            // e.g. IRremoteESP8266

struct IrEntry {
  String name, type, protocol;
  uint32_t address = 0, command = 0;
  uint16_t freq = 38000;
  std::vector<uint16_t> raw;
};

std::vector<IrEntry> parseIrFile(const String& path) {
  std::vector<IrEntry> entries;
  File f = SD.open(path);
  if (!f) return entries;

  IrEntry cur;
  bool inEntry = false;

  auto flush = [&]() {
    if (inEntry) entries.push_back(cur);
    cur = IrEntry();
    inEntry = false;
  };

  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line == "#") { flush(); inEntry = true; continue; }
    if (line.startsWith("name:"))     cur.name = valueOf(line);
    else if (line.startsWith("type:"))     cur.type = valueOf(line);
    else if (line.startsWith("protocol:")) cur.protocol = valueOf(line);
    else if (line.startsWith("frequency:")) cur.freq = valueOf(line).toInt();
    else if (line.startsWith("address:")) {
      cur.address = strtoul(valueOf(line).c_str(), nullptr, 16);
    } else if (line.startsWith("command:")) {
      cur.command = strtoul(valueOf(line).c_str(), nullptr, 16);
    } else if (line.startsWith("data:")) {
      String data = valueOf(line);
      int start = 0;
      while (start < (int)data.length()) {
        int sp = data.indexOf(' ', start);
        if (sp < 0) sp = data.length();
        String tok = data.substring(start, sp);
        if (tok.length()) cur.raw.push_back(tok.toInt());
        start = sp + 1;
      }
    }
  }
  flush();
  f.close();
  return entries;
}

void loadAndPlayIr(const String& path) {
  auto entries = parseIrFile(path);
  if (entries.empty()) return;

  IrEntry& e = entries[0]; // or let the menu pick which named button to fire
  if (e.type == "raw" && !e.raw.empty()) {
    irSendRaw(e.raw.data(), e.raw.size(), e.freq);
  } else if (e.type == "parsed" && e.protocol == "NEC") {
    irSendNEC(e.address, e.command);
  }
}

// =====================================================================
//  NFC (.nfc) — PN5180 load / read-compare
// =====================================================================
/*
  Flipper .nfc (v2, Mifare Classic/Ultralight) looks like:
    Filetype: Flipper NFC device
    Device type: Mifare Classic
    UID: 04 AA BB CC
    ATQA: 00 04
    SAK: 08
    Block 0: 04 AA BB CC DD 88 04 00 ...
    Block 1: ...

  This loads UID / ATQA / SAK and the block data into memory so you can
  compare against a card presented to the PN5180, or feed it into the
  PN5180 library's emulation call if/when you wire that up — full
  Mifare Classic emulation (including crypto1 key handling for locked
  sectors) is a bigger project on top of this; this gets you the data
  model and UID-level comparison working first.
*/

struct NfcDump {
  std::vector<uint8_t> uid, atqa;
  uint8_t sak = 0;
  std::vector<std::vector<uint8_t>> blocks;
};

std::vector<uint8_t> hexBytes(const String& s) {
  std::vector<uint8_t> out;
  int start = 0;
  while (start < (int)s.length()) {
    int sp = s.indexOf(' ', start);
    if (sp < 0) sp = s.length();
    String tok = s.substring(start, sp);
    if (tok.length()) out.push_back(strtoul(tok.c_str(), nullptr, 16));
    start = sp + 1;
  }
  return out;
}

NfcDump parseNfcFile(const String& path) {
  NfcDump d;
  File f = SD.open(path);
  if (!f) return d;

  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.startsWith("UID:"))       d.uid  = hexBytes(valueOf(line));
    else if (line.startsWith("ATQA:")) d.atqa = hexBytes(valueOf(line));
    else if (line.startsWith("SAK:"))  d.sak  = strtoul(valueOf(line).c_str(), nullptr, 16);
    else if (line.startsWith("Block ")) d.blocks.push_back(hexBytes(valueOf(line)));
  }
  f.close();
  return d;
}

void loadNfc(const String& path) {
  NfcDump d = parseNfcFile(path);
  // Hook point: compare d.uid against a card the PN5180 just read,
  // or pass d.blocks into your PN5180 library's emulation/write call.
  // e.g. pn5180.setupRF(); pn5180.activateCard(d.uid.data(), d.uid.size());
}

// =====================================================================
void setup() {
  pinMode(PIN_CC_GDO0, OUTPUT);
  pinMode(PIN_BTN_UP, INPUT_PULLUP);
  pinMode(PIN_BTN_DOWN, INPUT_PULLUP);
  pinMode(PIN_BTN_SEL, INPUT_PULLUP);

  sharedSPI.begin(4, 6, 5, PIN_SD_CS); // SCK, MISO, MOSI, default CS
  SD.begin(PIN_SD_CS, sharedSPI);

  // Initialize CC1101 / PN5180 / display here as already working in DIV.
}

void loop() {
  // Call runAppBrowser() from wherever your existing DIV menu system
  // hands off into a new "/APPS" menu item.
}
