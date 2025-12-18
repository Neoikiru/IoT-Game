#include <M5Stack.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <Adafruit_VL53L0X.h>
#include <Adafruit_NeoPixel.h>
#include "SharedTypes.h"
#include "Secrets.h"

// Pins
#define LIGHT_SENSOR_PIN 36 
#define LIGHT_THRESHOLD 1500

#define LED_PIN 15
#define LED_COUNT 10

Adafruit_NeoPixel strip(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);
Adafruit_VL53L0X lox = Adafruit_VL53L0X();
WiFiClient espClient;
PubSubClient client(espClient);

// Mqtt strings
String currentLobby = "wave1";
String topicInput   = "wave1/input";
String topicStatus  = "wave1/status";

int lastStage = 0;
int currentStage = 0;
bool isFlashing = false; 
unsigned long flashStartTime = 0;
float targetFreq = 1.0;
int matchPercent = 0;

// Mode Flags
bool isPrecisionMode = false;
bool fallbackMode = false; // Fallback if sensors are missing

// Smooth out TOF data
struct SimpleKalman {
    float err_measure;
    float err_estimate;
    float q;
    float current_estimate;
    float last_estimate;
    float kalman_gain;

    SimpleKalman(float mea_e, float est_e, float q) {
        err_measure = mea_e;
        err_estimate = est_e;
        this->q = q;
        current_estimate = 0;
        last_estimate = 0;
    }

    float update(float mea) {
        kalman_gain = err_estimate / (err_estimate + err_measure);
        current_estimate = last_estimate + kalman_gain * (mea - last_estimate);
        err_estimate =  (1.0 - kalman_gain) * err_estimate + fabs(last_estimate - current_estimate) * q;
        last_estimate = current_estimate;
        return current_estimate;
    }
};

// Initialize Kalman: measurement_noise=5.0, estimation_error=5.0, process_noise=0.1
SimpleKalman kFilter(5.0, 5.0, 0.01);

void drawWaves(float userFreq, float targetFreq) {
    int centerY = 120;
    int amplitude = 40;
    
    M5.Lcd.startWrite();
    M5.Lcd.fillRect(0, 50, 320, 140, BLACK);
    
    for (int x = 0; x < 320; x+=1) {
        float radT = x * 0.05 * targetFreq;
        M5.Lcd.drawPixel(x, centerY + (sin(radT) * amplitude), RED);
        
        float radU = x * 0.05 * userFreq;
        M5.Lcd.drawPixel(x, centerY + (sin(radU) * amplitude), GREEN);
    }
    M5.Lcd.endWrite();
}

void drawUI() {
    M5.Lcd.fillRect(0, 180, 320, 40, BLACK);
    
    // Draw Mode
    M5.Lcd.setCursor(10, 190);
    if (isPrecisionMode) {
        M5.Lcd.setTextColor(CYAN, BLACK);
        M5.Lcd.print("MODE: PRECISION");
    } else {
        M5.Lcd.setTextColor(ORANGE, BLACK);
        M5.Lcd.print("MODE: COARSE");
    }

    // Draw sensor status
    M5.Lcd.setCursor(10, 210);
    if (fallbackMode) {
        M5.Lcd.setTextColor(RED, BLACK);
        M5.Lcd.print("[FALLBACK: GYRO]");
    } else {
        M5.Lcd.setTextColor(GREEN, BLACK);
        M5.Lcd.print("[SENS: TOF]");
    }
}

// Win screen drawer
void drawWin() {
    // Create background
    for(int i=0; i<50; i++) {
        int x = random(320);
        int y = random(240);
        uint16_t color = (random(2) == 0) ? GREEN : 0x03E0; 
        M5.Lcd.drawPixel(x, y, color);
    }

    // central box 
    M5.Lcd.fillRect(50, 70, 220, 100, BLACK); 
    M5.Lcd.drawRect(50, 70, 220, 100, GREEN); 
    M5.Lcd.drawRect(54, 74, 212, 92, GREEN);  

    static long lastBlink = 0;
    static bool textVisible = true;
    if (millis() - lastBlink > 500) {
        textVisible = !textVisible;
        lastBlink = millis();
    }

    if (textVisible) {
        M5.Lcd.setTextSize(3);
        M5.Lcd.setTextColor(GREEN, BLACK);
        M5.Lcd.drawCentreString("SYSTEM", 160, 85, 1);
        M5.Lcd.drawCentreString("SECURED", 160, 125, 1);
    }

    // Round and round around round round
    static int ledIndex = 0;
    strip.clear();
    for(int i=0; i<3; i++) {
        int pixel = (ledIndex + i) % LED_COUNT;
        strip.setPixelColor(pixel, strip.Color(0, 255, 0));
    }
    strip.show();
    
    ledIndex++;
    if(ledIndex >= LED_COUNT) ledIndex = 0;
    
    delay(50); 
    M5.Lcd.setTextSize(2);
}

void updateLeds(int match) {
    if (isFlashing) {
        if (millis() - flashStartTime < 500) {
            bool blinkOn = (millis() / 100) % 2 == 0; 
            uint32_t c = blinkOn ? strip.Color(255, 255, 255) : strip.Color(0, 255, 0);
            strip.fill(c);
            strip.show();
            return;
        } else {
            isFlashing = false;
        }
    }

    uint8_t r = 0, g = 0, b = 0;
    if (match < 10) {
        b = 255; 
    } else {
        float progress = map(match, 10, 95, 0, 100) / 100.0;
        progress = constrain(progress, 0.0, 1.0);
        b = (uint8_t)(255 * (1.0 - progress));
        g = (uint8_t)(255 * progress);
    }

    if (match >= 95) {
        float breath = (exp(sin(millis()/200.0*PI)) - 0.36787944)*108.0; // Dont mind some magic
        float brightness = map(breath, 0, 255, 50, 255) / 255.0;
        r = (uint8_t)(r * brightness);
        g = (uint8_t)(g * brightness);
        b = (uint8_t)(b * brightness);
    }

    uint32_t finalColor = strip.Color(r, g, b);
    strip.fill(finalColor);
    if(isPrecisionMode) strip.setPixelColor(0, strip.Color(255,255,255)); 
    strip.show();
}

void mqttCallback(char* topic, byte* payload, unsigned int length) {
    String msg; for (int i = 0; i < length; i++) msg += (char)payload[i];
    
    if (String(topic) == topicStatus) {
        StaticJsonDocument<200> doc;
        deserializeJson(doc, msg);
        targetFreq = doc[KEY_TARGET_FREQ];
        matchPercent = doc[KEY_MATCH_PCT];
        int newStage = doc[KEY_STAGE];
        
        if (newStage < currentStage) { // Game was resetted (stage dropped)
            M5.Lcd.fillScreen(BLACK);
            drawUI();
        }
        else if (newStage > currentStage) { // Stage advance detection
            isFlashing = true;
            flashStartTime = millis();
        }

        currentStage = newStage;
    }

    if (String(topic) == TOPIC_GLOBAL_CONFIG) {
        StaticJsonDocument<100> doc; deserializeJson(doc, msg);
        // Clear the screen
        M5.Lcd.fillScreen(BLACK);
        drawUI();
        currentStage = 0; // Reset local stage        
        client.unsubscribe(topicStatus.c_str());
        currentLobby = doc[KEY_LOBBY].as<String>();
        topicInput = currentLobby + "/input";
        topicStatus = currentLobby + "/status";
        client.subscribe(topicStatus.c_str());

        M5.Lcd.setCursor(0,0);
        M5.Lcd.printf("JOINED: %s", currentLobby.c_str());
    }
}

void setup() {
    M5.begin();
    M5.Power.begin();
    M5.Lcd.setTextSize(2);
    M5.IMU.Init(); // Init IMU for fallback
    
    pinMode(LIGHT_SENSOR_PIN, INPUT);

    strip.begin(); strip.show();
    
    Wire.begin(21, 22); 
    delay(50);
    
    // Check for fallback
    M5.Lcd.setCursor(10, 100);
    M5.Lcd.println("Check Sensors...");
    
    if (!lox.begin()) { 
        // Fallback, TOF failed
        fallbackMode = true;
        M5.Lcd.setTextColor(RED, BLACK);
        M5.Lcd.println("FAIL!");
        M5.Lcd.println("Fallback: GYRO + BTN C");
    } else {
        // Normal Mode
        fallbackMode = false;
        M5.Lcd.setTextColor(GREEN, BLACK);
        M5.Lcd.println("OK!");
    }
    delay(1000); // Display sensor status
    
    WiFi.begin(AP_SSID, AP_PASS);
    while (WiFi.status() != WL_CONNECTED) delay(500);
    client.setServer(GATEWAY_IP, 1883);
    client.setCallback(mqttCallback);
    
    drawUI(); 
}

void loop() {
    M5.update();
    if (!client.connected()) {
        if (client.connect("M5_WaveClient")) {
            client.subscribe(topicStatus.c_str());
            client.subscribe(TOPIC_GLOBAL_CONFIG);
        }
    }
    client.loop(); 

    // Input handling
    float userFreq = 1.0;
    
    if (fallbackMode) {
        // Fallback sensors
        
        // Read Pitch from IMU
        float pitch = 0, roll = 0, yaw = 0;
        M5.IMU.getAhrsData(&pitch, &roll, &yaw);
        
        // Map Pitch to a distance
        float virtualDist = (pitch + 45.0) * 5.0; 
        if(virtualDist < 0) virtualDist = 0;
        
        // Read Button C for Mode Toggle
        if (M5.BtnC.wasReleased()) {
            isPrecisionMode = !isPrecisionMode;
            drawUI(); // Update UI text
        }
        
        // Calculate Frequency
        float sensitivity = isPrecisionMode ? 0.005 : 0.015;
        userFreq = 1.0 + (virtualDist * sensitivity);
        
    } else {
        // Primary sensors
        
        // Read TOF
        VL53L0X_RangingMeasurementData_t measure;
        lox.rangingTest(&measure, false);
        int rawDistance = (measure.RangeStatus != 4) ? measure.RangeMilliMeter : kFilter.last_estimate;
        int distance = (int)kFilter.update((float)rawDistance);
        
        // Read Light Sensor
        int lightLevel = analogRead(LIGHT_SENSOR_PIN);
        bool isDark = (lightLevel < LIGHT_THRESHOLD); 

        if (isDark != isPrecisionMode) {
            isPrecisionMode = isDark;
            drawUI();
        }

        // Calculate Frequency
        float sensitivity = isPrecisionMode ? 0.005 : 0.015;
        userFreq = 1.0 + (distance * sensitivity);
    }

    // Visualization
    static long lastUpdate = 0;
    
    if (currentStage >= 3){
        drawWin();
        if (millis() - lastUpdate > 1000) {
            // Keep connection alive
            StaticJsonDocument<200> doc; doc[KEY_USER_FREQ] = userFreq; 
            char buf[200]; serializeJson(doc, buf);
            client.publish(topicInput.c_str(), buf);
            lastUpdate = millis();
        }
    }
    else {
        if (millis() - lastUpdate > 80) {
            drawWaves(userFreq, targetFreq);
            updateLeds(matchPercent);
            
            StaticJsonDocument<200> doc;
            doc[KEY_USER_FREQ] = userFreq;
            char buf[200]; serializeJson(doc, buf);
            client.publish(topicInput.c_str(), buf);
            
            M5.Lcd.setCursor(0,0);
            M5.Lcd.setTextColor(WHITE, BLACK);
            M5.Lcd.printf("Lobby: %s   \n", currentLobby.c_str());
            M5.Lcd.printf("Match: %d%%  \n", matchPercent);
            
            // Show Debug Info
            if(fallbackMode) {
               M5.Lcd.setTextColor(RED, BLACK);
               M5.Lcd.setCursor(200, 0);
               M5.Lcd.print("FALLBACK"); 
            }
            
            lastUpdate = millis();
        }
    }
}