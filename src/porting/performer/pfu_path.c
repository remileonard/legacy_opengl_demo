/*
 * pfu_path.c - the paths and the vehicles of the later perfly
 * (perfly -A model.flt,file.path,Name): models moving along the paths of
 * .path files, which the eye can follow.
 *
 * A .path file holds these lines (# starts a comment):
 *
 *   speed s rate      the speed, in units per second, and its rate of
 *                     change (a negative speed runs the path backward)
 *   line x1 y1 z1 x2 y2 z2
 *                     a straight segment
 *   fillet r          rounds the corner between the line before and the
 *                     line after with an arc of radius r
 *   arc cx cy cz r a0 a1
 *                     an arc of center c and radius r, from angle a0 to
 *                     a1 (degrees, counterclockwise from +X)
 *   close             the path loops
 *
 * The models face +X: they are turned along the direction of their motion.
 *
 * The routes of the SGI demos (Hong Kong, Macau) come from the *PF
 * comments of their OpenFlight files (pfd_flt.c, pfuiAddRoute): points
 * with a speed, a pitch, a roll and a wait. A route with a model and
 * without HOST_RT is traffic: its model always travels it. A route with
 * HOST_RT or HOST_START is a tour: the eye rides it from the Motion menu
 * (Ride), on its points with their pitch and roll; its model, if any,
 * waits where it is until then. These models face +Y.
 *
 * Keys, taken here before perfly sees them: v follows the next vehicle
 * (then none), V goes to the next view: the chase view, the view on board,
 * then the tether views of a .perfly config (pfu_config.c).
 */
#include "pf_internal.h"

#include <ctype.h>
#include <math.h>

#define MAX_SEGS 1024
#define MAX_VEHICLES 32

typedef struct {
    int arc;
    pfVec3 p0, p1;              /* line: from p0 to p1 */
    pfVec3 center;              /* arc: center (z of the start), radius */
    float radius, a0, sweep;    /* degrees */
    float z0, z1;
    float len;
    /* a route: the speed, the pitch and the roll at the start of the
     * segment and at its end, the wait at its start */
    float sp0, sp1, pi0, pi1, ro0, ro1, wait;
} PathSeg;

typedef struct {
    PathSeg seg[MAX_SEGS];
    int nseg;
    float total;
    float speed, rate;
    int closed;
    int waypoints;              /* a route: the speeds of its points */
} Path;

typedef struct {
    char model[256], pathfile[256], name[64];
    /* from the model to its place on the path (X forward, Z up) */
    pfMatrix rest;
    int has_rest;
    Path path;
    pfDCS *dcs;
    pfSphere bs;
    float dist, speed;
    pfVec3 pos, dir;
    int ok;
    /* a route of an OpenFlight file: its model is in the scene already
     * (none for a tour without a model); toworld: from the space of the
     * route to the world; host: a tour */
    int route, host;
    pfNode *node;
    pfMatrix toworld;
    float smooth;               /* s: the delay of the angles of the eye */
    pfVec3 angles;              /* of the eye on board, delayed */
    int has_angles;
    float pause, stopped;
    float pitch, roll;          /* of the route, here */
    pfVec3 wpos, wdir;          /* in the world */
    /* the shadow of the model (its group SHADOW, taken out of the model)
     * on the ground under it, in a DCS of the file (root); toshadow: from
     * the space of the parent of the group to the space of the model; low:
     * the height of the shadow in its group */
    pfNode *root, *shadow;
    pfDCS *sdcs;
    pfMatrix toshadow;
    float low;
} Vehicle;

/* the shadows taken out of the models, by model: the models of the
 * external references are shared */
typedef struct {
    pfNode *key, *shadow;
    pfMatrix toshadow;
} Shadow;
static Shadow shadows[MAX_VEHICLES];
static int nshadows;

/* an eye tied to the vehicle: at xyz in the frame of its path (Y forward,
 * Z up), turned by hpr from the way it goes */
typedef struct {
    char name[64];
    pfVec3 xyz, hpr;
} TetherView;

static Vehicle vehicles[MAX_VEHICLES];
static int nvehicles, attached;
static TetherView tethers[MAX_VEHICLES];
static int ntethers;
/* the view of the followed vehicle: chase (onboard 0) or on board (1); a
 * tether view when tether >= 0 */
static int follow = -1, onboard, tether = -1;
/* the motion model under the vehicles, and the Motion menu of the GUI */
static int base_model;
static pfuWidget *motion;
/* the View menu of the tether views: chase, on board, then the tether views */
static pfuWidget *view;
#define VIEW_CHASE -2
#define VIEW_ONBOARD -1

#define PFUI_FOLLOW 100     /* + vehicle: the chase view */
#define PFUI_RIDE 200       /* + vehicle: the view on board */
static double last_update = -1;

/* --- paths ---------------------------------------------------------------- */

static void add_line(Path *p, const pfVec3 a, const pfVec3 b)
{
    PathSeg *s;
    if (p->nseg == MAX_SEGS)
        return;
    s = &p->seg[p->nseg++];
    memset(s, 0, sizeof(*s));
    pfCopyVec3(s->p0, a);
    pfCopyVec3(s->p1, b);
    s->len = pfDistancePt3(a, b);
}

static void add_arc(Path *p, const pfVec3 c, float r, float a0, float sweep, float z0, float z1)
{
    PathSeg *s;
    if (p->nseg == MAX_SEGS)
        return;
    s = &p->seg[p->nseg++];
    memset(s, 0, sizeof(*s));
    s->arc = 1;
    pfCopyVec3(s->center, c);
    s->radius = r;
    s->a0 = a0;
    s->sweep = sweep;
    s->z0 = z0;
    s->z1 = z1;
    s->len = (float)sqrt(PF_SQUARE(r * PF_DEG2RAD(fabs(sweep))) + PF_SQUARE(z1 - z0));
}

/* rounds the corner between the last line of the path and the line a-b:
 * the line is trimmed, the arc added, and a-b given back trimmed */
static void fillet(Path *p, float r, pfVec3 a, const pfVec3 b)
{
    PathSeg *l = p->nseg ? &p->seg[p->nseg - 1] : NULL;
    float d1[2], d2[2], l1, l2, cosang, phi, t, cross, a0, ang;
    pfVec3 c, s0, s1;
    if (!l || l->arc || r <= 0)
        return;
    d1[0] = l->p1[0] - l->p0[0]; d1[1] = l->p1[1] - l->p0[1];
    d2[0] = b[0] - a[0]; d2[1] = b[1] - a[1];
    l1 = (float)sqrt(d1[0] * d1[0] + d1[1] * d1[1]);
    l2 = (float)sqrt(d2[0] * d2[0] + d2[1] * d2[1]);
    if (l1 < 1e-6f || l2 < 1e-6f)
        return;
    d1[0] /= l1; d1[1] /= l1;
    d2[0] /= l2; d2[1] /= l2;
    cosang = d1[0] * d2[0] + d1[1] * d2[1];
    cross = d1[0] * d2[1] - d1[1] * d2[0];
    phi = (float)acos(PF_CLAMP(cosang, -1, 1));
    if (phi < 1e-4f || phi > 3.1415f)
        return;
    t = r * (float)tan(phi / 2);
    /* a corner too short for the radius takes what it can */
    if (t > 0.5f * l1 || t > 0.5f * l2) {
        t = PF_MIN2(0.5f * l1, 0.5f * l2);
        r = t / (float)tan(phi / 2);
    }
    /* the ends of the arc on the two lines */
    pfSetVec3(s0, l->p1[0] - d1[0] * t, l->p1[1] - d1[1] * t, l->p1[2]);
    pfSetVec3(s1, a[0] + d2[0] * t, a[1] + d2[1] * t, a[2]);
    l->p1[0] = s0[0];
    l->p1[1] = s0[1];
    l->len = pfDistancePt3(l->p0, l->p1);
    a[0] = s1[0];
    a[1] = s1[1];
    /* the center, on the side of the turn */
    if (cross > 0)
        pfSetVec3(c, s0[0] - d1[1] * r, s0[1] + d1[0] * r, s0[2]);
    else
        pfSetVec3(c, s0[0] + d1[1] * r, s0[1] - d1[0] * r, s0[2]);
    a0 = (float)PF_RAD2DEG(atan2(s0[1] - c[1], s0[0] - c[0]));
    ang = (float)PF_RAD2DEG(phi);
    add_arc(p, c, r, a0, cross > 0 ? ang : -ang, s0[2], s1[2]);
}

static int load_path(Path *p, const char *file)
{
    char path[4096], line[512];
    FILE *fp;
    float pending = 0;
    memset(p, 0, sizeof(*p));
    p->speed = 10;
    p->rate = 1000;
    if (!pfFindFile(file, path, R_OK) || (fp = fopen(path, "r")) == NULL) {
        pfNotify(PFNFY_WARN, PFNFY_RESOURCE, "path %s not found", file);
        return 0;
    }
    while (fgets(line, sizeof(line), fp)) {
        char *s = line, cmd[32];
        float v[8];
        while (isspace((unsigned char)*s))
            s++;
        if (*s == '#' || !*s || sscanf(s, "%31s", cmd) != 1)
            continue;
        s += strlen(cmd);
        if (strcmp(cmd, "speed") == 0) {
            if (sscanf(s, "%f %f", &v[0], &v[1]) >= 1) {
                p->speed = v[0];
                if (sscanf(s, "%f %f", &v[0], &v[1]) == 2)
                    p->rate = v[1];
            }
        } else if (strcmp(cmd, "line") == 0 &&
                   sscanf(s, "%f %f %f %f %f %f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) == 6) {
            pfVec3 a, b;
            pfSetVec3(a, v[0], v[1], v[2]);
            pfSetVec3(b, v[3], v[4], v[5]);
            if (pending > 0)
                fillet(p, pending, a, b);
            pending = 0;
            add_line(p, a, b);
        } else if (strcmp(cmd, "fillet") == 0 && sscanf(s, "%f", &v[0]) == 1) {
            pending = v[0];
        } else if (strcmp(cmd, "arc") == 0 &&
                   sscanf(s, "%f %f %f %f %f %f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) == 6) {
            pfVec3 c;
            pfSetVec3(c, v[0], v[1], v[2]);
            add_arc(p, c, v[3], v[4], v[5] - v[4], v[2], v[2]);
            pending = 0;
        } else if (strcmp(cmd, "close") == 0) {
            p->closed = 1;
        }
    }
    fclose(fp);
    if (p->closed && p->nseg > 1) {
        /* back to the start */
        PathSeg *last = &p->seg[p->nseg - 1], *first = &p->seg[0];
        pfVec3 e, st;
        if (last->arc) {
            float a = (float)PF_DEG2RAD(last->a0 + last->sweep);
            pfSetVec3(e, last->center[0] + last->radius * (float)cos(a),
                      last->center[1] + last->radius * (float)sin(a), last->z1);
        } else {
            pfCopyVec3(e, last->p1);
        }
        if (first->arc) {
            float a = (float)PF_DEG2RAD(first->a0);
            pfSetVec3(st, first->center[0] + first->radius * (float)cos(a),
                      first->center[1] + first->radius * (float)sin(a), first->z0);
        } else {
            pfCopyVec3(st, first->p0);
        }
        if (pfDistancePt3(e, st) > 1e-3f)
            add_line(p, e, st);
    }
    {
        int i;
        for (i = 0; i < p->nseg; i++)
            p->total += p->seg[i].len;
    }
    return p->nseg > 0 && p->total > 0;
}

/* the unit direction of a line segment, k wrapped or clamped */
static void seg_dir(const Path *p, int k, pfVec3 d)
{
    if (p->closed)
        k = ((k % p->nseg) + p->nseg) % p->nseg;
    else
        k = PF_CLAMP(k, 0, p->nseg - 1);
    pfSubVec3(d, p->seg[k].p1, p->seg[k].p0);
    pfNormalizeVec3(d);
}

/* the point and the direction at a distance along the path; a route turns
 * smoothly: the direction goes from the mean of the segment and the one
 * before to the mean of the segment and the one after. The speed, the
 * pitch and the roll of a route, when given. */
static void route_point(const Path *p, float d, pfVec3 pos, pfVec3 dir, float *speed, float *pitch, float *roll)
{
    int i;
    if (p->closed) {
        d = (float)fmod(d, p->total);
        if (d < 0)
            d += p->total;
    } else {
        d = PF_CLAMP(d, 0, p->total);
    }
    for (i = 0; i < p->nseg - 1 && d > p->seg[i].len; i++)
        d -= p->seg[i].len;
    {
        const PathSeg *s = &p->seg[i];
        float t = s->len > 0 ? PF_CLAMP(d / s->len, 0, 1) : 0;
        if (s->arc) {
            float a = (float)PF_DEG2RAD(s->a0 + s->sweep * t), sg = s->sweep > 0 ? 1.0f : -1.0f;
            pfSetVec3(pos, s->center[0] + s->radius * (float)cos(a),
                      s->center[1] + s->radius * (float)sin(a), s->z0 + (s->z1 - s->z0) * t);
            pfSetVec3(dir, -(float)sin(a) * sg * s->radius * (float)PF_DEG2RAD(fabs(s->sweep)),
                      (float)cos(a) * sg * s->radius * (float)PF_DEG2RAD(fabs(s->sweep)), s->z1 - s->z0);
        } else {
            pfCombineVec3(pos, 1 - t, s->p0, t, s->p1);
            pfSubVec3(dir, s->p1, s->p0);
        }
        pfNormalizeVec3(dir);
        if (p->waypoints && !s->arc) {
            pfVec3 a, b, c, t0, t1;
            seg_dir(p, i - 1, a);
            seg_dir(p, i, b);
            seg_dir(p, i + 1, c);
            pfAddVec3(t0, a, b);
            pfAddVec3(t1, b, c);
            pfNormalizeVec3(t0);
            pfNormalizeVec3(t1);
            pfCombineVec3(dir, 1 - t, t0, t, t1);
            if (pfNormalizeVec3(dir) < 0.5f)
                pfCopyVec3(dir, b);
        }
        if (speed)
            *speed = p->waypoints ? s->sp0 + (s->sp1 - s->sp0) * t : p->speed;
        if (pitch)
            *pitch = p->waypoints ? s->pi0 + (s->pi1 - s->pi0) * t : 0;
        if (roll)
            *roll = p->waypoints ? s->ro0 + (s->ro1 - s->ro0) * t : 0;
    }
}

static void path_point(const Path *p, float d, pfVec3 pos, pfVec3 dir)
{
    route_point(p, d, pos, dir, NULL, NULL, NULL);
}

/* --- vehicles --------------------------------------------------------------- */

int pfuiAddVehicle(const char *model, const char *pathfile, const char *name)
{
    Vehicle *v;
    if (nvehicles == MAX_VEHICLES)
        return -1;
    v = &vehicles[nvehicles];
    memset(v, 0, sizeof(*v));
    strncpy(v->model, model, sizeof(v->model) - 1);
    strncpy(v->pathfile, pathfile, sizeof(v->pathfile) - 1);
    strncpy(v->name, name && name[0] ? name : model, sizeof(v->name) - 1);
    return nvehicles++;
}

int pfuiNumVehicles(void) { return nvehicles; }

/* the place of the model on its path: moved to xyz, turned by hpr, scaled */
void pfuiVehicleRest(int vehicle, const pfVec3 xyz, const pfVec3 hpr, float scale)
{
    Vehicle *v;
    pfMatrix r;
    if (vehicle < 0 || vehicle >= nvehicles)
        return;
    v = &vehicles[vehicle];
    pfMakeScaleMat(v->rest, scale, scale, scale);
    pfMakeEulerMat(r, hpr[0], hpr[1], hpr[2]);
    pfPostMultMat(v->rest, r);
    pfPostTransMat(v->rest, v->rest, xyz[0], xyz[1], xyz[2]);
    v->has_rest = 1;
}

int pfuiAddTetherView(const char *name, const pfVec3 xyz, const pfVec3 hpr)
{
    TetherView *t;
    if (ntethers == MAX_VEHICLES)
        return -1;
    t = &tethers[ntethers];
    strncpy(t->name, name, sizeof(t->name) - 1);
    pfCopyVec3(t->xyz, xyz);
    pfCopyVec3(t->hpr, hpr);
    return ntethers++;
}

/* the name is SHADOW, case ignored */
static int is_shadow(const pfNode *n)
{
    const char *a = n->name, *b = "SHADOW";
    if (!a)
        return 0;
    for (; *a && *b; a++, b++)
        if (toupper((unsigned char)*a) != *b)
            return 0;
    return !*a && !*b;
}

/* a group SHADOW under n: it is taken out of its parent; m: from the space
 * of the children of n to the space of the model, given back for the
 * parent of the group */
static pfNode *take_shadow(pfNode *n, pfMatrix m, int depth)
{
    int i;
    if (!n || depth > 32)
        return NULL;
    for (i = 0; i < n->nchildren; i++) {
        pfNode *c = n->children[i];
        pfMatrix cm;
        pfNode *s;
        if (is_shadow(c)) {
            pfRemoveChild(n, c);
            return c;
        }
        pfCopyMat(cm, m);
        if (c->type == PFNODE_DCS || c->type == PFNODE_SCS)
            pfMultMat(cm, c->mat, m);
        if ((s = take_shadow(c, cm, depth + 1)) != NULL) {
            pfCopyMat(m, cm);
            return s;
        }
    }
    return NULL;
}

/* the shadow of a model: the one taken out of the same shared model, or
 * the group SHADOW of the model */
static pfNode *model_shadow(pfNode *model, pfMatrix toshadow)
{
    pfNode *key = model->nchildren == 1 ? model->children[0] : model;
    pfNode *s;
    int i;
    for (i = 0; i < nshadows; i++)
        if (shadows[i].key == key) {
            pfCopyMat(toshadow, shadows[i].toshadow);
            return shadows[i].shadow;
        }
    pfMakeIdentMat(toshadow);
    s = take_shadow(model, toshadow, 0);
    if (s && nshadows < MAX_VEHICLES) {
        shadows[nshadows].key = key;
        shadows[nshadows].shadow = s;
        pfCopyMat(shadows[nshadows].toshadow, toshadow);
        nshadows++;
    }
    return s;
}

/*
 * A route of an OpenFlight file (pfd_flt.c): its points in the space of
 * the route, closed or not; the model that travels it (none: a tour of the
 * eye only), in the scene under parent as the node wrap (wrap is the
 * model, or the matrices over it: rest); toworld from the space of the
 * route to the world; host: a tour; smooth: the delay of the eye.
 */
int pfuiAddRoute(const char *name, const pfuiRoutePoint *pts, int npts, int closed, pfNode *parent, pfNode *wrap,
                 pfNode *model, pfMatrix rest, pfMatrix toworld, int host, float smooth, pfNode *root)
{
    Vehicle *v;
    Path *p;
    int i, n;
    if (nvehicles == MAX_VEHICLES || npts < 2)
        return -1;
    v = &vehicles[nvehicles];
    memset(v, 0, sizeof(*v));
    strncpy(v->name, name && name[0] ? name : "route", sizeof(v->name) - 1);
    strcpy(v->model, model ? "route" : "");
    strncpy(v->pathfile, v->name, sizeof(v->pathfile) - 1);
    p = &v->path;
    p->waypoints = 1;
    p->closed = closed && npts > 2;
    n = p->closed ? npts : npts - 1;
    for (i = 0; i < n && p->nseg < MAX_SEGS; i++) {
        const pfuiRoutePoint *a = &pts[i], *b = &pts[(i + 1) % npts];
        PathSeg *s;
        if (pfDistancePt3(a->pos, b->pos) < 1e-4f)
            continue;
        add_line(p, a->pos, b->pos);
        s = &p->seg[p->nseg - 1];
        s->sp0 = a->speed;
        s->sp1 = b->speed;
        s->pi0 = a->pitch;
        s->pi1 = b->pitch;
        s->ro0 = a->roll;
        s->ro1 = b->roll;
        s->wait = a->wait;
    }
    for (i = 0; i < p->nseg; i++)
        p->total += p->seg[i].len;
    if (p->nseg == 0 || p->total <= 0)
        return -1;
    v->route = 1;
    v->host = host || !model;
    v->smooth = smooth;
    pfCopyMat(v->toworld, toworld);
    if (model && parent && wrap) {
        /* a DCS in the place of the model and its matrices: their matrix
         * at rest, then the place on the route */
        pfCopyMat(v->rest, rest);
        v->has_rest = 1;
        v->node = model;
        v->dcs = pfNewDCS();
        pfReplaceChild(parent, wrap, v->dcs);
        pfAddChild(v->dcs, model);
        /* the rays to the ground do not hit the vehicles */
        pfNodeTravMask(v->dcs, PFTRAV_ISECT, 0, PFTRAV_SELF, PF_SET);
        v->shadow = root ? model_shadow(model, v->toshadow) : NULL;
        if (v->shadow) {
            pfSphere sb;
            v->root = root;
            v->low = 0;
            if (v->shadow->nchildren > 0) {
                pfGetNodeBSphere(v->shadow->children[0], &sb);
                v->low = sb.center[2];
            }
            v->sdcs = pfNewDCS();
            pfAddChild(v->sdcs, v->shadow);
            pfAddChild(root, v->sdcs);
            pfNodeTravMask(v->sdcs, PFTRAV_ISECT, 0, PFTRAV_SELF, PF_SET);
        }
        pfGetNodeBSphere(model, &v->bs);
        if (v->bs.radius <= 0)
            v->bs.radius = 1;
    }
    v->ok = 1;
    pfNotify(PFNFY_NOTICE, PFNFY_PRINT, "route %s: %d points, %.0f long, %s%s", v->name, npts, p->total,
             v->host ? "a tour" : "traffic", v->dcs ? " with a model" : "");
    return nvehicles++;
}

/* the matrix of a model facing +X along a direction */
static void vehicle_mat(pfMatrix m, const pfVec3 pos, const pfVec3 dir)
{
    pfVec3 x, y, z, up;
    pfCopyVec3(x, dir);
    if (pfNormalizeVec3(x) < 1e-6f)
        pfSetVec3(x, 1, 0, 0);
    pfSetVec3(up, 0, 0, 1);
    pfCrossVec3(y, up, x);
    if (pfNormalizeVec3(y) < 1e-6f)
        pfSetVec3(y, 0, 1, 0);
    pfCrossVec3(z, x, y);
    pfMakeIdentMat(m);
    pfCopyVec3(m[0], x);
    pfCopyVec3(m[1], y);
    pfCopyVec3(m[2], z);
    pfCopyVec3(m[3], pos);
}

/* the matrix of a model of a route, facing +Y along a direction, with the
 * roll of the route (degrees, the right side down) */
static void route_mat(pfMatrix m, const pfVec3 pos, const pfVec3 dir, float roll)
{
    pfVec3 f, r, u, up, r2, u2;
    float c = (float)cos(PF_DEG2RAD(roll)), sn = (float)sin(PF_DEG2RAD(roll));
    int k;
    pfCopyVec3(f, dir);
    if (pfNormalizeVec3(f) < 1e-6f)
        pfSetVec3(f, 0, 1, 0);
    pfSetVec3(up, 0, 0, 1);
    pfCrossVec3(r, f, up);
    if (pfNormalizeVec3(r) < 1e-6f)
        pfSetVec3(r, 1, 0, 0);
    pfCrossVec3(u, r, f);
    for (k = 0; k < 3; k++) {
        r2[k] = r[k] * c - u[k] * sn;
        u2[k] = u[k] * c + r[k] * sn;
    }
    pfMakeIdentMat(m);
    pfCopyVec3(m[0], r2);
    pfCopyVec3(m[1], f);
    pfCopyVec3(m[2], u2);
    pfCopyVec3(m[3], pos);
}

/* the shadow flat on the ground under the model, turned to its heading,
 * 0.3 units over the ground; hidden when nothing is under it. frame: from
 * the space of the vehicle (its DCS) to the world. */
static void place_shadow(Vehicle *v, pfMatrix dcsmat)
{
    pfMatrix a, frame, w;
    pfSegSet ss;
    pfHit **hits[PFIS_MAX_SEGS];
    pfVec3 o, f, up, r, hit;
    float sc;
    int k;
    if (!v->sdcs)
        return;
    pfMultMat(a, v->toshadow, dcsmat);
    pfMultMat(frame, a, v->toworld);
    pfCopyVec3(o, frame[3]);
    sc = pfLengthVec3(frame[0]);
    memset(&ss, 0, sizeof(ss));
    ss.mode = PFTRAV_IS_PRIM;
    ss.activeMask = 1;
    ss.isectMask = 0xffffffffu;
    pfCopyVec3(ss.segs[0].pos, o);
    pfSetVec3(ss.segs[0].dir, 0, 0, -1);
    ss.segs[0].length = 20000 * sc;
    if (sc <= 0 || pfNodeIsectSegs(v->root, &ss, hits) == 0 || !(hits[0][0]->flags & PFHIT_POINT)) {
        pfNodeTravMask(v->sdcs, PFTRAV_DRAW, 0, PFTRAV_SELF, PF_SET);
        return;
    }
    pfQueryHit(hits[0][0], PFQHIT_POINT, hit);
    pfSetVec3(up, 0, 0, 1);
    pfSetVec3(f, frame[1][0], frame[1][1], 0);
    if (pfNormalizeVec3(f) < 1e-6f)
        pfSetVec3(f, 0, 1, 0);
    pfCrossVec3(r, f, up);
    pfMakeIdentMat(w);
    for (k = 0; k < 3; k++) {
        w[0][k] = r[k] * sc;
        w[1][k] = f[k] * sc;
        w[2][k] = up[k] * sc;
        w[3][k] = hit[k] + up[k] * sc * (0.3f - v->low);
    }
    pfDCSMat(v->sdcs, w);
    pfNodeTravMask(v->sdcs, PFTRAV_DRAW, 0xffffffffu, PFTRAV_SELF, PF_SET);
}

/* a route moves on: its speed is the speed of the route here (at least 1
 * unit a second, so that a point of speed 0 is passed); it stops on a
 * point with a wait for that time; an open tour starts again 2 s after
 * its end */
static void advance_route(Vehicle *v, float dt)
{
    const Path *p = &v->path;
    float from = v->dist, to, sp, at;
    pfVec3 pos, dir;
    int i, k;
    if (v->pause > 0) {
        v->pause -= dt;
        v->speed = 0;
        return;
    }
    route_point(p, v->dist, pos, dir, &sp, NULL, NULL);
    v->speed = PF_MAX2(sp, 1.0f);
    to = v->dist + v->speed * dt;
    v->dist = to;
    /* the first point with a wait on the way */
    for (i = 0, at = 0; i < p->nseg; at += p->seg[i].len, i++)
        for (k = 0; k < 2; k++) {
            float a = at + k * p->total;
            if (p->seg[i].wait > 0 && a > from && a <= to && a <= v->dist) {
                v->dist = a;
                v->pause = p->seg[i].wait;
            }
        }
    if (p->closed) {
        v->dist = (float)fmod(v->dist, p->total);
    } else if (v->dist >= p->total - 1e-3f) {
        v->dist = p->total;
        v->stopped += dt;
        if (v->host && v->stopped > 2) {
            v->dist = 0;
            v->stopped = 0;
        }
    } else {
        v->stopped = 0;
    }
}

/* the models are loaded and put in the scene with the first channel scene */
void pfuiAttachVehicles(pfScene *scene)
{
    int i;
    if (attached || !scene)
        return;
    attached = 1;
    for (i = 0; i < nvehicles; i++) {
        Vehicle *v = &vehicles[i];
        pfNode *model;
        if (v->route)
            continue;
        pfMakeIdentMat(v->toworld);
        pfdInitConverter(v->model);
        if (!load_path(&v->path, v->pathfile))
            continue;
        if ((model = pfdLoadFile(v->model)) == NULL) {
            pfNotify(PFNFY_WARN, PFNFY_RESOURCE, "vehicle %s: cannot load %s", v->name, v->model);
            continue;
        }
        if (v->has_rest) {
            pfSCS *scs = pfNewSCS(v->rest);
            pfAddChild(scs, model);
            model = (pfNode *)scs;
        }
        pfGetNodeBSphere(model, &v->bs);
        if (v->bs.radius <= 0)
            v->bs.radius = 1;
        v->dcs = pfNewDCS();
        pfAddChild(v->dcs, model);
        pfAddChild(scene, v->dcs);
        v->speed = v->path.rate >= 1000 ? v->path.speed : 0;
        v->ok = 1;
        pfNotify(PFNFY_NOTICE, PFNFY_PRINT, "vehicle %s: %s on %s, %.0f long, %.1f per second",
                 v->name, v->model, v->pathfile, v->path.total, v->path.speed);
    }
    if (nvehicles)
        pfNotify(PFNFY_NOTICE, PFNFY_PRINT, "v: follow the next vehicle, V: the next view");
}

/* the vehicles at the time of the frame */
void pfuiUpdateVehicles(void)
{
    double now = pfGetTime();
    float dt = last_update >= 0 ? (float)(now - last_update) : 0;
    int i;
    if (now == last_update)
        return;
    last_update = now;
    if (dt > 0.25f)
        dt = 0.25f;
    for (i = 0; i < nvehicles; i++) {
        Vehicle *v = &vehicles[i];
        pfMatrix m;
        pfVec3 dir;
        float target = v->path.speed, step = v->path.rate * dt;
        if (!v->ok)
            continue;
        if (v->route) {
            /* traffic always moves, a tour while the eye rides it */
            if (!v->host || i == follow)
                advance_route(v, dt);
            route_point(&v->path, v->dist, v->pos, v->dir, NULL, &v->pitch, &v->roll);
            pfXformPt3(v->wpos, v->pos, v->toworld);
            pfXformVec3(v->wdir, v->dir, v->toworld);
            pfNormalizeVec3(v->wdir);
            if (v->dcs) {
                pfMatrix place;
                route_mat(place, v->pos, v->dir, v->roll);
                pfMultMat(m, v->rest, place);
                pfDCSMat(v->dcs, m);
                place_shadow(v, m);
                /* on board, the model is not seen from the inside */
                pfNodeTravMask(v->dcs, PFTRAV_DRAW, i == follow && onboard && tether < 0 ? 0 : 0xffffffffu,
                               PFTRAV_SELF, PF_SET);
            }
            continue;
        }
        /* the speed goes to its target at its rate */
        if (v->speed < target) v->speed = PF_MIN2(target, v->speed + step);
        else if (v->speed > target) v->speed = PF_MAX2(target, v->speed - step);
        v->dist += v->speed * dt;
        path_point(&v->path, v->dist, v->pos, dir);
        /* the model faces where it goes */
        if (v->speed < 0)
            pfScaleVec3(dir, -1, dir);
        pfCopyVec3(v->dir, dir);
        pfCopyVec3(v->wpos, v->pos);
        pfCopyVec3(v->wdir, dir);
        vehicle_mat(m, v->pos, dir);
        pfDCSMat(v->dcs, m);
    }
}

/* --- following --------------------------------------------------------------- */

/* d = a + s b */
static void add_scaled(pfVec3 d, const pfVec3 a, float s, const pfVec3 b)
{
    pfSetVec3(d, a[0] + s * b[0], a[1] + s * b[1], a[2] + s * b[2]);
}

int pfuiFollowedVehicle(void)
{
    return follow >= 0 && follow < nvehicles && vehicles[follow].ok ? follow : -1;
}

/* the eye that follows a vehicle: behind and above it, or on board */
int pfuiFollowEye(pfCoord *eye)
{
    Vehicle *v;
    pfVec3 dir, look, horiz;
    float r, hd;
    if (pfuiFollowedVehicle() < 0)
        return 0;
    v = &vehicles[follow];
    pfuiUpdateVehicles();
    r = v->bs.radius;
    pfCopyVec3(dir, v->wdir);
    if (v->route && (onboard || !v->dcs) && tether < 0) {
        /* on the route, with its pitch and roll, the angles delayed by
         * the smooth time of the route */
        pfVec3 target;
        pfCopyVec3(eye->xyz, v->wpos);
        pfSetVec3(target, (float)PF_RAD2DEG(atan2(-dir[0], dir[1])), v->pitch, v->roll);
        if (!v->has_angles || v->smooth <= 0) {
            pfCopyVec3(v->angles, target);
            v->has_angles = 1;
        } else {
            static double last = -1;
            double now = pfGetTime();
            float dt = last >= 0 ? (float)PF_MIN2(now - last, 0.25) : 0, k = 1 - (float)exp(-dt / v->smooth);
            pfVec3 delta;
            last = now;
            pfSubVec3(delta, target, v->angles);
            delta[0] -= 360 * (float)floor(delta[0] / 360 + 0.5f);
            add_scaled(v->angles, v->angles, k, delta);
        }
        pfCopyVec3(eye->hpr, v->angles);
        return 1;
    }
    pfSetVec3(horiz, dir[0], dir[1], 0);
    if (pfNormalizeVec3(horiz) < 1e-6f)
        pfSetVec3(horiz, 1, 0, 0);
    if (tether >= 0) {
        /* the frame of the path: Y forward, Z up */
        const TetherView *t = &tethers[tether];
        pfVec3 right, up, l;
        float h = (float)PF_DEG2RAD(t->hpr[0]), p = (float)PF_DEG2RAD(t->hpr[1]);
        pfSetVec3(up, 0, 0, 1);
        pfCrossVec3(right, dir, up);
        if (pfNormalizeVec3(right) < 1e-6f)
            pfSetVec3(right, horiz[1], -horiz[0], 0);
        pfCrossVec3(up, right, dir);
        pfCopyVec3(eye->xyz, v->wpos);
        add_scaled(eye->xyz, eye->xyz, t->xyz[0], right);
        add_scaled(eye->xyz, eye->xyz, t->xyz[1], dir);
        add_scaled(eye->xyz, eye->xyz, t->xyz[2], up);
        /* +Y turned by the heading and the pitch of the view */
        pfSetVec3(l, -(float)sin(h) * (float)cos(p), (float)cos(h) * (float)cos(p), (float)sin(p));
        pfScaleVec3(look, l[0], right);
        add_scaled(look, look, l[1], dir);
        add_scaled(look, look, l[2], up);
    } else if (onboard) {
        /* above the center of the model, looking ahead */
        pfSetVec3(eye->xyz, v->wpos[0] + horiz[0] * r * 0.2f, v->wpos[1] + horiz[1] * r * 0.2f,
                  v->bs.center[2] + v->wpos[2] + r * 0.35f);
        pfCopyVec3(look, dir);
    } else {
        /* behind, above, looking at the model */
        pfSetVec3(eye->xyz, v->wpos[0] - horiz[0] * r * 2.5f, v->wpos[1] - horiz[1] * r * 2.5f,
                  v->wpos[2] + v->bs.center[2] + r * 0.9f);
        pfSetVec3(look, v->wpos[0] - eye->xyz[0], v->wpos[1] - eye->xyz[1],
                  v->wpos[2] + v->bs.center[2] - eye->xyz[2]);
    }
    hd = (float)sqrt(look[0] * look[0] + look[1] * look[1]);
    /* the eye looks along +Y at heading 0 */
    eye->hpr[0] = (float)PF_RAD2DEG(atan2(-look[0], look[1]));
    eye->hpr[1] = (float)PF_RAD2DEG(atan2(look[2], hd));
    eye->hpr[2] = 0;
    return 1;
}

/* the View menu shows the view of the followed vehicle; it is off when
 * no vehicle is followed */
static void show_view(void)
{
    if (!view)
        return;
    pfuWidgetValue(view, (float)(tether >= 0 ? tether : onboard ? VIEW_ONBOARD : VIEW_CHASE));
    if (follow >= 0)
        pfuEnableWidget(view);
    else
        pfuDisableWidget(view);
}

/* the motion models numbered past the 3 of perfly: the vehicles */
void pfuiSelectMotion(int model)
{
    int f = -1, ob = onboard;
    if (model >= PFUI_RIDE && model - PFUI_RIDE < nvehicles) {
        f = model - PFUI_RIDE;
        ob = 1;
    } else if (model >= PFUI_FOLLOW && model - PFUI_FOLLOW < nvehicles) {
        f = model - PFUI_FOLLOW;
        ob = 0;
    } else {
        base_model = model;
    }
    if (f >= 0 && !vehicles[f].ok)
        f = -1;
    /* a tour without a model: on board only */
    if (f >= 0 && !vehicles[f].dcs)
        ob = 1;
    /* the menu gives the chase view or the view on board; a tether view
     * stays while the Ride entry of its vehicle is shown */
    if (f < 0 || f != follow || !ob)
        tether = -1;
    if (f != follow || (f >= 0 && ob != onboard)) {
        if (f >= 0)
            pfNotify(PFNFY_NOTICE, PFNFY_PRINT, "following %s (%s view)", vehicles[f].name,
                     ob ? "on board" : "chase");
        else if (follow >= 0)
            pfNotify(PFNFY_NOTICE, PFNFY_PRINT, "following nothing");
    }
    follow = f;
    onboard = ob;
    show_view();
}

/* a view chosen in the View menu, for the followed vehicle */
static void view_action(pfuWidget *w)
{
    int k = (int)pfuGetWidgetValue(w), ob = k != VIEW_CHASE;
    if (follow < 0) {
        show_view();
        return;
    }
    if (ob != onboard) {
        /* through the menu of perfly, which changes the motion model */
        pfuWidgetValue(motion, (float)((ob ? PFUI_RIDE : PFUI_FOLLOW) + follow));
        pfuGetWidgetActionFunc(motion)(motion);
    }
    tether = k >= 0 && k < ntethers ? k : -1;
    show_view();
}

/* the index of the motion model with the vehicles, -1: none followed */
int pfuiFollowModel(void)
{
    if (pfuiFollowedVehicle() < 0)
        return -1;
    return (onboard ? PFUI_RIDE : PFUI_FOLLOW) + follow;
}

/* the Motion menu of perfly gets an entry to follow and one to ride each
 * vehicle; strs and vals are given back extended, n their count */
int pfuiVehicleMenu(pfuWidget *w, pfuGUIString **strs, int **vals, int n)
{
    static pfuGUIString s[3 + 2 * MAX_VEHICLES];
    static int v[3 + 2 * MAX_VEHICLES];
    static char names[2 * MAX_VEHICLES][80];
    int i, k = 0;
    if (!nvehicles || n != 3)
        return n;
    for (i = 0; i < n; i++) {
        s[i] = (*strs)[i];
        v[i] = *vals ? (*vals)[i] : i;
    }
    for (i = 0; i < nvehicles; i++) {
        if (!vehicles[i].ok)
            continue;
        if (vehicles[i].dcs) {
            sprintf(names[k], "Follow %.60s", vehicles[i].name);
            s[n] = names[k++];
            v[n++] = PFUI_FOLLOW + i;
        }
        sprintf(names[k], "Ride %.60s", vehicles[i].name);
        s[n] = names[k++];
        v[n++] = PFUI_RIDE + i;
    }
    *strs = s;
    *vals = v;
    motion = w;
    if (ntethers && !view && (view = pfuiNewExtraWidget(w, PFUGUI_MENU_BUTTON)) != NULL) {
        static pfuGUIString vs[MAX_VEHICLES + 2];
        static int vv[MAX_VEHICLES + 2];
        vs[0] = "Chase";
        vv[0] = VIEW_CHASE;
        vs[1] = "On board";
        vv[1] = VIEW_ONBOARD;
        for (i = 0; i < ntethers; i++) {
            vs[i + 2] = tethers[i].name;
            vv[i + 2] = i;
        }
        pfuWidgetLabel(view, "View");
        pfuWidgetSelections(view, vs, vv, NULL, ntethers + 2);
        pfuWidgetActionFunc(view, view_action);
        show_view();
    }
    return n;
}

/* v and V; 1 when the key was taken */
int pfuiVehicleKey(int key)
{
    int i, f = follow, ob = onboard, model;
    if (!nvehicles || (key != 'v' && key != 'V'))
        return 0;
    if (key == 'V') {
        /* chase, on board, then each tether view */
        if (f >= 0 && !ob) {
            ob = 1;
        } else if (f >= 0 && tether + 1 < ntethers) {
            tether++;
            pfNotify(PFNFY_NOTICE, PFNFY_PRINT, "following %s (%s)", vehicles[f].name, tethers[tether].name);
            show_view();
            return 1;
        } else {
            ob = !ob;
        }
    } else {
        /* the next vehicle that moves, then none */
        for (i = 0; i <= nvehicles; i++) {
            f = f + 1 >= nvehicles ? -1 : f + 1;
            if (f < 0 || vehicles[f].ok)
                break;
        }
    }
    model = f < 0 ? base_model : (ob ? PFUI_RIDE : PFUI_FOLLOW) + f;
    if (f < 0)
        onboard = ob;
    if (motion) {
        /* through the menu of perfly, which changes the motion model */
        pfuWidgetValue(motion, (float)model);
        pfuGetWidgetActionFunc(motion)(motion);
    } else {
        pfuiSelectMotion(model);
    }
    return 1;
}

/* the name of the followed vehicle at the bottom of the master channel */
void pfuiDrawVehicleName(pfChannel *chan)
{
    char buf[128];
    int k = pfuiFollowedVehicle();
    if (k < 0 || !chan)
        return;
    sprintf(buf, "%s - %.60s  (v: next, V: view)", vehicles[k].name,
            tether >= 0 ? tethers[tether].name : onboard ? "on board" : "chase");
    pfuDrawMessage(chan, buf, PFU_MSG_CHAN, PFU_CENTER_JUSTIFIED, 0.5f, 0.04f, PFU_FONT_SMALL, PFU_RGB);
}
