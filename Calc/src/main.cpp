#include "App.h"

// arduino-esp32's default loop-task stack is only 8KB (CONFIG_ARDUINO_
// LOOP_STACK_SIZE). Every typed +/-/* wraps the whole expression tree one
// level deeper (see ExprEditor::insertOp/climbOpenTail), and the textbook
// renderer (measureExpr/drawExprRec/originRec in ExprRender.cpp) recurses
// once per tree level, all from inside appLoop() -- so a moderately long
// equation blows the 8KB stack and the board hard-resets mid-input.
// arduino-esp32's startup code calls this (weak by default) to size the
// loop task; overriding it here gives editing plenty of headroom without
// having to rewrite the renderer to be iterative.
size_t getArduinoLoopTaskStackSize(void) {
    return 32768;
}

void setup() {
    Serial.begin(115200);
    delay(50);
    Serial.println("Cardputer ADV Calc boot");
    appSetup();
}

void loop() {
    appLoop();
}
