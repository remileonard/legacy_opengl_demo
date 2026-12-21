/*
 * lgrplay - plays back a recorded DIS exercise: a file of the MaK data
 * logger (.lgr), as the Stealth of the MaK demo shows it over the
 * Monterey database, on the Performer layer (src/porting/performer).
 *
 *   lgrplay [-d datadir] [-t terrain.flt] [-s speed] [-p period] [-l] file.lgr
 *
 *   -d datadir   the folder of Monterey, viewpoint and EffectsTextures
 *                (default: data)
 *   -t terrain   the terrain, in datadir/Monterey/Monterey (default:
 *                N36_45_0W121_30_0.flt; N36_45_0W121_30_0.impact.flt is
 *                smaller)
 *   -s speed     the speed of the playback (default 1)
 *   -p period    the period of the smoothing of the entities, in seconds
 *                (default 1, as the MaK demo; 0: no smoothing)
 *   -l           play the file again at its end
 *
 * Keys: Space pause, + and - speed, R restart, L loop, S smoothing, Esc
 * quit.
 *
 * The file: records of a header (the length of the previous record, the
 * length of the PDU, 0, the time in seconds as a double), then the PDU,
 * all big-endian. The PDUs:
 *   - Entity State (1): an entity moves; its position is geocentric, its
 *     orientation the Euler angles of DIS from the geocentric axes; the
 *     other positions come from its dead reckoning;
 *   - Fire (2), Detonation (3): the effects, with the textures of
 *     datadir/EffectsTextures;
 *   - 202, a PDU of MaK: the commands of the camera of the Stealth.
 * The geocentric positions go to the terrain: WGS 84 latitude and
 * longitude, then UTM about the origin of the terrain (its header).
 */
#include <GL/freeglut.h>

#include <Performer/pf.h>
#include <Performer/pfdu.h>
#include <Performer/pfutil.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* --- the file ---------------------------------------------------------- */

typedef struct {
    double t;
    const unsigned char *pdu;
    int len;
} Record;

static unsigned char *file_data;
static Record *records;
static int nrecords;

static unsigned int u16(const unsigned char *p) { return (p[0] << 8) | p[1]; }
static unsigned long u32(const unsigned char *p)
{
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) | ((unsigned long)p[2] << 8) | p[3];
}
static float f32(const unsigned char *p)
{
    unsigned long v = u32(p);
    float f;
    unsigned int w = (unsigned int)v;
    memcpy(&f, &w, 4);
    return f;
}
static double f64(const unsigned char *p)
{
    unsigned char b[8];
    double d;
    int i;
    for (i = 0; i < 8; i++)
        b[i] = p[7 - i];
    memcpy(&d, b, 8);
    return d;
}

/* the records of the file; 0 if it cannot be read */
static int read_lgr(const char *path)
{
    FILE *fp = fopen(path, "rb");
    long size, p = 0;
    if (!fp)
        return 0;
    fseek(fp, 0, SEEK_END);
    size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    file_data = (unsigned char *)malloc(size > 0 ? size : 1);
    if (fread(file_data, 1, size, fp) != (size_t)size) {
        fclose(fp);
        return 0;
    }
    fclose(fp);
    records = (Record *)malloc(sizeof(Record) * (size / 32 + 1));
    while (p + 20 <= size) {
        long len = (long)u32(file_data + p + 4);
        if (len < 12 || p + 20 + len > size)
            break;
        records[nrecords].t = f64(file_data + p + 12);
        records[nrecords].pdu = file_data + p + 20;
        records[nrecords].len = (int)len;
        nrecords++;
        p += 20 + len;
    }
    return nrecords > 0;
}

/* --- the coordinates ----------------------------------------------------- */

#define WGS_A 6378137.0
#define WGS_F (1.0 / 298.257223563)
#define WGS_E2 (WGS_F * (2.0 - WGS_F))

static double origin_x, origin_y; /* the UTM of the origin of the terrain */
static double central_meridian;   /* of its UTM zone, radians */

/* latitude, longitude (radians) and height of a geocentric point */
static void ecef_to_lla(const double *p, double *lat, double *lon, double *h)
{
    double r = sqrt(p[0] * p[0] + p[1] * p[1]);
    double n, la = atan2(p[2], r * (1.0 - WGS_E2));
    int i;
    for (i = 0; i < 6; i++) {
        n = WGS_A / sqrt(1.0 - WGS_E2 * sin(la) * sin(la));
        *h = r / cos(la) - n;
        la = atan2(p[2], r * (1.0 - WGS_E2 * n / (n + *h)));
    }
    n = WGS_A / sqrt(1.0 - WGS_E2 * sin(la) * sin(la));
    *h = r / cos(la) - n;
    *lat = la;
    *lon = atan2(p[1], p[0]);
}

/* UTM (transverse Mercator, k0 0.9996) about the central meridian */
static void utm(double lat, double lon, double *x, double *y)
{
    double e2 = WGS_E2, ep2 = e2 / (1.0 - e2), k0 = 0.9996;
    double s = sin(lat), c = cos(lat), t = tan(lat);
    double n = WGS_A / sqrt(1.0 - e2 * s * s), tt = t * t, cc = ep2 * c * c;
    double a = c * (lon - central_meridian);
    double m = WGS_A * ((1 - e2 / 4 - 3 * e2 * e2 / 64 - 5 * e2 * e2 * e2 / 256) * lat -
                        (3 * e2 / 8 + 3 * e2 * e2 / 32 + 45 * e2 * e2 * e2 / 1024) * sin(2 * lat) +
                        (15 * e2 * e2 / 256 + 45 * e2 * e2 * e2 / 1024) * sin(4 * lat) -
                        (35 * e2 * e2 * e2 / 3072) * sin(6 * lat));
    *x = k0 * n * (a + (1 - tt + cc) * a * a * a / 6 + (5 - 18 * tt + tt * tt + 72 * cc - 58 * ep2) * pow(a, 5) / 120) + 500000.0;
    *y = k0 * (m + n * t * (a * a / 2 + (5 - tt + 9 * cc + 4 * cc * cc) * pow(a, 4) / 24 +
                            (61 - 58 * tt + tt * tt + 600 * cc - 330 * ep2) * pow(a, 6) / 720));
}

/* the origin of the terrain from its OpenFlight header: the projection
 * (4: UTM) and the latitude and longitude of the origin */
static int terrain_origin(const char *path)
{
    unsigned char h[260];
    FILE *fp = fopen(path, "rb");
    double lat, lon;
    int zone;
    if (!fp)
        return 0;
    if (fread(h, 1, sizeof(h), fp) != sizeof(h)) {
        fclose(fp);
        return 0;
    }
    fclose(fp);
    if (u16(h) != 1 || u16(h + 2) < 236 || u32(h + 92) != 4) {
        fprintf(stderr, "lgrplay: %s: not a terrain in UTM\n", path);
        return 0;
    }
    lat = f64(h + 220) * M_PI / 180.0;
    lon = f64(h + 228) * M_PI / 180.0;
    zone = (int)floor((lon * 180.0 / M_PI + 180.0) / 6.0);
    central_meridian = (zone * 6 - 177) * M_PI / 180.0;
    utm(lat, lon, &origin_x, &origin_y);
    return 1;
}

/* a geocentric point in the terrain (x east, y north, z the height). The
 * points stay in double: at 140 km from the origin, a float has steps of
 * 1.6 cm, and the cockpit shakes about the eye. The scene is drawn about
 * the eye (see place_scene). */
static void to_terrain(const double *p, double *out)
{
    double lat, lon, h, x, y;
    ecef_to_lla(p, &lat, &lon, &h);
    utm(lat, lon, &x, &y);
    out[0] = x - origin_x;
    out[1] = y - origin_y;
    out[2] = h;
}

/* a geocentric direction at a point in the axes of the terrain: east,
 * north, up, turned by the convergence of the UTM grid */
static void dir_to_terrain(const double *p, const double *d, pfVec3 out)
{
    double lat, lon, h, e, n, u, g;
    ecef_to_lla(p, &lat, &lon, &h);
    e = -sin(lon) * d[0] + cos(lon) * d[1];
    n = -sin(lat) * cos(lon) * d[0] - sin(lat) * sin(lon) * d[1] + cos(lat) * d[2];
    u = cos(lat) * cos(lon) * d[0] + cos(lat) * sin(lon) * d[1] + sin(lat) * d[2];
    g = atan(tan(lon - central_meridian) * sin(lat));
    out[0] = (float)(e * cos(g) - n * sin(g));
    out[1] = (float)(e * sin(g) + n * cos(g));
    out[2] = (float)u;
}

/* --- the models ---------------------------------------------------------- */

/* the models of the entity types, as the model-map of the MaK demo: -1
 * matches any value */
typedef struct {
    int type[7];
    const char *dirs;  /* in datadir, separated by ':' */
    const char *file;
    int has_eye;
    float eye[3];      /* the eye of the pilot: forward, right, down */
    pfNode *node;
    int tried;
} ModelMap;

/* The eye of the pilot of smart_hog: 0.8 m behind the instrument panel
 * (Y 5.82), under the top of the canopy (Z 1.56) and above the glare
 * shield (Z 1.38). The offset of the recording (3.47, 0, -1.47) puts the
 * eye behind the canopy, out of it. */
static ModelMap model_map[] = {
    { { 2, -1, -1, -1, -1, -1, -1 }, "viewpoint/Patriot", "patriot.flt", 0, { 0, 0, 0 }, NULL, 0 },
    { { 1, 1, 222, 1, 1, -1, -1 }, "viewpoint/t72_l3", "t72lv3.flt", 0, { 0, 0, 0 }, NULL, 0 },
    { { 1, 1, 222, 4, 19, -1, -1 }, "Monterey/Moving_models:Monterey/Textures", "sa6.flt", 0, { 0, 0, 0 }, NULL, 0 },
    { { 1, 1, 222, 8, 10, -1, -1 }, "Monterey/Moving_models:Monterey/Textures", "sa6_radar.flt", 0, { 0, 0, 0 }, NULL, 0 },
    { { 1, 2, 225, -1, -1, -1, -1 },
      "Monterey/Moving_models:Monterey/Textures:Monterey/Textures/detail",
      "smart_hog.flt",
      1,
      { 5.1f, 0.0f, -1.18f },
      NULL,
      0 },
};
#define NMODELS (int)(sizeof(model_map) / sizeof(model_map[0]))

static char datadir[1024] = "data";

/* the search path of a list of folders of datadir */
static void set_path(const char *dirs)
{
    char path[4096], one[1024];
    const char *p = dirs;
    path[0] = '\0';
    while (*p) {
        const char *e = strchr(p, ':');
        int n = e ? (int)(e - p) : (int)strlen(p);
        if (n > (int)sizeof(one) - 1)
            n = (int)sizeof(one) - 1;
        memcpy(one, p, n);
        one[n] = '\0';
        if (path[0])
            strcat(path, ":");
        sprintf(path + strlen(path), "%s/%s", datadir, one);
        p = e ? e + 1 : p + n;
    }
    pfFilePath(path);
}

/* the map of an entity type; NULL if none */
static ModelMap *map_of(const int *type)
{
    int i, k;
    for (i = 0; i < NMODELS; i++) {
        for (k = 0; k < 7; k++)
            if (model_map[i].type[k] >= 0 && model_map[i].type[k] != type[k])
                break;
        if (k == 7)
            return &model_map[i];
    }
    return NULL;
}

/* the model of an entity type, loaded the first time; NULL if none */
static pfNode *model_of(const int *type)
{
    int i, k;
    for (i = 0; i < NMODELS; i++) {
        ModelMap *m = &model_map[i];
        for (k = 0; k < 7; k++)
            if (m->type[k] >= 0 && m->type[k] != type[k])
                break;
        if (k < 7)
            continue;
        if (!m->tried) {
            char file[2048];
            m->tried = 1;
            set_path(m->dirs);
            sprintf(file, "%s/%.*s/%s", datadir, (int)strcspn(m->dirs, ":"), m->dirs, m->file);
            m->node = pfdLoadFile(file);
            if (!m->node)
                fprintf(stderr, "lgrplay: model %s not loaded\n", file);
        }
        return m->node;
    }
    return NULL;
}

/* --- the entities -------------------------------------------------------- */

#define MAX_ENTITIES 128
#define ENTITY_TIMEOUT 12.0     /* s without an update: the entity is gone */

typedef struct {
    int site, app, id;
    int type[7];
    char marking[12];
    double t;                   /* of the last update */
    double pos[3];              /* geocentric */
    float vel[3], acc[3];       /* geocentric */
    float euler[3];             /* psi, theta, phi from the geocentric axes */
    float spin[3];              /* angular velocity, body axes */
    unsigned long appearance;
    int dr;                     /* the algorithm of the dead reckoning */
    pfDCS *dcs;
    int shown;
    double next_smoke;          /* the next puff of its smoke */
    double trail[3];            /* the last puff of the trail of a munition */
    int has_trail;
    /* the smoothing: from the place shown when an update comes to the dead
     * reckoning of the update, in one period. The position: two halves of
     * the period at a constant acceleration; the axes: the turn between
     * the axes shown and the new axes, undone at a constant rate. */
    int smooth;
    double sm_t0;
    double sm_p0[3], sm_v0[3], sm_a1[3];
    double sm_pm[3], sm_vm[3], sm_a2[3];
    double sm_axis[3], sm_angle;
    /* this frame, in the terrain */
    double at[3];
    pfVec3 fwd, right, up;
} Entity;

static Entity entities[MAX_ENTITIES];
static int nentities;
static pfGroup *entity_group;
static pfDCS *land_dcs;
static double eye[3];  /* in the terrain */
static double smooth_period = 1.0;  /* s; 0: no smoothing */
static int smoothing = 1;

static Entity *find_entity(int site, int app, int id)
{
    int i;
    for (i = 0; i < nentities; i++)
        if (entities[i].site == site && entities[i].app == app && entities[i].id == id)
            return &entities[i];
    return NULL;
}

/* the axes of the body (forward, right, down) from the Euler angles of
 * DIS: psi about Z, theta about the new Y, phi about the new X */
static void body_axes(const float *e, double *x, double *y, double *z)
{
    double cp = cos(e[0]), sp = sin(e[0]), ct = cos(e[1]), st = sin(e[1]), cf = cos(e[2]), sf = sin(e[2]);
    x[0] = ct * cp;
    x[1] = ct * sp;
    x[2] = -st;
    y[0] = sf * st * cp - cf * sp;
    y[1] = sf * st * sp + cf * cp;
    y[2] = sf * ct;
    z[0] = cf * st * cp + sf * sp;
    z[1] = cf * st * sp - sf * cp;
    z[2] = cf * ct;
}

/* v turned about the unit axis k by the angle a (Rodrigues) */
static void rotate(double *v, const double *k, double a)
{
    double c = cos(a), s = sin(a), d = k[0] * v[0] + k[1] * v[1] + k[2] * v[2];
    double x[3];
    x[0] = v[0] * c + (k[1] * v[2] - k[2] * v[1]) * s + k[0] * d * (1 - c);
    x[1] = v[1] * c + (k[2] * v[0] - k[0] * v[2]) * s + k[1] * d * (1 - c);
    x[2] = v[2] * c + (k[0] * v[1] - k[1] * v[0]) * s + k[2] * d * (1 - c);
    v[0] = x[0];
    v[1] = x[1];
    v[2] = x[2];
}

/* the acceleration of the dead reckoning (algorithms 4, 5) */
static double dr_acc(const Entity *e, int k) { return e->dr == 4 || e->dr == 5 ? e->acc[k] : 0.0; }

/* the place of the entity at the time t, from the dead reckoning of its
 * last update: the position and the velocity with the acceleration, the
 * axes with the angular velocity (algorithms 3, 4: rotating; 2, 5: fixed) */
static void dead_reckon(const Entity *e, double t, double *p, double *v, double *x, double *y, double *z)
{
    double dt = t - e->t, w[3], wl;
    int k;
    if (dt < 0)
        dt = 0;
    for (k = 0; k < 3; k++) {
        p[k] = e->pos[k];
        v[k] = 0;
        if (e->dr >= 2) {
            p[k] += e->vel[k] * dt + 0.5 * dr_acc(e, k) * dt * dt;
            v[k] = e->vel[k] + dr_acc(e, k) * dt;
        }
    }
    body_axes(e->euler, x, y, z);
    if (e->dr == 3 || e->dr == 4) {
        for (k = 0; k < 3; k++)
            w[k] = e->spin[0] * x[k] + e->spin[1] * y[k] + e->spin[2] * z[k];
        wl = sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
        if (wl > 1e-9) {
            for (k = 0; k < 3; k++)
                w[k] /= wl;
            rotate(x, w, wl * dt);
            rotate(y, w, wl * dt);
            rotate(z, w, wl * dt);
        }
    }
}

/* the place shown at the time t: the dead reckoning, or the smoothing to
 * it during the period after an update */
static void shown_place(const Entity *e, double t, double *p, double *v, double *x, double *y, double *z)
{
    double s = t - e->sm_t0, h = 0.5 * smooth_period;
    int k;
    dead_reckon(e, t, p, v, x, y, z);
    if (!e->smooth || s < 0 || s >= smooth_period)
        return;
    for (k = 0; k < 3; k++) {
        if (s <= h) {
            p[k] = e->sm_p0[k] + e->sm_v0[k] * s + 0.5 * e->sm_a1[k] * s * s;
            v[k] = e->sm_v0[k] + e->sm_a1[k] * s;
        } else {
            p[k] = e->sm_pm[k] + e->sm_vm[k] * (s - h) + 0.5 * e->sm_a2[k] * (s - h) * (s - h);
            v[k] = e->sm_vm[k] + e->sm_a2[k] * (s - h);
        }
    }
    if (e->sm_angle > 0) {
        double a = e->sm_angle * (1.0 - s / smooth_period);
        rotate(x, e->sm_axis, a);
        rotate(y, e->sm_axis, a);
        rotate(z, e->sm_axis, a);
    }
}

/* a new update at the time t: the smoothing goes from the place shown
 * (p0, v0, the axes a0) to the dead reckoning of the update. The first
 * half of the period has the acceleration a1, the second a2: the position
 * and the velocity reach those of the dead reckoning at the end. */
static void start_smoothing(Entity *e, double t, const double *p0, const double *v0, double a0[3][3])
{
    double T = smooth_period, h = 0.5 * T, pn[3], vn[3], an[3][3], m[3][3], sk[3], l;
    int i, j, k;
    dead_reckon(e, t, pn, vn, an[0], an[1], an[2]);
    for (k = 0; k < 3; k++) {
        double dv = vn[k] - v0[k];
        e->sm_p0[k] = p0[k];
        e->sm_v0[k] = v0[k];
        e->sm_a1[k] = dr_acc(e, k) + 4.0 * (pn[k] - p0[k]) / (T * T) + 3.0 * dv / T;
        e->sm_a2[k] = 2.0 * dr_acc(e, k) + 2.0 * dv / T - e->sm_a1[k];
        e->sm_pm[k] = p0[k] + v0[k] * h + 0.5 * e->sm_a1[k] * h * h;
        e->sm_vm[k] = v0[k] + e->sm_a1[k] * h;
    }
    /* the turn m that takes the new axes to the axes shown: its axis (unit:
     * a turn of a longer axis would scale the axes) and its angle, from its
     * antisymmetric part and its trace */
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            m[i][j] = a0[0][i] * an[0][j] + a0[1][i] * an[1][j] + a0[2][i] * an[2][j];
    sk[0] = m[2][1] - m[1][2];
    sk[1] = m[0][2] - m[2][0];
    sk[2] = m[1][0] - m[0][1];
    l = sqrt(sk[0] * sk[0] + sk[1] * sk[1] + sk[2] * sk[2]);
    e->sm_angle = 0;
    if (l > 1e-12) {
        for (k = 0; k < 3; k++)
            e->sm_axis[k] = sk[k] / l;
        e->sm_angle = atan2(0.5 * l, 0.5 * (m[0][0] + m[1][1] + m[2][2] - 1.0));
    }
    e->sm_t0 = t;
    e->smooth = 1;
}

/* the place of the entity in the terrain at the time t */
static void reckon(Entity *e, double t)
{
    double p[3], v[3], x[3], y[3], z[3];
    shown_place(e, t, p, v, x, y, z);
    to_terrain(p, e->at);
    dir_to_terrain(p, x, e->fwd);
    dir_to_terrain(p, y, e->right);
    dir_to_terrain(p, z, e->up);
    pfScaleVec3(e->up, -1.0f, e->up);
}

/* the scene about the eye: the eye is at the origin, the terrain and the
 * entities are moved by -eye. The differences are in double, then small
 * enough for a float. */
static void place_scene(void)
{
    float mat[4][4];
    int i, k;
    pfDCSTrans(land_dcs, (float)-eye[0], (float)-eye[1], (float)-eye[2]);
    for (i = 0; i < nentities; i++) {
        Entity *e = &entities[i];
        if (!e->shown)
            continue;
        /* the models: X right, Y forward, Z up */
        for (k = 0; k < 3; k++) {
            mat[0][k] = e->right[k];
            mat[1][k] = e->fwd[k];
            mat[2][k] = e->up[k];
            mat[3][k] = (float)(e->at[k] - eye[k]);
        }
        mat[0][3] = mat[1][3] = mat[2][3] = 0;
        mat[3][3] = 1;
        pfDCSMat(e->dcs, mat);
    }
}

/* an Entity State PDU */
static void entity_state(const unsigned char *q, int len, double t)
{
    Entity *e;
    int k, site = u16(q + 12), app = u16(q + 14), id = u16(q + 16);
    if (len < 144)
        return;
    e = find_entity(site, app, id);
    if (!e) {
        pfNode *model;
        if (nentities == MAX_ENTITIES)
            return;
        e = &entities[nentities++];
        memset(e, 0, sizeof(*e));
        e->site = site;
        e->app = app;
        e->id = id;
        e->type[0] = q[20];
        e->type[1] = q[21];
        e->type[2] = u16(q + 22);
        for (k = 3; k < 7; k++)
            e->type[k] = q[21 + k];
        memcpy(e->marking, q + 129, 11);
        e->dcs = pfNewDCS();
        model = model_of(e->type);
        if (model)
            pfAddChild(e->dcs, model);
        pfAddChild(entity_group, e->dcs);
    }
    /* the place shown now, the start of the smoothing to the update */
    if (smoothing && smooth_period > 0 && e->shown && t >= e->t) {
        double p0[3], v0[3], a0[3][3];
        shown_place(e, t, p0, v0, a0[0], a0[1], a0[2]);
        e->smooth = 0;
        e->t = t;
        for (k = 0; k < 3; k++) {
            e->vel[k] = f32(q + 36 + 4 * k);
            e->pos[k] = f64(q + 48 + 8 * k);
            e->euler[k] = f32(q + 72 + 4 * k);
            e->acc[k] = f32(q + 104 + 4 * k);
            e->spin[k] = f32(q + 116 + 4 * k);
        }
        e->appearance = u32(q + 84);
        e->dr = q[88];
        start_smoothing(e, t, p0, v0, a0);
        return;
    }
    e->smooth = 0;
    e->t = t;
    for (k = 0; k < 3; k++) {
        e->vel[k] = f32(q + 36 + 4 * k);
        e->pos[k] = f64(q + 48 + 8 * k);
        e->euler[k] = f32(q + 72 + 4 * k);
        e->acc[k] = f32(q + 104 + 4 * k);
        e->spin[k] = f32(q + 116 + 4 * k);
    }
    e->appearance = u32(q + 84);
    e->dr = q[88];
}

/* the entities shown this frame: not deactivated, updated lately */
static void update_entities(double t)
{
    int i;
    for (i = 0; i < nentities; i++) {
        Entity *e = &entities[i];
        int shown = !(e->appearance & 0x800000UL) && t - e->t < ENTITY_TIMEOUT;
        if (shown)
            reckon(e, t);
        if (shown != e->shown)
            pfNodeTravMask(e->dcs, PFTRAV_DRAW, shown ? 0xffffffffu : 0, PFTRAV_SELF, PF_SET);
        e->shown = shown;
    }
}

static void reset_entities(void)
{
    int i;
    for (i = 0; i < nentities; i++) {
        entities[i].t = -1e9;
        entities[i].appearance = 0x800000UL;
    }
}

/* --- the effects --------------------------------------------------------- */

enum { FX_FLASH, FX_FLAMES, FX_SMOKE };

#define MAX_EFFECTS 2048
#define NFLAMES 32

typedef struct {
    int kind;
    double at[3];
    double t0, life;
    float size, grow, rise;
    float dist;                 /* to the eye, this frame */
} Effect;

static Effect effects[MAX_EFFECTS];
static int neffects;
static pfTexture *flash_tex, *steam_tex, *flame_tex[NFLAMES];

static void add_effect(int kind, const double *at, double t, double life, float size, float grow, float rise)
{
    Effect *f;
    if (neffects == MAX_EFFECTS)
        return;
    f = &effects[neffects++];
    f->kind = kind;
    f->at[0] = at[0];
    f->at[1] = at[1];
    f->at[2] = at[2];
    f->t0 = t;
    f->life = life;
    f->size = size;
    f->grow = grow;
    f->rise = rise;
}

/* the effects that are over go */
static void age_effects(double t)
{
    int i, n = 0;
    for (i = 0; i < neffects; i++)
        if (t >= effects[i].t0 && t - effects[i].t0 < effects[i].life)
            effects[n++] = effects[i];
    neffects = n;
}

static int load_textures(void)
{
    char dir[4096], name[64];
    int i;
    sprintf(dir, "%s/EffectsTextures:%s/EffectsTextures/flames", datadir, datadir);
    pfFilePath(dir);
    flash_tex = pfNewTex(NULL);
    steam_tex = pfNewTex(NULL);
    if (!pfLoadTexFile(flash_tex, "flash.rgba") || !pfLoadTexFile(steam_tex, "steam.inta"))
        return 0;
    for (i = 0; i < NFLAMES; i++) {
        flame_tex[i] = pfNewTex(NULL);
        sprintf(name, "f%d", i + 1);
        if (!pfLoadTexFile(flame_tex[i], name))
            return 0;
    }
    return 1;
}

/* a munition: a missile (category 1) or a shell of the cannon */
static int is_missile(const unsigned char *type) { return type[4] == 1; }

/* a Fire PDU: the flash at the muzzle */
static void fire(const unsigned char *q, int len, double t)
{
    double p[3], at[3];
    int k, missile;
    if (len < 96)
        return;
    for (k = 0; k < 3; k++)
        p[k] = f64(q + 40 + 8 * k);
    to_terrain(p, at);
    missile = is_missile(q + 64);
    add_effect(FX_FLASH, at, t, missile ? 0.3 : 0.12, missile ? 8.0f : 3.0f, 0, 0);
    if (missile)
        add_effect(FX_SMOKE, at, t, 4.0, 6.0f, 2.0f, 1.0f);
}

/* a Detonation PDU: the flash, the fire ball and its smoke; the munition
 * entity is over */
static void detonation(const unsigned char *q, int len, double t)
{
    double p[3], at[3];
    int k, missile;
    Entity *m;
    if (len < 104)
        return;
    for (k = 0; k < 3; k++)
        p[k] = f64(q + 48 + 8 * k);
    to_terrain(p, at);
    missile = is_missile(q + 72);
    add_effect(FX_FLASH, at, t, missile ? 0.35 : 0.2, missile ? 30.0f : 10.0f, 0, 0);
    add_effect(FX_FLAMES, at, t, missile ? 1.6 : 1.0, missile ? 22.0f : 7.0f, missile ? 6.0f : 2.0f, missile ? 3.0f : 1.5f);
    for (k = 0; k < (missile ? 4 : 2); k++) {
        double s[3];
        s[0] = at[0] + (k - 1) * (missile ? 4.0 : 1.5);
        s[1] = at[1];
        s[2] = at[2];
        add_effect(FX_SMOKE, s, t + 0.3 * k, missile ? 9.0 : 5.0, missile ? 14.0f : 5.0f, missile ? 3.0f : 1.5f,
                   missile ? 4.0f : 2.0f);
    }
    m = find_entity(u16(q + 24), u16(q + 26), u16(q + 28));
    if (m)
        m->appearance |= 0x800000UL;
}

/* the fire and the smoke of the entities, and the trail of the missiles */
static void entity_effects(double t)
{
    int i;
    for (i = 0; i < nentities; i++) {
        Entity *e = &entities[i];
        if (!e->shown)
            continue;
        if (e->type[0] == 2) {
            /* the trail of a munition: a puff each 4 m of its path */
            double d[3], at[3], len, k;
            int j;
            if (!e->has_trail) {
                for (j = 0; j < 3; j++)
                    e->trail[j] = e->at[j];
                e->has_trail = 1;
            }
            for (j = 0; j < 3; j++)
                d[j] = e->at[j] - e->trail[j];
            len = sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            for (k = 4.0; k <= len; k += 4.0) {
                for (j = 0; j < 3; j++)
                    at[j] = e->trail[j] + d[j] * k / len;
                add_effect(FX_SMOKE, at, t, 3.0, 2.0f, 2.5f, 0.5f);
            }
            if (len >= 4.0)
                for (j = 0; j < 3; j++)
                    e->trail[j] += d[j] * (k - 4.0) / len;
            continue;
        }
        /* a plume of smoke (bits 5-6), and the flames of a flaming entity */
        if (((e->appearance >> 5) & 3) || (e->appearance & 0x8000UL)) {
            if (t >= e->next_smoke) {
                double s[3];
                s[0] = e->at[0];
                s[1] = e->at[1];
                s[2] = e->at[2] + 2.0;
                add_effect(FX_SMOKE, s, t, 8.0, 5.0f, 2.0f, 4.0f);
                if (e->appearance & 0x8000UL)
                    add_effect(FX_FLAMES, s, t, 1.6, 6.0f, 0.5f, 0.5f);
                e->next_smoke = t + 0.4;
            }
        }
    }
}

/* --- the camera ---------------------------------------------------------- */

typedef struct {
    int code;
    double pos[3];              /* codes 0, 6 */
    float v[6];                 /* offset (forward, right, down), heading, pitch, roll */
    int ids[4][3];
    int nids;
} Camera;

static Camera camera;
static pfChannel *channel;
static pfVec3 eye_fwd, eye_right, eye_up;

/* a command of the camera: a PDU 202 of MaK */
static void camera_command(const unsigned char *q, int len)
{
    int k, o;
    if (len < 36)
        return;
    memset(&camera, 0, sizeof(camera));
    camera.code = (int)u32(q + 24);
    if (camera.code == 0 || camera.code == 6) {
        for (k = 0; k < 3 && 40 + 8 * k + 8 <= len; k++)
            camera.pos[k] = f64(q + 40 + 8 * k);
        if (camera.code == 0 && len >= 72) {
            camera.v[3] = f32(q + 64);
            camera.v[4] = f32(q + 68);
        }
        if (camera.code == 6 && len >= 70) {
            camera.ids[0][0] = u16(q + 64);
            camera.ids[0][1] = u16(q + 66);
            camera.ids[0][2] = u16(q + 68);
            camera.nids = 1;
        }
        return;
    }
    for (k = 0; k < 3; k++)
        camera.v[k] = f32(q + 36 + 4 * k);
    if (camera.code == 7 || camera.code == 8) {
        /* the offset from the first entity, looking at the second */
        o = 48;
    } else {
        for (k = 3; k < 6; k++)
            camera.v[k] = f32(q + 36 + 4 * k);
        o = 60;
        /* a list of entities: -1, its count, then the entities */
        if (len >= o + 8 && u32(q + o) == 0xffffffffUL)
            o += 8;
    }
    while (o + 6 <= len && camera.nids < 4) {
        camera.ids[camera.nids][0] = u16(q + o);
        camera.ids[camera.nids][1] = u16(q + o + 2);
        camera.ids[camera.nids][2] = u16(q + o + 4);
        camera.nids++;
        o += 6;
    }
}

static Entity *camera_entity(int i)
{
    Entity *e;
    if (i >= camera.nids)
        return NULL;
    e = find_entity(camera.ids[i][0], camera.ids[i][1], camera.ids[i][2]);
    return e && e->shown ? e : NULL;
}

/* the axes of the eye looking at a point */
static void look_at(const double *at)
{
    pfVec3 z;
    pfSetVec3(eye_fwd, (float)(at[0] - eye[0]), (float)(at[1] - eye[1]), (float)(at[2] - eye[2]));
    if (pfLengthVec3(eye_fwd) < 1e-3f)
        return;
    pfNormalizeVec3(eye_fwd);
    pfSetVec3(z, 0, 0, 1);
    pfCrossVec3(eye_right, eye_fwd, z);
    if (pfLengthVec3(eye_right) < 1e-3f)
        pfSetVec3(eye_right, 1, 0, 0);
    pfNormalizeVec3(eye_right);
    pfCrossVec3(eye_up, eye_right, eye_fwd);
}

/* a point at an offset (forward, right, down) of an entity */
static void offset_of(const Entity *e, const float *v, double *out)
{
    int k;
    for (k = 0; k < 3; k++)
        out[k] = e->at[k] + v[0] * e->fwd[k] + v[1] * e->right[k] - v[2] * e->up[k];
}

/* the eye of the command of the camera, this frame */
static void update_camera(void)
{
    Entity *a = camera_entity(0), *b = camera_entity(1);
    float m[4][4];
    int k;
    switch (camera.code) {
    case 0: {
        /* at a point, a heading (from the north, to the east) and a pitch */
        float h = camera.v[3], p = camera.v[4];
        to_terrain(camera.pos, eye);
        pfSetVec3(eye_fwd, sinf(h) * cosf(p), cosf(h) * cosf(p), sinf(p));
        pfSetVec3(eye_right, cosf(h), -sinf(h), 0);
        pfCrossVec3(eye_up, eye_right, eye_fwd);
        break;
    }
    case 6:
        /* at a point, looking at an entity */
        to_terrain(camera.pos, eye);
        if (a)
            look_at(a->at);
        break;
    case 7:
        /* behind an entity on the line to another (its target), above,
         * looking at the target */
        if (a && b) {
            pfVec3 f;
            pfSetVec3(f, (float)(b->at[0] - a->at[0]), (float)(b->at[1] - a->at[1]), 0);
            if (pfLengthVec3(f) > 1e-3f) {
                /* forward: to the target; right: (f.y, -f.x); down: -Z */
                pfNormalizeVec3(f);
                eye[0] = a->at[0] + camera.v[0] * f[0] + camera.v[1] * f[1];
                eye[1] = a->at[1] + camera.v[0] * f[1] - camera.v[1] * f[0];
                eye[2] = a->at[2] - camera.v[2];
            }
            look_at(b->at);
        } else if (a) {
            offset_of(a, camera.v, eye);
            look_at(a->at);
        }
        break;
    case 8:
        /* at an offset of an entity (on the ground), looking at another */
        if (a)
            offset_of(a, camera.v, eye);
        if (b)
            look_at(b->at);
        else if (a)
            look_at(a->at);
        break;
    default: {
        /* on board of an entity at an offset, turned by a heading and a
         * pitch from its axes (1, 3: a view on board, 9: the chase) */
        float h = camera.v[3], p = camera.v[4];
        pfVec3 f, r;
        ModelMap *mm;
        if (!a)
            break;
        /* the cockpit: the eye of the pilot of the model, if known */
        mm = map_of(a->type);
        if (camera.code == 3 && mm && mm->has_eye)
            offset_of(a, mm->eye, eye);
        else
            offset_of(a, camera.v, eye);
        for (k = 0; k < 3; k++) {
            f[k] = a->fwd[k] * cosf(h) + a->right[k] * sinf(h);
            r[k] = a->right[k] * cosf(h) - a->fwd[k] * sinf(h);
        }
        for (k = 0; k < 3; k++)
            eye_fwd[k] = f[k] * cosf(p) + a->up[k] * sinf(p);
        pfCopyVec3(eye_right, r);
        pfCrossVec3(eye_up, eye_right, eye_fwd);
        break;
    }
    }
    for (k = 0; k < 3; k++) {
        m[0][k] = eye_right[k];
        m[1][k] = eye_fwd[k];
        m[2][k] = eye_up[k];
        m[3][k] = 0;
    }
    m[0][3] = m[1][3] = m[2][3] = 0;
    m[3][3] = 1;
    pfChanViewMat(channel, m);
    /* in the cockpit, the canopy is at 0.4 m of the eye */
    pfChanNearFar(channel, camera.code == 3 ? 0.1f : 0.5f, 25000.0f);
}

/* --- the playback -------------------------------------------------------- */

static double play_time, last_wall;
static int next_record, paused, loop_play;
static float speed = 1.0f;

static void restart(void)
{
    play_time = records[0].t;
    next_record = 0;
    neffects = 0;
    reset_entities();
}

/* the records up to the time t */
static void play_until(double t)
{
    while (next_record < nrecords && records[next_record].t <= t) {
        const Record *r = &records[next_record++];
        switch (r->pdu[2]) {
        case 1:
            entity_state(r->pdu, r->len, r->t);
            break;
        case 2:
            fire(r->pdu, r->len, r->t);
            break;
        case 3:
            detonation(r->pdu, r->len, r->t);
            break;
        case 202:
            camera_command(r->pdu, r->len);
            break;
        }
    }
}

/* --- the drawing --------------------------------------------------------- */

static int far_first(const void *a, const void *b)
{
    float d = ((const Effect *)b)->dist - ((const Effect *)a)->dist;
    return d > 0 ? 1 : d < 0 ? -1 : 0;
}

/* the effects, as billboards turned to the eye, the farthest first */
static void draw_effects(void)
{
    int i, k;
    for (i = 0; i < neffects; i++) {
        double d[3];
        for (k = 0; k < 3; k++)
            d[k] = effects[i].at[k] - eye[k];
        effects[i].dist = (float)sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    }
    qsort(effects, neffects, sizeof(Effect), far_first);
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glDepthMask(GL_FALSE);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    for (i = 0; i < neffects; i++) {
        const Effect *f = &effects[i];
        float age = (float)(play_time - f->t0), u = age / (float)f->life, s, alpha;
        pfVec3 c, r, up;
        if (age < 0)
            continue;
        s = 0.5f * (f->size + f->grow * age);
        /* about the eye */
        for (k = 0; k < 3; k++)
            c[k] = (float)(f->at[k] - eye[k]);
        c[2] += f->rise * age;
        switch (f->kind) {
        case FX_FLASH:
            pfApplyTex(flash_tex);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            alpha = 1.0f - u;
            break;
        case FX_FLAMES:
            k = (int)(u * NFLAMES);
            pfApplyTex(flame_tex[k < NFLAMES ? k : NFLAMES - 1]);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            alpha = u < 0.8f ? 1.0f : (1.0f - u) / 0.2f;
            /* a fire stands on the ground */
            c[2] += s * 0.8f;
            break;
        default:
            pfApplyTex(steam_tex);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            alpha = 0.7f * (1.0f - u);
            break;
        }
        for (k = 0; k < 3; k++) {
            r[k] = eye_right[k] * s;
            up[k] = eye_up[k] * s;
        }
        if (f->kind == FX_SMOKE)
            glColor4f(0.35f, 0.33f, 0.32f, alpha);
        else
            glColor4f(1, 1, 1, alpha);
        glBegin(GL_QUADS);
        glTexCoord2f(0, 0);
        glVertex3f(c[0] - r[0] - up[0], c[1] - r[1] - up[1], c[2] - r[2] - up[2]);
        glTexCoord2f(1, 0);
        glVertex3f(c[0] + r[0] - up[0], c[1] + r[1] - up[1], c[2] + r[2] - up[2]);
        glTexCoord2f(1, 1);
        glVertex3f(c[0] + r[0] + up[0], c[1] + r[1] + up[1], c[2] + r[2] + up[2]);
        glTexCoord2f(0, 1);
        glVertex3f(c[0] - r[0] + up[0], c[1] - r[1] + up[1], c[2] - r[2] + up[2]);
        glEnd();
    }
    glPopAttrib();
}

static void draw_text(int x, int y, const char *s)
{
    glRasterPos2i(x, y);
    glutBitmapString(GLUT_BITMAP_8_BY_13, (const unsigned char *)s);
}

/* the time, the speed and the camera over the view */
static void draw_status(pfChannel *chan)
{
    static const char *views[10] = { "free", "chase", "", "cockpit", "", "", "fixed", "behind", "ground", "chase" };
    char text[200];
    int w, h;
    pfGetChanSize(chan, &w, &h);
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0, w, 0, h, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    glDisable(GL_LIGHTING);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_TEXTURE_2D);
    glColor3f(1, 1, 0.3f);
    sprintf(text, "%6.1f s  x%.2g%s%s%s  camera: %s", play_time - records[0].t, speed, paused ? "  paused" : "",
            loop_play ? "  loop" : "", smoothing && smooth_period > 0 ? "  smooth" : "",
            camera.code >= 0 && camera.code < 10 ? views[camera.code] : "?");
    draw_text(10, h - 20, text);
    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopAttrib();
}

static void draw(pfChannel *chan, void *data)
{
    float model[16], proj[16];
    (void)data;
    glGetFloatv(GL_MODELVIEW_MATRIX, model);
    glGetFloatv(GL_PROJECTION_MATRIX, proj);
    pfClearChan(chan);
    pfDraw();
    glMatrixMode(GL_PROJECTION);
    glLoadMatrixf(proj);
    glMatrixMode(GL_MODELVIEW);
    glLoadMatrixf(model);
    draw_effects();
    draw_status(chan);
}

/* --- the input ----------------------------------------------------------- */

static void keyboard(unsigned char key, int x, int y)
{
    (void)x;
    (void)y;
    switch (key) {
    case 27:
        exit(0);
    case ' ':
        paused = !paused;
        break;
    case '+':
    case '=':
        speed = speed < 32 ? speed * 2 : speed;
        break;
    case '-':
        speed = speed > 1.0f / 32 ? speed / 2 : speed;
        break;
    case 'r':
    case 'R':
        restart();
        break;
    case 'l':
    case 'L':
        loop_play = !loop_play;
        break;
    case 's':
    case 'S':
        smoothing = !smoothing;
        break;
    }
}

/* --- main ---------------------------------------------------------------- */

static void usage(void)
{
    fprintf(stderr, "usage: lgrplay [-d datadir] [-t terrain.flt] [-s speed] [-p period] [-l] file.lgr\n");
    exit(1);
}

int main(int argc, char **argv)
{
    const char *lgr = NULL, *terrain = "N36_45_0W121_30_0.flt";
    char terrain_path[2048], path[8192];
    pfPipe *pipe;
    pfPipeWindow *pw;
    pfChannel *chan;
    pfScene *scene;
    pfEarthSky *sky;
    pfNode *land;
    int i;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-d") == 0 && i + 1 < argc)
            strncpy(datadir, argv[++i], sizeof(datadir) - 1);
        else if (strcmp(argv[i], "-t") == 0 && i + 1 < argc)
            terrain = argv[++i];
        else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc)
            speed = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "-l") == 0)
            loop_play = 1;
        else if (strcmp(argv[i], "-p") == 0 && i + 1 < argc)
            smooth_period = atof(argv[++i]);
        else if (argv[i][0] == '-')
            usage();
        else
            lgr = argv[i];
    }
    if (!lgr)
        usage();
    if (speed <= 0)
        speed = 1;
    if (!read_lgr(lgr)) {
        fprintf(stderr, "lgrplay: %s: no record\n", lgr);
        return 1;
    }
    sprintf(terrain_path, "%s/Monterey/Monterey/%s", datadir, terrain);
    if (!terrain_origin(terrain_path))
        return 1;

    pfInit();
    pfConfig();
    pipe = pfGetPipe(0);
    pw = pfNewPWin(pipe);
    pfPWinName(pw, "lgrplay");
    pfPWinOriginSize(pw, 0, 0, 1280, 960);
    pfOpenPWin(pw);
    glutKeyboardFunc(keyboard);

    chan = channel = pfNewChan(pipe);
    pfChanFOV(chan, 45.0f, -1.0f);
    pfChanNearFar(chan, 0.5f, 25000.0f);
    sky = pfNewESky();
    pfESkyMode(sky, PFES_BUFFER_CLEAR, PFES_FAST);
    pfESkyColor(sky, PFES_CLEAR, 0.55f, 0.7f, 0.9f, 1);
    pfChanESky(chan, sky);
    pfChanTravFunc(chan, PFTRAV_DRAW, draw);

    scene = pfNewScene();
    pfChanScene(chan, scene);
    sprintf(path, "%s/Monterey/Monterey:%s/Monterey/Models:%s/Monterey/Textures:%s/Monterey/Textures/detail", datadir,
            datadir, datadir, datadir);
    pfFilePath(path);
    /* the loaders of the files (OpenFlight) */
    pfdInitConverter(terrain_path);
    land = pfdLoadFile(terrain_path);
    if (!land) {
        fprintf(stderr, "lgrplay: %s: not loaded\n", terrain_path);
        return 1;
    }
    land_dcs = pfNewDCS();
    pfAddChild(land_dcs, land);
    pfAddChild(scene, land_dcs);
    entity_group = pfNewGroup();
    pfAddChild(scene, entity_group);
    if (!load_textures()) {
        fprintf(stderr, "lgrplay: the textures of %s/EffectsTextures are not loaded\n", datadir);
        return 1;
    }

    restart();
    last_wall = pfGetTime();
    for (;;) {
        double now = pfGetTime();
        if (!paused)
            play_time += (now - last_wall) * speed;
        last_wall = now;
        if (play_time > records[nrecords - 1].t) {
            if (loop_play)
                restart();
            else
                play_time = records[nrecords - 1].t;
        }
        play_until(play_time);
        update_entities(play_time);
        entity_effects(play_time);
        age_effects(play_time);
        update_camera();
        place_scene();
        pfSync();
        pfFrame();
    }
    return 0;
}
