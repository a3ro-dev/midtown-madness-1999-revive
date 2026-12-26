#define VEH_HOST_TEST
#include <assert.h>
#include <math.h>
#include "vehicle.h"

int main(void) {
    VehInput in = vehDefaultInput();
    float dry = vehEffectiveMu(&in);
    in.wetness = 1;
    assert(vehEffectiveMu(&in) < dry);
    for (int i = 0; i < VEH_CAR_DEFAULT; i++) {
        VehState car;
        vehInit(&car, vehGetCarById(i));
        assert(car.spec->id == i);
        for (int frame = 0; frame < 720; frame++) {
            in.throttle = frame < 480 ? .8f : 0;
            in.brake = frame >= 480 ? .7f : 0;
            in.steer = frame < 240 ? .1f : -.1f;
            vehStep(&car, &in, 1.f / 144);
            assert(isfinite(car.speed) && car.speed >= 0 && isfinite(car.rpm));
        }
    }
}
