#ifndef GAME_ENGINE_H
#define GAME_ENGINE_H

#include <Arduino.h>

struct GameState {
    float targetFreq;     // The frequency the user must hit
    int matchPercent;     // How close is the user (0-100%)
    int currentStage;     // 0, 1, 2
    bool stageCleared;    // Did they just finish a stage?
    bool gameWon;         // Is the game over?
};

class GameEngine {
private:
    float _targetFreq;
    int _currentStage;
    unsigned long _holdStartTime;
    bool _isLockedOn;     // Is user currently matching?
    
public:
    GameEngine();
    void reset();
    void generateNewTarget();
    GameState update(float userFreq); // Core logic
    float getTargetFreq(); 
    int getStage();
};
#endif