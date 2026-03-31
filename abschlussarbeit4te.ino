// Abschlussarbeit 4. Klasse
// Ultraschallsensor HC-SR04 → MIDI Controller mit Arduino Mega
// Sensoren C, D, E sequenziell – smooth experience
// 2 Nachbar-Sensoren gleichzeitig = Halbton dazwischen
//
// MIDI ueber Serial (115200 baud fuer Hairless MIDI)
// Jeder Sensor sendet:
//   - Note On/Off (Noten wie vorher)
//   - CC (Control Change) mit Distanz-Prozentwert (0-127)
//     → In der DAW frei mappbar auf Filter, Reverb, Delay, etc.
//
// Setup auf dem PC:
//   1. loopMIDI installieren → virtuellen MIDI-Port erstellen
//   2. Hairless MIDI installieren → Serial Port auf Arduino setzen
//      Baud: 115200, MIDI Out auf loopMIDI-Port
//   3. DAW → MIDI Input auf loopMIDI-Port setzen
//   4. CC-Zuweisungen in der DAW: MIDI Learn auf den gewuenschten Knob

// --- Sensor pins (C, D, E) ---
const int trig[3] = {5, 7, 11};
const int echo_pin[3] = {6, 8, 12};  // renamed to avoid conflict

// --- MIDI Noten (MIDI Note Numbers) ---
// C4=60, C#4=61, D4=62, D#4=63, E4=64
const byte NOTE_C4  = 60;
const byte NOTE_CS4 = 61;
const byte NOTE_D4  = 62;
const byte NOTE_DS4 = 63;
const byte NOTE_E4  = 64;

// --- MIDI CC Nummern pro Sensor ---
// Frei waehlbar! In der DAW auf alles mappbar:
// Filter Cutoff, Resonance, Reverb Send, Delay Mix, LFO Rate,
// Pan, Volume, Chorus, Distortion, Pitch Bend...
const byte CC_SENSOR[3] = {1, 2, 3};
// CC 1 = Mod Wheel (Sensor 0/C)
// CC 2 = Breath Controller (Sensor 1/D)
// CC 3 = Undefined (Sensor 2/E)
// Aendere diese Werte falls deine DAW andere CCs bevorzugt

// --- MIDI Channel (0-15, 0 = Channel 1) ---
const byte MIDI_CH = 0;

// --- MIDI Velocity ---
const byte VELOCITY = 100;

// --- Distance limits ---
const int MAX_CM = 35;
const int MIN_CM = 4;

// Timeout fuer 35cm hin+zurueck
const unsigned long ECHO_TIMEOUT = 4500;

// Pause zwischen Sensoren
const unsigned long SENSOR_PAUSE_US = 300;

// --- Smoothing ---
const int CONFIRM_COUNT = 3;
int hitCount[3] = {0, 0, 0};

const int RELEASE_COUNT = 5;
int silenceCount = 0;

// --- State tracking ---
byte lastNote = 0;        // Letzte gespielte MIDI Note (0 = keine)
bool noteIsOn = false;     // Laeuft gerade eine Note?
byte lastCC[3] = {0, 0, 0};  // Letzte CC-Werte pro Sensor (gegen Spam)
int rawDist[3] = {0, 0, 0};  // Rohe Distanzwerte pro Sensor

// =============================================
// MIDI Send Functions (Serial MIDI @ 115200)
// =============================================

void midiNoteOn(byte channel, byte note, byte velocity) {
  Serial.write(0x90 | channel);
  Serial.write(note & 0x7F);
  Serial.write(velocity & 0x7F);
}

void midiNoteOff(byte channel, byte note) {
  Serial.write(0x80 | channel);
  Serial.write(note & 0x7F);
  Serial.write((byte)0);
}

void midiCC(byte channel, byte control, byte value) {
  Serial.write(0xB0 | channel);
  Serial.write(control & 0x7F);
  Serial.write(value & 0x7F);
}

// =============================================
// Setup
// =============================================

void setup() {
  // 115200 fuer Hairless MIDI (Standard)
  Serial.begin(115200);

  for (int i = 0; i < 3; i++) {
    pinMode(trig[i], OUTPUT);
    pinMode(echo_pin[i], INPUT);
    digitalWrite(trig[i], LOW);
  }
}

// =============================================
// Main Loop
// =============================================

void loop() {
  // --- Alle 3 Sensoren lesen + Smoothing ---
  for (int i = 0; i < 3; i++) {
    int d = readDistance(trig[i], echo_pin[i]);
    bool hit = (d > 0 && d < MAX_CM);

    if (hit) {
      rawDist[i] = d;
      if (hitCount[i] < CONFIRM_COUNT) hitCount[i]++;
    } else {
      if (hitCount[i] > 0) hitCount[i]--;
    }

    delayMicroseconds(SENSOR_PAUSE_US);
  }

  // --- Bestaetigte Sensoren ---
  bool c = (hitCount[0] >= CONFIRM_COUNT);
  bool d = (hitCount[1] >= CONFIRM_COUNT);
  bool e = (hitCount[2] >= CONFIRM_COUNT);

  // --- CC-Werte senden (Distanz als Prozentwert 0-127) ---
  // Wird IMMER gesendet wenn Sensor aktiv → kontinuierliche Modulation
  for (int i = 0; i < 3; i++) {
    if (hitCount[i] >= CONFIRM_COUNT) {
      byte ccVal = distanceToCC(rawDist[i]);
      // Nur senden wenn sich der Wert geaendert hat (weniger MIDI-Traffic)
      if (ccVal != lastCC[i]) {
        midiCC(MIDI_CH, CC_SENSOR[i], ccVal);
        lastCC[i] = ccVal;
      }
    }
  }

  // --- Note bestimmen (gleiche Logik wie vorher) ---
  byte note = 0;

  if (c && d && e) {
    note = NOTE_D4;
  }
  else if (c && d) {
    note = NOTE_CS4;
  }
  else if (d && e) {
    note = NOTE_DS4;
  }
  else if (c && e) {
    note = NOTE_D4;
  }
  else if (c) {
    note = NOTE_C4;
  }
  else if (d) {
    note = NOTE_D4;
  }
  else if (e) {
    note = NOTE_E4;
  }

  // --- MIDI Note On/Off mit smooth Release ---
  if (note != 0) {
    silenceCount = 0;

    if (note != lastNote) {
      // Neue Note → alte Note Off, neue Note On
      if (noteIsOn) {
        midiNoteOff(MIDI_CH, lastNote);
      }
      midiNoteOn(MIDI_CH, note, VELOCITY);
      lastNote = note;
      noteIsOn = true;
    }
    // Gleiche Note → nichts tun (laeuft weiter)

  } else {
    // Keine Note erkannt
    silenceCount++;
    if (silenceCount >= RELEASE_COUNT) {
      if (noteIsOn) {
        midiNoteOff(MIDI_CH, lastNote);
        noteIsOn = false;
        lastNote = 0;
      }
    }
    // Sonst: letzte Note laeuft noch weiter (smooth release)
  }
}

// =============================================
// Distanz lesen
// =============================================

int readDistance(int t, int e) {
  digitalWrite(t, LOW);  delayMicroseconds(2);
  digitalWrite(t, HIGH); delayMicroseconds(10);
  digitalWrite(t, LOW);

  long dur = pulseIn(e, HIGH, ECHO_TIMEOUT);
  if (dur == 0) return -1;

  return dur / 58;
}

// =============================================
// Distanz → CC-Wert (0-127)
// Naeher = hoeherer Wert (mehr Effekt)
// =============================================

byte distanceToCC(int cm) {
  if (cm <= MIN_CM) return 127;
  if (cm >= MAX_CM) return 0;

  // Invertiert: nah = 127, weit = 0
  int val = map(cm, MIN_CM, MAX_CM, 127, 0);
  return constrain(val, 0, 127);
}
