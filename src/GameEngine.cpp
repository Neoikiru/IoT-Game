#include "GameEngine.h"

GameEngine::GameEngine() {
    generateNewTarget();
}

void GameEngine::reset() {
    _holdStartTime = 0;
    _isLockedOn = false;
    _currentStage = 0;
    generateNewTarget();
}

void GameEngine::generateNewTarget() {
    // Stage 0: Low freq. Stage 2: High freq
    if (_currentStage == 0) _targetFreq = random(15, 20) / 10.0; // 1.5 - 2.0 Hz
    else if (_currentStage == 1) _targetFreq = random(20, 35) / 10.0; // 2.0 - 3.5 Hz
    else _targetFreq = random(30, 60) / 10.0; // 3.0 - 6.0 Hz
    
    _holdStartTime = 0;
    _isLockedOn = false;
}

GameState GameEngine::update(float userFreq){
    GameState state;
    state.targetFreq = _targetFreq;
    state.currentStage = _currentStage;
    state.gameWon = (_currentStage >= 3);
    state.stageCleared = false;

    if (state.gameWon) {
        state.matchPercent = 100;
        return state;
    }

    // Calculate Error
    float diff = abs(_targetFreq - userFreq);
    
    // Map to percentage
    int match = 0;
    if (diff < 0.1) match = 100; // locked
    else if (diff > 1.0) match = 0;
    else match = map(diff * 100, 10, 100, 99, 0);
    
    state.matchPercent = match;

    // Holding Logic (hold > 95% match for 2 seconds)
    if (match > 95) {
        if (!_isLockedOn) {
            _isLockedOn = true;
            _holdStartTime = millis();
        }
        
        if (millis() - _holdStartTime > 2000) {
            _currentStage++;
            state.stageCleared = true;
            state.matchPercent = 0;
            generateNewTarget(); // Next level
        }
    } else {
        _isLockedOn = false;
        _holdStartTime = 0;
    }

    return state;
}

float GameEngine::getTargetFreq() { return _targetFreq; }
int GameEngine::getStage() { return _currentStage; }