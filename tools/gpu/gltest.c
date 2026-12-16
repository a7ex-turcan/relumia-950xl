/*
 * gltest: does the GPU draw? (#9) Renders a red triangle on blue off-screen through EGL (surfaceless
 * platform: no window system, no display) and GLES2, reads the pixels back and checks them, then times
 * N full-screen frames at the panel's 1440x2560. From the Lumia 830 bring-up (relumia, tools/gpu).
 * Built in an arm64 Alpine container by tools/gpu/build-gltest.sh, run in the Alpine chroot on the
 * phone:  gltest [frames]   (EGL_PLATFORM=surfaceless; MESA_LOADER_DRIVER_OVERRIDE picks the driver,
 * e.g. msm for the Adreno, llvmpipe for the CPU, to compare).
 */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define W 1440
#define H 2560

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static GLuint shader(GLenum type, const char *src)
{
    GLuint s = glCreateShader(type);
    GLint ok = 0;
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        fprintf(stderr, "shader: %s\n", log);
        exit(1);
    }
    return s;
}

int main(int argc, char **argv)
{
    int frames = argc > 1 ? atoi(argv[1]) : 300;
    EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint major, minor, n;
    if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor)) {
        fprintf(stderr, "eglInitialize failed: 0x%x\n", eglGetError());
        return 1;
    }
    eglBindAPI(EGL_OPENGL_ES_API);
    static const EGLint cfg_attr[] = { EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_NONE };
    EGLConfig cfg = NULL;
    eglChooseConfig(dpy, cfg_attr, &cfg, 1, &n);
    static const EGLint ctx_attr[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    EGLContext ctx = eglCreateContext(dpy, n ? cfg : NULL, EGL_NO_CONTEXT, ctx_attr);
    if (ctx == EGL_NO_CONTEXT || !eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) {
        fprintf(stderr, "context failed: 0x%x\n", eglGetError());
        return 1;
    }
    printf("EGL %d.%d  GL_VENDOR %s\nGL_RENDERER %s\nGL_VERSION %s\n", major, minor,
           glGetString(GL_VENDOR), glGetString(GL_RENDERER), glGetString(GL_VERSION));

    /* An off-screen colour buffer the size of the phone's screen */
    GLuint fbo, rb;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA4, W, H);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        fprintf(stderr, "framebuffer incomplete\n");
        return 1;
    }
    glViewport(0, 0, W, H);

    GLuint prog = glCreateProgram();
    glAttachShader(prog, shader(GL_VERTEX_SHADER,
        "attribute vec2 p; void main() { gl_Position = vec4(p, 0.0, 1.0); }"));
    glAttachShader(prog, shader(GL_FRAGMENT_SHADER,
        "precision mediump float; uniform vec4 c; void main() { gl_FragColor = c; }"));
    glBindAttribLocation(prog, 0, "p");
    glLinkProgram(prog);
    glUseProgram(prog);
    GLint ucol = glGetUniformLocation(prog, "c");
    static const GLfloat tri[] = { -0.5f, -0.5f, 0.5f, -0.5f, 0.0f, 0.5f };
    static const GLfloat quad[] = { -1, -1, 1, -1, -1, 1, 1, 1 };
    glEnableVertexAttribArray(0);

    /* 1. Correctness: blue background, red triangle; centre red, corner blue */
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUniform4f(ucol, 1, 0, 0, 1);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, tri);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    unsigned char centre[4], corner[4];
    glReadPixels(W / 2, H / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, centre);
    glReadPixels(5, 5, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, corner);
    int ok = centre[0] > 200 && centre[2] < 50 && corner[0] < 50 && corner[2] > 200;
    printf("centre %u,%u,%u corner %u,%u,%u: %s\n", centre[0], centre[1], centre[2],
           corner[0], corner[1], corner[2], ok ? "DRAWN CORRECTLY" : "WRONG");

    /* 2. Speed: full-screen blended quads, like a compositor's layers */
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, quad);
    glFinish();
    double t0 = now();
    for (int i = 0; i < frames; i++) {
        glUniform4f(ucol, (i % 7) / 7.0f, (i % 5) / 5.0f, (i % 3) / 3.0f, 0.5f);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glFlush();
    }
    glFinish();
    double dt = now() - t0;
    printf("%d frames of 3 full-screen blended layers (%dx%d) in %.2f s: %.1f frames/s\n",
           frames, W, H, dt, frames / dt);
    return ok ? 0 : 2;
}
