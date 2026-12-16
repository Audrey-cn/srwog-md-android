// Link with the Android build's ps4_null_input.c and ps4_pad_map.c using
// --gc-sections and -llog -lm. Run on an ARM64 device without launching a game.
#include "ps4_pad.h"
#include <stdio.h>
#include <unistd.h>

extern void ps4_android_input_set_gamepad(uint32_t, float, float, float, float, float, float);
extern void ps4_android_input_set_left_stick(uint8_t, uint8_t);
extern void ps4_android_input_set_touch_buttons(uint32_t, int);

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Failed: %s\n", #expr); return 1; } } while (0)

int main(void) {
    const int handle = scePadOpen(1, 0, 0, NULL);
    OrbisPadData state;
    CHECK(handle > 0);
    CHECK(scePadReadState(handle, &state) == 0);
    CHECK(state.buttons == 0 && state.leftStick.x == 128 && state.rightStick.y == 128);
    const uint32_t chord = ORBIS_PAD_BUTTON_CIRCLE | ORBIS_PAD_BUTTON_R1;
    ps4_android_input_set_gamepad(chord, 0, -1, 1, 0, .25f, .75f);
    CHECK(scePadReadState(handle, &state) == 0);
    CHECK(state.buttons == (chord | ORBIS_PAD_BUTTON_L2 | ORBIS_PAD_BUTTON_R2));
    CHECK(state.leftStick.x == 128 && state.leftStick.y == 0);
    CHECK(state.rightStick.x == 255 && state.rightStick.y == 128);
    CHECK(state.analogButtons.l2 == 64 && state.analogButtons.r2 == 191);
    ps4_android_input_set_gamepad(ORBIS_PAD_BUTTON_L2, -1, 0, 0, 1, 0, .01f);
    CHECK(scePadReadState(handle, &state) == 0);
    CHECK(state.buttons == ORBIS_PAD_BUTTON_L2);
    CHECK(state.analogButtons.l2 == 255 && state.analogButtons.r2 == 0);
    CHECK(state.leftStick.x == 0 && state.rightStick.y == 255);
    ps4_android_input_set_left_stick(225, 128);
    CHECK(scePadReadState(handle, &state) == 0 && state.leftStick.x == 225);
    ps4_android_input_set_left_stick(128, 128);
    CHECK(scePadReadState(handle, &state) == 0 && state.leftStick.x == 0);
    ps4_android_input_set_gamepad(ORBIS_PAD_BUTTON_R1, .02f, 0, .01f, 0, 0, 0);
    ps4_android_input_set_touch_buttons(ORBIS_PAD_BUTTON_CIRCLE, 1);
    CHECK(scePadReadState(handle, &state) == 0 && state.buttons == ORBIS_PAD_BUTTON_R1);
    CHECK(state.leftStick.x == 128 && state.rightStick.x == 128);
    ps4_android_input_set_touch_buttons(ORBIS_PAD_BUTTON_CIRCLE, 0);
    ps4_android_input_set_gamepad(0, 0, 0, 0, 0, 0, 0);
    CHECK(scePadReadState(handle, &state) == 0 && state.buttons == 0);
    CHECK(state.leftStick.y == 128 && state.rightStick.y == 128);
    // An intentional chord survives the ordinary 68 ms tap timeout.
    for (int i = 0; i < 5; ++i) {
        ps4_android_input_set_touch_buttons(chord, 1);
        usleep(100000);
        CHECK(scePadReadState(handle, &state) == 0 && state.buttons == chord);
    }
    ps4_android_input_set_touch_buttons(chord, 0);
    CHECK(scePadReadState(handle, &state) == 0 && state.buttons == 0);
    // Losing a release event must not leave the game accelerated.
    ps4_android_input_set_touch_buttons(chord, 1);
    usleep(400000);
    CHECK(scePadReadState(handle, &state) == 0 && state.buttons == 0);
    ps4_android_input_set_touch_buttons(ORBIS_PAD_BUTTON_CIRCLE, 1);
    usleep(100000);
    CHECK(scePadReadState(handle, &state) == 0 && state.buttons == 0);
    CHECK(scePadClose(handle) == 0);
    puts("ScePad input checks passed");
    return 0;
}
