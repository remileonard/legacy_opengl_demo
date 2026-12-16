/*
 * pfu_config.c - the config files of the later perfly (town.perfly): a
 * scene and its demo, read for the perfly of Performer 2.0.
 *
 * A config file has one command on each line; # starts a comment and a
 * name with spaces is in quotes:
 *
 *   cmdline options and files   the command line of perfly; -F folders
 *                               are taken from the folder of the config
 *   loc "Name" x y z h p r      a place of the Reposition menu
 *   vehicle "Name" model path [x y z [h p r [scale]]]
 *                               a model on a path (pfu_path.c); the numbers
 *                               put the model with X forward and Z up
 *   tetherview "Name" [x y z [h p r]]
 *                               a view tied to the followed vehicle
 *
 * The options of the command line that the perfly of Performer 2.0 does not
 * know are left out. perfly_paths.c puts the command line of the config in
 * place of the config file.
 */
#include "pf_internal.h"

#include <ctype.h>

#define MAX_WORDS 64
#define MAX_PLACES 32

typedef struct {
    char name[64];
    pfCoord coord;
} Place;

static Place places[MAX_PLACES];
static int nplaces;
/* the Reposition button of perfly, made a menu: Default (when the command
 * line gives the position with -p or -e), then the places */
static pfuWidget *reposition;
static int has_default;

/* the words of a line, cut in place: a "quoted string" is one word */
static int split(char *s, char **w)
{
    int n = 0;
    while (*s && n < MAX_WORDS) {
        while (isspace((unsigned char)*s))
            s++;
        if (!*s || *s == '#')
            break;
        if (*s == '"') {
            w[n++] = ++s;
            while (*s && *s != '"')
                s++;
        } else {
            w[n++] = s;
            while (*s && !isspace((unsigned char)*s) && *s != '#')
                s++;
        }
        if (*s == '#') {
            *s = '\0';
            break;
        }
        if (*s)
            *s++ = '\0';
    }
    return n;
}

/* up to n numbers from the words, the others 0 */
static void numbers(char **w, int nw, float *v, int n)
{
    int i;
    for (i = 0; i < n; i++)
        v[i] = i < nw ? (float)atof(w[i]) : 0.0f;
}

static char *copy(const char *s)
{
    char *c = (char *)malloc(strlen(s) + 1);
    strcpy(c, s);
    return c;
}

/* the option letters of the perfly of Performer 2.0, and those that take a
 * value (in the same word or the next one) */
static const char *known = "AabBcCdDeEfFgGhHiIjJkKlLmMoONnpPqQrRsStTuvVWwxXyYzZ";
static const char *valued = "AabBcCeEFgHiIjJkKlmMoOnpPqQrRsStTvVWwxXyYz";

/* 1 when the word is only numbers: "3", "1.5,2,0" */
static int numeric(const char *s)
{
    if (!*s)
        return 0;
    for (; *s; s++)
        if (!isdigit((unsigned char)*s) && !strchr("+-.,eE", *s))
            return 0;
    return 1;
}

/* the folders of -F, from the folder of the config */
static void file_path(const char *dir, const char *value, char *out, size_t size)
{
    const char *p = value;
    out[0] = '\0';
    while (*p) {
        const char *e = strchr(p, ':');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        char folder[1024];
        if (n > 0 && n < sizeof(folder)) {
            memcpy(folder, p, n);
            folder[n] = '\0';
            if (strlen(out) + strlen(dir) + n + 3 < size) {
                if (out[0])
                    strcat(out, ":");
                if (strcmp(folder, ".") == 0) {
                    strcat(out, dir);
                } else {
                    if (folder[0] != '/' && folder[0] != '\\' && !(n > 1 && folder[1] == ':')) {
                        strcat(out, dir);
                        strcat(out, "/");
                    }
                    strcat(out, folder);
                }
            }
        }
        p += n;
        if (*p == ':')
            p++;
    }
}

/* the arguments of the command line of the config, added to args (their
 * count in *n, at most max) */
static void command_line(const char *dir, char **w, int nw, char **args, int *n, int max)
{
    int i;
    for (i = 1; i < nw && *n + 2 < max; i++) {
        const char *a = w[i];
        char opt;
        const char *value = NULL;
        if (a[0] != '-' || !a[1]) {
            args[(*n)++] = copy(a);
            continue;
        }
        opt = a[1];
        if (!strchr(known, opt)) {
            /* its value, when it is numbers */
            if (!a[2] && i + 1 < nw && numeric(w[i + 1]))
                i++;
            pfNotify(PFNFY_NOTICE, PFNFY_PRINT, "perfly config: option -%c left out", opt);
            continue;
        }
        if (strchr(valued, opt))
            value = a[2] ? a + 2 : i + 1 < nw ? w[++i] : NULL;
        if (opt == 'F' && value) {
            char path[4096];
            file_path(dir, value, path, sizeof(path));
            args[(*n)++] = copy("-F");
            args[(*n)++] = copy(path);
            continue;
        }
        args[(*n)++] = copy(a);
        if (value && !a[2])
            args[(*n)++] = copy(value);
    }
}

int pfuiReadConfig(const char *file, char **args, int *n, int max)
{
    char line[2048], dir[1024], *w[MAX_WORDS];
    const char *slash = strrchr(file, '/');
    FILE *fp = fopen(file, "r");
    if (!fp) {
        pfNotify(PFNFY_WARN, PFNFY_RESOURCE, "perfly config %s not found", file);
        return 0;
    }
#ifdef _WIN32
    if (!slash || strrchr(file, '\\') > slash)
        slash = strrchr(file, '\\');
#endif
    if (slash && (size_t)(slash - file) < sizeof(dir)) {
        memcpy(dir, file, slash - file);
        dir[slash - file] = '\0';
    } else {
        strcpy(dir, ".");
    }
    /* the folder of the config first: its models and paths */
    if (*n + 2 < max) {
        args[(*n)++] = copy("-F");
        args[(*n)++] = copy(dir);
    }
    while (fgets(line, sizeof(line), fp)) {
        int nw = split(line, w);
        float v[7];
        if (nw == 0)
            continue;
        if (strcmp(w[0], "cmdline") == 0) {
            command_line(dir, w, nw, args, n, max);
        } else if (strcmp(w[0], "loc") == 0 && nw >= 2 && nplaces < MAX_PLACES) {
            Place *p = &places[nplaces++];
            strncpy(p->name, w[1], sizeof(p->name) - 1);
            numbers(w + 2, nw - 2, v, 6);
            pfSetVec3(p->coord.xyz, v[0], v[1], v[2]);
            pfSetVec3(p->coord.hpr, v[3], v[4], v[5]);
        } else if (strcmp(w[0], "vehicle") == 0 && nw >= 4) {
            int k = pfuiAddVehicle(w[2], w[3], w[1]);
            if (k >= 0 && nw > 4) {
                numbers(w + 4, nw - 4, v, 7);
                pfuiVehicleRest(k, v, v + 3, nw > 10 ? v[6] : 1.0f);
            }
        } else if (strcmp(w[0], "tetherview") == 0 && nw >= 2) {
            numbers(w + 2, nw - 2, v, 6);
            pfuiAddTetherView(w[1], v, v + 3);
        }
    }
    fclose(fp);
    return 1;
}

/* the command line gives the start position (-p or -e): the Reposition
 * menu gets the entry Default */
void pfuiDefaultPlace(void)
{
    has_default = 1;
}

/* the Reposition button of perfly becomes a menu of the places: its
 * entries (Default, then the places), their count; 0: it stays a button,
 * as a menu of one entry */
int pfuiPlaceMenu(pfuWidget *w, pfuGUIString **strs, int **vals)
{
    static pfuGUIString s[MAX_PLACES + 1];
    static int v[MAX_PLACES + 1];
    int i, n = 0;
    if (has_default + nplaces < 2 || reposition)
        return 0;
    if (has_default) {
        s[n] = "Default";
        v[n++] = 0;
    }
    for (i = 0; i < nplaces; i++) {
        s[n] = places[i].name;
        v[n++] = i + 1;
    }
    reposition = w;
    *strs = s;
    *vals = v;
    return n;
}

/* the place chosen in the Reposition menu (the only place when it stays a
 * button); 0: the start */
int pfuiPlaceCoord(pfCoord *coord)
{
    int k = reposition ? (int)pfuGetWidgetValue(reposition) : has_default ? 0 : 1;
    if (k < 1 || k > nplaces)
        return 0;
    *coord = places[k - 1].coord;
    return 1;
}
