/*
 * pfd_flt.c - an OpenFlight (.flt) loader for the Performer layer, the
 * pfdLoadFile_flt of libpfdu: the 14.2 format and the older format of
 * version 12 (integer coordinates, vertices given inside the faces).
 *
 * Read: the header (units, made meters), the color, material and texture palettes, the
 * vertex palette and the vertex lists (14.2), the old vertices (7, 8, 9),
 * the groups (the animated groups: sequences), objects, levels of detail,
 * matrices, external references, the compressed OpenFlight of the SGI
 * demos (.cflt: the file names compressed by their beginning), and the
 * routes of the SGI demos in the *PF comments of the top file: a group
 * with ROUTE, the faces of one vertex under it are its points (UNITS,
 * SPEED, P, R, WAIT), an external reference under it its model, HOST_RT
 * or HOST_START a tour of the eye (pfu_path.c, pfuiAddRoute)
 * (loaded once and shared), the faces with their subfaces (decals) and
 * the billboard faces. The transform records (78, 80...) only describe
 * the matrix, the other records are skipped.
 *
 * The faces are gathered into geosets of triangles by texture, material
 * and mode under each node. A face is lit when it has a material; its
 * color is then the face color times the diffuse color of the material.
 */
#include "pf_internal.h"

#include <ctype.h>
#include <math.h>

/* records */
enum {
    OP_HEADER = 1, OP_GROUP = 2, OP_OLD_LOD = 3, OP_OBJECT = 4, OP_FACE = 5,
    OP_OLD_VERTEX = 7, OP_OLD_VERTEX_COLOR = 8, OP_OLD_VERTEX_NORMAL = 9,
    OP_PUSH = 10, OP_POP = 11, OP_PUSH_SUBFACE = 19, OP_POP_SUBFACE = 20,
    OP_COMMENT = 31, OP_LONG_ID = 33,
    OP_COLOR_PALETTE = 32, OP_MATRIX = 49, OP_EXTREF = 63, OP_TEXTURE = 64,
    OP_MATERIAL_TABLE = 66, OP_VERTEX_PALETTE = 67, OP_VERTEX_C = 68,
    OP_VERTEX_CN = 69, OP_VERTEX_CNT = 70, OP_VERTEX_CT = 71, OP_VERTEX_LIST = 72,
    OP_LOD = 73, OP_MATERIAL = 113
};

typedef struct {
    double xyz[3];
    float nrm[3], uv[2];
    float color[4];
    int hasnrm, hasuv, hascolor;
} FltVertex;

typedef struct {
    float amb[3], dif[3], spec[3], emis[3];
    float shininess, alpha;
} FltMaterial;

/* a face being read */
typedef struct {
    float color[4];
    int texture, material, drawtype, template_, lightmode;
    int subface;
    int n, max;
    FltVertex *v;
    char *comment;              /* a point of a route: its *PF comment */
} FltFace;

/* the geosets made under a node */
typedef struct {
    int texture, material, drawtype, transp, decal, alphatex;
    int vcolors;                /* lit with the vertex colors */
    float color[4];             /* the face color its material modulates */
    int nv, max;
    float *co, *no, *tc, *cl;
} FltBatch;

typedef struct {
    pfNode *node;
    FltBatch *batches;
    int nbatches;
    pfNode *bboards;            /* billboard faces, one geoset each */
} FltBuilder;

/* an animated group: a sequence of its children. The fields of version
 * 15.8: the count of the loops (0: always), the time of a loop and of the
 * last frame (0: not given) */
typedef struct {
    pfSequence *seq;
    int swing, backward, loops;
    float loop_time, last_time;
} FltAnim;

/* a route of the SGI demos: its group, its points in the space of the
 * group (under its matrix), its model (an external reference under it, in
 * parent as wrap: the model or its first matrix, rest the matrices of the
 * model), from the space of the route to the file */
typedef struct {
    char name[64];
    pfNode *node;
    int host;
    float smooth;
    pfuiRoutePoint *pts;
    int npts;
    pfNode *vehicle, *vparent, *vwrap;
    pfMatrix vrest, toworld;
} FltRoute;

typedef struct {
    const char *path;
    char dir[1024];
    int version;
    double unit;                /* units per step of the old integer coordinates */
    double meters;              /* meters per unit (the units of the header) */
    float palette[1024][4];
    int npalette, oldpalette;
    FltMaterial materials[256];
    int nmaterials;
    /* the textures by slot, in the order of their records; texindex: the
     * index of the palette of each slot (any number: smart_hog of Monterey
     * uses 0, then 2048 to 2079) */
    pfTexture *textures[1024];
    int alphatex[1024];
    int texindex[1024];
    int ntex;
    /* the vertex palette: its records by offset */
    int *vindex;
    long vpal_len;
    FltVertex *verts;
    int nverts, maxverts;
    FltBuilder *builders;
    int nbuilders;
    /* the animated groups, timed when their children are read */
    FltAnim *anims;
    int nanims;
    /* the routes of the top file; the route of the last node (its
     * comment), the matrices of the last node, the units of the speeds */
    int top;
    FltRoute *routes;
    int nroutes, lastroute;
    pfMatrix lastmat;
    char units[16];
} FltFile;

static unsigned int be16(const unsigned char *p) { return (p[0] << 8) | p[1]; }
static int sbe16(const unsigned char *p) { return (short)be16(p); }
static unsigned long be32(const unsigned char *p)
{
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) | ((unsigned long)p[2] << 8) | p[3];
}
static long sbe32(const unsigned char *p) { return (long)(int)be32(p); }

static float bef(const unsigned char *p)
{
    union { unsigned int i; float f; } u;
    u.i = (unsigned int)be32(p);
    return u.f;
}

static double bed(const unsigned char *p)
{
    union { unsigned char b[8]; double d; } u;
    int i, little = 1;
    little = *(unsigned char *)&little;
    for (i = 0; i < 8; i++)
        u.b[i] = little ? p[7 - i] : p[i];
    return u.d;
}

/* a color index: the color index / 128, at the intensity index % 128 */
static void index_color(FltFile *f, unsigned int c, float *rgba)
{
    int base, k;
    float in;
    if (f->oldpalette && c >= 4096) {
        base = 32 + (int)(c - 4096);
        in = 1;
    } else {
        base = (int)(c / 128);
        in = (c % 128) / 127.0f;
    }
    if (base >= f->npalette) {
        rgba[0] = rgba[1] = rgba[2] = rgba[3] = 1;
        return;
    }
    for (k = 0; k < 3; k++)
        rgba[k] = f->palette[base][k] * in;
    rgba[3] = 1;
}

/* the color index of a face or a vertex: from version 15.1, a 32-bit word
 * at the offset at (the 16-bit word at the offset old is then the color
 * name); before, the 16-bit word at old */
static unsigned int color_index(const FltFile *f, const unsigned char *r, int len, int at, int old)
{
    if (f->version >= 1510 && len >= at + 4 && be32(r + at) != 0xffffffffUL)
        return (unsigned int)be32(r + at);
    return be16(r + old);
}

static void packed_color(const unsigned char *p, float *rgba)
{
    /* alpha, blue, green, red */
    rgba[0] = p[3] / 255.0f;
    rgba[1] = p[2] / 255.0f;
    rgba[2] = p[1] / 255.0f;
    rgba[3] = 1;
}

static int add_vertex(FltFile *f, const FltVertex *v)
{
    if (f->nverts == f->maxverts) {
        f->maxverts = f->maxverts ? 2 * f->maxverts : 1024;
        f->verts = (FltVertex *)realloc(f->verts, sizeof(FltVertex) * f->maxverts);
    }
    f->verts[f->nverts] = *v;
    return f->nverts++;
}

static void face_vertex(FltFace *fc, const FltVertex *v)
{
    if (fc->n == fc->max) {
        fc->max = fc->max ? 2 * fc->max : 16;
        fc->v = (FltVertex *)realloc(fc->v, sizeof(FltVertex) * fc->max);
    }
    fc->v[fc->n++] = *v;
}

/* the vertex records of the 14.2 palette */
static void palette_vertex(FltFile *f, int op, const unsigned char *r, int len, int flags_color)
{
    FltVertex v;
    int k, flags = sbe16(r + 6);
    memset(&v, 0, sizeof(v));
    for (k = 0; k < 3; k++)
        v.xyz[k] = bed(r + 8 + 8 * k) * f->meters;
    switch (op) {
    case OP_VERTEX_CN:
        for (k = 0; k < 3; k++) v.nrm[k] = bef(r + 32 + 4 * k);
        v.hasnrm = 1;
        break;
    case OP_VERTEX_CNT:
        for (k = 0; k < 3; k++) v.nrm[k] = bef(r + 32 + 4 * k);
        v.uv[0] = bef(r + 44);
        v.uv[1] = bef(r + 48);
        v.hasnrm = v.hasuv = 1;
        break;
    case OP_VERTEX_CT:
        v.uv[0] = bef(r + 32);
        v.uv[1] = bef(r + 36);
        v.hasuv = 1;
        break;
    }
    (void)flags_color;
    /* bit 2: no color, bit 3: packed color (bits from the high one) */
    if (!(flags & 0x2000)) {
        int pc = op == OP_VERTEX_C ? 32 : op == OP_VERTEX_CN ? 44 : op == OP_VERTEX_CNT ? 52 : 40;
        if (flags & 0x1000)
            packed_color(r + pc, v.color);
        else
            index_color(f, color_index(f, r, len, pc + 4, 4), v.color);
        v.hascolor = 1;
    }
    add_vertex(f, &v);
}

/* the old vertices: integer coordinates in units, normals in 2^30 */
static void old_vertex(FltFile *f, FltFace *fc, int op, const unsigned char *r, int len)
{
    FltVertex v;
    int k;
    memset(&v, 0, sizeof(v));
    for (k = 0; k < 3; k++)
        v.xyz[k] = sbe32(r + 4 + 4 * k) * f->unit * f->meters;
    if (op == OP_OLD_VERTEX && len >= 24) {
        v.uv[0] = bef(r + 16);
        v.uv[1] = bef(r + 20);
        v.hasuv = 1;
    } else if (op == OP_OLD_VERTEX_NORMAL) {
        for (k = 0; k < 3; k++)
            v.nrm[k] = (float)(sbe32(r + 16 + 4 * k) / 1073741824.0);
        v.hasnrm = 1;
        if (len >= 40) {
            v.uv[0] = bef(r + 32);
            v.uv[1] = bef(r + 36);
            v.hasuv = 1;
        }
    } else if (op == OP_OLD_VERTEX_COLOR && len >= 28) {
        v.uv[0] = bef(r + 20);
        v.uv[1] = bef(r + 24);
        v.hasuv = 1;
    }
    face_vertex(fc, &v);
}

static FltBuilder *builder(FltFile *f, pfNode *node)
{
    int i;
    for (i = 0; i < f->nbuilders; i++)
        if (f->builders[i].node == node)
            return &f->builders[i];
    f->builders = (FltBuilder *)realloc(f->builders, sizeof(FltBuilder) * (f->nbuilders + 1));
    memset(&f->builders[f->nbuilders], 0, sizeof(FltBuilder));
    f->builders[f->nbuilders].node = node;
    return &f->builders[f->nbuilders++];
}

static void batch_vertex(FltBatch *b, const FltVertex *v, const float *nrm, const float *color,
                         const double *offset)
{
    int k;
    if (b->nv == b->max) {
        b->max = b->max ? 2 * b->max : 192;
        b->co = (float *)realloc(b->co, sizeof(float) * 3 * b->max);
        b->no = (float *)realloc(b->no, sizeof(float) * 3 * b->max);
        b->tc = (float *)realloc(b->tc, sizeof(float) * 2 * b->max);
        b->cl = (float *)realloc(b->cl, sizeof(float) * 4 * b->max);
    }
    for (k = 0; k < 3; k++) {
        b->co[3 * b->nv + k] = (float)(v->xyz[k] - (offset ? offset[k] : 0));
        b->no[3 * b->nv + k] = nrm[k];
    }
    b->tc[2 * b->nv] = v->uv[0];
    b->tc[2 * b->nv + 1] = v->uv[1];
    memcpy(b->cl + 4 * b->nv, color, sizeof(float) * 4);
    b->nv++;
}

/* the triangles of a face, added to the batch of its modes */
static void add_face(FltFile *f, FltBuilder *bu, FltFace *fc)
{
    FltBatch *b = NULL, local;
    float fn[3], col[4];
    double center[3];
    int i, k, transp, alphatex, billboard, lines, points, vcolors;
    /* the level of a subface: the count of the subfaces it is in (1 to 7) */
    int decal = fc->subface > 7 ? 7 : fc->subface;
    const FltMaterial *m = fc->material >= 0 && fc->material < f->nmaterials ? &f->materials[fc->material] : NULL;

    if (fc->n < (fc->drawtype >= 8 ? 1 : fc->drawtype >= 2 ? 2 : 3))
        return;
    points = fc->drawtype >= 8;
    lines = !points && (fc->drawtype == 2 || fc->drawtype == 3 || fc->n < 3);
    alphatex = fc->texture >= 0 && fc->texture < 1024 && f->alphatex[fc->texture];
    transp = fc->color[3] < 1 || fc->template_ == 1 || fc->template_ == 2 || fc->template_ == 4 ||
             (m && m->alpha < 1);
    billboard = fc->template_ == 2 || fc->template_ == 4;

    /* the normal of the face, Newell's method */
    fn[0] = fn[1] = fn[2] = 0;
    center[0] = center[1] = center[2] = 0;
    for (i = 0; i < fc->n; i++) {
        const double *a = fc->v[i].xyz, *c = fc->v[(i + 1) % fc->n].xyz;
        fn[0] += (float)((a[1] - c[1]) * (a[2] + c[2]));
        fn[1] += (float)((a[2] - c[2]) * (a[0] + c[0]));
        fn[2] += (float)((a[0] - c[0]) * (a[1] + c[1]));
        for (k = 0; k < 3; k++)
            center[k] += a[k] / fc->n;
    }
    pfNormalizeVec3(fn);

    /* a lit face with vertex colors uses them as its diffuse color */
    vcolors = m && (fc->lightmode == 1 || fc->lightmode == 3) && fc->n && fc->v[0].hascolor;
    if (billboard) {
        memset(&local, 0, sizeof(local));
        b = &local;
    } else {
        for (i = 0; i < bu->nbatches; i++) {
            FltBatch *c = &bu->batches[i];
            if (c->texture == fc->texture && c->material == (m ? fc->material : -1) &&
                c->drawtype == (points ? 8 : lines ? 2 : fc->drawtype) && c->transp == transp &&
                c->decal == decal && c->alphatex == alphatex && c->vcolors == vcolors &&
                (!m || vcolors || memcmp(c->color, fc->color, sizeof(c->color)) == 0)) {
                b = c;
                break;
            }
        }
        if (!b) {
            bu->batches = (FltBatch *)realloc(bu->batches, sizeof(FltBatch) * (bu->nbatches + 1));
            b = &bu->batches[bu->nbatches++];
            memset(b, 0, sizeof(*b));
        }
    }
    b->texture = fc->texture;
    b->material = m ? fc->material : -1;
    b->drawtype = points ? 8 : lines ? 2 : fc->drawtype;
    b->transp = transp;
    b->decal = decal;
    b->alphatex = alphatex;
    b->vcolors = vcolors;
    memcpy(b->color, fc->color, sizeof(b->color));

    if (lines) {
        /* the edges, as pairs of vertices (draw type 3: open) */
        for (i = 0; i < fc->n; i++) {
            if (fc->drawtype == 3 && i == fc->n - 1)
                break;
            batch_vertex(b, &fc->v[i], fn, fc->color, NULL);
            batch_vertex(b, &fc->v[(i + 1) % fc->n], fn, fc->color, NULL);
        }
    } else {
        /* the points, or a fan of triangles */
        int nt = points ? fc->n : 3 * (fc->n - 2), t;
        for (t = 0; t < nt; t++) {
            int vi = points ? t : t % 3 == 0 ? 0 : t / 3 + t % 3;
            const FltVertex *v = &fc->v[vi];
            const float *nrm = (fc->lightmode >= 2 || f->version < 13) && v->hasnrm ? v->nrm : fn;
            if ((fc->lightmode == 1 || fc->lightmode == 3) && v->hascolor)
                memcpy(col, v->color, sizeof(col));
            else
                memcpy(col, fc->color, sizeof(col));
            /* unlit, the face color; lit, the material times it */
            if (vcolors)
                for (k = 0; k < 3; k++)
                    col[k] *= m->dif[k];
            batch_vertex(b, v, nrm, col, billboard ? center : NULL);
        }
    }

    if (billboard) {
        FltBatch *nb;
        pfVec3 *bb;
        if (!bu->bboards) {
            bu->bboards = pfNewGeode();
            bu->bboards->type = PFNODE_BBOARD;
        }
        bu->batches = (FltBatch *)realloc(bu->batches, sizeof(FltBatch) * (bu->nbatches + 1));
        nb = &bu->batches[bu->nbatches++];
        *nb = local;
        /* the billboard batches are marked by their geoset slot */
        nb->drawtype = 100 + bu->bboards->ngsets;
        bb = (pfVec3 *)realloc(bu->bboards->bbpos, sizeof(pfVec3) * (bu->bboards->ngsets + 1));
        bu->bboards->bbpos = bb;
        pfSetVec3(bb[bu->bboards->ngsets], (float)center[0], (float)center[1], (float)center[2]);
        /* the geoset is made at the end; the slot keeps the count */
        pfAddGSet(bu->bboards, NULL);
    }
}

static pfGeoState *batch_gstate(FltFile *f, const FltBatch *b)
{
    pfGeoState *gs = pfNewGState(NULL);
    const FltMaterial *m = b->material >= 0 ? &f->materials[b->material] : NULL;
    pfTexture *tex = b->texture >= 0 && b->texture < 1024 ? f->textures[b->texture] : NULL;
    gs->lighting = m != NULL;
    gs->texturing = tex != NULL;
    gs->texture = tex;
    if (tex && tex->blend) {
        /* BLEND: color * (1 - texel) + white * texel */
        static pfTexEnv blend_env = { GL_BLEND, { 1, 1, 1, 1 } };
        gs->texenv = &blend_env;
    }
    gs->lpoint = 0;
    gs->transparency = b->transp;
    gs->cullface = b->drawtype == 0 && !b->decal ? GL_BACK : 0;
    if (b->alphatex) {
        gs->alphafunc = GL_GREATER;
        gs->alpharef = 0.5f;
    }
    if (m) {
        pfMaterial *mtl = pfNewMtl(NULL);
        int k;
        /* the face color modulates the ambient and diffuse colors */
        for (k = 0; k < 3; k++) {
            mtl->ambient[k] = m->amb[k] * b->color[k];
            mtl->diffuse[k] = m->dif[k] * b->color[k];
        }
        memcpy(mtl->specular, m->spec, sizeof(pfVec3));
        memcpy(mtl->emission, m->emis, sizeof(pfVec3));
        mtl->shininess = m->shininess;
        mtl->alpha = m->alpha * b->color[3];
        /* with vertex colors, they are the ambient and diffuse colors */
        mtl->colormode = b->vcolors;
        gs->frontmtl = mtl;
    }
    return gs;
}

static pfGeoSet *batch_gset(FltFile *f, FltBatch *b)
{
    pfGeoSet *g = pfNewGSet(NULL);
    int prim = b->drawtype == 8 ? PFGS_POINTS : b->drawtype == 2 || b->drawtype == 3 ? PFGS_LINES : PFGS_TRIS;
    int per = prim == PFGS_POINTS ? 1 : prim == PFGS_LINES ? 2 : 3;
    pfGSetPrimType(g, prim);
    pfGSetNumPrims(g, b->nv / per);
    pfGSetAttr(g, PFGS_COORD3, PFGS_PER_VERTEX, b->co, NULL);
    pfGSetAttr(g, PFGS_NORMAL3, PFGS_PER_VERTEX, b->no, NULL);
    pfGSetAttr(g, PFGS_COLOR4, PFGS_PER_VERTEX, b->cl, NULL);
    if (b->texture >= 0 && b->texture < 1024 && f->textures[b->texture])
        pfGSetAttr(g, PFGS_TEXCOORD2, PFGS_PER_VERTEX, b->tc, NULL);
    g->nverts = b->nv;
    if (prim == PFGS_POINTS)
        pfGSetPntSize(g, 3);
    pfGSetGState(g, batch_gstate(f, b));
    return g;
}

/* the geodes of the faces read under each node */
static void build_geometry(FltFile *f)
{
    int i, j;
    for (i = 0; i < f->nbuilders; i++) {
        FltBuilder *bu = &f->builders[i];
        pfGeode *base = NULL, *decals[8] = { NULL };
        int level, top = 0;
        for (j = 0; j < bu->nbatches; j++) {
            FltBatch *b = &bu->batches[j];
            if (b->nv == 0)
                continue;
            if (b->drawtype >= 100) {
                int k = b->drawtype - 100;
                b->drawtype = 0;
                bu->bboards->gsets[k] = batch_gset(f, b);
                continue;
            }
            if (b->decal) {
                if (!decals[b->decal])
                    decals[b->decal] = pfNewGeode();
                pfAddGSet(decals[b->decal], batch_gset(f, b));
                if (b->decal > top)
                    top = b->decal;
            } else {
                if (!base)
                    base = pfNewGeode();
                pfAddGSet(base, batch_gset(f, b));
            }
        }
        if (top) {
            /* the subfaces are drawn over their faces: the child k of the
             * layer is the level k */
            pfLayer *layer = pfNewLayer();
            pfAddChild(layer, base ? base : pfNewGeode());
            for (level = 1; level <= top; level++)
                pfAddChild(layer, decals[level] ? decals[level] : pfNewGeode());
            pfAddChild(bu->node, layer);
        } else if (base) {
            pfAddChild(bu->node, base);
        }
        if (bu->bboards)
            pfAddChild(bu->node, bu->bboards);
        free(bu->batches);
    }
}

/* --- the external references: each file is loaded once ---------------------- */

static struct { char path[1024]; pfNode *node; } refcache[256];
static int nrefcache;

/* the folder of the first file: the root of the database */
static char db_root[1024];

/* the names of the .cflt (the compressed OpenFlight of the SGI demos):
 * n slashes (n of 2 or more) stand for the path of the database on its
 * machine ("/DATABASE/macau/", n its length), and the rest of the name is
 * in the folder of the first file. One slash is a path from the root, as
 * in a .flt. 1 if the name was compressed. */
static int expand_name(const char *name, char *out, size_t size)
{
    size_t n = 0;
    while (name[n] == '/')
        n++;
    if (n < 2) {
        snprintf(out, size, "%s", name);
        return 0;
    }
    snprintf(out, size, "%s%s", db_root, name + n);
    return 1;
}

/* a name in a folder, or on the file path when the folder is NULL */
static int find_in(const char *dir, const char *name, char *found)
{
    char path[4096];
    if (!dir)
        return pfFindFile(name, found, R_OK);
    snprintf(path, sizeof(path), "%.1200s%.2047s", dir, name);
    return pfFindFile(path, found, R_OK);
}

/* the file of a name, as the loader of r4nkine: compressed (.cflt) or
 * absolute as it is; else next to the file, in the folder above it
 * (models/x.flt names texture/y.rgb, beside models/) and on the file
 * path. Then the ends of the path, from the longest: a database copied
 * with its folders ("/DATABASE/town/texture/road.rgb" in
 * town/texture/road.rgb). Then the base name next to the file, in the
 * texture folders and on the file path. 0 if none. */
static int find_name(const FltFile *f, const char *name, char *found)
{
    char full[2048], up[1100], dirs[3][1200];
    const char *base, *p;
    int k;
    if (!name[0])
        return 0;
    snprintf(up, sizeof(up), "%s../", f->dir);
    if (expand_name(name, full, sizeof(full)) || full[0] == '/') {
        if (pfFindFile(full, found, R_OK))
            return 1;
    } else if (find_in(f->dir, full, found) || find_in(up, full, found) || find_in(NULL, full, found)) {
        return 1;
    }
    base = strrchr(full, '/');
    for (p = strchr(full + 1, '/'); p && base && p < base; p = strchr(p + 1, '/'))
        if (find_in(f->dir, p + 1, found) || find_in(up, p + 1, found) || find_in(NULL, p + 1, found))
            return 1;
    base = base ? base + 1 : full;
    snprintf(dirs[0], sizeof(dirs[0]), "%s", f->dir);
    snprintf(dirs[1], sizeof(dirs[1]), "%s../textures/", f->dir);
    snprintf(dirs[2], sizeof(dirs[2]), "%stextures/", f->dir);
    for (k = 0; k < 3; k++)
        if (find_in(dirs[k], base, found))
            return 1;
    return find_in(NULL, base, found);
}
static int load_depth;

static pfNode *load_flt(const char *file);

static pfNode *external_ref(FltFile *f, const char *name)
{
    char found[4096];
    int i;
    /* "file.flt<node>" names a node: the whole file is used */
    char nm[256];
    char *lt;
    strncpy(nm, name, sizeof(nm) - 1);
    nm[sizeof(nm) - 1] = '\0';
    if ((lt = strchr(nm, '<')) != NULL)
        *lt = '\0';
    if (!find_name(f, nm, found)) {
        /* a .cflt for a .flt, and the reverse */
        char other[256];
        size_t l = strlen(nm);
        int ok = 0;
        if (l > 5 && strcmp(nm + l - 5, ".cflt") == 0) {
            snprintf(other, sizeof(other), "%.*s.flt", (int)(l - 5), nm);
            ok = find_name(f, other, found);
        } else if (l > 4 && strcmp(nm + l - 4, ".flt") == 0) {
            snprintf(other, sizeof(other), "%.*s.cflt", (int)(l - 4), nm);
            ok = find_name(f, other, found);
        }
        if (!ok) {
            pfNotify(PFNFY_WARN, PFNFY_RESOURCE, "pfdLoadFile_flt: %s not found", nm);
            return NULL;
        }
    }
    for (i = 0; i < nrefcache; i++)
        if (strcmp(refcache[i].path, found) == 0)
            return refcache[i].node;
    if (load_depth > 16)
        return NULL;
    load_depth++;
    {
        pfNode *n = load_flt(found);
        load_depth--;
        if (nrefcache < 256) {
            strncpy(refcache[nrefcache].path, found, sizeof(refcache[0].path) - 1);
            refcache[nrefcache++].node = n;
        }
        return n;
    }
}

#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif

/*
 * The texture attribute file next to an image (name.attr): the wrap of
 * u at 40 and of v at 44 (0 repeat, 1 clamp, 3 the method at 36), and the
 * environment at 60 (1: BLEND, the face color to white by the texel: the
 * clouds of the sky of Hong Kong).
 */
static void read_attr(pfTexture *t, const char *image)
{
    char path[4096];
    unsigned char a[64];
    FILE *fp;
    int k, method;
    sprintf(path, "%.4000s.attr", image);
    if ((fp = fopen(path, "rb")) == NULL)
        return;
    if (fread(a, 1, sizeof(a), fp) == sizeof(a)) {
        method = (int)sbe32(a + 36);
        for (k = 0; k < 2; k++) {
            int w = (int)sbe32(a + 40 + 4 * k);
            if (w == 3)
                w = method;
            if (k == 0)
                t->wrap_s = w == 1 ? GL_CLAMP_TO_EDGE : 0;
            else
                t->wrap_t = w == 1 ? GL_CLAMP_TO_EDGE : 0;
        }
        t->blend = sbe32(a + 60) == 1;
    }
    fclose(fp);
}

/* the images used by several files are loaded once */
static struct { char path[512]; pfTexture *tex; } texcache[512];
static int ntexcache;

static pfTexture *cached_texture(const char *path)
{
    pfTexture *t;
    int i;
    for (i = 0; i < ntexcache; i++)
        if (strcmp(texcache[i].path, path) == 0)
            return texcache[i].tex;
    t = pfNewTex(NULL);
    if (!pfLoadTexFile(t, path)) {
        free(t);
        return NULL;
    }
    read_attr(t, path);
    if (ntexcache < 512 && strlen(path) < sizeof(texcache[0].path)) {
        strcpy(texcache[ntexcache].path, path);
        texcache[ntexcache++].tex = t;
    }
    return t;
}

static void load_texture(FltFile *f, const unsigned char *r, int len)
{
    char name[256], found[4096];
    int idx, namelen = f->version >= 13 ? 200 : 80;
    pfTexture *t;
    const char *ext;
    if (len < namelen + 8)
        return;
    memcpy(name, r + 4, namelen < 255 ? namelen : 255);
    name[namelen < 255 ? namelen : 255] = '\0';
    idx = (int)sbe32(r + 4 + namelen);
    if (idx < 0 || f->ntex >= 1024)
        return;
    /* the name as given (absolute, or next to the file), then its base
     * name on the file path: the absolute paths of the machines where the
     * databases were made (/usr/mg/..., /show/...) are not there */
    if (!find_name(f, name, found)) {
        pfNotify(PFNFY_NOTICE, PFNFY_RESOURCE, "pfdLoadFile_flt: texture %s not found", name);
        return;
    }
    t = cached_texture(found);
    if (!t)
        return;
    f->textures[f->ntex] = t;
    ext = strrchr(name, '.');
    f->alphatex[f->ntex] = t->comps == 2 || t->comps == 4 ||
                           (ext && (strcmp(ext, ".rgba") == 0 || strcmp(ext, ".inta") == 0));
    f->texindex[f->ntex] = idx;
    f->ntex++;
}

/* the slot of the texture of an index of the palette, -1 if none */
static int tex_slot(const FltFile *f, int index)
{
    int i;
    for (i = 0; i < f->ntex; i++)
        if (f->texindex[i] == index)
            return i;
    return -1;
}

/* the animated groups play their children, one after the other: a frame
 * is the time of a loop divided by the count of frames, else 1/30 s (the
 * frame of Performer). Backward: the children in the opposite order. */
static void time_anims(FltFile *f)
{
    int i, k;
    for (i = 0; i < f->nanims; i++) {
        FltAnim *a = &f->anims[i];
        pfSequence *s = a->seq;
        int n = s->nchildren;
        if (n == 0)
            continue;
        if (a->backward)
            for (k = 0; k < n / 2; k++) {
                pfNode *c = s->children[k];
                s->children[k] = s->children[n - 1 - k];
                s->children[n - 1 - k] = c;
            }
        pfSeqTime(s, -1, a->loop_time > 0 ? a->loop_time / n : 1.0f / 30);
        if (a->last_time > 0)
            pfSeqTime(s, n - 1, a->last_time);
        pfSeqInterval(s, a->swing ? PFSEQ_SWING : PFSEQ_CYCLE, 0, -1);
        pfSeqDuration(s, 1, a->loops > 0 ? a->loops : -1);
        pfSeqMode(s, PFSEQ_START);
    }
}

/* --- reading ------------------------------------------------------------------- */

typedef struct {
    pfNode *container;          /* NULL: the level of a face */
    FltFace face;               /* the face whose vertices follow */
    /* the route of the level (-1: none), from its space to the space of
     * the route and to the file */
    int route;
    pfMatrix toroute, toroot;
} Level;

/* the first n characters of a and b are the same, case ignored (MSVC has
 * no strncasecmp) */
static int same_chars(const char *a, const char *b, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
        if (toupper((unsigned char)a[i]) != toupper((unsigned char)b[i]))
            return 0;
    return 1;
}

static int same_text(const char *a, const char *b)
{
    return strlen(a) == strlen(b) && same_chars(a, b, strlen(a));
}

/* the value of a word of a *PF comment (KEY= value, or a word alone: "1");
 * NULL if the comment has not the word */
static const char *pf_word(const char *text, const char *key, char *value, size_t size)
{
    const char *line;
    size_t kl = strlen(key);
    if (strncmp(text, "*PF", 3) != 0)
        return NULL;
    for (line = text + 3; line && *line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL) {
        const char *a = line, *e;
        size_t n;
        while (*a == ' ' || *a == '\t')
            a++;
        for (e = a; *e && *e != '=' && *e != '\n' && *e != '\r' && *e != ' ' && *e != '\t'; e++)
            ;
        if ((size_t)(e - a) != kl || !same_chars(a, key, kl))
            continue;
        while (*e == ' ' || *e == '\t')
            e++;
        if (*e != '=') {
            snprintf(value, size, "1");
            return value;
        }
        e++;
        while (*e == ' ' || *e == '\t')
            e++;
        for (n = 0; e[n] && e[n] != '\n' && e[n] != '\r' && n + 1 < size; n++)
            value[n] = e[n];
        while (n > 0 && (value[n - 1] == ' ' || value[n - 1] == '\t'))
            n--;
        value[n] = '\0';
        return value;
    }
    return NULL;
}

/* meters a second in one unit of the *PF speeds (MPH by default) */
static double speed_unit(const char *u)
{
    if (same_text(u, "KTS") || same_text(u, "KNOTS") || same_text(u, "KT"))
        return 1852.0 / 3600.0;
    if (same_text(u, "KPH") || same_text(u, "KMH") || same_text(u, "KM/H"))
        return 1000.0 / 3600.0;
    if (same_text(u, "MPS") || same_text(u, "M/S"))
        return 1;
    if (same_text(u, "FPS") || same_text(u, "FT/S"))
        return 0.3048;
    return 1609.344 / 3600.0;
}

/* a *PF comment of a node: ROUTE makes a route of it (HOST_START: a tour,
 * SMOOTH_TIME: the delay of the eye); HOST_RT or HOST_START on a node of a
 * route: the eye travels the route */
static void node_comment(FltFile *f, pfNode *n, const char *text, int route)
{
    char w[64];
    /* the object of a zone (ZONE_ABOX, ZONE_GBOX) gives a volume, as in
     * r4fly: it is not drawn and not hit */
    if (pf_word(text, "ZONE_ABOX", w, sizeof(w)) || pf_word(text, "ZONE_GBOX", w, sizeof(w))) {
        pfNodeTravMask(n, PFTRAV_DRAW, 0, PFTRAV_SELF, PF_SET);
        pfNodeTravMask(n, PFTRAV_ISECT, 0, PFTRAV_SELF, PF_SET);
    }
    if (!f->top)
        return;
    if (pf_word(text, "ROUTE", w, sizeof(w))) {
        FltRoute *r;
        f->routes = (FltRoute *)realloc(f->routes, sizeof(FltRoute) * (f->nroutes + 1));
        r = &f->routes[f->nroutes];
        memset(r, 0, sizeof(*r));
        snprintf(r->name, sizeof(r->name), "%s", n->name ? n->name : "route");
        r->node = n;
        if (pf_word(text, "SMOOTH_TIME", w, sizeof(w)))
            r->smooth = (float)atof(w);
        pfMakeIdentMat(r->vrest);
        pfMakeIdentMat(r->toworld);
        f->lastroute = route = f->nroutes++;
    }
    if (route >= 0 && (pf_word(text, "HOST_RT", w, sizeof(w)) || pf_word(text, "HOST_START", w, sizeof(w))))
        f->routes[route].host = 1;
}

/* a face of one vertex in a route: a point in the space of the route, with
 * the speed, the pitch and the roll of its comment (those of the point
 * before when it gives none), and its wait */
static void route_point(FltFile *f, FltRoute *r, const FltFace *fc, pfMatrix toroute)
{
    pfuiRoutePoint *p;
    pfVec3 v;
    char w[64];
    const char *c = fc->comment ? fc->comment : "";
    r->pts = (pfuiRoutePoint *)realloc(r->pts, sizeof(pfuiRoutePoint) * (r->npts + 1));
    p = &r->pts[r->npts];
    if (r->npts > 0)
        *p = r->pts[r->npts - 1];
    else
        memset(p, 0, sizeof(*p));
    r->npts++;
    pfSetVec3(v, (float)fc->v[0].xyz[0], (float)fc->v[0].xyz[1], (float)fc->v[0].xyz[2]);
    pfXformPt3(p->pos, v, toroute);
    if (pf_word(c, "UNITS", w, sizeof(w)))
        snprintf(f->units, sizeof(f->units), "%.15s", w);
    if (pf_word(c, "SPEED", w, sizeof(w)))
        p->speed = (float)(atof(w) * speed_unit(f->units));
    if (pf_word(c, "P", w, sizeof(w)))
        p->pitch = (float)atof(w);
    if (pf_word(c, "R", w, sizeof(w)))
        p->roll = (float)atof(w);
    p->wait = pf_word(c, "WAIT", w, sizeof(w)) ? (float)atof(w) : 0;
}

/* the templates of the modeler (a group "templat...": the drawings of the
 * model around it, as the red planes of the 747 of Hong Kong) are not
 * shown */
static void remove_templates(pfNode *n, int depth)
{
    int i;
    if (!n || depth > 64)
        return;
    for (i = n->nchildren - 1; i >= 0; i--) {
        pfNode *c = n->children[i];
        if (c->name && strncmp(c->name, "templat", 7) == 0)
            pfRemoveChild(n, c);
        else
            remove_templates(c, depth + 1);
    }
}

/* the routes of the top file go to pfu_path.c: closed when the last point
 * is the first; only the eye travels a route without a model */
static void add_routes(FltFile *f, pfNode *root)
{
    int i;
    for (i = 0; i < f->nroutes; i++) {
        FltRoute *r = &f->routes[i];
        int closed = 0, n = r->npts;
        if (n > 2 && pfDistancePt3(r->pts[0].pos, r->pts[n - 1].pos) < 1e-3f * (1 + pfLengthVec3(r->pts[0].pos))) {
            n--;
            closed = 1;
        }
        if (n >= 2)
            pfuiAddRoute(r->name, r->pts, n, closed, r->vparent, r->vwrap, r->vehicle, r->vrest, r->toworld,
                         r->host || !r->vehicle, r->smooth, root);
        free(r->pts);
    }
    free(f->routes);
}

static pfNode *load_flt(const char *file)
{
    FltFile *f;
    FILE *fp;
    unsigned char *data;
    long size, pos, vpal_start = -1;
    Level stack[256];
    int depth = 0, subface = 0, k;
    pfGroup *root;
    pfNode *last = NULL, *lastparent = NULL;
    int lastface = 0;
    FltFace face;

    if ((fp = fopen(file, "rb")) == NULL)
        return NULL;
    fseek(fp, 0, SEEK_END);
    size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    data = (unsigned char *)malloc(size > 0 ? size : 1);
    if (fread(data, 1, size, fp) != (size_t)size) {
        fclose(fp);
        free(data);
        return NULL;
    }
    fclose(fp);
    if (size < 4 || be16(data) != OP_HEADER) {
        free(data);
        return NULL;
    }

    f = (FltFile *)calloc(1, sizeof(FltFile));
    f->path = file;
    {
        const char *sl = strrchr(file, '/');
        if (sl)
            sprintf(f->dir, "%.*s/", (int)(sl - file), file);
    }
    f->unit = 1;
    f->meters = 1;
    memset(&face, 0, sizeof(face));
    root = pfNewGroup();
    root->name = (char *)malloc(strlen(file) + 1);
    strcpy(root->name, file);
    stack[0].container = root;
    stack[0].route = -1;
    pfMakeIdentMat(stack[0].toroute);
    pfMakeIdentMat(stack[0].toroot);
    f->top = load_depth == 0;
    f->lastroute = -1;
    pfMakeIdentMat(f->lastmat);
    strcpy(f->units, "MPH");
    last = root;

    for (pos = 0; pos + 4 <= size;) {
        const unsigned char *r = data + pos;
        int op = (int)be16(r), len = (int)be16(r + 2);
        pfNode *parent = stack[depth].container;
        if (len < 4 || pos + len > size)
            break;
        switch (op) {
        case OP_HEADER:
            if (len >= 64) {
                int mult = sbe16(r + 60);
                f->version = (int)sbe32(r + 12);
                /* the old integer coordinates: multiplied or divided */
                f->unit = mult > 0 ? mult : mult < 0 ? 1.0 / -mult : 1;
                /* the units of the coordinates, made meters as Performer */
                switch (r[62]) {
                case 1: f->meters = 1000; break;     /* kilometers */
                case 4: f->meters = 0.3048; break;   /* feet */
                case 5: f->meters = 0.0254; break;   /* inches */
                case 8: f->meters = 1852; break;     /* nautical miles */
                default: f->meters = 1; break;       /* meters */
                }
            }
            break;
        case OP_COLOR_PALETTE:
            if (f->version >= 13) {
                /* 128 reserved bytes, then the colors */
                f->npalette = PF_MIN2((len - 132) / 4, 1024);
                for (k = 0; k < f->npalette; k++)
                    packed_color(r + 132 + 4 * k, f->palette[k]);
                break;
            }
            /* the old palette: 32 colors and 56 fixed ones, unsigned
             * shorts r, g, b from 0 to 255 */
            f->oldpalette = 1;
            f->npalette = PF_MIN2((len - 4) / 6, 1024);
            for (k = 0; k < f->npalette; k++) {
                f->palette[k][0] = be16(r + 4 + 6 * k) / 255.0f;
                f->palette[k][1] = be16(r + 6 + 6 * k) / 255.0f;
                f->palette[k][2] = be16(r + 8 + 6 * k) / 255.0f;
                f->palette[k][3] = 1;
            }
            break;
        case OP_MATERIAL_TABLE:
            /* 64 materials of 184 bytes */
            f->nmaterials = PF_MIN2((len - 4) / 184, 256);
            for (k = 0; k < f->nmaterials; k++) {
                const unsigned char *e = r + 4 + 184 * k;
                FltMaterial *m = &f->materials[k];
                int j;
                for (j = 0; j < 3; j++) {
                    m->amb[j] = bef(e + 4 * j);
                    m->dif[j] = bef(e + 12 + 4 * j);
                    m->spec[j] = bef(e + 24 + 4 * j);
                    m->emis[j] = bef(e + 36 + 4 * j);
                }
                m->shininess = bef(e + 48);
                m->alpha = bef(e + 52);
                if (m->alpha <= 0)
                    m->alpha = 1;
            }
            break;
        case OP_MATERIAL:
            if (len >= 84) {
                int idx = (int)sbe32(r + 4), j;
                if (idx >= 0 && idx < 256) {
                    FltMaterial *m = &f->materials[idx];
                    for (j = 0; j < 3; j++) {
                        m->amb[j] = bef(r + 24 + 4 * j);
                        m->dif[j] = bef(r + 36 + 4 * j);
                        m->spec[j] = bef(r + 48 + 4 * j);
                        m->emis[j] = bef(r + 60 + 4 * j);
                    }
                    m->shininess = bef(r + 72);
                    m->alpha = bef(r + 76);
                    if (idx >= f->nmaterials)
                        f->nmaterials = idx + 1;
                }
            }
            break;
        case OP_TEXTURE:
            load_texture(f, r, len);
            break;
        case OP_VERTEX_PALETTE:
            vpal_start = pos;
            f->vpal_len = len >= 8 ? (long)be32(r + 4) : 0;
            if (f->vpal_len > 0) {
                f->vindex = (int *)malloc(sizeof(int) * (f->vpal_len / 4 + 1));
                for (k = 0; k <= f->vpal_len / 4; k++)
                    f->vindex[k] = -1;
            }
            break;
        case OP_VERTEX_C: case OP_VERTEX_CN: case OP_VERTEX_CNT: case OP_VERTEX_CT:
            if (vpal_start >= 0 && f->vindex && pos - vpal_start < f->vpal_len) {
                f->vindex[(pos - vpal_start) / 4] = f->nverts;
                palette_vertex(f, op, r, len, 0);
            }
            break;
        case OP_GROUP:
        case OP_OBJECT:
        case OP_LOD:
        case OP_OLD_LOD:
        case OP_EXTREF: {
            pfNode *n, *child = NULL;
            if (!parent)
                break;
            if (op == OP_LOD || op == OP_OLD_LOD) {
                pfVec3 c;
                double in, out;
                n = pfNewLOD();
                if (op == OP_LOD && len >= 64) {
                    in = bed(r + 16) * f->meters;
                    out = bed(r + 24) * f->meters;
                    for (k = 0; k < 3; k++)
                        c[k] = (float)(bed(r + 40 + 8 * k) * f->meters);
                } else {
                    in = sbe32(r + 12) * f->unit * f->meters;
                    out = sbe32(r + 16) * f->unit * f->meters;
                    for (k = 0; k < 3; k++)
                        c[k] = (float)(sbe32(r + 28 + 4 * k) * f->unit * f->meters);
                }
                pfLODRange(n, 0, (float)out);
                pfLODRange(n, 1, (float)in);
                pfLODCenter(n, c);
                child = pfNewGroup();
                pfAddChild(n, child);
            } else if (op == OP_EXTREF) {
                char name[256];
                memcpy(name, r + 4, PF_MIN2(len - 4, 200));
                name[PF_MIN2(len - 4, 200)] = '\0';
                n = pfNewGroup();
                child = external_ref(f, name);
                if (child)
                    pfAddChild(n, child);
                child = n;
            } else if (op == OP_GROUP && len >= 20 && (be32(r + 16) & 0x62000000UL)) {
                /* bits 1, 2, 6 of the flags: an animation forward, swing,
                 * backward */
                unsigned long flags = be32(r + 16);
                FltAnim *a;
                n = pfNewSeq();
                child = n;
                f->anims = (FltAnim *)realloc(f->anims, sizeof(FltAnim) * (f->nanims + 1));
                a = &f->anims[f->nanims++];
                memset(a, 0, sizeof(*a));
                a->seq = n;
                a->swing = (flags & 0x20000000UL) != 0;
                a->backward = (flags & 0x02000000UL) && !(flags & 0x40000000UL);
                if (f->version >= 1580 && len >= 44) {
                    a->loops = (int)sbe32(r + 32);
                    a->loop_time = bef(r + 36);
                    a->last_time = bef(r + 40);
                }
            } else {
                n = pfNewGroup();
                child = n;
            }
            if (len >= 12) {
                n->name = (char *)malloc(9);
                memcpy(n->name, r + 4, 8);
                n->name[8] = '\0';
            }
            pfAddChild(parent, n);
            last = n;
            lastparent = parent;
            /* the children of the next push go into child */
            n->userdata = child;
            lastface = 0;
            f->lastroute = -1;
            pfMakeIdentMat(f->lastmat);
            /* the model of a route: the first external reference in it */
            if (op == OP_EXTREF && stack[depth].route >= 0 && !f->routes[stack[depth].route].vehicle) {
                FltRoute *rt = &f->routes[stack[depth].route];
                rt->vehicle = rt->vwrap = n;
                rt->vparent = parent;
            }
            break;
        }
        case OP_MATRIX:
            if (last && lastparent && len >= 68) {
                pfMatrix m;
                pfSCS *scs;
                for (k = 0; k < 16; k++)
                    m[k / 4][k % 4] = bef(r + 4 + 4 * k);
                for (k = 0; k < 3; k++)
                    m[3][k] *= (float)((f->version < 14 ? f->unit : 1) * f->meters);
                scs = pfNewSCS(m);
                pfReplaceChild(lastparent, last, scs);
                pfAddChild(scs, last);
                lastparent = scs;
                /* the matrices of the node: the new one first */
                {
                    pfMatrix t;
                    pfMultMat(t, m, f->lastmat);
                    pfCopyMat(f->lastmat, t);
                }
                for (k = 0; k < f->nroutes; k++)
                    if (f->routes[k].vehicle == last) {
                        if (f->routes[k].vwrap == last)
                            f->routes[k].vwrap = scs;
                        pfCopyMat(f->routes[k].vrest, f->lastmat);
                    }
            }
            break;
        case OP_COMMENT:
            if (len > 4) {
                char *text = (char *)malloc(len - 3);
                memcpy(text, r + 4, len - 4);
                text[len - 4] = '\0';
                if (lastface) {
                    free(face.comment);
                    face.comment = text;
                    text = NULL;
                } else if (last) {
                    node_comment(f, last, text, stack[depth].route);
                }
                free(text);
            }
            break;
        case OP_LONG_ID:
            /* the long name of the last node (and of its route) */
            if (!lastface && last && len > 4) {
                int l = (int)strnlen((const char *)r + 4, len - 4);
                free(last->name);
                last->name = (char *)malloc(l + 1);
                memcpy(last->name, r + 4, l);
                last->name[l] = '\0';
                if (f->lastroute >= 0)
                    snprintf(f->routes[f->lastroute].name, sizeof(f->routes[0].name), "%s", last->name);
            }
            break;
        case OP_FACE:
            free(face.v);
            free(face.comment);
            memset(&face, 0, sizeof(face));
            face.subface = subface;
            face.drawtype = len > 18 ? r[18] : 0;
            face.template_ = len > 25 ? r[25] : 0;
            face.texture = len >= 30 ? tex_slot(f, sbe16(r + 28)) : -1;
            face.material = len >= 32 ? sbe16(r + 30) : -1;
            face.lightmode = len > 48 && f->version >= 13 ? r[48] : 0;
            {
                unsigned long flags = len >= 48 && f->version >= 13 ? be32(r + 44) : 0;
                if (flags & 0x40000000UL)
                    face.color[0] = face.color[1] = face.color[2] = face.color[3] = 1;
                else if ((flags & 0x10000000UL) && len >= 60)
                    packed_color(r + 56, face.color);
                else
                    index_color(f, color_index(f, r, len, 68, 20), face.color);
                if (face.texture >= 0 && len > 19 && r[19])
                    face.color[0] = face.color[1] = face.color[2] = 1;
                face.color[3] = 1;
                if (f->version >= 13 && len >= 42)
                    face.color[3] = 1 - be16(r + 40) / 65535.0f;
            }
            lastface = 1;
            break;
        case OP_VERTEX_LIST:
            if (depth > 0 && !stack[depth].container && f->vindex) {
                for (k = 4; k + 4 <= len; k += 4) {
                    long off = (long)be32(r + k);
                    int vi = off >= 0 && off < f->vpal_len ? f->vindex[off / 4] : -1;
                    if (vi >= 0)
                        face_vertex(&stack[depth].face, &f->verts[vi]);
                }
            }
            break;
        case OP_OLD_VERTEX: case OP_OLD_VERTEX_COLOR: case OP_OLD_VERTEX_NORMAL:
            if (depth > 0 && !stack[depth].container)
                old_vertex(f, &stack[depth].face, op, r, len);
            break;
        case OP_PUSH:
            if (depth + 1 < 256) {
                depth++;
                memset(&stack[depth].face, 0, sizeof(FltFace));
                if (lastface) {
                    /* the face takes its vertices */
                    stack[depth].container = NULL;
                    stack[depth].face = face;
                    memset(&face, 0, sizeof(face));
                    stack[depth].route = stack[depth - 1].route;
                    pfCopyMat(stack[depth].toroute, stack[depth - 1].toroute);
                    pfCopyMat(stack[depth].toroot, stack[depth - 1].toroot);
                } else {
                    stack[depth].container = last && last->userdata ? (pfNode *)last->userdata :
                                             last ? last : parent;
                    /* the space of the children of the last node */
                    pfMultMat(stack[depth].toroot, f->lastmat, stack[depth - 1].toroot);
                    if (f->lastroute >= 0) {
                        stack[depth].route = f->lastroute;
                        pfMakeIdentMat(stack[depth].toroute);
                        pfCopyMat(f->routes[f->lastroute].toworld, stack[depth].toroot);
                    } else {
                        stack[depth].route = stack[depth - 1].route;
                        pfMultMat(stack[depth].toroute, f->lastmat, stack[depth - 1].toroute);
                    }
                }
            }
            lastface = 0;
            break;
        case OP_POP:
            if (depth > 0) {
                if (!stack[depth].container) {
                    pfNode *owner = stack[depth - 1].container;
                    int d = depth - 1;
                    while (!owner && d > 0)
                        owner = stack[--d].container;
                    if (stack[depth].route >= 0 && stack[depth].face.n == 1)
                        route_point(f, &f->routes[stack[depth].route], &stack[depth].face, stack[depth].toroute);
                    else if (owner)
                        add_face(f, builder(f, owner), &stack[depth].face);
                    free(stack[depth].face.v);
                    free(stack[depth].face.comment);
                }
                depth--;
            }
            lastface = 0;
            break;
        case OP_PUSH_SUBFACE:
            subface++;
            break;
        case OP_POP_SUBFACE:
            if (subface > 0)
                subface--;
            break;
        }
        pos += len;
    }
    free(face.v);
    free(face.comment);
    build_geometry(f);
    time_anims(f);
    remove_templates(root, 0);
    add_routes(f, root);
    free(f->anims);
    free(f->builders);
    free(f->verts);
    free(f->vindex);
    free(data);
    free(f);
    return root;
}

static void clear_userdata(pfNode *n, int depth)
{
    int i;
    if (!n || depth > 64)
        return;
    n->userdata = NULL;
    for (i = 0; i < n->nchildren; i++)
        clear_userdata(n->children[i], depth + 1);
}

pfNode *pfdLoadFile_flt(const char *file)
{
    char path[4096];
    pfNode *n;
    if (!pfFindFile(file, path, R_OK)) {
        pfNotify(PFNFY_WARN, PFNFY_RESOURCE, "pfdLoadFile_flt: cannot open %s", file);
        return NULL;
    }
    /* the root of the database: the folder of the file */
    {
        const char *sl = strrchr(path, '/');
#ifdef _WIN32
        const char *bs = strrchr(path, '\\');
        if (bs && (!sl || bs > sl))
            sl = bs;
#endif
        if (sl)
            snprintf(db_root, sizeof(db_root), "%.*s/", (int)(sl - path), path);
        else
            db_root[0] = '\0';
    }
    n = load_flt(path);
    if (!n)
        pfNotify(PFNFY_WARN, PFNFY_RESOURCE, "pfdLoadFile_flt: %s is not an OpenFlight file", file);
    else
        clear_userdata(n, 0);
    return n;
}
