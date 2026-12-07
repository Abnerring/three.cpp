#include "ControlsParityHarness.h"
#include "controls/OrbitControls.h"

int main() {
    return controls_parity::runProbe({"OrbitControls", nativeOrbitControlsConstructor});
}
