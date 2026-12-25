#include <EGL/egl.h>
#include <GL/gl.h>

int main(void) {
    EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    (void)dpy;
    (void)&glClearColor;
    return 0;
}
