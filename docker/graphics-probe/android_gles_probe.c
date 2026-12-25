#include <EGL/egl.h>
#include <GLES3/gl3.h>

int main(void) {
    EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    (void)dpy;
    (void)&glDrawElementsInstanced;
    return 0;
}
