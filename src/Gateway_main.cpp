#include <M5Stack.h>
#include <WiFi.h>
#include <PicoMQTT.h>
#include <InfluxDbClient.h>
#include <ArduinoJson.h>
#include "Secrets.h"
#include "SharedTypes.h"
#include "GameEngine.h"

PicoMQTT::Server mqtt;
InfluxDBClient influx(INFLUX_URL, INFLUX_ORG, INFLUX_BUCKET, INFLUX_TOKEN);
Point sensorPoint("resonanceM5");
GameEngine game;

// Topics
String currentLobby = "wave1";
String topicInput;    // wave1/input (from client)
String topicStatus;   // wave1/status (to client)

float lastUserFreq = 0.0;
int lastMatch = 0;

void updateTopics(String lobby) {
    currentLobby = lobby;
    topicInput = lobby + "/input";
    topicStatus = lobby + "/status";
}

// Draw labels for buttons
void drawUI() {
    // Button A (Left) - Reset
    M5.Lcd.setCursor(35, 220);
    M5.Lcd.setTextColor(RED, BLACK);
    M5.Lcd.print("RESET");

    // Button B (Middle) - New Lobby
    M5.Lcd.setCursor(135, 220);
    M5.Lcd.setTextColor(YELLOW, BLACK);
    M5.Lcd.print("LOBBY");
    
    // Reset Text Color for main loop
    M5.Lcd.setTextColor(WHITE, BLACK); 
}

void setup() {
    M5.begin();
    M5.Lcd.setTextSize(2);
    updateTopics("wave1");
    
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP(AP_SSID, AP_PASS);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    
    mqtt.begin();
    mqtt.subscribe("#", [](const char* topic, const char* payload) {
        if (String(topic) == topicInput) {
            StaticJsonDocument<200> doc;
            if(deserializeJson(doc, payload) == DeserializationError::Ok) {
                lastUserFreq = doc[KEY_USER_FREQ];
                
                // Update Game Logic
                GameState state = game.update(lastUserFreq);
                lastMatch = state.matchPercent;

                // Send Status back to Client
                StaticJsonDocument<200> resp;
                resp[KEY_TARGET_FREQ] = state.targetFreq;
                resp[KEY_MATCH_PCT]   = state.matchPercent;
                resp[KEY_STAGE]       = state.currentStage;
                
                char buffer[200];
                serializeJson(resp, buffer);
                mqtt.publish(topicStatus.c_str(), buffer);
            }
        }
    });

    drawUI(); // Draw labels initially
}

void loop() {
    M5.update();
    mqtt.loop();

    // Button A: RESET GAME
    if (M5.BtnA.wasReleased()) {
        game.reset();
        
        M5.Lcd.fillScreen(BLACK);
        M5.Lcd.setCursor(0,0);
        M5.Lcd.println("GAME RESET!");
        delay(1000);
        M5.Lcd.fillScreen(BLACK);
        drawUI(); // Redraw buttons
    }

    // Button B: CHANGE LOBBY
    if (M5.BtnB.wasReleased()) {
        String newLobby = "wave" + String(random(10, 99));
        updateTopics(newLobby);
        StaticJsonDocument<100> doc; doc[KEY_LOBBY] = newLobby;
        char buf[100]; serializeJson(doc, buf);
        mqtt.publish(TOPIC_GLOBAL_CONFIG, buf);
        
        M5.Lcd.fillScreen(BLACK);
        M5.Lcd.setCursor(0,0);
        M5.Lcd.printf("NEW LOBBY: %s", newLobby.c_str());
        delay(1000);
        M5.Lcd.fillScreen(BLACK);
        drawUI(); // Redraw buttons
    }
    
    // Influx Logs
    static long lastInflux = 0;
    if (millis() - lastInflux > 100 && WiFi.status() == WL_CONNECTED) {
        sensorPoint.clearFields();
        sensorPoint.addField("user_freq", lastUserFreq);
        sensorPoint.addField("target_freq", game.getTargetFreq());
        sensorPoint.addField("match_pct", lastMatch);
        influx.writePoint(sensorPoint);
        lastInflux = millis();
    }
    
    // Display info
    M5.Lcd.setCursor(0, 0);
    M5.Lcd.printf("Lobby: %s\n", currentLobby.c_str());
    M5.Lcd.printf("Stage: %d / 3\n", game.getStage() + 1);
    M5.Lcd.printf("Target: %.2f Hz\n", game.getTargetFreq());
    M5.Lcd.printf("User:   %.2f Hz\n", lastUserFreq);
    M5.Lcd.printf("Match:  %d %%\n", lastMatch);
}