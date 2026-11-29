
#include "director.h"
#include "../../../drivers/display.h"
#include "../../../libs/util/info.h"

#include <stdint.h>

#define PI 3.14159265358979323846f
#define TWO_PI (2.0f * PI)

#define CUBE_SIZE 40.0f
#define MOVE_SPEED 2.0f
#define ROT_SPEED 0.00025f
#define CAMERA_DISTANCE 140.0f

typedef struct {
    float x, y, z;
} Vec3;

typedef struct {
    int x, y;
} Point2D;

static const Vec3 cube_vertices[8] = {
    {-CUBE_SIZE, -CUBE_SIZE, -CUBE_SIZE},
    { CUBE_SIZE, -CUBE_SIZE, -CUBE_SIZE},
    { CUBE_SIZE,  CUBE_SIZE, -CUBE_SIZE},
    {-CUBE_SIZE,  CUBE_SIZE, -CUBE_SIZE},
    {-CUBE_SIZE, -CUBE_SIZE,  CUBE_SIZE},
    { CUBE_SIZE, -CUBE_SIZE,  CUBE_SIZE},
    { CUBE_SIZE,  CUBE_SIZE,  CUBE_SIZE},
    {-CUBE_SIZE,  CUBE_SIZE,  CUBE_SIZE}
};

static const int cube_edges[12][2] = {
    {0, 1}, {1, 2}, {2, 3}, {3, 0},
    {4, 5}, {5, 6}, {6, 7}, {7, 4},
    {0, 4}, {1, 5}, {2, 6}, {3, 7}
};

static float rotation_x = 0.0f;
static float rotation_y = 0.0f;
static float rotation_z = 0.0f;

static float position_x = 160.0f;
static float position_y = 100.0f;

static float fast_sin(float x)
{
    while (x > PI)
        x -= TWO_PI;

    while (x < -PI)
        x += TWO_PI;

    float x2 = x * x;

    return x * (
        1.0f
        - x2 / 6.0f
        + (x2 * x2) / 120.0f
        - (x2 * x2 * x2) / 5040.0f
        + (x2 * x2 * x2 * x2) / 362880.0f
    );
}

static float fast_cos(float x)
{
    return fast_sin(x + PI / 2.0f);
}

static Vec3 rotate_point(Vec3 p)
{
    Vec3 r;

    float cx = fast_cos(rotation_x);
    float sx = fast_sin(rotation_x);

    float cy = fast_cos(rotation_y);
    float sy = fast_sin(rotation_y);

    float cz = fast_cos(rotation_z);
    float sz = fast_sin(rotation_z);

    float y = p.y * cx - p.z * sx;
    float z = p.y * sx + p.z * cx;

    p.y = y;
    p.z = z;

    float x = p.x * cy + p.z * sy;
    z = -p.x * sy + p.z * cy;

    p.x = x;
    p.z = z;

    x = p.x * cz - p.y * sz;
    y = p.x * sz + p.y * cz;

    r.x = x;
    r.y = y;
    r.z = p.z;

    return r;
}

static Point2D project_point(Vec3 p)
{
    Point2D result;

    float depth = CAMERA_DISTANCE + p.z;

    if (depth < 10.0f)
        depth = 10.0f;

    float scale = CAMERA_DISTANCE / depth;

    result.x = (int)(p.x * scale + position_x);
    result.y = (int)(p.y * scale + position_y);

    return result;
}

static void draw_cube(void)
{
    Point2D projected[8];

    for (int i = 0; i < 8; i++) {
        Vec3 rotated = rotate_point(cube_vertices[i]);
        projected[i] = project_point(rotated);
    }

    for (int i = 0; i < 12; i++) {
        int a = cube_edges[i][0];
        int b = cube_edges[i][1];

        uint8_t color;

        if (i < 4)
            color = 11;
        else if (i < 8)
            color = 10;
        else
            color = 14;

        draw_line(
            projected[a].x,
            projected[a].y,
            projected[b].x,
            projected[b].y,
            color
        );
    }
}

bool director_init(ProgramArgs args)
{
    switch_direct();

    rotation_x = 0.3f;
    rotation_y = 0.3f;
    rotation_z = 0.0f;

    position_x = 160.0f;
    position_y = 100.0f;

    draw_rect(0, 0, 320, 200, 0);

    return true;
}

void director_update(void)
{
    draw_rect(0, 0, 320, 200, 0);

    rotation_x += ROT_SPEED;
    rotation_y += ROT_SPEED * 0.8f;
    rotation_z += ROT_SPEED * 0.5f;

    if (rotation_x > TWO_PI) rotation_x -= TWO_PI;
    if (rotation_y > TWO_PI) rotation_y -= TWO_PI;
    if (rotation_z > TWO_PI) rotation_z -= TWO_PI;

    draw_cube();

}

void director_input(KeyEvent ch)
{
    switch (ch.code) {
        case KEY_UP:
            position_y -= MOVE_SPEED;
            break;

        case KEY_DOWN:
            position_y += MOVE_SPEED;
            break;

        case KEY_LEFT:
            position_x -= MOVE_SPEED;
            break;

        case KEY_RIGHT:
            position_x += MOVE_SPEED;
            break;

        case KEY_CHAR:
            if (ch.ch == 'r' || ch.ch == 'R') {
                position_x = 160.0f;
                position_y = 100.0f;

                rotation_x = 0.3f;
                rotation_y = 0.3f;
                rotation_z = 0.0f;
            }
            break;
        /*case KEY_ESCAPE:
            switch_text();
            program_current_kill();
            print("[c]","closed director",0x01,0x0F);*/
        default:
            break;
    }
}
