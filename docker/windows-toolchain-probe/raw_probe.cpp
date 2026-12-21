#include <windows.h>
#include <bcrypt.h>
#include <mmsystem.h>
#include <cstdint>
#include <string>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    std::uint8_t buf[16]{};
    BCryptGenRandom(nullptr, buf, sizeof(buf), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    timeGetTime();
    return 0;
}
