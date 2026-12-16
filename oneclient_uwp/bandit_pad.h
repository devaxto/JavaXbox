#pragma once
#include <math.h>

// Normalized axes: positive X right, positive Y down, triggers in [0,1].
enum {
    BP_A=1, BP_B=2, BP_X=4, BP_Y=8, BP_LB=16, BP_RB=32, BP_LS=64, BP_RS=128,
    BP_MENU=256, BP_VIEW=512, BP_UP=1024, BP_DOWN=2048, BP_LEFT=4096, BP_RIGHT=8192,
    BP_LT=16384, BP_RT=32768
};
enum {
    BP_FORWARD=1, BP_BACK=2, BP_STRAFE_L=4, BP_STRAFE_R=8, BP_JUMP=16,
    BP_SPRINT=32, BP_SNEAK=64, BP_INV=128, BP_DROP=256, BP_PAUSE=512,
    BP_CHAT=1024, BP_CONFIG=2048, BP_PRIMARY=4096, BP_SECONDARY=8192
};
typedef struct {
    unsigned held, blocked;
    int playing, connected;
    double time, fracX, fracY;
} BanditPad;
typedef struct { unsigned actions; int dx, dy, scroll; } BanditPadFrame;

static void BanditStick(float *x, float *y, float dead)
{
    const float r = sqrtf(*x * *x + *y * *y);
    if (r <= dead) { *x = *y = 0; return; }
    const float t = ((r > 1 ? 1 : r) - dead) / (1 - dead);
    const float gain = t * (0.32f + 0.68f * t) / r;
    *x *= gain;
    *y *= gain;
}

static BanditPadFrame BanditReadPad(BanditPad *pad, double now, int connected, int playing,
        int height, unsigned buttons, float lx, float ly, float rx, float ry, float lt, float rt)
{
    BanditPadFrame out = {0,0,0,0};
    if (!connected) {
        pad->connected = 0;
        pad->held = pad->blocked = 0;
        pad->fracX = pad->fracY = 0;
        return out;
    }
    if (lt > ((pad->held & BP_LT) ? 0.28f : 0.42f)) buttons |= BP_LT;
    if (rt > ((pad->held & BP_RT) ? 0.28f : 0.42f)) buttons |= BP_RT;
    double dt = now - pad->time;
    if (!pad->connected || playing != pad->playing) {
        // A held across "Back to Game" must not also jump. Y opening the
        // inventory must not shift-click the first item under the cursor.
        pad->blocked = buttons;
        pad->fracX = pad->fracY = 0;
        dt = 0;
    }
    pad->connected = 1;
    pad->playing = playing;
    pad->time = now;
    if (dt < 0) dt = 0;
    if (dt > 0.05) dt = 0.05;
    pad->blocked &= buttons;
    const unsigned press = buttons & ~pad->held & ~pad->blocked;
    pad->held = buttons;
    buttons &= ~pad->blocked;
    float x = rx, y = ry;
    if (playing) {
        if (ly < -0.28f) out.actions |= BP_FORWARD;
        if (ly > 0.28f) out.actions |= BP_BACK;
        if (lx < -0.28f) out.actions |= BP_STRAFE_L;
        if (lx > 0.28f) out.actions |= BP_STRAFE_R;
        if (buttons & BP_A) out.actions |= BP_JUMP;
        if (buttons & BP_LS) out.actions |= BP_SPRINT;
        if (buttons & BP_RS) out.actions |= BP_SNEAK;
        if (press & BP_Y) out.actions |= BP_INV;
        if (press & BP_B) out.actions |= BP_DROP;
        if (press & BP_VIEW) out.actions |= BP_CHAT;
        if (buttons & BP_UP) out.actions |= BP_CONFIG;
        if (buttons & BP_RT) out.actions |= BP_PRIMARY;
        if (buttons & BP_LT) out.actions |= BP_SECONDARY;
    } else {
        if (lx*lx + ly*ly > rx*rx + ry*ry) { x = lx; y = ly; }
        if (buttons & (BP_LEFT|BP_RIGHT|BP_UP|BP_DOWN)) {
            x = (float)(!!(buttons & BP_RIGHT) - !!(buttons & BP_LEFT)) * 0.60f;
            y = (float)(!!(buttons & BP_DOWN) - !!(buttons & BP_UP)) * 0.60f;
        }
        if (buttons & (BP_A|BP_RT)) out.actions |= BP_PRIMARY;
        if (buttons & (BP_X|BP_LT)) out.actions |= BP_SECONDARY;
        if (buttons & BP_Y) out.actions |= BP_SNEAK | BP_PRIMARY;
        if (press & BP_B) out.actions |= BP_PAUSE;
    }
    if (press & BP_MENU) out.actions |= BP_PAUSE;
    out.scroll = !!(press & BP_LB) - !!(press & BP_RB);
    BanditStick(&x, &y, 0.18f);
    const double speed = playing ? 1200.0 : (height > 0 ? height : 720) * 1.25;
    pad->fracX += x * speed * dt;
    pad->fracY += y * speed * dt;
    out.dx = (int)pad->fracX;
    out.dy = (int)pad->fracY;
    pad->fracX -= out.dx;
    pad->fracY -= out.dy;
    return out;
}
