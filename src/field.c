#include "field.h"

static float ships[FIELD_SHIPS][3];
static int   owners[FIELD_SHIPS];
static int   ship_count = 0, pass = 0;

void field_set_ships(const float pos[][3], const int who[], int n) {
    if (n > FIELD_SHIPS) n = FIELD_SHIPS;
    for (int i = 0; i < n; i++) {
        ships[i][0] = pos[i][0]; ships[i][1] = pos[i][1]; ships[i][2] = pos[i][2];
        owners[i] = who[i];
    }
    ship_count = n;
    pass = 0;
}

int field_ship_count(void) { return ship_count; }
int field_ship_who(int i) { return i >= 0 && i < ship_count ? owners[i] : 0; }

static float d2(float x, float y, float z, const float p[3]) {
    float dx = x - p[0], dy = y - p[1], dz = z - p[2];
    return dx * dx + dy * dy + dz * dz;
}

int field_nearest(float x, float y, float z) {
    int best = 0;
    for (int i = 1; i < ship_count; i++)
        if (d2(x, y, z, ships[i]) < d2(x, y, z, ships[best])) best = i;
    return best;
}

void field_set_pass(int i) { pass = i; }
int  field_pass(void) { return pass; }
int  field_pass_first(void) { return pass == 0; }

int field_far(float x, float y, float z, float fx, float fy, float fz, float radius) {
    float r2 = radius * radius;
    if (ship_count <= 1) {
        float p[3] = { fx, fy, fz };
        return d2(x, y, z, p) > r2;
    }
    for (int i = 0; i < ship_count; i++)
        if (d2(x, y, z, ships[i]) <= r2) return 0;
    return 1;
}
