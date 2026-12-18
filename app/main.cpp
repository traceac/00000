#include "runtime.h"
#include <windows.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    cheat::app::Runtime runtime;
    return runtime.start() ? 0 : 1;
}
