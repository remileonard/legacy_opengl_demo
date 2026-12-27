/*
 * pf_runtime.c - libpf of IRIS Performer 2.0 on freeglut: the pipes and
 * their windows, the channels, the frame loop, the Earth/sky, the fog, the
 * frustums and the statistics. See Performer/pf.h.
 */
/* freeglut first: windows.h before the GL headers of Performer/pf.h */
#include <GL/freeglut.h>

#include "pf_internal.h"
#include <X11/Xlib.h>
#include <math.h>
#include <stdarg.h>
#ifndef _WIN32
#include <time.h>
#endif

#ifndef GL_MULTISAMPLE
#define GL_MULTISAMPLE 0x809D
#endif

#define PFI_VIDEO_RATE 60

static pfPipe pipes[PFI_MAX_PIPES];
static pfPipeWindow pwins[PFI_MAX_PIPES];
static int npipes = 1, npipes_made;
static pfChannel *chans[PFI_MAX_CHANS];
static int nchans;
static pfChannel *cur_chan;
static int frame_count;
static float frame_rate = 30;
static int phase = PFPHASE_FREE_RUN;
static int mp_mode = PFMP_DEFAULT;
static int notify_level = PFNFY_NOTICE;
static void (*isect_func)(void *);
static void (*win_hook)(pfPipeWindow *pw);
static double last_frame_end = -1, last_sync_sleep, frame_start;

/* --- notification ----------------------------------------------------------- */

void pfNotifyLevel(int level) { notify_level = level; }
int pfGetNotifyLevel(void) { return notify_level; }

void pfNotify(int level, int code, const char *fmt, ...)
{
    static const char *names[] = {
        "", "Fatal", "Warning", "Notice", "Info", "Debug", "FPDebug"
    };
    static int last_level = PFNFY_INFO;
    va_list ap;
    if (code == PFNFY_MORE)
        level = last_level;
    else
        last_level = level;
    if (level > notify_level || !fmt)
        return;
    if (code == PFNFY_MORE)
        fprintf(stderr, "PF           ");
    else
        fprintf(stderr, "PF %-9s ", level > 0 && level <= 6 ? names[level] : "");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    if (fmt[0] && fmt[strlen(fmt) - 1] != '\n')
        fputc('\n', stderr);
    fflush(stderr);
    if (level == PFNFY_FATAL)
        exit(1);
}

/* --- math -------------------------------------------------------------------- */

void pfSetVec4(pfVec4 v, float x, float y, float z, float w) { v[0] = x; v[1] = y; v[2] = z; v[3] = w; }
void pfCopyVec4(pfVec4 d, const pfVec4 s) { d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = s[3]; }

void pfCombineVec3(pfVec3 d, float a, const pfVec3 u, float b, const pfVec3 v)
{
    d[0] = a * u[0] + b * v[0];
    d[1] = a * u[1] + b * v[1];
    d[2] = a * u[2] + b * v[2];
}

float pfTan(float deg) { return (float)tan(PF_DEG2RAD(deg)); }
float pfArcSin(float x) { return (float)PF_RAD2DEG(asin(x < -1 ? -1 : x > 1 ? 1 : x)); }

/* rotation of deg around (x, y, z), for row vectors (v' = v m) */
void pfMakeRotMat(pfMatrix m, float deg, float x, float y, float z)
{
    float l = (float)sqrt(x * x + y * y + z * z), s, c, t;
    pfMakeIdentMat(m);
    if (l <= 0)
        return;
    x /= l; y /= l; z /= l;
    s = (float)sin(PF_DEG2RAD(deg));
    c = (float)cos(PF_DEG2RAD(deg));
    t = 1 - c;
    m[0][0] = t * x * x + c;     m[0][1] = t * x * y + s * z; m[0][2] = t * x * z - s * y;
    m[1][0] = t * x * y - s * z; m[1][1] = t * y * y + c;     m[1][2] = t * y * z + s * x;
    m[2][0] = t * x * z + s * y; m[2][1] = t * y * z - s * x; m[2][2] = t * z * z + c;
}

void pfMakeScaleMat(pfMatrix m, float x, float y, float z)
{
    pfMakeIdentMat(m);
    m[0][0] = x; m[1][1] = y; m[2][2] = z;
}

void pfPreMultMat(pfMatrix m, pfMatrix a)
{
    pfMatrix t;
    pfMultMat(t, a, m);
    pfCopyMat(m, t);
}

void pfPostMultMat(pfMatrix m, pfMatrix a)
{
    pfMatrix t;
    pfMultMat(t, m, a);
    pfCopyMat(m, t);
}

void pfPreTransMat(pfMatrix d, float x, float y, float z, pfMatrix m)
{
    pfMatrix t;
    pfMakeTransMat(t, x, y, z);
    pfMultMat(d, t, m);
}

void pfPostTransMat(pfMatrix d, pfMatrix m, float x, float y, float z)
{
    pfMatrix t;
    pfMakeTransMat(t, x, y, z);
    pfMultMat(d, m, t);
}

void pfPreRotMat(pfMatrix d, float deg, float x, float y, float z, pfMatrix m)
{
    pfMatrix t;
    pfMakeRotMat(t, deg, x, y, z);
    pfMultMat(d, t, m);
}

void pfPostRotMat(pfMatrix d, pfMatrix m, float deg, float x, float y, float z)
{
    pfMatrix t;
    pfMakeRotMat(t, deg, x, y, z);
    pfMultMat(d, m, t);
}

/* the position and the Euler angles of an orthonormal matrix */
void pfGetOrthoMatCoord(pfMatrix m, pfCoord *c)
{
    float cp;
    pfSetVec3(c->xyz, m[3][0], m[3][1], m[3][2]);
    c->hpr[1] = pfArcSin(m[1][2]);
    cp = (float)cos(PF_DEG2RAD(c->hpr[1]));
    if (cp > 1e-6f) {
        c->hpr[0] = (float)PF_RAD2DEG(atan2(-m[1][0], m[1][1]));
        c->hpr[2] = (float)PF_RAD2DEG(atan2(-m[0][2], m[2][2]));
    } else {
        c->hpr[0] = (float)PF_RAD2DEG(atan2(m[0][1], m[0][0]));
        c->hpr[2] = 0;
    }
}

void pfInvertFullMat(pfMatrix d, pfMatrix m)
{
    pfInvertAffMat(d, m);
}

/* --- objects ------------------------------------------------------------------ */

void *pfCalloc(size_t n, size_t size, void *arena)
{
    return pfMalloc(n * size, arena);
}

int pfDelete(void *obj)
{
    (void)obj;
    return 0;
}

int pfCopy(void *dst, void *src)
{
    if (!dst || !src)
        return -1;
    memcpy(dst, src, sizeof(pfGeoState));
    return 0;
}

pfType pfGetType(const void *obj) { return obj ? *(const int *)obj : 0; }

static const char *node_type_name(int type)
{
    static const char *names[] = {
        "pfNode", "pfGroup", "pfScene", "pfDCS", "pfSCS", "pfSwitch", "pfSequence",
        "pfLOD", "pfLayer", "pfGeode", "pfMorph", "pfBillboard", "pfLightSource"
    };
    return type >= 0 && type <= PFNODE_LSOURCE ? names[type] : "pfObject";
}

static void print_node(pfNode *n, int depth, unsigned int which, unsigned int verbose, FILE *fp)
{
    int i;
    if (!n)
        return;
    fprintf(fp, "%*s%s", 2 * depth, "", node_type_name(n->type));
    if (n->name)
        fprintf(fp, " \"%s\"", n->name);
    if (n->ngsets)
        fprintf(fp, " %d geosets", n->ngsets);
    if (n->nchildren)
        fprintf(fp, " %d children", n->nchildren);
    fputc('\n', fp);
    if (verbose)
        for (i = 0; i < n->ngsets; i++)
            fprintf(fp, "%*s  pfGeoSet prim %d nprims %d\n", 2 * depth, "",
                    n->gsets[i]->prim, n->gsets[i]->nprims);
    if (which & PFTRAV_DESCEND)
        for (i = 0; i < n->nchildren; i++)
            print_node(n->children[i], depth + 1, which, verbose, fp);
}

void pfPrint(void *obj, unsigned int which, unsigned int verbose, FILE *fp)
{
    int type = pfGetType(obj);
    if (!fp)
        fp = stderr;
    if (type == PFI_TYPE_FSTATS) {
        pfFrameStats *fs = (pfFrameStats *)obj;
        fprintf(fp, "Frame statistics: %.1f Hz, frame %.2f ms, app %.2f ms, cull %.2f ms, draw %.2f ms\n",
                fs->fps, fs->ms_frame, fs->ms_app, fs->ms_cull, fs->ms_draw);
        fprintf(fp, "    %d geosets, %d primitives, %d vertices drawn\n",
                fs->gsets, fs->prims, fs->verts);
        return;
    }
    if (type > 0 && type <= PFNODE_LSOURCE)
        print_node((pfNode *)obj, 0, which, verbose, fp);
    else
        fprintf(fp, "pfObject type %d\n", type);
}

pfList *pfNewList(int eltsize, int len, void *arena)
{
    pfList *l = (pfList *)pfMalloc(sizeof(pfList), arena);
    (void)eltsize;
    l->type = PFI_TYPE_LIST;
    l->max = len > 0 ? len : 4;
    l->elts = (void **)calloc(l->max, sizeof(void *));
    return l;
}

void pfAdd(pfList *l, void *elt)
{
    if (l->num == l->max) {
        l->max *= 2;
        l->elts = (void **)realloc(l->elts, sizeof(void *) * l->max);
    }
    l->elts[l->num++] = elt;
}

int pfGetNum(const pfList *l) { return l ? l->num : 0; }
void *pfGetListElt(const pfList *l, int i) { return l && i >= 0 && i < l->num ? l->elts[i] : NULL; }

/* --- initialization -------------------------------------------------------------- */

int pfInit(void)
{
    static int done;
    int argc = 1;
    char *argv[2];
    argv[0] = (char *)"perfly";
    argv[1] = NULL;
    if (done)
        return 1;
    done = 1;
    glutInit(&argc, argv);
    glutSetOption(GLUT_ACTION_ON_WINDOW_CLOSE, GLUT_ACTION_EXIT);
    /* Performer's light sources are on when made */
    pfLSourceDefaultOn(1);
    pfGetTime();
    return 1;
}

int pfMultiprocess(int mode) { mp_mode = mode; return 0; }
int pfGetMultiprocess(void) { return mp_mode == PFMP_DEFAULT ? PFMP_APPCULLDRAW : mp_mode; }
int pfMultipipe(int n) { npipes = n < 1 ? 1 : n > PFI_MAX_PIPES ? PFI_MAX_PIPES : n; return 0; }
int pfGetMultipipe(void) { return npipes; }
int pfHyperpipe(int n) { (void)n; return 0; }
int pfConfig(void) { return 1; }
void pfExit(void) { exit(0); }
void pfIsectFunc(void (*func)(void *)) { isect_func = func; }

void pfStageConfigFunc(int pipe, unsigned int stage, pfStageFuncType func)
{
    int i;
    for (i = 0; i < npipes; i++)
        if (pipe < 0 || pipe == i)
            if (func)
                func(i, stage);
}

int pfConfigStage(int pipe, unsigned int stage) { (void)pipe; (void)stage; return 0; }

int pfQueryFeature(int which, int *dst)
{
    switch (which) {
    case PFQFTR_TEXTURE: *dst = PFQFTR_FAST; break;
    case PFQFTR_DISPLACE_POLYGON: *dst = PFQFTR_FAST; break;
    default: *dst = PFQFTR_FALSE; break;
    }
    return 1;
}

int pfMQueryFeature(int *which, int *dst)
{
    int i;
    for (i = 0; which[i]; i++)
        pfQueryFeature(which[i], &dst[i]);
    return i;
}

/* --- windows --------------------------------------------------------------------- */

int pfuScreenWidth(void) { pfInit(); return glutGet(GLUT_SCREEN_WIDTH); }
int pfuScreenHeight(void) { pfInit(); return glutGet(GLUT_SCREEN_HEIGHT); }
Display *pfGetCurWSConnection(void) { static int dpy; pfInit(); return (Display *)&dpy; }

static void display_nothing(void) {}

pfWindow *pfOpenNewNoPortWin(const char *name, int screen)
{
    pfWindow *w = (pfWindow *)calloc(1, sizeof(pfWindow));
    (void)screen;
    pfInit();
    w->type = PFI_TYPE_WIN;
    glutInitDisplayMode(GLUT_RGBA | GLUT_DOUBLE | GLUT_DEPTH | GLUT_STENCIL);
    glutInitWindowSize(16, 16);
    w->glutwin = glutCreateWindow(name ? name : "Query");
    glutDisplayFunc(display_nothing);
    glutHideWindow();
    return w;
}

void pfCloseWin(pfWindow *w)
{
    if (w && w->type == PFI_TYPE_WIN && w->glutwin) {
        glutDestroyWindow(w->glutwin);
        w->glutwin = 0;
    }
}

void pfSelectWin(pfWindow *w)
{
    if (w && w->glutwin)
        glutSetWindow(w->glutwin);
}

pfPipe *pfGetPipe(int i)
{
    if (i < 0 || i >= PFI_MAX_PIPES)
        return NULL;
    if (!pipes[i].type) {
        pipes[i].type = PFI_TYPE_PIPE;
        pipes[i].id = i;
        if (i >= npipes_made)
            npipes_made = i + 1;
    }
    return &pipes[i];
}

int pfGetId(void *obj)
{
    int type = pfGetType(obj);
    if (type == PFI_TYPE_PIPE) return ((pfPipe *)obj)->id;
    if (type == PFI_TYPE_CHAN) return ((pfChannel *)obj)->id;
    return -1;
}

void pfPipeScreen(pfPipe *p, int screen) { if (p) p->screen = screen; }

void pfGetPipeSize(pfPipe *p, int *xs, int *ys)
{
    *xs = pfuScreenWidth();
    *ys = pfuScreenHeight();
    (void)p;
}

pfPipeWindow *pfGetPipePWin(pfPipe *p, int i) { return p && i == 0 ? p->pwin : NULL; }
int pfGetPipeNumPWins(pfPipe *p) { return p && p->pwin ? 1 : 0; }

pfPipeWindow *pfNewPWin(pfPipe *p)
{
    pfPipeWindow *pw = &pwins[p->id];
    memset(pw, 0, sizeof(*pw));
    pw->type = PFI_TYPE_PWIN;
    pw->pipe = p;
    pw->xs = 640;
    pw->ys = 480;
    pw->index = PFWIN_GFX_WIN;
    pw->win.type = PFI_TYPE_WIN;
    strcpy(pw->name, "IRIS Performer");
    p->pwin = pw;
    return pw;
}

void pfPWinName(pfPipeWindow *pw, const char *name)
{
    strncpy(pw->name, name, sizeof(pw->name) - 1);
    if (pw->glutwin) {
        glutSetWindow(pw->glutwin);
        glutSetWindowTitle(pw->name);
    }
}

void pfPWinOriginSize(pfPipeWindow *pw, int xo, int yo, int xs, int ys)
{
    pw->xo = xo; pw->yo = yo;
    pw->xs = xs > 0 ? xs : 640;
    pw->ys = ys > 0 ? ys : 480;
}

void pfGetPWinSize(pfPipeWindow *pw, int *xs, int *ys) { *xs = pw->xs; *ys = pw->ys; }
void pfGetPWinOrigin(pfPipeWindow *pw, int *xo, int *yo) { *xo = pw->xo; *yo = pw->yo; }
void pfPWinConfigFunc(pfPipeWindow *pw, pfPWinFuncType func) { pw->config = func; }
void pfPWinFBConfigId(pfPipeWindow *pw, int id) { (void)pw; (void)id; }
pfPipe *pfGetPWinPipe(pfPipeWindow *pw) { return pw->pipe; }
void pfPWinIndex(pfPipeWindow *pw, int index) { pw->index = index; }
int pfGetPWinIndex(pfPipeWindow *pw) { return pw->index; }
pfWindow *pfGetPWinSelect(pfPipeWindow *pw) { return pw->glutwin ? &pw->win : NULL; }
pfWindow *pfGetPWinOverlayWin(pfPipeWindow *pw) { (void)pw; return NULL; }
int pfGetPWinType(pfPipeWindow *pw) { (void)pw; return PFPWIN_TYPE_X; }

static pfPipeWindow *pwin_of_glut(int win)
{
    int i;
    for (i = 0; i < PFI_MAX_PIPES; i++)
        if (pwins[i].glutwin == win)
            return &pwins[i];
    return NULL;
}

static void reshape(int w, int h)
{
    pfPipeWindow *pw = pwin_of_glut(glutGetWindow());
    if (pw) {
        pw->xs = w;
        pw->ys = h;
    }
}

void pfConfigPWin(pfPipeWindow *pw)
{
    if (pw->config)
        pw->config(pw);
    else
        pfOpenPWin(pw);
}

void pfOpenPWin(pfPipeWindow *pw)
{
    if (pw->glutwin) {
        glutSetWindow(pw->glutwin);
        return;
    }
    pfInit();
    glutInitDisplayMode(GLUT_RGBA | GLUT_DOUBLE | GLUT_DEPTH | GLUT_STENCIL);
    glutInitWindowPosition(pw->xo, pw->yo);
    glutInitWindowSize(pw->xs, pw->ys);
    pw->glutwin = glutCreateWindow(pw->name);
    pw->win.glutwin = pw->glutwin;
    glutDisplayFunc(display_nothing);
    glutReshapeFunc(reshape);
    glViewport(0, 0, pw->xs, pw->ys);
    glEnable(GL_DEPTH_TEST);
    pfuiWinCreated(pw);
}

void pfClosePWin(pfPipeWindow *pw)
{
    if (pw->glutwin)
        glutDestroyWindow(pw->glutwin);
    pw->glutwin = 0;
}

void pfSelectPWin(pfPipeWindow *pw)
{
    if (pw && pw->glutwin)
        glutSetWindow(pw->glutwin);
}

void pfSwapPWinBuffers(pfPipeWindow *pw)
{
    if (pw && pw->glutwin) {
        glutSetWindow(pw->glutwin);
        glutSwapBuffers();
    }
}

/* --- channels ---------------------------------------------------------------------- */

#define PFCHAN_DEFAULT_SHARE (PFCHAN_FOV | PFCHAN_VIEW | PFCHAN_NEARFAR | PFCHAN_SCENE | \
    PFCHAN_EARTHSKY | PFCHAN_STRESS | PFCHAN_LOD | PFCHAN_SWAPBUFFERS | PFCHAN_APPFUNC | \
    PFCHAN_CULLFUNC | PFCHAN_DRAWFUNC | PFCHAN_STATS_DRAWMODE)

/* the channel that holds an attribute: the master of the group when shared */
static pfChannel *src(pfChannel *c, unsigned int bit)
{
    return c->master && (c->master->share & bit) ? c->master : c;
}

int pfiNumChans(void) { return nchans; }
pfChannel *pfiChan(int i) { return i >= 0 && i < nchans ? chans[i] : NULL; }
int pfiNumPipes(void) { return npipes_made; }
pfChannel *pfGetCurChan(void) { return cur_chan; }
double pfiFrameStart(void) { return frame_start; }

pfChannel *pfNewChan(pfPipe *p)
{
    pfChannel *c;
    int i;
    if (nchans == PFI_MAX_CHANS)
        return NULL;
    c = (pfChannel *)calloc(1, sizeof(pfChannel));
    c->type = PFI_TYPE_CHAN;
    c->id = nchans;
    c->pipe = p;
    c->master = c;
    c->share = PFCHAN_DEFAULT_SHARE;
    c->near_ = 1;
    c->far_ = 1000;
    c->fovh = 45;
    c->fovv = -1;
    c->autoaspect = PFFRUST_CALC_VERT;
    pfMakeIdentMat(c->view);
    c->vl = 0; c->vr = 1; c->vb = 0; c->vt = 1;
    c->lodscale = 1;
    for (i = 0; i < 4; i++)
        c->travmode[i] = PFCULL_ALL;
    c->fstats.type = PFI_TYPE_FSTATS;
    c->fstats.update_secs = 2;
    c->pvchan.type = PFI_TYPE_PVCHAN;
    c->pvchan.xs = c->pvchan.outxs = 1280;
    c->pvchan.ys = c->pvchan.outys = 1024;
    chans[nchans++] = c;
    return c;
}

pfPipe *pfGetChanPipe(pfChannel *c) { return c->pipe; }
pfPipeWindow *pfGetChanPWin(pfChannel *c) { return c->pipe->pwin; }

void pfAttachChan(pfChannel *master, pfChannel *c)
{
    c->master = master->master;
}

void pfChanShare(pfChannel *c, unsigned int mask) { c->master->share = mask; }
unsigned int pfGetChanShare(pfChannel *c) { return c->master->share; }

void pfChanTravFunc(pfChannel *c, int trav, pfChanFuncType func)
{
    static const unsigned int bits[4] = { 0, PFCHAN_APPFUNC, PFCHAN_CULLFUNC, PFCHAN_DRAWFUNC };
    if (trav >= 1 && trav <= 3)
        src(c, bits[trav])->func[trav] = func;
}

static pfChanFuncType chan_func(pfChannel *c, int trav)
{
    static const unsigned int bits[4] = { 0, PFCHAN_APPFUNC, PFCHAN_CULLFUNC, PFCHAN_DRAWFUNC };
    return src(c, bits[trav])->func[trav];
}

void pfChanScene(pfChannel *c, pfScene *s)
{
    src(c, PFCHAN_SCENE)->scene = s;
    /* the worlds of the face demo, when a file "paths" is here */
    pfuiFaceAttach(s, c);
    /* the vehicles of the paths go into the first scene */
    pfuiAttachVehicles(s);
}
pfScene *pfGetChanScene(pfChannel *c) { return src(c, PFCHAN_SCENE)->scene; }
void pfChanESky(pfChannel *c, pfEarthSky *es) { src(c, PFCHAN_EARTHSKY)->esky = es; }
pfEarthSky *pfiChanESky(pfChannel *c) { return src(c, PFCHAN_EARTHSKY)->esky; }

void pfChanNearFar(pfChannel *c, float n, float f)
{
    c = src(c, PFCHAN_NEARFAR);
    c->near_ = n > 0 ? n : 1e-3f;
    c->far_ = f > c->near_ ? f : c->near_ * 2;
}

void pfGetChanNearFar(pfChannel *c, float *n, float *f)
{
    c = src(c, PFCHAN_NEARFAR);
    *n = c->near_;
    *f = c->far_;
}

void pfChanFOV(pfChannel *c, float h, float v)
{
    c = src(c, PFCHAN_FOV);
    c->fovh = h;
    c->fovv = v;
}

void pfChanAutoAspect(pfChannel *c, int which) { src(c, PFCHAN_FOV)->autoaspect = which; }

void pfMakeSimpleChan(pfChannel *c, float fov)
{
    pfChanFOV(c, fov, -1);
}

void pfiChanRect(pfChannel *c, int *x, int *y, int *w, int *h)
{
    pfPipeWindow *pw = c->pipe->pwin;
    pfChannel *v = src(c, PFCHAN_VIEWPORT);
    int ws = pw ? pw->xs : 640, hs = pw ? pw->ys : 480;
    *x = (int)(v->vl * ws + 0.5f);
    *y = (int)(v->vb * hs + 0.5f);
    *w = (int)(v->vr * ws + 0.5f) - *x;
    *h = (int)(v->vt * hs + 0.5f) - *y;
    if (*w < 1) *w = 1;
    if (*h < 1) *h = 1;
}

/* the field of view, the missing angle from the aspect of the viewport */
static void chan_fov(pfChannel *c, float *h, float *v)
{
    pfChannel *f = src(c, PFCHAN_FOV);
    int x, y, w, hh;
    float fh = f->fovh, fv = f->fovv;
    pfiChanRect(c, &x, &y, &w, &hh);
    if (fh <= 0 && fv <= 0)
        fh = 45;
    if (fv <= 0)
        fv = (float)PF_RAD2DEG(2 * atan(tan(PF_DEG2RAD(fh) / 2) * hh / w));
    else if (fh <= 0)
        fh = (float)PF_RAD2DEG(2 * atan(tan(PF_DEG2RAD(fv) / 2) * w / hh));
    *h = fh;
    *v = fv;
}

void pfGetChanFOV(pfChannel *c, float *h, float *v) { chan_fov(c, h, v); }

void pfChanView(pfChannel *c, pfVec3 xyz, pfVec3 hpr)
{
    pfCoord co;
    pfCopyVec3(co.xyz, xyz);
    pfCopyVec3(co.hpr, hpr);
    pfMakeCoordMat(src(c, PFCHAN_VIEW)->view, &co);
}

void pfGetChanView(pfChannel *c, pfVec3 xyz, pfVec3 hpr)
{
    pfCoord co;
    pfGetOrthoMatCoord(src(c, PFCHAN_VIEW)->view, &co);
    pfCopyVec3(xyz, co.xyz);
    pfCopyVec3(hpr, co.hpr);
}

void pfChanViewMat(pfChannel *c, pfMatrix m) { pfCopyMat(src(c, PFCHAN_VIEW)->view, m); }
void pfGetChanViewMat(pfChannel *c, pfMatrix m) { pfCopyMat(m, src(c, PFCHAN_VIEW)->view); }

void pfChanViewOffsets(pfChannel *c, pfVec3 xyz, pfVec3 hpr)
{
    pfCopyVec3(c->offxyz, xyz);
    pfCopyVec3(c->offhpr, hpr);
}

void pfGetChanOffsetViewMat(pfChannel *c, pfMatrix m)
{
    pfCoord co;
    pfMatrix off;
    pfCopyVec3(co.xyz, c->offxyz);
    pfCopyVec3(co.hpr, c->offhpr);
    pfMakeCoordMat(off, &co);
    pfMultMat(m, off, src(c, PFCHAN_VIEW)->view);
}

void pfChanViewport(pfChannel *c, float l, float r, float b, float t)
{
    c = src(c, PFCHAN_VIEWPORT);
    c->vl = l; c->vr = r; c->vb = b; c->vt = t;
}

void pfGetChanViewport(pfChannel *c, float *l, float *r, float *b, float *t)
{
    c = src(c, PFCHAN_VIEWPORT);
    *l = c->vl; *r = c->vr; *b = c->vb; *t = c->vt;
}

void pfGetChanOrigin(pfChannel *c, int *xo, int *yo)
{
    int w, h;
    pfiChanRect(c, xo, yo, &w, &h);
}

void pfGetChanSize(pfChannel *c, int *xs, int *ys)
{
    int x, y;
    pfiChanRect(c, &x, &y, xs, ys);
}

void pfGetChanOutputOrigin(pfChannel *c, int *xo, int *yo) { pfGetChanOrigin(c, xo, yo); }
void pfGetChanOutputSize(pfChannel *c, int *xs, int *ys) { pfGetChanSize(c, xs, ys); }
void pfChanProjMode(pfChannel *c, int mode) { c->projmode = mode; }
void pfChanBinOrder(pfChannel *c, int bin, int order) { (void)c; (void)bin; (void)order; }
void pfChanTravMode(pfChannel *c, int trav, int mode) { if (trav >= 0 && trav < 4) c->travmode[trav] = mode; }
int pfGetChanTravMode(pfChannel *c, int trav) { return trav >= 0 && trav < 4 ? c->travmode[trav] : 0; }

void pfChanLODAttr(pfChannel *c, int attr, float val)
{
    c = src(c, PFCHAN_LOD);
    if (attr == PFLOD_SCALE) c->lodscale = val;
    else if (attr == PFLOD_FADE) c->lodfade = val;
    else if (attr == PFLOD_STRESS_PIX_LIMIT) c->pixlimit = val;
}

float pfGetChanLODAttr(pfChannel *c, int attr)
{
    c = src(c, PFCHAN_LOD);
    if (attr == PFLOD_SCALE) return c->lodscale;
    if (attr == PFLOD_FADE) return c->lodfade;
    if (attr == PFLOD_STRESS_PIX_LIMIT) return c->pixlimit;
    return 0;
}

void pfChanStressFilter(pfChannel *c, float frac, float low, float high, float scale, float max)
{
    c = src(c, PFCHAN_STRESS);
    c->stress[0] = frac; c->stress[1] = low; c->stress[2] = high;
    c->stress[3] = scale; c->stress[4] = max;
}

void pfChanStatsMode(pfChannel *c, unsigned int mode, unsigned int val)
{
    (void)mode;
    c->statsmode = val;
}

void pfChanCullPtope(pfChannel *c, pfPolytope *ptope) { c->cullptope = ptope; }
pfFrameStats *pfGetChanFStats(pfChannel *c) { return &c->fstats; }
pfPipeVideoChannel *pfGetChanPVChan(pfChannel *c) { return &c->pvchan; }

void pfGetPVChanSize(pfPipeVideoChannel *v, int *xs, int *ys) { *xs = v->xs; *ys = v->ys; }
void pfPVChanOutputSize(pfPipeVideoChannel *v, int xs, int ys) { v->outxs = xs; v->outys = ys; }
void pfGetPVChanOutputSize(pfPipeVideoChannel *v, int *xs, int *ys) { *xs = v->outxs; *ys = v->outys; }
void pfPVChanDVRMode(pfPipeVideoChannel *v, int mode) { v->dvr = mode; }
void pfPVChanStressFilter(pfPipeVideoChannel *v, float frac, float low, float high,
                          float pipeload, float scale, float max)
{
    (void)v; (void)frac; (void)low; (void)high; (void)pipeload; (void)scale; (void)max;
}

/* the frustum of a channel without its offsets */
void pfGetChanBaseFrust(pfChannel *c, pfFrustum *f)
{
    float h, v, n, fa;
    chan_fov(c, &h, &v);
    pfGetChanNearFar(c, &n, &fa);
    f->type = PFI_TYPE_FRUST;
    f->near_ = n;
    f->far_ = fa;
    f->r = n * pfTan(h / 2);
    f->l = -f->r;
    f->t = n * pfTan(v / 2);
    f->b = -f->t;
}

/*
 * The far plane of the drawing reaches the whole scene, as the automatic
 * clip planes of r4nkine: at least the distance from the eye to the center
 * of the scene plus its radius. The far plane that perfly gives (twice the
 * radius of the scene, from its center) cuts the sky of Hong Kong (a wall
 * of clouds 150 km around the center) when the eye is away from the
 * center. The sphere of the scene is computed once for each scene.
 */
static float scene_far(pfChannel *c)
{
    static pfScene *last;
    static pfSphere s;
    pfScene *scene = pfGetChanScene(c);
    pfMatrix m;
    pfVec3 d;
    if (!scene)
        return 0;
    if (scene != last) {
        pfGetNodeBSphere(scene, &s);
        last = scene;
    }
    if (s.radius <= 0)
        return 0;
    pfGetChanOffsetViewMat(c, m);
    pfSubVec3(d, m[3], s.center);
    return pfLengthVec3(d) + s.radius;
}

void pfiChanProjection(pfChannel *c)
{
    pfFrustum f;
    float far_;
    pfGetChanBaseFrust(c, &f);
    far_ = scene_far(c);
    if (far_ > f.far_)
        f.far_ = far_;
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glFrustum(f.l, f.r, f.b, f.t, f.near_, f.far_);
    glMatrixMode(GL_MODELVIEW);
}

/* the eye looks along +Y with +Z up in Performer, along -Z with +Y up in GL */
void pfiChanModelview(pfChannel *c)
{
    pfMatrix m, inv;
    pfGetChanOffsetViewMat(c, m);
    pfInvertAffMat(inv, m);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glRotatef(-90, 1, 0, 0);
    glMultMatrixf(&inv[0][0]);
}

/* --- frustums --------------------------------------------------------------------- */

pfFrustum *pfNewFrust(void *arena)
{
    pfFrustum *f = (pfFrustum *)pfMalloc(sizeof(pfFrustum), arena);
    f->type = PFI_TYPE_FRUST;
    f->near_ = 1;
    f->far_ = 1000;
    pfMakeSimpleFrust(f, 45);
    return f;
}

void pfMakeSimpleFrust(pfFrustum *f, float fov)
{
    f->r = f->near_ * pfTan(fov / 2);
    f->l = -f->r;
    f->t = f->r;
    f->b = -f->r;
}

void pfMakePerspFrust(pfFrustum *f, float l, float r, float b, float t)
{
    f->l = l; f->r = r; f->b = b; f->t = t;
}

void pfFrustNearFar(pfFrustum *f, float n, float fa)
{
    /* the extents stay those of the same angles */
    if (n > 0 && f->near_ > 0) {
        float k = n / f->near_;
        f->l *= k; f->r *= k; f->b *= k; f->t *= k;
    }
    f->near_ = n;
    f->far_ = fa;
}

void pfGetFrustNearFar(const pfFrustum *f, float *n, float *fa) { *n = f->near_; *fa = f->far_; }

void pfGetFrustNear(const pfFrustum *f, pfVec3 ll, pfVec3 lr, pfVec3 ul, pfVec3 ur)
{
    pfSetVec3(ll, f->l, f->near_, f->b);
    pfSetVec3(lr, f->r, f->near_, f->b);
    pfSetVec3(ul, f->l, f->near_, f->t);
    pfSetVec3(ur, f->r, f->near_, f->t);
}

void pfApplyFrust(pfFrustum *f)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glFrustum(f->l, f->r, f->b, f->t, f->near_, f->far_);
    glMatrixMode(GL_MODELVIEW);
}

/* --- state --------------------------------------------------------------------------- */

pfGeoState *pfNewGState(void *arena)
{
    pfGeoState *gs = (pfGeoState *)pfMalloc(sizeof(pfGeoState), arena);
    gs->lighting = gs->texturing = gs->lpoint = gs->transparency = -1;
    gs->cullface = ~0U;
    return gs;
}

void pfMakeBasicGState(pfGeoState *gs)
{
    memset(gs, 0, sizeof(*gs));
}

pfMaterial *pfNewMtl(void *arena)
{
    pfMaterial *m = (pfMaterial *)pfMalloc(sizeof(pfMaterial), arena);
    m->alpha = 1;
    pfSetVec3(m->ambient, 0.2f, 0.2f, 0.2f);
    pfSetVec3(m->diffuse, 0.8f, 0.8f, 0.8f);
    return m;
}

void pfMtlColorMode(pfMaterial *m, int side, int mode)
{
    (void)side;
    m->colormode = mode != PFMTL_CMODE_OFF;
}

void pfApplyMtl(pfMaterial *m)
{
    float c[4];
    c[3] = m->alpha;
    memcpy(c, m->ambient, sizeof(pfVec3));
    glMaterialfv(GL_FRONT_AND_BACK, GL_AMBIENT, c);
    memcpy(c, m->diffuse, sizeof(pfVec3));
    glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, c);
    memcpy(c, m->specular, sizeof(pfVec3));
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, c);
    memcpy(c, m->emission, sizeof(pfVec3));
    glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, c);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, m->shininess);
    if (m->colormode) {
        glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
        glEnable(GL_COLOR_MATERIAL);
    } else {
        glDisable(GL_COLOR_MATERIAL);
    }
}

pfLightModel *pfNewLModel(void *arena)
{
    pfLightModel *lm = (pfLightModel *)pfMalloc(sizeof(pfLightModel), arena);
    lm->type = PFI_TYPE_LMODEL;
    pfSetVec3(lm->ambient, 0.2f, 0.2f, 0.2f);
    return lm;
}

void pfLModelAmbient(pfLightModel *lm, float r, float g, float b) { pfSetVec3(lm->ambient, r, g, b); }
void pfLModelLocal(pfLightModel *lm, int local) { lm->local = local; }

void pfApplyLModel(pfLightModel *lm)
{
    float a[4];
    a[0] = lm->ambient[0]; a[1] = lm->ambient[1]; a[2] = lm->ambient[2]; a[3] = 1;
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, a);
    glLightModeli(GL_LIGHT_MODEL_LOCAL_VIEWER, lm->local ? GL_TRUE : GL_FALSE);
}

void pfBasicState(void)
{
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_FOG);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDisable(GL_ALPHA_TEST);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
}

void pfAntialias(int mode)
{
    if (mode == PFAA_ON)
        glEnable(GL_MULTISAMPLE);
    else
        glDisable(GL_MULTISAMPLE);
}

pfLight *pfNewLight(void *arena)
{
    static int next = 7;
    pfLight *l = (pfLight *)pfMalloc(sizeof(pfLight), arena);
    l->type = PFI_TYPE_LIGHT;
    l->index = next > 0 ? next-- : 0;
    l->pos[2] = 1;
    pfSetVec3(l->diffuse, 1, 1, 1);
    pfSetVec3(l->specular, 1, 1, 1);
    return l;
}

void pfLightPos(pfLight *l, float x, float y, float z, float w) { pfSetVec4(l->pos, x, y, z, w); }

void pfLightColor(pfLight *l, int which, float r, float g, float b)
{
    float *c = which == PFLT_AMBIENT ? l->ambient : which == PFLT_SPECULAR ? l->specular : l->diffuse;
    pfSetVec3(c, r, g, b);
}

void pfLightOn(pfLight *l)
{
    GLenum id = GL_LIGHT0 + l->index;
    float c[4];
    c[3] = 1;
    memcpy(c, l->ambient, sizeof(pfVec3));
    glLightfv(id, GL_AMBIENT, c);
    memcpy(c, l->diffuse, sizeof(pfVec3));
    glLightfv(id, GL_DIFFUSE, c);
    memcpy(c, l->specular, sizeof(pfVec3));
    glLightfv(id, GL_SPECULAR, c);
    glLightfv(id, GL_POSITION, l->pos);
    glEnable(id);
}

void pfLightOff(pfLight *l) { glDisable(GL_LIGHT0 + l->index); }

void pfClear(int which, const pfVec4 col)
{
    GLbitfield bits = 0;
    if (col)
        glClearColor(col[0], col[1], col[2], col[3]);
    if (which & PFCL_COLOR) bits |= GL_COLOR_BUFFER_BIT;
    if (which & (PFCL_DEPTH | PFCL_MSDEPTH)) bits |= GL_DEPTH_BUFFER_BIT;
    if (which & PFCL_STENCIL) bits |= GL_STENCIL_BUFFER_BIT;
    glClear(bits);
}

void pfPushMatrix(void) { glPushMatrix(); }
void pfPopMatrix(void) { glPopMatrix(); }
void pfPushIdentMatrix(void) { glPushMatrix(); glLoadIdentity(); }
void pfLoadMatrix(pfMatrix m) { glLoadMatrixf(&m[0][0]); }
void pfMultMatrix(pfMatrix m) { glMultMatrixf(&m[0][0]); }
void pfTranslate(float x, float y, float z) { glTranslatef(x, y, z); }
void pfScale(float x, float y, float z) { glScalef(x, y, z); }

void pfRotate(int axis, float deg)
{
    glRotatef(deg, axis == PF_X, axis == PF_Y, axis == PF_Z);
}

/* --- Earth/sky and fog -------------------------------------------------------------------- */

pfEarthSky *pfNewESky(void)
{
    pfEarthSky *es = (pfEarthSky *)calloc(1, sizeof(pfEarthSky));
    es->type = PFI_TYPE_ESKY;
    es->mode = PFES_FAST;
    pfSetVec4(es->skytop, 0.0f, 0.1f, 0.6f, 1);
    pfSetVec4(es->skybot, 0.3f, 0.5f, 0.9f, 1);
    pfSetVec4(es->horiz, 0.8f, 0.6f, 0.6f, 1);
    pfSetVec4(es->grndfar, 0.4f, 0.3f, 0.1f, 1);
    pfSetVec4(es->grndnear, 0.3f, 0.2f, 0.0f, 1);
    pfSetVec4(es->clear, 0, 0, 0, 1);
    es->horizangle = 10;
    return es;
}

void pfESkyMode(pfEarthSky *es, int which, int mode) { if (which == PFES_BUFFER_CLEAR) es->mode = mode; }
int pfGetESkyMode(pfEarthSky *es, int which) { return which == PFES_BUFFER_CLEAR ? es->mode : 0; }

void pfESkyAttr(pfEarthSky *es, int which, float val)
{
    if (which == PFES_GRND_HT) es->grndht = val;
    else if (which == PFES_HORIZ_ANGLE) es->horizangle = val;
}

float pfGetESkyAttr(pfEarthSky *es, int which)
{
    return which == PFES_GRND_HT ? es->grndht : which == PFES_HORIZ_ANGLE ? es->horizangle : 0;
}

static float *esky_color(pfEarthSky *es, int which)
{
    switch (which) {
    case PFES_SKY_TOP: return es->skytop;
    case PFES_SKY_BOT: return es->skybot;
    case PFES_HORIZ: return es->horiz;
    case PFES_GRND_FAR: return es->grndfar;
    case PFES_GRND_NEAR: return es->grndnear;
    case PFES_CLEAR: return es->clear;
    }
    return NULL;
}

void pfESkyColor(pfEarthSky *es, int which, float r, float g, float b, float a)
{
    float *c = esky_color(es, which);
    if (c)
        pfSetVec4(c, r, g, b, a);
}

void pfGetESkyColor(pfEarthSky *es, int which, float *r, float *g, float *b, float *a)
{
    float *c = esky_color(es, which);
    if (c) {
        *r = c[0]; *g = c[1]; *b = c[2]; *a = c[3];
    }
}

void pfESkyFog(pfEarthSky *es, int which, pfFog *fog) { if (which == PFES_GENERAL) es->fog = fog; }

pfFog *pfNewFog(void *arena)
{
    pfFog *f = (pfFog *)pfMalloc(sizeof(pfFog), arena);
    f->type = PFI_TYPE_FOG;
    f->fogtype = PFFOG_PIX_EXP2;
    pfSetVec3(f->color, 1, 1, 1);
    f->onset = 0;
    f->opaque = 1000;
    return f;
}

void pfFogType(pfFog *f, int type) { f->fogtype = type; }
void pfFogColor(pfFog *f, float r, float g, float b) { pfSetVec3(f->color, r, g, b); }
void pfFogRange(pfFog *f, float onset, float opaque) { f->onset = onset; f->opaque = opaque; }

void pfApplyFog(pfFog *f)
{
    float c[4];
    float range = f->opaque > 0 ? f->opaque : 1;
    if (!f || f->fogtype == PFFOG_OFF) {
        glDisable(GL_FOG);
        return;
    }
    c[0] = f->color[0]; c[1] = f->color[1]; c[2] = f->color[2]; c[3] = 1;
    glFogfv(GL_FOG_COLOR, c);
    switch (f->fogtype) {
    case PFFOG_PIX_EXP: case PFFOG_VTX_EXP:
        glFogi(GL_FOG_MODE, GL_EXP);
        /* opaque (1/256) at the far range */
        glFogf(GL_FOG_DENSITY, 5.545f / range);
        break;
    case PFFOG_PIX_EXP2: case PFFOG_VTX_EXP2:
        glFogi(GL_FOG_MODE, GL_EXP2);
        glFogf(GL_FOG_DENSITY, 2.355f / range);
        break;
    default:
        glFogi(GL_FOG_MODE, GL_LINEAR);
        glFogf(GL_FOG_START, f->onset);
        glFogf(GL_FOG_END, f->opaque > f->onset ? f->opaque : f->onset + 1);
        break;
    }
    glHint(GL_FOG_HINT, f->fogtype == PFFOG_VTX_LIN || f->fogtype == PFFOG_VTX_EXP ||
                        f->fogtype == PFFOG_VTX_EXP2 ? GL_FASTEST : GL_NICEST);
    glEnable(GL_FOG);
}

/* the color of the sky at an elevation (degrees) */
static void sky_color(pfEarthSky *es, float elev, int ground, float *c)
{
    const float *a, *b;
    float t;
    int k;
    if (elev < 0) {
        if (!ground) {
            memcpy(c, es->mode == PFES_SKY_CLEAR ? es->clear : es->horiz, sizeof(pfVec4));
            return;
        }
        a = es->grndfar;
        b = es->grndnear;
        t = -elev / 90;
    } else if (elev < es->horizangle) {
        a = es->horiz;
        b = es->skybot;
        t = es->horizangle > 0 ? elev / es->horizangle : 1;
    } else {
        a = es->skybot;
        b = es->skytop;
        t = (elev - es->horizangle) / (90 - es->horizangle);
    }
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    for (k = 0; k < 4; k++)
        c[k] = a[k] + (b[k] - a[k]) * t;
}

/* a dome around the eye, oriented like the world, without depth */
static void draw_sky(pfChannel *c, pfEarthSky *es)
{
    static const float elevs[] = { -90, -10, -1, 0, 0.5f, 1, 2, 4, 7, 10, 20, 35, 55, 90 };
    int ground = es->mode == PFES_SKY_GRND;
    float h, v, n = 0.1f;
    pfMatrix m, inv;
    int i, j, ne = (int)(sizeof(elevs) / sizeof(elevs[0]));

    chan_fov(c, &h, &v);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glFrustum(-n * pfTan(h / 2), n * pfTan(h / 2), -n * pfTan(v / 2), n * pfTan(v / 2), n, 10);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    pfGetChanOffsetViewMat(c, m);
    m[3][0] = m[3][1] = m[3][2] = 0;
    pfInvertOrthoMat(inv, m);
    glLoadIdentity();
    glRotatef(-90, 1, 0, 0);
    glMultMatrixf(&inv[0][0]);
    glPushAttrib(GL_ENABLE_BIT | GL_DEPTH_BUFFER_BIT);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_LIGHTING);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_FOG);
    glDisable(GL_CULL_FACE);
    glShadeModel(GL_SMOOTH);
    for (i = 0; i + 1 < ne; i++) {
        float e0 = elevs[i], e1 = elevs[i + 1];
        float c0[4], c1[4];
        float e0r = (float)PF_DEG2RAD(e0), e1r = (float)PF_DEG2RAD(e1);
        sky_color(es, e0 < 0 ? e0 : e0 + 1e-4f, ground, c0);
        sky_color(es, e1 <= 0 ? (e1 == 0 ? -1e-4f : e1) : e1, ground, c1);
        if (e0 == 0 && e1 > 0)
            sky_color(es, 0, ground, c0);
        glBegin(GL_QUAD_STRIP);
        for (j = 0; j <= 32; j++) {
            float a = (float)(j * 2 * 3.14159265358979 / 32);
            float ca = (float)cos(a), sa = (float)sin(a);
            glColor4fv(c1);
            glVertex3f((float)cos(e1r) * ca, (float)cos(e1r) * sa, (float)sin(e1r));
            glColor4fv(c0);
            glVertex3f((float)cos(e0r) * ca, (float)cos(e0r) * sa, (float)sin(e0r));
        }
        glEnd();
    }
    glPopAttrib();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
}

void pfClearChan(pfChannel *c)
{
    pfEarthSky *es = src(c, PFCHAN_EARTHSKY)->esky;
    int x, y, w, h;
    pfiChanRect(c, &x, &y, &w, &h);
    glPushAttrib(GL_SCISSOR_BIT | GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(x, y, w, h);
    if (!es) {
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    } else {
        glClearColor(es->clear[0], es->clear[1], es->clear[2], es->clear[3]);
        if (es->mode == PFES_FAST || es->mode == PFES_TAG) {
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        } else {
            glClear(GL_DEPTH_BUFFER_BIT);
            draw_sky(c, es);
        }
    }
    glPopAttrib();
}

/* --- drawing ---------------------------------------------------------------------------- */

static pfScene *scene_gs_scene[8];
static pfGeoState *scene_gs[8];

void pfSceneGState(pfScene *s, pfGeoState *gs)
{
    int i;
    for (i = 0; i < 8; i++)
        if (scene_gs_scene[i] == s || !scene_gs_scene[i]) {
            scene_gs_scene[i] = s;
            scene_gs[i] = gs;
            return;
        }
}

pfGeoState *pfGetSceneGState(pfScene *s)
{
    int i;
    for (i = 0; i < 8; i++)
        if (scene_gs_scene[i] == s)
            return scene_gs[i];
    return NULL;
}

void pfApp(void) {}
void pfCull(void) {}

void pfDraw(void)
{
    pfChannel *c = cur_chan;
    pfScene *scene;
    pfEarthSky *es;
    if (!c || (scene = pfGetChanScene(c)) == NULL)
        return;
    es = src(c, PFCHAN_EARTHSKY)->esky;
    pfiChanProjection(c);
    pfiChanModelview(c);
    pfInheritState(pfGetSceneGState(scene));
    pfLODScale(pfGetChanLODAttr(c, PFLOD_SCALE) > 0 ? pfGetChanLODAttr(c, PFLOD_SCALE) : 1);
    if (es && es->fog)
        pfApplyFog(es->fog);
    pfPlaceLights(scene);
    pfDrawScene(scene, pfGetFrameTime());
    glDisable(GL_FOG);
    pfInheritState(NULL);
    pfLODScale(1);
}

/* --- the frame loop ---------------------------------------------------------------------- */

void pfiSetWinHook(void (*draw)(pfPipeWindow *pw)) { win_hook = draw; }

void pfFrameRate(float rate)
{
    int fields;
    if (rate <= 0)
        rate = 30;
    fields = (int)(PFI_VIDEO_RATE / rate + 0.5f);
    if (fields < 1)
        fields = 1;
    frame_rate = (float)PFI_VIDEO_RATE / fields;
}

float pfGetFrameRate(void) { return frame_rate; }
void pfFieldRate(int fields) { frame_rate = (float)PFI_VIDEO_RATE / (fields < 1 ? 1 : fields); }
int pfGetFieldRate(void) { return (int)(PFI_VIDEO_RATE / frame_rate + 0.5f); }
int pfGetVideoRate(void) { return PFI_VIDEO_RATE; }
void pfPhase(int p) { phase = p; }
int pfGetPhase(void) { return phase; }
int pfGetFrameCount(void) { return frame_count; }

static void sleep_secs(double s)
{
#ifdef _WIN32
    if (s > 0.001)
        Sleep((DWORD)(s * 1000));
#else
    struct timespec ts;
    if (s <= 0)
        return;
    ts.tv_sec = (time_t)s;
    ts.tv_nsec = (long)((s - (double)ts.tv_sec) * 1e9);
    nanosleep(&ts, NULL);
#endif
}

/* waits for the start of the next frame: the frame rate, or the video
 * rate in free run (the swaps of Performer wait for the retrace) */
int pfSync(void)
{
    double period = phase == PFPHASE_FREE_RUN ? 1.0 / PFI_VIDEO_RATE : 1.0 / frame_rate;
    double now = pfGetTime(), wait = frame_start + period - now;
    last_sync_sleep = 0;
    if (frame_start > 0 && wait > 0) {
        sleep_secs(wait);
        last_sync_sleep = pfGetTime() - now;
    }
    pfuiUpdateVehicles();
    return 0;
}

/* proc: the start and the end of isect, app, cull and draw */
/* --- Pipe statistics: the time of the graphics pipe ---------------------------------------- */

/* The GPU writes a time stamp when it starts and when it ends the
 * drawing of the window (GL timer queries, GL 3.3 or ARB_timer_query).
 * The result comes some frames later; it goes to the statistics of the
 * frame it measures, in the time of pfGetTime. */
#ifndef GL_TIMESTAMP
#define GL_TIMESTAMP 0x8E28
#endif
#ifndef GL_QUERY_RESULT
#define GL_QUERY_RESULT 0x8866
#endif
#ifndef GL_QUERY_RESULT_AVAILABLE
#define GL_QUERY_RESULT_AVAILABLE 0x8867
#endif
#ifndef APIENTRY
#define APIENTRY
#endif
typedef long long pfiInt64;
typedef unsigned long long pfiUInt64;
typedef void(APIENTRY *pfiGenQueriesFn)(GLsizei n, GLuint *ids);
typedef void(APIENTRY *pfiQueryCounterFn)(GLuint id, GLenum target);
typedef void(APIENTRY *pfiGetQueryObjectivFn)(GLuint id, GLenum pname, GLint *v);
typedef void(APIENTRY *pfiGetQueryObjectui64vFn)(GLuint id, GLenum pname, pfiUInt64 *v);
typedef void(APIENTRY *pfiGetInteger64vFn)(GLenum pname, pfiInt64 *v);

#define GFX_QUERIES 8
static int gfx_state; /* 0: not tried, 1: ready, -1: not supported */
static pfiGenQueriesFn gen_queries;
static pfiQueryCounterFn query_counter;
static pfiGetQueryObjectivFn get_query_iv;
static pfiGetQueryObjectui64vFn get_query_ui64v;
static pfiGetInteger64vFn get_integer64v;
static GLuint gfx_query[GFX_QUERIES][2];
static int gfx_frame[GFX_QUERIES]; /* the frame of each pair, 0 when free */
static int gfx_slot = -1;          /* the pair of this frame */
static double gfx_offset;          /* pfGetTime - the time of the GPU */

static int gfx_init(void)
{
    const char *version = (const char *)glGetString(GL_VERSION);
    const char *ext = (const char *)glGetString(GL_EXTENSIONS);
    int major = 0, minor = 0;
    if (version)
        sscanf(version, "%d.%d", &major, &minor);
    if (major * 10 + minor < 33 && !(ext && strstr(ext, "GL_ARB_timer_query")))
        return -1;
    gen_queries = (pfiGenQueriesFn)glutGetProcAddress("glGenQueries");
    query_counter = (pfiQueryCounterFn)glutGetProcAddress("glQueryCounter");
    get_query_iv = (pfiGetQueryObjectivFn)glutGetProcAddress("glGetQueryObjectiv");
    get_query_ui64v = (pfiGetQueryObjectui64vFn)glutGetProcAddress("glGetQueryObjectui64v");
    get_integer64v = (pfiGetInteger64vFn)glutGetProcAddress("glGetInteger64v");
    if (!gen_queries || !query_counter || !get_query_iv || !get_query_ui64v || !get_integer64v)
        return -1;
    gen_queries(2 * GFX_QUERIES, &gfx_query[0][0]);
    return 1;
}

int pfiGfxTimesSupported(void) { return gfx_state > 0; }

/* the GPU time of a frame goes to the statistics of the channels */
static void gfx_store(int frame, double a, double b)
{
    int i, n;
    for (i = 0; i < nchans; i++) {
        pfFrameStats *fs = &chans[i]->fstats;
        for (n = 0; n < fs->count && n < 16; n++) {
            int k = (fs->last - n + PFI_STATS_FRAMES) % PFI_STATS_FRAMES;
            if (fs->number[k] == frame) {
                fs->gfx[k][0] = a;
                fs->gfx[k][1] = b;
                fs->sum_gfx += b - a;
                fs->n_gfx++;
                break;
            }
        }
    }
}

/* before the drawing of the window: the results that came, and the
 * time stamp of the start */
static void gfx_begin(void)
{
    pfiInt64 now;
    int s;
    gfx_slot = -1;
    if (gfx_state == 0)
        gfx_state = gfx_init();
    if (gfx_state < 0)
        return;
    for (s = 0; s < GFX_QUERIES; s++) {
        GLint ready = 0;
        pfiUInt64 a, b;
        if (!gfx_frame[s])
            continue;
        get_query_iv(gfx_query[s][1], GL_QUERY_RESULT_AVAILABLE, &ready);
        if (!ready)
            continue;
        get_query_ui64v(gfx_query[s][0], GL_QUERY_RESULT, &a);
        get_query_ui64v(gfx_query[s][1], GL_QUERY_RESULT, &b);
        gfx_store(gfx_frame[s], a * 1e-9 + gfx_offset, b * 1e-9 + gfx_offset);
        gfx_frame[s] = 0;
    }
    s = frame_count % GFX_QUERIES;
    if (gfx_frame[s])
        return; /* the GPU is late: this frame is not measured */
    get_integer64v(GL_TIMESTAMP, &now);
    gfx_offset = pfGetTime() - now * 1e-9;
    query_counter(gfx_query[s][0], GL_TIMESTAMP);
    gfx_slot = s;
}

/* after the drawing of the window: the time stamp of the end */
static void gfx_end(void)
{
    if (gfx_slot < 0)
        return;
    query_counter(gfx_query[gfx_slot][1], GL_TIMESTAMP);
    gfx_frame[gfx_slot] = frame_count;
    gfx_slot = -1;
}

/* --- Fill statistics: the depth complexity ------------------------------------------------- */

/* The stencil buffer counts the fragments of each pixel while the
 * channel is drawn. pfDrawChanStats reads the counts and shows the
 * channel in false colors, one color by depth complexity. */
static pfChannel *fill_chan;
static const float fill_colors[9][3] = {
    { 0, 0, 0 }, { 0, 0, 0.6f }, { 0, 0.4f, 1 }, { 0, 0.9f, 0.9f }, { 0, 0.8f, 0 },
    { 0.9f, 0.9f, 0 }, { 1, 0.5f, 0 }, { 0.9f, 0, 0 }, { 1, 1, 1 }
};

static void fill_begin(pfChannel *c, int x, int y, int w, int h)
{
    GLint bits = 0;
    glGetIntegerv(GL_STENCIL_BITS, &bits);
    if (bits == 0)
        return;
    glPushAttrib(GL_SCISSOR_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(x, y, w, h);
    glStencilMask(0xff);
    glClearStencil(0);
    glClear(GL_STENCIL_BUFFER_BIT);
    glPopAttrib();
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 0, 0xff);
    /* DEPTHCMP: the fragments that fail the depth test count too */
    if (c->fstats.fill_modes & PFSTATSHW_GFXPIPE_FILL_DEPTHCMP)
        glStencilOp(GL_KEEP, GL_INCR, GL_INCR);
    else
        glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
    fill_chan = c;
}

/* the counting stops; when show, the counts are read and drawn */
static void fill_end(pfChannel *c, int show)
{
    int x, y, w, h, i, n;
    unsigned char *buf;
    pfFrameStats *fs = &c->fstats;
    if (fill_chan != c)
        return;
    fill_chan = NULL;
    glDisable(GL_STENCIL_TEST);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    if (!show)
        return;
    pfiChanRect(c, &x, &y, &w, &h);
    buf = (unsigned char *)malloc((size_t)w * h);
    if (!buf)
        return;
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(x, y, w, h, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, buf);
    memset(fs->fill_hist, 0, sizeof(fs->fill_hist));
    fs->fill_pixels = w * h;
    fs->fill_frags = 0;
    fs->fill_max = 0;
    for (i = 0; i < w * h; i++) {
        n = buf[i];
        fs->fill_frags += n;
        if (n > fs->fill_max)
            fs->fill_max = n;
        fs->fill_hist[n < 8 ? n : 8]++;
    }
    free(buf);
    /* the channel in false colors, in its own coordinates (0..w, 0..h) */
    glEnable(GL_STENCIL_TEST);
    for (n = 0; n < 9; n++) {
        glStencilFunc(n < 8 ? GL_EQUAL : GL_LEQUAL, n, 0xff);
        glColor3fv(fill_colors[n]);
        glRectf(0, 0, (float)w, (float)h);
    }
    glDisable(GL_STENCIL_TEST);
}

static void stats_record(double tframe, double tapp, double tcull, double tdraw, double proc[4][2])
{
    int i;
    double now = pfGetTime(), target = 1.0 / frame_rate;
    pfDrawStats ds;
    pfGetDrawStats(&ds, 1);
    for (i = 0; i < nchans; i++) {
        pfFrameStats *fs = &chans[i]->fstats;
        int k = fs->last = (fs->last + 1) % PFI_STATS_FRAMES;
        memcpy(fs->proc[k], proc, sizeof(fs->proc[k]));
        fs->gfx[k][0] = fs->gfx[k][1] = 0;
        fs->number[k] = frame_count;
        fs->sum_isect += proc[0][1] - proc[0][0];
        if (tframe > target * 1.05)
            fs->cur_misses++;
        if (tapp + tcull + tdraw > target)
            fs->cur_misses_acd++;
        fs->frame[k] = (float)tframe;
        fs->app[k] = (float)tapp;
        fs->cull[k] = (float)tcull;
        fs->draw[k] = (float)tdraw;
        if (fs->count < PFI_STATS_FRAMES)
            fs->count++;
        fs->sum_frame += tframe;
        fs->sum_app += tapp;
        fs->sum_cull += tcull;
        fs->sum_draw += tdraw;
        fs->avg_frames++;
        if (fs->avg_start <= 0)
            fs->avg_start = now;
        if (now - fs->avg_start >= (fs->update_secs > 0 ? fs->update_secs : 2) || fs->fps == 0) {
            double n = fs->avg_frames;
            fs->fps = (float)(n / (now - fs->avg_start > 1e-6 ? now - fs->avg_start : 1e-6));
            fs->ms_frame = (float)(1000 * fs->sum_frame / n);
            fs->ms_app = (float)(1000 * fs->sum_app / n);
            fs->ms_cull = (float)(1000 * fs->sum_cull / n);
            fs->ms_draw = (float)(1000 * fs->sum_draw / n);
            fs->ms_isect = (float)(1000 * fs->sum_isect / n);
            fs->ms_gfx = fs->n_gfx ? (float)(1000 * fs->sum_gfx / fs->n_gfx) : 0;
            fs->sum_gfx = 0;
            fs->n_gfx = 0;
            fs->nframes = fs->avg_frames;
            fs->misses = fs->cur_misses;
            fs->misses_acd = fs->cur_misses_acd;
            fs->draw_stats = ds;
            fs->avg_start = now;
            fs->avg_frames = 0;
            fs->cur_misses = fs->cur_misses_acd = 0;
            fs->sum_frame = fs->sum_app = fs->sum_cull = fs->sum_draw = fs->sum_isect = 0;
        }
        fs->gsets = ds.gsets;
        fs->prims = ds.prims;
        fs->verts = ds.verts;
    }
}

int pfFrame(void)
{
    double t0 = pfGetTime(), tapp, tcull = 0, tdraw = 0, t, proc[4][2];
    int p, i, timed;

    tapp = last_frame_end >= 0 ? t0 - last_frame_end - last_sync_sleep : 0;
    if (tapp < 0)
        tapp = 0;
    frame_count++;
    pfFrameTime(t0);

    proc[1][0] = last_frame_end >= 0 ? last_frame_end + last_sync_sleep : t0;
    proc[0][0] = t0;
    if (isect_func)
        isect_func(NULL);
    proc[0][1] = pfGetTime();

    /* APP */
    for (i = 0; i < nchans; i++) {
        pfChanFuncType f = chan_func(chans[i], PFTRAV_APP);
        cur_chan = chans[i];
        if (f)
            f(chans[i], NULL);
        else
            pfApp();
    }
    tapp += pfGetTime() - t0;
    proc[1][1] = proc[2][0] = pfGetTime();

    /* CULL and DRAW, window by window */
    for (p = 0; p < PFI_MAX_PIPES; p++) {
        pfPipeWindow *pw = &pwins[p];
        if (!pw->glutwin)
            continue;
        glutSetWindow(pw->glutwin);
        timed = nchans && chans[0]->pipe->pwin == pw;
        if (timed)
            gfx_begin();
        for (i = 0; i < nchans; i++) {
            pfChannel *c = chans[i];
            pfChanFuncType f;
            int x, y, w, h;
            if (c->pipe->pwin != pw)
                continue;
            cur_chan = c;
            t = pfGetTime();
            if ((f = chan_func(c, PFTRAV_CULL)) != NULL)
                f(c, NULL);
            else
                pfCull();
            tcull += pfGetTime() - t;
            t = pfGetTime();
            pfiChanRect(c, &x, &y, &w, &h);
            glViewport(x, y, w, h);
            glScissor(x, y, w, h);
            pfiChanProjection(c);
            pfiChanModelview(c);
            if (c->fstats.classes & PFSTATSHW_ENGFXPIPE_FILL)
                fill_begin(c, x, y, w, h);
            if ((f = chan_func(c, PFTRAV_DRAW)) != NULL) {
                f(c, NULL);
            } else {
                pfClearChan(c);
                pfDraw();
            }
            fill_end(c, 0); /* the stencil stops counting, if no stats were drawn */
            tdraw += pfGetTime() - t;
        }
        if (timed)
            gfx_end();
        cur_chan = NULL;
        if (nchans && chans[0]->master->pipe->pwin == pw)
            pfuiDrawVehicleName(chans[0]->master);
        glViewport(0, 0, pw->xs, pw->ys);
        if (win_hook)
            win_hook(pw);
    }
    proc[2][1] = proc[2][0] + tcull;
    proc[3][0] = proc[2][1];
    proc[3][1] = proc[3][0] + tdraw;
    for (p = 0; p < PFI_MAX_PIPES; p++)
        if (pwins[p].glutwin) {
            glutSetWindow(pwins[p].glutwin);
            glutSwapBuffers();
        }
    /* the events of the windows */
    glutMainLoopEvent();

    last_frame_end = pfGetTime();
    stats_record(frame_start > 0 ? t0 - frame_start : 0, tapp, tcull, tdraw, proc);
    frame_start = t0;
    return frame_count;
}

/* --- statistics ------------------------------------------------------------------------------- */

/* updateStats of perfly can pass a pointer it did not set (it keeps the
 * value of a register on IRIX): only the statistics of a channel are read */
static pfFrameStats *valid_fstats(pfFrameStats *fs)
{
    int i;
    for (i = 0; i < nchans; i++)
        if (fs == &chans[i]->fstats)
            return fs;
    return nchans ? &chans[0]->fstats : NULL;
}

void pfFStatsAttr(pfFrameStats *fs, int attr, float val)
{
    if ((fs = valid_fstats(fs)) != NULL && attr == PFFSTATS_UPDATE_SECS)
        fs->update_secs = val;
}

unsigned int pfFStatsClass(pfFrameStats *fs, unsigned int mask, int val)
{
    unsigned int old;
    if ((fs = valid_fstats(fs)) == NULL)
        return 0;
    old = fs->classes;
    switch (val) {
    case PFSTATS_ON: fs->classes |= mask; break;
    case PFSTATS_OFF: fs->classes &= ~mask; break;
    case PFSTATS_DEFAULT: fs->classes &= ~mask; break;
    case PFSTATS_SET: fs->classes = mask; break;
    }
    return old;
}

unsigned int pfGetFStatsClass(pfFrameStats *fs, unsigned int mask)
{
    fs = valid_fstats(fs);
    return fs ? fs->classes & mask : 0;
}

void pfFStatsClassMode(pfFrameStats *fs, int cls, unsigned int mask, int val)
{
    /* only the modes of the fill statistics change what is shown */
    if ((fs = valid_fstats(fs)) == NULL || !(cls & PFSTATSHW_GFXPIPE_FILL))
        return;
    switch (val) {
    case PFSTATS_ON: fs->fill_modes |= mask; break;
    case PFSTATS_SET: fs->fill_modes = mask; break;
    default: fs->fill_modes &= ~mask; break;
    }
}

void pfHlightMode(pfHighlight *h, unsigned int mode) { (void)h; (void)mode; }

/* the statistics as drawn by Performer: a status line, the graph of the
 * processes (isect, app, cull, draw) along the time of the last frames,
 * their times and the missed frames; then, with the graphics statistics,
 * the geometry, the state and the matrices that were drawn; with the
 * database statistics, the visible nodes */
#define STATS_LINE 14

static void stats_text(float x, float y, const char *s)
{
    glRasterPos2f(x, y);
    for (; *s; s++)
        glutBitmapCharacter(GLUT_BITMAP_8_BY_13, (unsigned char)*s);
}

static void stats_box(float x0, float y0, float x1, float y1)
{
    glColor3f(0.1f, 0.9f, 0.1f);
    glBegin(GL_LINE_LOOP);
    glVertex2f(x0, y0); glVertex2f(x1, y0); glVertex2f(x1, y1); glVertex2f(x0, y1);
    glEnd();
}

static void stats_hline(float x0, float x1, float y)
{
    glColor3f(0.9f, 0.9f, 0.1f);
    glBegin(GL_LINES);
    glVertex2f(x0, y); glVertex2f(x1, y);
    glEnd();
}

static const char *phase_name(void)
{
    switch (phase) {
    case PFPHASE_FLOAT: return "FLOAT";
    case PFPHASE_LOCK: return "LOCK";
    case PFPHASE_LIMIT: return "LIMIT";
    }
    return "FREE_RUN";
}

/* the graph of the processes; its top at y, its height returned */
/* the interval of a process in a frame; row 4 is the graphics pipe */
static const double *stats_interval(pfFrameStats *fs, int k, int r)
{
    return r < 4 ? fs->proc[k][r] : fs->gfx[k];
}

static float stats_graph(pfFrameStats *fs, float x0, float x1, float y)
{
    static const char *rows[5] = { "isect", "app", "cull", "draw", "gfx" };
    static const char tags[5] = { 'i', 'a', 'c', 'd', 'g' };
    const float rh = 22, lx = x0 + 6, gx0 = x0 + 56, gx1 = x1 - 6;
    double target = 1.0 / frame_rate, span, right;
    int i, r, n, nrows = (fs->classes & PFFSTATS_ENGFXPFTIMES) ? 5 : 4;
    char buf[32];
    if (fs->count == 0)
        return 0;
    /* room for the frames above the first row */
    y -= 12;
    /* three frames at the target rate, or at the rate reached */
    span = 3 * (fs->ms_frame > 1000 * target ? fs->ms_frame / 1000.0 : target);
    right = fs->proc[fs->last][3][1];
    glColor3f(1, 1, 1);
    for (r = 0; r < nrows; r++)
        stats_text(lx, y - rh * (r + 1) + 6, rows[r]);
    if (nrows == 5 && !pfiGfxTimesSupported())
        stats_text(gx0 + 4, y - rh * 5 + 6, "no GPU timer queries (GL 3.3) on this driver");
    /* the starts of the frames */
    glColor3f(0.1f, 0.9f, 0.1f);
    glBegin(GL_LINES);
    for (i = 0; i < fs->count && i < 16; i++) {
        int k = (fs->last - i + PFI_STATS_FRAMES) % PFI_STATS_FRAMES;
        float px = (float)(gx1 - (right - fs->proc[k][0][0]) / span * (gx1 - gx0));
        if (px < gx0)
            break;
        glVertex2f(px, y);
        glVertex2f(px, y - nrows * rh);
    }
    glEnd();
    /* each process: high while it runs, with its frame */
    for (r = 0; r < nrows; r++) {
        float base = y - rh * (r + 1) + 4, high = base + 10, prev = gx0;
        glColor3f(1, 1, 1);
        for (n = 15; n >= 0; n--) {
            int k = (fs->last - n + PFI_STATS_FRAMES) % PFI_STATS_FRAMES;
            const double *v = stats_interval(fs, k, r);
            float a, b;
            if (n >= fs->count || v[1] <= 0)
                continue;
            a = (float)(gx1 - (right - v[0]) / span * (gx1 - gx0));
            b = (float)(gx1 - (right - v[1]) / span * (gx1 - gx0));
            if (b < gx0 || a > gx1)
                continue;
            if (a < gx0)
                a = gx0;
            if (b > gx1)
                b = gx1; /* the GPU can end after the end of the draw process */
            if (b < a + 1)
                b = a + 1;
            glBegin(GL_LINE_STRIP);
            glVertex2f(prev, base); glVertex2f(a, base); glVertex2f(a, high);
            glVertex2f(b, high); glVertex2f(b, base);
            glEnd();
            prev = b;
            if (b - a > 4 || r == 0) {
                sprintf(buf, "%c-%d", tags[r], fs->number[k] % 10);
                stats_text(a + 2, high + 2, buf);
            }
        }
        glBegin(GL_LINES);
        glVertex2f(prev, base); glVertex2f(gx1, base);
        glEnd();
    }
    return nrows * rh + 16;
}

void pfDrawChanStats(pfChannel *c)
{
    pfFrameStats *fs = &c->fstats;
    const pfDrawStats *d = &fs->draw_stats;
    int x, y, w, h, i, tris = 0;
    float x0 = 8, x1, top, t, cx, col2;
    char buf[200];

    pfiChanRect(c, &x, &y, &w, &h);
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0, w, 0, h, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    pfBasicState();
    glDisable(GL_DEPTH_TEST);
    /* Fill: the channel in false colors, under the statistics */
    fill_end(c, 1);
    x1 = w - 8.0f;
    col2 = x0 + (x1 - x0) / 2;

    /* the status line */
    t = h - 16.0f;
    glColor3f(1, 1, 1);
    sprintf(buf, "%.1f/%.1fHz  %s  APPCULLDRAW  Draw=%.1fms  tris=%d verts=%d",
            fs->fps, frame_rate, phase_name(), fs->ms_draw, d->tris, d->verts);
    stats_text(x0 + 4, t, buf);
    t -= 6;

    /* the processes */
    top = t;
    t -= stats_graph(fs, x0, x1, t);
    glColor3f(1, 1, 1);
    t -= STATS_LINE;
    sprintf(buf, "msecs: frame=%.1f app=%.1f cull=%.1f draw=%.1f isect=%.1f",
            fs->ms_frame, fs->ms_app, fs->ms_cull, fs->ms_draw, fs->ms_isect);
    if ((fs->classes & PFFSTATS_ENGFXPFTIMES) && pfiGfxTimesSupported())
        sprintf(buf + strlen(buf), " gfx=%.1f", fs->ms_gfx);
    stats_text(x0 + 6, t, buf);
    t -= STATS_LINE;
    sprintf(buf, "Frames=%d Misses: total=%d app+cull+draw=%d",
            fs->nframes, fs->misses, fs->misses_acd);
    stats_text(x0 + 6, t, buf);
    t -= 6;
    stats_box(x0, top, x1, t);

    if (fs->classes & PFSTATS_ENGFX) {
        float hx0 = x0 + 80, cw = 34, bh = 30;
        int maxp = 1;
        /* the geometry */
        top = t;
        glColor3f(1, 1, 1);
        t -= STATS_LINE;
        stats_text(x0 + 6, t, "Visible Geom");
        sprintf(buf, "tris=%d lines=%d points=%d verts=%d", d->tris, d->lines, d->points, d->verts);
        stats_text(x0 + 110, t, buf);
        t -= STATS_LINE;
        sprintf(buf, "tStripTris=%d tStrips=%d tris/strip=%.2f", d->striptris, d->strips,
                d->strips ? (float)d->striptris / d->strips : 0.0f);
        stats_text(x0 + 110, t, buf);
        t -= STATS_LINE;
        sprintf(buf, "prims/GSet=%.1f GSets/GState=%.1f",
                d->gsets ? (float)d->prims / d->gsets : 0.0f,
                d->gstates ? (float)d->gsets / d->gstates : 0.0f);
        stats_text(x0 + 110, t, buf);
        t -= STATS_LINE;
        sprintf(buf, "colors=%d normals=%d texcoords=%d Attr Bytes=%d", d->colors, d->normals,
                d->texcoords, 12 * d->verts + 16 * d->colors + 12 * d->normals + 8 * d->texcoords);
        stats_text(x0 + 110, t, buf);
        t -= STATS_LINE;
        sprintf(buf, "gsets=%d flat=%d transp=%d bboards=%d", d->gsets, d->flat, d->transp, d->bbgsets);
        stats_text(x0 + 110, t, buf);

        /* the triangles by length of strip */
        for (i = 1; i < 15; i++) {
            tris += d->striplen[i];
            if (d->striplen[i] > maxp)
                maxp = d->striplen[i];
        }
        t -= STATS_LINE;
        for (i = 1; i < 15; i++) {
            sprintf(buf, "%d%%", tris ? (100 * d->striplen[i] + tris / 2) / tris : 0);
            stats_text(hx0 + (i - 1) * cw, t, buf);
        }
        t -= 4;
        glColor3f(0.9f, 0.9f, 0.1f);
        for (i = 1; i < 15; i++) {
            float bx = hx0 + (i - 1) * cw;
            glRectf(bx, t - bh * d->striplen[i] / maxp, bx + cw - 10, t);
        }
        t -= bh + STATS_LINE;
        glColor3f(1, 1, 1);
        stats_text(x0 + 6, t + 2, "Tris");
        for (i = 1; i < 15; i++) {
            sprintf(buf, i < 14 ? "%d" : "%d+", i);
            stats_text(hx0 + (i - 1) * cw + 4, t, buf);
        }
        t -= STATS_LINE;
        stats_text(hx0 + 2 * cw, t, "Strip Lengths");
        t -= 6;
        stats_hline(x0, x1, t);

        /* the state */
        glColor3f(1, 1, 1);
        t -= STATS_LINE;
        stats_text(x0 + 6, t, "State:");
        sprintf(buf, "gstates=%d textures=%d transp=%d", d->gstates, d->textures, d->transp);
        stats_text(x0 + 110, t, buf);
        t -= STATS_LINE;
        sprintf(buf, "decals=%d lights=%d", d->nodes[PFNODE_LAYER], d->nodes[PFNODE_LSOURCE]);
        stats_text(x0 + 110, t, buf);
        t -= 6;
        stats_hline(x0, x1, t);

        /* the matrices */
        glColor3f(1, 1, 1);
        t -= STATS_LINE;
        stats_text(x0 + 6, t, "Xform:");
        sprintf(buf, "matrix: push=%d pop=%d load=%d mult=%d", d->push, d->pop, d->load, d->mult);
        stats_text(x0 + 110, t, buf);
        t -= 6;
        stats_box(x0, top, x1, t);
    }

    if (fs->classes & PFFSTATS_ENDB) {
        static const struct { const char *name; int type; } col1[] = {
            { "Groups=", PFNODE_GROUP }, { "Geodes=", PFNODE_GEODE },
            { "Sequences=", PFNODE_SEQUENCE }, { "SCSs=", PFNODE_SCS }, { "DCSs=", PFNODE_DCS }
        }, col2n[] = {
            { "Bboards=", PFNODE_BBOARD }, { "LODs=", PFNODE_LOD }, { "Layers=", PFNODE_LAYER },
            { "Switches=", PFNODE_SWITCH }, { "LightSources=", PFNODE_LSOURCE }
        };
        int total = 0;
        for (i = 0; i < 16; i++)
            total += d->nodes[i];
        top = t;
        glColor3f(1, 1, 1);
        t -= STATS_LINE;
        stats_text(x0 + 6, t, "Nodes Visible:");
        cx = t;
        t -= STATS_LINE;
        sprintf(buf, "Total=%6d", total);
        stats_text(x0 + 70, t, buf);
        for (i = 0; i < 5; i++) {
            t -= STATS_LINE;
            sprintf(buf, "%-11s%5d", col1[i].name, d->nodes[col1[i].type]);
            stats_text(x0 + 70, t, buf);
            sprintf(buf, "%-14s%5d", col2n[i].name, d->nodes[col2n[i].type]);
            stats_text(col2, cx - STATS_LINE * (i + 1), buf);
        }
        t -= 6;
        stats_box(x0, top, x1, t);
    }

    if (fs->classes & PFSTATSHW_ENGFXPIPE_FILL) {
        GLint bits = 0;
        glGetIntegerv(GL_STENCIL_BITS, &bits);
        top = t;
        glColor3f(1, 1, 1);
        t -= STATS_LINE;
        if (bits == 0) {
            stats_text(x0 + 6, t, "Fill: no stencil buffer in this window");
        } else {
            int filled = fs->fill_pixels - fs->fill_hist[0];
            float bx = x0 + 6, bw = (x1 - x0 - 12) / 9;
            sprintf(buf, "Fill: pixels=%d filled=%d frags=%.0f  depth complexity: avg=%.2f "
                         "(filled %.2f) max=%d",
                    fs->fill_pixels, filled, fs->fill_frags,
                    fs->fill_pixels ? fs->fill_frags / fs->fill_pixels : 0.0,
                    filled ? fs->fill_frags / filled : 0.0, fs->fill_max);
            stats_text(x0 + 6, t, buf);
            /* the pixels by depth complexity, in their false color */
            t -= STATS_LINE + 4;
            for (i = 0; i < 9; i++) {
                float px = bx + i * bw;
                glColor3fv(fill_colors[i]);
                glRectf(px, t - 2, px + 12, t + 10);
                glColor3f(1, 1, 1);
                sprintf(buf, "%d%s %4.1f%%", i, i == 8 ? "+" : "",
                        fs->fill_pixels ? 100.0f * fs->fill_hist[i] / fs->fill_pixels : 0.0f);
                stats_text(px + 16, t, buf);
            }
        }
        t -= 6;
        stats_box(x0, top, x1, t);
    }

    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
    glPopAttrib();
}

/* --- strings: drawn with the stroke font of freeglut ------------------------------------------ */

pfString *pfNewString(void *arena)
{
    pfString *s = (pfString *)pfMalloc(sizeof(pfString), arena);
    s->type = PFI_TYPE_STRING;
    pfSetVec4(s->color, 1, 1, 1, 1);
    pfMakeIdentMat(s->mat);
    return s;
}

void pfStringMode(pfString *s, int mode, int val) { if (mode == PFSTR_JUSTIFY) s->justify = val; }
void pfStringFont(pfString *s, pfFont *f) { (void)s; (void)f; }
void pfStringColor(pfString *s, float r, float g, float b, float a) { pfSetVec4(s->color, r, g, b, a); }
void pfStringMat(pfString *s, pfMatrix m) { pfCopyMat(s->mat, m); }
void pfFlattenString(pfString *s) { (void)s; }

void pfStringString(pfString *s, const char *text)
{
    float w = 0;
    const char *p;
    free(s->text);
    s->text = (char *)malloc(strlen(text) + 1);
    strcpy(s->text, text);
    for (p = text; *p; p++)
        w += glutStrokeWidth(GLUT_STROKE_ROMAN, *p) / 119.05f;
    pfSetVec3(s->bbox.min, s->justify == PFSTR_MIDDLE ? -w / 2 : 0, 0, 0);
    pfSetVec3(s->bbox.max, s->bbox.min[0] + w, 0, 1);
}

const pfBox *pfGetStringBBox(pfString *s) { return &s->bbox; }

void pfDrawString(pfString *s)
{
    const char *p;
    if (!s->text)
        return;
    glPushMatrix();
    glMultMatrixf(&s->mat[0][0]);
    glColor4fv(s->color);
    /* in the XZ plane, facing -Y */
    glTranslatef(s->bbox.min[0], 0, 0);
    glRotatef(90, 1, 0, 0);
    glScalef(1 / 119.05f, 1 / 119.05f, 1 / 119.05f);
    for (p = s->text; *p; p++)
        glutStrokeCharacter(GLUT_STROKE_ROMAN, *p);
    glPopMatrix();
}
