/*
  CYD (ESP32-2432S028) Speaker Test
  Speaker is driven via GPIO26 through onboard amp
  Compatible with ESP32 Arduino Core 3.x (new LEDC API)
*/

#define SPEAKER_PIN 26
#define LEDC_RES     10   // 10-bit resolution

void playTone(int freq, int duration_ms) {
  if (freq == 0) {
    ledcWriteTone(SPEAKER_PIN, 0);
  } else {
    ledcWriteTone(SPEAKER_PIN, freq);
  }
  delay(duration_ms);
  ledcWriteTone(SPEAKER_PIN, 0); // stop tone
  delay(30);                     // small gap between notes
}

void setup() {
  Serial.begin(115200);
  delay(500);

  // Attach LEDC directly to the speaker pin (core 3.x style)
  ledcAttach(SPEAKER_PIN, 2000, LEDC_RES); // pin, initial freq, resolution

  Serial.println("=== CYD Speaker Test ===");

  // 1. Frequency sweep — confirms amp + speaker respond across range
  Serial.println("Running frequency sweep: 200Hz -> 4000Hz");
  for (int freq = 200; freq <= 4000; freq += 100) {
    ledcWriteTone(SPEAKER_PIN, freq);
    delay(30);
  }
  ledcWriteTone(SPEAKER_PIN, 0);
  delay(500);

  // 2. Simple melody test
  Serial.println("Playing test melody (C major scale)");
  int melody[]  = {262, 294, 330, 349, 392, 440, 494, 523}; // C D E F G A B C
  int noteCount = sizeof(melody) / sizeof(melody[0]);

  for (int i = 0; i < noteCount; i++) {
    playTone(melody[i], 200);
  }

  Serial.println("Speaker test complete.");
}

void loop() {
  // Test runs once in setup(); nothing to repeat
}