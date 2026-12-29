#!/bin/sh
#if 0
exec "$(dirname -- "$0")/../c" '-lglut -lGLU -lGL --' "$0" "$@"
#endif
/*
 * A turning cube with light, drawn with OpenGL.
 * Needs FreeGLUT: apt install freeglut3-dev
 * With the command itself: c 'cube.c -lglut -lGLU -lGL'
 */
#include <GL/freeglut.h>

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { STEP = 16 /* milliseconds between two pictures */ };

static const char *program;
static int turning = 1, visible = 1, waiting;
static double angle = 30; /* degrees */
static int last_time;
static long frames;       /* with --frames: pictures that are still to be drawn */
static const char *image; /* with --image: file for the last picture */

static int usage(FILE *stream)
{
    fprintf(stream,
            "usage: %s [--frames NUMBER] [--image FILE.ppm]\n"
            "Shows a turning cube. The space bar stops it and lets it turn again, Esc or q ends the program.\n"
            "--frames ends the program after this many pictures, --image then stores the last one.\n",
            program);
    return stream == stdout ? EXIT_SUCCESS : EXIT_FAILURE;
}

static void no_window(const char *format, va_list values)
{
    fprintf(stderr, "%s: cannot open a window: ", program);
    vfprintf(stderr, format, values);
    fputc('\n', stderr);
    exit(EXIT_FAILURE);
}

static int store_picture(const char *path)
{
    int width = glutGet(GLUT_WINDOW_WIDTH), height = glutGet(GLUT_WINDOW_HEIGHT);
    size_t line = (size_t)width * 3;
    unsigned char *pixels = malloc(line * (size_t)height);
    FILE *file = pixels ? fopen(path, "wb") : NULL;
    int good = file != NULL;
    if (good) {
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels);
        fprintf(file, "P6\n%d %d\n255\n", width, height);
        for (int y = height - 1; y >= 0; y--) /* OpenGL begins at the bottom */
            fwrite(pixels + line * (size_t)y, 1, line, file);
        good = !ferror(file);
        good &= fclose(file) == 0;
    }
    if (!good)
        fprintf(stderr, "%s: cannot write %s: %s\n", program, path, strerror(errno));
    free(pixels);
    return good;
}

static void draw_cube(void)
{
    static const float colour[6][3] = {{0.90f, 0.45f, 0.10f}, {0.10f, 0.55f, 0.60f}, {0.95f, 0.80f, 0.35f},
                                       {0.35f, 0.25f, 0.55f}, {0.70f, 0.85f, 0.75f}, {0.75f, 0.20f, 0.35f}};
    glBegin(GL_QUADS);
    for (int side = 0; side < 6; side++) {
        int axis = side / 2, sign = side % 2 ? 1 : -1;
        float normal[3] = {0, 0, 0};
        normal[axis] = (float)sign;
        glColor3fv(colour[side]);
        glNormal3fv(normal);
        for (int corner = 0; corner < 4; corner++) {
            float point[3];
            /* Around the side in the order that shows its front to the outside */
            int right = corner == 1 || corner == 2 ? 1 : -1, up = corner >= 2 ? 1 : -1;
            point[axis] = (float)sign;
            point[(axis + 1) % 3] = (float)(right * sign);
            point[(axis + 2) % 3] = (float)up;
            glVertex3fv(point);
        }
    }
    glEnd();
}

static void turn(int milliseconds)
{
    angle += milliseconds * 0.04;
    if (angle >= 360)
        angle -= 360;
}

static void display(void)
{
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glLoadIdentity();
    gluLookAt(0, 1.8, 6, 0, 0, 0, 0, 1, 0);
    static const float light[4] = {3, 5, 6, 1};
    glLightfv(GL_LIGHT0, GL_POSITION, light);
    glRotated(angle, 0.2, 1, 0.1);
    draw_cube();

    if (frames) {
        if (--frames == 0) {
            int good = !image || store_picture(image);
            glutSwapBuffers();
            exit(good ? EXIT_SUCCESS : EXIT_FAILURE);
        }
        turn(STEP); /* so that picture number N is the same everywhere */
    }
    glutSwapBuffers();
}

static void next_picture(int value)
{
    (void)value;
    waiting = 0;
    if (!turning || !visible)
        return; /* nothing happens until a key or the window asks for it */
    int now = glutGet(GLUT_ELAPSED_TIME);
    if (!frames)
        turn(now - last_time); /* the speed does not depend on the computer */
    last_time = now;
    glutPostRedisplay();
    waiting = 1;
    glutTimerFunc(frames ? 0 : STEP, next_picture, 0);
}

static void go_on(void)
{
    if (waiting || !turning || !visible)
        return;
    waiting = 1;
    last_time = glutGet(GLUT_ELAPSED_TIME);
    glutTimerFunc(0, next_picture, 0);
}

static void keyboard(unsigned char key, int x, int y)
{
    (void)x;
    (void)y;
    if (key == 27 || key == 'q')
        exit(EXIT_SUCCESS);
    if (key == ' ') {
        turning = !turning;
        go_on();
    }
}

static void window_status(int status)
{
    visible = status != GLUT_HIDDEN && status != GLUT_FULLY_COVERED;
    go_on();
}

static void reshape(int width, int height)
{
    glViewport(0, 0, width, height);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    /* The cube always fits into the smaller side of the window. */
    double wide = (double)width / (height ? height : 1), size = wide < 1 ? 0.45 / (wide > 0 ? wide : 1) : 0.45;
    glFrustum(-size * wide, size * wide, -size, size, 1, 20);
    glMatrixMode(GL_MODELVIEW);
}

int main(int count, char **word)
{
    program = word[0];
    for (int i = 1; i < count; i++) {
        if (strcmp(word[i], "-h") == 0 || strcmp(word[i], "--help") == 0)
            return usage(stdout);
        if (i + 1 == count)
            return usage(stderr);
        if (strcmp(word[i], "--image") == 0) {
            image = word[++i];
        } else if (strcmp(word[i], "--frames") == 0) {
            char *end;
            frames = strtol(word[++i], &end, 10);
            if (*end || frames < 1)
                return usage(stderr);
        } else {
            return usage(stderr);
        }
    }
    if (image && !frames)
        return usage(stderr);

    int nothing = 1;
    char *only_name[] = {word[0], NULL};
    glutInitErrorFunc(no_window);
    glutInitDisplayMode(GLUT_DOUBLE | GLUT_RGB | GLUT_DEPTH);
    glutInitWindowSize(500, 400);
    glutInit(&nothing, only_name);
    glutCreateWindow("Cube");
    glutDisplayFunc(display);
    glutReshapeFunc(reshape);
    glutKeyboardFunc(keyboard);
    glutWindowStatusFunc(window_status);

    glClearColor(0.12f, 0.14f, 0.18f, 1);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glEnable(GL_COLOR_MATERIAL);
    go_on();
    glutMainLoop();
    return EXIT_SUCCESS;
}
