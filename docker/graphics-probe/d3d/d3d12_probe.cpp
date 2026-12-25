#include <d3d12.h>
#include <dxgi1_4.h>
#include <windows.h>

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    auto fn = &D3D12CreateDevice;
    auto dx = &CreateDXGIFactory1;
    (void)fn;
    (void)dx;
    return 0;
}
