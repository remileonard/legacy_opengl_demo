/*
 * pf_internal.h - the objects of the Performer layer shared by its files
 */
#ifndef PF_INTERNAL_H
#define PF_INTERNAL_H

#include <Performer/pf.h>
#include <Performer/pfutil.h>
#include <Performer/pfui.h>
#include <Performer/pfdu.h>

#define PFI_MAX_PIPES 8
#define PFI_MAX_CHANS 64
#define PFI_STATS_FRAMES 120

/* the types of the objects for pfIsOfType/pfGetType (nodes are below 100) */
enum {
    PFI_TYPE_PIPE = 100, PFI_TYPE_PWIN, PFI_TYPE_WIN, PFI_TYPE_CHAN, PFI_TYPE_ESKY,
    PFI_TYPE_FOG, PFI_TYPE_FRUST, PFI_TYPE_FSTATS, PFI_TYPE_LIGHT, PFI_TYPE_LMODEL,
    PFI_TYPE_STRING, PFI_TYPE_LIST, PFI_TYPE_PVCHAN,
    PFI_TYPE_TRACKBALL = 200, PFI_TYPE_TRAVEL, PFI_TYPE_DRIVE, PFI_TYPE_FLY
};

struct pfWindow {
    int type;
    int glutwin;
};

struct pfPipe {
    int type;
    int id;
    int screen;
    pfPipeWindow *pwin;
};

struct pfPipeWindow {
    int type;
    pfPipe *pipe;
    char name[PF_MAXSTRING];
    int xo, yo, xs, ys;
    int glutwin;            /* 0: not opened */
    int index;
    pfPWinFuncType config;
    pfWindow win;
};

struct pfPipeVideoChannel {
    int type;
    int xs, ys, outxs, outys;
    int dvr;
};

struct pfFrameStats {
    int type;
    unsigned int classes;
    float update_secs;
    /* the times of the last frames, in seconds */
    float frame[PFI_STATS_FRAMES], app[PFI_STATS_FRAMES], cull[PFI_STATS_FRAMES],
        draw[PFI_STATS_FRAMES];
    int count, last;
    /* the averages shown, updated every update_secs */
    double avg_start;
    int avg_frames;
    double sum_frame, sum_app, sum_cull, sum_draw;
    float fps, ms_frame, ms_app, ms_cull, ms_draw;
    int gsets, prims, verts;
    /* the process times of the last frames for the graph: the start and
     * the end of isect, app, cull and draw, and the frame numbers */
    double proc[PFI_STATS_FRAMES][4][2];
    int number[PFI_STATS_FRAMES];
    double sum_isect;
    float ms_isect;
    /* the frames of the last update and those that took too long: in
     * total, and for app, cull and draw */
    int nframes, misses, misses_acd, cur_misses, cur_misses_acd;
    /* what was drawn in the last frame of the update */
    pfDrawStats draw_stats;
    /* Pipe: the time of the graphics pipe (GPU) of each frame, in the
     * time of pfGetTime, 0 while it is not known */
    double gfx[PFI_STATS_FRAMES][2];
    double sum_gfx;
    int n_gfx;
    float ms_gfx;
    /* Fill: the pixels of the channel by depth complexity (8 for 8 and
     * more), the fragments, the largest depth complexity; the class
     * modes of PFSTATSHW_GFXPIPE_FILL */
    int fill_hist[9];
    int fill_pixels, fill_max;
    double fill_frags;
    unsigned int fill_modes;
};

struct pfChannel {
    int type;
    int id;
    pfPipe *pipe;
    pfChannel *master;      /* of the group, itself when alone */
    unsigned int share;
    pfChanFuncType func[4];
    pfScene *scene;
    pfEarthSky *esky;
    float near_, far_;
    float fovh, fovv;
    int autoaspect;
    pfMatrix view;          /* the eye: position and orientation */
    pfVec3 offxyz, offhpr;
    float vl, vr, vb, vt;   /* the viewport in the window, fractions */
    int projmode;
    int travmode[4];
    float lodscale, lodfade, pixlimit;
    float stress[5];
    unsigned int statsmode;
    pfFrustum *cullptope;
    pfFrameStats fstats;
    pfPipeVideoChannel pvchan;
};

struct pfFog {
    int type;
    int fogtype;
    pfVec3 color;
    float onset, opaque;
};

struct pfEarthSky {
    int type;
    int mode;
    pfVec4 skytop, skybot, horiz, grndfar, grndnear, clear;
    float grndht, horizangle;
    pfFog *fog;
};

struct pfFrustum {
    int type;
    float near_, far_;
    float l, r, b, t;       /* at the near plane */
};

struct pfLightModel {
    int type;
    pfVec3 ambient;
    int local;
};

struct pfLight {
    int type;
    int index;              /* GL_LIGHT0 + index */
    pfVec4 pos;
    pfVec3 ambient, diffuse, specular;
};

struct pfString {
    int type;
    char *text;
    pfVec4 color;
    int justify;
    pfMatrix mat;
    pfBox bbox;
};

struct pfList {
    int type;
    int num, max;
    void **elts;
};

/* the runtime (pf_runtime.c) */
int pfiNumPipes(void);
int pfiNumChans(void);
pfChannel *pfiChan(int i);
int pfiGfxTimesSupported(void);
/* the pixel rectangle of a channel in its window */
void pfiChanRect(pfChannel *c, int *x, int *y, int *w, int *h);
/* the OpenGL projection and modelview of a channel */
void pfiChanProjection(pfChannel *c);
void pfiChanModelview(pfChannel *c);
/* hooks of libpfutil: the drawing of the GUI at the end of each window, the
 * input after each frame */
void pfiSetWinHook(void (*draw)(pfPipeWindow *pw));
double pfiFrameStart(void);

/* libpfutil (pfu_input.c, pfu_gui.c) */
void pfuiWinCreated(pfPipeWindow *pw);
/* the mouse as it is, without taking its events */
void pfuiPeekMouse(pfuMouse *mouse);
void pfuiTextWidth(const char *s, int big, int *w);
void pfuiDrawText(float x, float y, const char *s, int big);
/* the vehicles on paths (pfu_path.c) */
int pfuiAddVehicle(const char *model, const char *pathfile, const char *name);
int pfuiNumVehicles(void);
void pfuiAttachVehicles(pfScene *scene);
void pfuiUpdateVehicles(void);
int pfuiFollowedVehicle(void);
int pfuiFollowEye(pfCoord *eye);
int pfuiVehicleKey(int key);
void pfuiSelectMotion(int model);
int pfuiFollowModel(void);
int pfuiVehicleMenu(pfuWidget *w, pfuGUIString **strs, int **vals, int n);
void pfuiDrawVehicleName(pfChannel *chan);
void pfuiVehicleRest(int vehicle, const pfVec3 xyz, const pfVec3 hpr, float scale);
int pfuiAddTetherView(const char *name, const pfVec3 xyz, const pfVec3 hpr);
/* a point of a route of the SGI demos (*PF comments of OpenFlight): in the
 * space of the route, its speed (units a second), pitch and roll
 * (degrees), and its wait (seconds) */
typedef struct {
    pfVec3 pos;
    float speed, pitch, roll, wait;
} pfuiRoutePoint;
int pfuiAddRoute(const char *name, const pfuiRoutePoint *pts, int npts, int closed, pfNode *parent, pfNode *wrap,
                 pfNode *model, pfMatrix rest, pfMatrix toworld, int host, float smooth, pfNode *root);
/* the config files of the later perfly (pfu_config.c) */
int pfuiReadConfig(const char *file, char **args, int *n, int max);
int pfuiPlaceMenu(pfuWidget *w, pfuGUIString **strs, int **vals);
int pfuiPlaceCoord(pfCoord *coord);
void pfuiDefaultPlace(void);
pfuWidget *pfuiNewExtraWidget(pfuWidget *beside, int type);
/* the worlds of perfly.face (pfu_face.c) */
void pfuiFaceAttach(pfScene *scene, pfChannel *chan);
int pfuiFaceActive(void);
int pfuiFaceSpecial(int key, int down);
int pfuiFaceEye(pfuMouse *m, int inside, int cx, int cy, int cw, int ch, float dt, pfCoord *eye);
pfEarthSky *pfiChanESky(pfChannel *c);
/* the bounding sphere of a graph under a matrix (pf_scene.c) */
int pfiNodeBound(pfNode *n, pfSphere *s);

#endif
