#include "ControlsParityHarness.h"
#include "controls/OrbitControls.h"

int main(int argc, char* argv[]) {
    return controls_parity::runProbe({"OrbitControls", nativeOrbitControlsConstructor}, argc, argv);
}
