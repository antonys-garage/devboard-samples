#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// Game variables
int ballX = 64, ballY = 32;
int ballDX = 2, ballDY = 2;
int paddleX = 54;
int paddleWidth = 20;
int score = 0;
int lives = 3;

// Use GPIO 0 (BOOT button on most ESP32 boards) or change to any pin
#define BUTTON_PIN 0

void setup() {
  Serial.begin(115200);
  Wire.begin(5, 4);
  
  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("SSD1306 allocation failed"));
    for(;;);
  }
  
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(25, 20);
  display.println("MINI PONG");
  display.setCursor(20, 35);
  display.println("Press BOOT btn");
  display.display();
  
  // Wait for button press to start
  while(digitalRead(BUTTON_PIN) == HIGH) { delay(10); }
  delay(200);
}

void loop() {
  if (lives <= 0) {
    gameOver();
    return;
  }
  
  // Move paddle with button
  if (digitalRead(BUTTON_PIN) == LOW) {
    paddleX += 4;
    if (paddleX > SCREEN_WIDTH - paddleWidth) paddleX = 0;
    delay(50);
  }
  
  // Move ball
  ballX += ballDX;
  ballY += ballDY;
  
  // Wall collisions
  if (ballX <= 0 || ballX >= SCREEN_WIDTH - 4) ballDX = -ballDX;
  if (ballY <= 0) ballDY = -ballDY;
  
  // Paddle collision
  if (ballY >= SCREEN_HEIGHT - 6 && ballY <= SCREEN_HEIGHT - 2) {
    if (ballX >= paddleX && ballX <= paddleX + paddleWidth) {
      ballDY = -ballDY;
      score++;
      // Speed up slightly
      if (score % 5 == 0) {
        ballDX = (ballDX > 0) ? ballDX + 1 : ballDX - 1;
      }
    }
  }
  
  // Ball missed
  if (ballY > SCREEN_HEIGHT) {
    lives--;
    ballX = 64;
    ballY = 32;
    ballDX = 2;
    ballDY = 2;
    delay(500);
  }
  
  // Draw
  display.clearDisplay();
  
  // Score
  display.setCursor(0, 0);
  display.print("S:");
  display.print(score);
  display.print(" L:");
  display.print(lives);
  
  // Ball
  display.fillRect(ballX, ballY, 4, 4, SSD1306_WHITE);
  
  // Paddle
  display.fillRect(paddleX, SCREEN_HEIGHT - 4, paddleWidth, 3, SSD1306_WHITE);
  
  display.display();
  delay(30);
}

void gameOver() {
  display.clearDisplay();
  display.setTextSize(2);
  display.setCursor(15, 15);
  display.println("GAME OVER");
  display.setTextSize(1);
  display.setCursor(25, 40);
  display.print("Score: ");
  display.println(score);
  display.display();
  
  delay(2000);
  
  // Reset
  score = 0;
  lives = 3;
  ballX = 64; ballY = 32;
  ballDX = 2; ballDY = 2;
  
  display.clearDisplay();
  display.setCursor(20, 25);
  display.println("Press to restart");
  display.display();
  
  while(digitalRead(BUTTON_PIN) == HIGH) { delay(10); }
  delay(200);
}