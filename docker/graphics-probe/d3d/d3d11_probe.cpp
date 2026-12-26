#include <d3d11.h>
#include <dxgi.h>
#include <windows.h>

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    auto fn = &D3D11CreateDevice;
    auto dx = &CreateDXGIFactory1;
    (void)fn;
    (void)dx;
    return 0;
}
