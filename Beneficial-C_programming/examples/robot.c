#!/bin/sh
#if 0
exec "$(dirname -- "$0")/../c" '-lglut -lGLU -lGL -lm --' "$0" "$@"
#endif
/*
 * A robot walks over a shiny floor. The floor shows its shadow and its mirror image. Both are drawn with the oldest
 * means of OpenGL: the robot is drawn again, once pressed flat onto the floor and once upside down below it.
 * Needs FreeGLUT: apt install freeglut3-dev
 * With the command itself: c 'robot.c -lglut -lGLU -lGL -lm'
 */
#include <GL/freeglut.h>

#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef GL_GENERATE_MIPMAP
#define GL_GENERATE_MIPMAP 0x8191
#endif

enum {
    STEP = 16,  /* milliseconds between two pictures */
    FLOOR = 10, /* half the side of the floor */
    STEPS = 7   /* double steps of the robot in one round */
};

static const char *program;

/* ---- what can be switched ---- */

enum { MOTION, LIGHT, TEXTURE, SHADOW, MIRROR, ROBOT, CUT_SHADOW, CUT_MIRROR, OFFSET, FAR_LIGHT, RATE, SWITCHES };

static struct {
    char key;
    int on;
    const char *text;
} switches[SWITCHES] = {
    {'m', 1, "motion"},
    {'l', 1, "light"},
    {'t', 1, "pattern of the floor"},
    {'s', 1, "shadow"},
    {'i', 1, "mirror image"},
    {'r', 1, "robot"},
    {'1', 1, "shadow only on the floor"},
    {'2', 1, "mirror image only in the floor"},
    {'o', 1, "shift of the shadow against flickering"},
    {'d', 0, "light from a direction instead of a point"},
    {'p', 0, "pictures per second on standard output"},
};

static double view_around = 30, view_height = 25;  /* degrees */
static double light_around = 60, light_height = 11;
static double walked;                              /* seconds since the start of the round */
static int filter;                                 /* 0: nearest, 1: linear, 2: mipmaps */
static int has_stencil, has_offset, has_textures, has_mipmaps;

static int visible = 1, waiting, last_time, dragging = -1, drag_x, drag_y;
static long frames;
static const char *image;

static int usage(FILE *stream)
{
    fprintf(stream,
            "usage: %s [OPTION...]\n"
            "A robot walks over a floor that shows its shadow and its mirror image.\n"
            "\n"
            "  --filter KIND    of the pattern: nearest, linear or mipmap (the smoothest)\n"
            "  --keys TEXT      presses these keys at the start\n"
            "  --frames NUMBER  ends after this many pictures\n"
            "  --image FILE     with --frames: stores the last picture in the format PPM\n"
            "  --info           prints what this OpenGL can do, and ends\n"
            "\n"
            "Left button, arrow keys, [ ] ( ): turn the view\n"
            "Middle button, < > + -:           move the light around the floor, up and down\n"
            "Right button:                     menu\n"
            "Esc, q:                           end\n"
            "Keys that switch something on or off:\n",
            program);
    for (int i = 0; i < SWITCHES; i++)
        fprintf(stream, "  %c  %s (%s)\n", switches[i].key, switches[i].text, switches[i].on ? "on" : "off");
    fputs("Any other key draws the picture again.\n", stream);
    return stream == stdout ? EXIT_SUCCESS : EXIT_FAILURE;
}

static void no_window(const char *format, va_list values)
{
    fprintf(stderr, "%s: cannot open a window: ", program);
    vfprintf(stderr, format, values);
    fputc('\n', stderr);
    exit(EXIT_FAILURE);
}

static double limited(double value, double lowest, double highest)
{
    return value < lowest ? lowest : value > highest ? highest : value;
}

/* ---- the robot, made of boxes, balls and cylinders ---- */

static void box(double x, double y, double z, double width, double height, double depth)
{
    glPushMatrix();
    glTranslated(x, y, z);
    glScaled(width, height, depth);
    glutSolidCube(1);
    glPopMatrix();
}

static void ball(double x, double y, double z, double radius)
{
    glPushMatrix();
    glTranslated(x, y, z);
    glutSolidSphere(radius, 20, 14);
    glPopMatrix();
}

/* The shadow has one colour of its own. */
static void colour(int real, float red, float green, float blue)
{
    if (real)
        glColor3f(red, green, blue);
}

static void draw_limb(int real, double x, double y, double length, double swing, int foot)
{
    glPushMatrix();
    glTranslated(x, y, 0);
    glRotated(swing, 1, 0, 0);
    colour(real, 0.55f, 0.58f, 0.62f);
    box(0, -length / 2, 0, 0.28, length, 0.28);
    colour(real, 0.92f, 0.62f, 0.12f);
    if (foot)
        box(0, -length + 0.12, 0.15, 0.5, 0.24, 0.8);
    else
        ball(0, -length, 0, 0.24);
    glPopMatrix();
}

static void draw_robot(int real)
{
    double step = walked * 6.283185307179586 * STEPS / 9, swing = 32 * sin(step), lift = 0.1 * fabs(cos(step));
    glPushMatrix();
    glRotated(-walked * 360 / 9, 0, 1, 0); /* on a circle with a radius of 4.5 */
    glTranslated(4.5, lift + 0.02, 0);
    draw_limb(real, -0.45, 1.5, 1.5, swing, 1);
    draw_limb(real, 0.45, 1.5, 1.5, -swing, 1);
    draw_limb(real, -1.1, 3.1, 1.3, -swing, 0);
    draw_limb(real, 1.1, 3.1, 1.3, swing, 0);
    colour(real, 0.20f, 0.50f, 0.52f);
    box(0, 2.4, 0, 1.8, 1.8, 1.1);
    colour(real, 0.92f, 0.62f, 0.12f);
    ball(0, 2.6, 0.5, 0.25);
    colour(real, 0.70f, 0.74f, 0.78f);
    ball(0, 3.9, 0, 0.75);
    colour(real, 0.10f, 0.12f, 0.15f);
    ball(-0.28, 4.0, 0.62, 0.15);
    ball(0.28, 4.0, 0.62, 0.15);
    colour(real, 0.55f, 0.58f, 0.62f);
    box(0, 4.85, 0, 0.07, 0.6, 0.07);
    colour(real, 0.80f, 0.20f, 0.22f);
    ball(0, 5.2, 0, 0.15);
    glPopMatrix();
}

/* ---- the floor ---- */

/* Rings and spokes that are bent by a wave */
static void make_pattern(void)
{
    enum { SIZE = 256 };
    static unsigned char pattern[SIZE][SIZE][3];
    for (int y = 0; y < SIZE; y++)
        for (int x = 0; x < SIZE; x++) {
            double u = (x + 0.5) / SIZE * 2 - 1, v = (y + 0.5) / SIZE * 2 - 1;
            double distance = sqrt(u * u + v * v), direction = atan2(v, u);
            int ring = (int)floor(distance * 9 + 0.35 * sin(direction * 8));
            int spoke = (int)floor((direction / 6.283185307179586 + 1) * 24 + 0.02);
            int bright = (ring + spoke) % 2;
            pattern[y][x][0] = (unsigned char)(bright ? 214 : 84);
            pattern[y][x][1] = (unsigned char)(bright ? 205 : 98 + 3 * ring);
            pattern[y][x][2] = (unsigned char)(bright ? 186 : 122);
        }
    static const GLint smaller[] = {GL_NEAREST, GL_LINEAR, GL_LINEAR_MIPMAP_LINEAR};
    int kind = filter == 2 && !has_mipmaps ? 1 : filter;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, kind ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, smaller[kind]);
    if (kind == 2)
        glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, SIZE, SIZE, 0, GL_RGB, GL_UNSIGNED_BYTE, pattern);
}

static void draw_floor(double strength)
{
    enum { PARTS = 20 }; /* light is computed at the corners, so the floor has many */
    if (switches[TEXTURE].on)
        glEnable(GL_TEXTURE_2D);
    glColor4d(switches[TEXTURE].on ? 1 : 0.6, switches[TEXTURE].on ? 1 : 0.65, switches[TEXTURE].on ? 1 : 0.7, strength);
    glNormal3f(0, 1, 0);
    for (int row = 0; row < PARTS; row++) {
        glBegin(GL_QUAD_STRIP);
        for (int column = 0; column <= PARTS; column++)
            for (int next = 0; next < 2; next++) {
                double u = (double)column / PARTS, v = (double)(row + next) / PARTS;
                glTexCoord2d(u, v);
                glVertex3d((2 * u - 1) * FLOOR, 0, (2 * v - 1) * FLOOR);
            }
        glEnd();
    }
    glDisable(GL_TEXTURE_2D);
}

/* ---- shadow and mirror image ---- */

/*
 * Presses everything onto the plane y = 0, away from the light. The point (x, y, z) moves along the line from the light
 * (a, b, c, w) to the place where this line meets the plane.
 */
static void press_flat(const float light[4])
{
    const double a = light[0], b = light[1], c = light[2], w = light[3];
    const double matrix[16] = {b, 0, 0, 0, -a, 0, -c, -w, 0, 0, b, 0, 0, 0, 0, b}; /* column after column */
    glMultMatrixd(matrix);
}

static void draw_shadow(const float light[4])
{
    int cut = switches[CUT_SHADOW].on && has_stencil;
    if (cut) {
        /* Only where the floor is, and only once: where parts overlap, the shadow must not become darker. */
        glEnable(GL_STENCIL_TEST);
        glStencilFunc(GL_EQUAL, 1, 0xff);
        glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
    }
    if (switches[OFFSET].on && has_offset) {
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(-2, -2);
    }
    glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE); /* pressed flat, a body can show its inside */
    glEnable(GL_BLEND);
    glDepthMask(GL_FALSE);
    glColor4d(0, 0, 0, 0.5);
    glPushMatrix();
    press_flat(light);
    draw_robot(0);
    glPopMatrix();
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDisable(GL_STENCIL_TEST);
}

static void draw_mirror_image(const float light[4])
{
    int cut = switches[CUT_MIRROR].on && has_stencil;
    if (cut) {
        /* First the floor marks its place without being seen. */
        glEnable(GL_STENCIL_TEST);
        glStencilFunc(GL_ALWAYS, 1, 0xff);
        glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glDepthMask(GL_FALSE);
        draw_floor(1);
        glDepthMask(GL_TRUE);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glStencilFunc(GL_EQUAL, 1, 0xff);
        glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    }
    glPushMatrix();
    glScaled(1, -1, 1);
    glLightfv(GL_LIGHT0, GL_POSITION, light); /* the light is mirrored, too */
    glFrontFace(GL_CW);
    draw_robot(1);
    glFrontFace(GL_CCW);
    glPopMatrix();
    glLightfv(GL_LIGHT0, GL_POSITION, light);
    glDisable(GL_STENCIL_TEST);
}

/* ---- the picture ---- */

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
        for (int y = height - 1; y >= 0; y--)
            fwrite(pixels + line * (size_t)y, 1, line, file);
        good = !ferror(file);
        good &= fclose(file) == 0;
    }
    if (!good)
        fprintf(stderr, "%s: cannot write %s: %s\n", program, path, strerror(errno));
    free(pixels);
    return good;
}

static void count_pictures(void)
{
    static int start, pictures;
    int now = glutGet(GLUT_ELAPSED_TIME);
    if (!switches[RATE].on) {
        pictures = 0;
        return;
    }
    if (pictures++ == 0) {
        start = now;
    } else if (now - start >= 1000) {
        printf("%.1f pictures per second\n", (pictures - 1) * 1000.0 / (now - start));
        fflush(stdout);
        pictures = 0;
    }
}

static void walk(int milliseconds)
{
    /* A round takes 9 seconds. After it the legs are at the start again, too. */
    if (switches[MOTION].on)
        walked = fmod(walked + milliseconds / 1000.0, 9);
}

static void display(void)
{
    double around = light_around * 3.141592653589793 / 180;
    /* A light of the second kind is infinitely far away, only its direction counts. */
    const float light[4] = {(float)(9 * cos(around)), (float)light_height, (float)(9 * sin(around)), switches[FAR_LIGHT].on ? 0 : 1};

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | (has_stencil ? GL_STENCIL_BUFFER_BIT : 0));
    glLoadIdentity();
    glTranslated(0, -1.2, -24);
    glRotated(view_height, 1, 0, 0);
    glRotated(view_around, 0, 1, 0);
    glLightfv(GL_LIGHT0, GL_POSITION, light);
    if (switches[LIGHT].on)
        glEnable(GL_LIGHTING);

    int mirror = switches[MIRROR].on && switches[ROBOT].on;
    if (mirror)
        draw_mirror_image(light);
    if (has_stencil) { /* the shadow needs to know where the floor is */
        glEnable(GL_STENCIL_TEST);
        glStencilFunc(GL_ALWAYS, 1, 0xff);
        glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    }
    if (mirror)
        glEnable(GL_BLEND);
    draw_floor(mirror ? 0.72 : 1);
    glDisable(GL_BLEND);
    glDisable(GL_STENCIL_TEST);
    if (switches[SHADOW].on && switches[ROBOT].on)
        draw_shadow(light);
    if (switches[LIGHT].on)
        glEnable(GL_LIGHTING);
    if (switches[ROBOT].on)
        draw_robot(1);
    glDisable(GL_LIGHTING);

    /* The light itself: a ball, or a line in its direction */
    glColor3f(1, 0.95f, 0.6f);
    if (switches[FAR_LIGHT].on) {
        glBegin(GL_LINES);
        glVertex3fv(light);
        glVertex3f(light[0] * 0.8f, light[1] * 0.8f, light[2] * 0.8f);
        glEnd();
    } else {
        ball(light[0], light[1], light[2], 0.25);
    }
    count_pictures();

    if (frames) {
        if (--frames == 0) {
            int good = !image || store_picture(image);
            glutSwapBuffers();
            exit(good ? EXIT_SUCCESS : EXIT_FAILURE);
        }
        walk(STEP); /* so that picture number N is the same everywhere */
    }
    glutSwapBuffers();
}

/* ---- time: nothing is done while the window is hidden or nothing moves ---- */

static int is_moving(void)
{
    return visible && (switches[MOTION].on || frames);
}

static void next_picture(int value)
{
    (void)value;
    waiting = 0;
    if (!is_moving())
        return;
    int now = glutGet(GLUT_ELAPSED_TIME);
    if (!frames)
        walk(now - last_time);
    last_time = now;
    glutPostRedisplay();
    waiting = 1;
    glutTimerFunc(frames ? 0 : STEP, next_picture, 0);
}

static void go_on(void)
{
    if (waiting || !is_moving())
        return;
    waiting = 1;
    last_time = glutGet(GLUT_ELAPSED_TIME);
    glutTimerFunc(0, next_picture, 0);
}

static void window_status(int status)
{
    visible = status != GLUT_HIDDEN && status != GLUT_FULLY_COVERED;
    go_on();
}

/* ---- keys, mouse, menu ---- */

static void turn_view(double around, double height)
{
    view_around = fmod(view_around + around, 360);
    view_height = limited(view_height + height, 4, 88); /* never from below */
    glutPostRedisplay();
}

static void move_light(double around, double height)
{
    light_around = fmod(light_around + around, 360);
    light_height = limited(light_height + height, 7, 25); /* always higher than the robot */
    glutPostRedisplay();
}

static void press(unsigned char key)
{
    if (key == 27 || key == 'q')
        exit(EXIT_SUCCESS);
    for (int i = 0; i < SWITCHES; i++)
        if (key == switches[i].key)
            switches[i].on = !switches[i].on;
    if (key == '<' || key == '>')
        move_light(key == '<' ? -5 : 5, 0);
    if (key == '[' || key == ']')
        turn_view(key == '[' ? -5 : 5, 0);
    if (key == '(' || key == ')')
        turn_view(0, key == ')' ? 3 : -3);
    if (key == '+' || key == '-')
        move_light(0, key == '+' ? 0.5 : -0.5);
    go_on();
    glutPostRedisplay();
}

static void keyboard(unsigned char key, int x, int y)
{
    (void)x;
    (void)y;
    press(key);
}

static void special(int key, int x, int y)
{
    (void)x;
    (void)y;
    turn_view(key == GLUT_KEY_LEFT ? -5 : key == GLUT_KEY_RIGHT ? 5 : 0, key == GLUT_KEY_UP ? 3 : key == GLUT_KEY_DOWN ? -3 : 0);
}

static void choose(int key)
{
    press((unsigned char)key);
}

static void mouse(int button, int state, int x, int y)
{
    dragging = state == GLUT_DOWN ? button : -1;
    drag_x = x;
    drag_y = y;
}

static void drag(int x, int y)
{
    if (dragging == GLUT_LEFT_BUTTON)
        turn_view((x - drag_x) * 0.5, (y - drag_y) * 0.5);
    else if (dragging == GLUT_MIDDLE_BUTTON)
        move_light((x - drag_x) * 0.5, (drag_y - y) * 0.05);
    drag_x = x;
    drag_y = y;
}

static void reshape(int width, int height)
{
    glViewport(0, 0, width, height);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    gluPerspective(45, (double)width / (height ? height : 1), 1, 60);
    glMatrixMode(GL_MODELVIEW);
}

/* ---- start ---- */

/* Is this version, for example "3.0 Mesa", at least major.minor? */
static int is_version(const char *text, int major, int minor)
{
    int first = 0, second = 0;
    if (!text || sscanf(text, "%d.%d", &first, &second) != 2)
        return 0;
    return first != major ? first > major : second >= minor;
}

static void examine_opengl(int print)
{
    const char *version = (const char *)glGetString(GL_VERSION);
    int bits = glutGet(GLUT_WINDOW_STENCIL_SIZE);
    has_textures = has_offset = is_version(version, 1, 1);
    has_mipmaps = is_version(version, 1, 4);
    has_stencil = bits > 0;
    if (print) {
        printf("OpenGL %s\npolygon offset: %s\nmipmaps: %s\nstencil bits: %d\n", version ? version : "unknown",
               has_offset ? "yes" : "no", has_mipmaps ? "yes" : "no", bits);
        exit(fflush(stdout) == 0 ? EXIT_SUCCESS : EXIT_FAILURE);
    }
    if (!has_stencil) {
        fprintf(stderr, "%s: there is no stencil buffer, so shadow and mirror image are switched off\n", program);
        switches[SHADOW].on = switches[MIRROR].on = 0;
    }
    if (!has_offset)
        fprintf(stderr, "%s: this OpenGL is older than 1.1, the shadow may flicker\n", program);
}

int main(int count, char **word)
{
    const char *keys = "";
    int print = 0;
    program = word[0];
    for (int i = 1; i < count; i++) {
        const char *value = i + 1 < count ? word[i + 1] : NULL;
        if (strcmp(word[i], "-h") == 0 || strcmp(word[i], "--help") == 0) {
            return usage(stdout);
        } else if (strcmp(word[i], "--info") == 0) {
            print = 1;
            continue;
        } else if (value && strcmp(word[i], "--keys") == 0) {
            keys = value;
        } else if (value && strcmp(word[i], "--image") == 0) {
            image = value;
        } else if (value && strcmp(word[i], "--frames") == 0) {
            char *end;
            frames = strtol(value, &end, 10);
            if (*end || frames < 1)
                return usage(stderr);
        } else if (value && strcmp(word[i], "--filter") == 0) {
            static const char *const kinds[] = {"nearest", "linear", "mipmap"};
            for (filter = 0; filter < 3 && strcmp(value, kinds[filter]) != 0; filter++)
                ;
            if (filter == 3)
                return usage(stderr);
        } else {
            return usage(stderr);
        }
        i++;
    }
    if (image && !frames)
        return usage(stderr);

    int nothing = 1;
    char *only_name[] = {word[0], NULL};
    glutInitErrorFunc(no_window);
    glutInitWindowSize(700, 500);
    glutInit(&nothing, only_name);
    glutInitDisplayMode(GLUT_DOUBLE | GLUT_RGB | GLUT_DEPTH | GLUT_STENCIL);
    if (!glutGet(GLUT_DISPLAY_MODE_POSSIBLE))
        glutInitDisplayMode(GLUT_DOUBLE | GLUT_RGB | GLUT_DEPTH);
    glutCreateWindow("Robot");
    examine_opengl(print);

    glutDisplayFunc(display);
    glutReshapeFunc(reshape);
    glutKeyboardFunc(keyboard);
    glutSpecialFunc(special);
    glutMouseFunc(mouse);
    glutMotionFunc(drag);
    glutWindowStatusFunc(window_status);
    glutCreateMenu(choose);
    for (int i = 0; i < SWITCHES; i++) {
        char text[100];
        snprintf(text, sizeof text, "[%c] %s", switches[i].key, switches[i].text);
        glutAddMenuEntry(text, switches[i].key);
    }
    glutAddMenuEntry("[q] end", 'q');
    glutAttachMenu(GLUT_RIGHT_BUTTON);

    glClearColor(0.10f, 0.12f, 0.16f, 1);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glEnable(GL_LIGHT0);
    glEnable(GL_NORMALIZE);
    glEnable(GL_COLOR_MATERIAL);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (has_textures)
        make_pattern();
    else
        switches[TEXTURE].on = 0;
    for (; *keys; keys++)
        press((unsigned char)*keys);
    go_on();
    glutMainLoop();
    return EXIT_SUCCESS;
}
