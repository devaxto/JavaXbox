#include "../../oneclient_uwp/bandit_pad.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static int travel(int fps, int playing, float x)
{
    BanditPad pad = {0, 0, 0, 0, 0, 0, 0};
    int sum = 0;
    for (int i = 0; i <= fps; ++i) {
        const BanditPadFrame f = BanditReadPad(&pad, (double)i/fps, 1, playing, 720, 0, 0, 0, x, 0, 0, 0);
        sum += f.dx;
    }
    return sum;
}

int main(void)
{
    const int fps[] = {30, 60, 90, 120, 200, 500};
    for (unsigned i = 0; i < sizeof(fps)/sizeof(fps[0]); ++i) {
        assert(abs(travel(fps[i], 1, 1) - 1200) <= 1);
        assert(abs(travel(fps[i], 0, -1) + 900) <= 1);
        assert(travel(fps[i], 1, 0.17f) == 0);
        assert(travel(fps[i], 0, 0.22f) > 0);
    }
    BanditPad pad = {0, 0, 0, 0, 0, 0, 0};
    double t = 0;
#define STEP(game, buttons) BanditReadPad(&pad, (t += 0.01), 1, game, 720, buttons, 0,0,0,0,0,0)
    STEP(1, 0);
    assert(STEP(1, BP_A).actions == BP_JUMP);
    assert(STEP(1, BP_B).actions == BP_DROP);
    assert(STEP(1, BP_B).actions == 0);
    assert(STEP(1, BP_LS | BP_RS).actions == (BP_SPRINT | BP_SNEAK));
    assert(STEP(1, BP_LB).scroll == 1);
    assert(STEP(1, BP_LB).scroll == 0);
    assert(STEP(1, BP_RB).scroll == -1);
    assert(STEP(1, BP_Y).actions == BP_INV);
    assert(STEP(0, BP_Y).actions == 0);
    STEP(0, 0);
    assert(STEP(0, BP_Y).actions == (BP_PRIMARY | BP_SNEAK));
    assert(STEP(0, BP_X).actions == BP_SECONDARY);
    assert(STEP(0, BP_B).actions == BP_PAUSE);
    assert(STEP(0, BP_A).actions == BP_PRIMARY);
    assert(STEP(1, BP_A).actions == 0);
    assert(BanditReadPad(&pad,t+=0.01,1,1,720,0,0,0,0,0,1,1).actions == (BP_PRIMARY | BP_SECONDARY));
    assert(BanditReadPad(&pad,t+=0.01,1,1,720,0,0,0,0,0,0.35f,0).actions == BP_SECONDARY);
    assert(BanditReadPad(&pad,t+=0.01,0,1,720,0,0,0,0,0,0,0).actions == 0);
    assert(STEP(1, BP_A).actions == 0);
    assert(BanditReadPad(&pad,t+3,1,1,720,0,0,0,1,0,0,0).dx <= 60);
    puts("OneClient pad tests passed");
    return 0;
}
