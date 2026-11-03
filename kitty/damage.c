/*
 * damage.c: see damage.h.
 */
#include "damage.h"
#include "state.h"

uint64_t damage_generation = 1;

void damage_invalidate_all(void) { damage_generation++; }

#define BLANK_ROW_HASH 0x9e3779b97f4a7c15ULL

uint64_t
damage_hash(const void *data, size_t len) {
    // FNV-1a over 64-bit words with an extra xorshift; a change detector, not a
    // cryptographic hash. Collisions would only under-report one row for one frame.
    const uint8_t *p = data;
    uint64_t h = 0xcbf29ce484222325ULL ^ (uint64_t)len;
    size_t i = 0;
    for (; i + 8 <= len; i += 8) {
        uint64_t w; memcpy(&w, p + i, 8);
        h ^= w; h *= 0x100000001b3ULL; h ^= h >> 29;
    }
    for (; i < len; i++) { h ^= p[i]; h *= 0x100000001b3ULL; }
    return h == BLANK_ROW_HASH ? h + 1 : h;
}

void
damage_rows_resize(DamageRows *dr, unsigned count) {
    if (count != dr->count) {
        uint64_t *a = realloc(dr->pending, sizeof(uint64_t) * (count ? count : 1));
        uint64_t *b = realloc(dr->presented, sizeof(uint64_t) * (count ? count : 1));
        if (!a || !b) fatal("Out of memory allocating damage rows");
        dr->pending = a; dr->presented = b;
        memset(dr->pending, 0, sizeof(uint64_t) * count);
        memset(dr->presented, 0, sizeof(uint64_t) * count);
        dr->count = count;
    }
    dr->all_dirty = true;
}

void
damage_rows_set(DamageRows *dr, unsigned row, const void *data, size_t len) {
    if (row < dr->count) dr->pending[row] = damage_hash(data, len);
}

void
damage_rows_set_blank(DamageRows *dr, unsigned row) {
    if (row < dr->count) dr->pending[row] = BLANK_ROW_HASH;
}

bool
damage_rows_is_dirty(const DamageRows *dr, unsigned row) {
    if (row >= dr->count) return true;
    return dr->all_dirty || dr->pending[row] != dr->presented[row];
}

void
damage_rows_commit(DamageRows *dr) {
    if (dr->count) memcpy(dr->presented, dr->pending, sizeof(uint64_t) * dr->count);
    dr->all_dirty = false;
}

void
damage_rows_free(DamageRows *dr) {
    free(dr->pending); free(dr->presented);
    *dr = (DamageRows){0};
}

void
damage_list_reset(DamageList *dl, int fb_w, int fb_h) {
    dl->count = 0; dl->fb_w = fb_w; dl->fb_h = fb_h; dl->full = false; dl->full_reason = NULL;
}

void
damage_list_full(DamageList *dl, const char *reason) {
    if (!dl->full) dl->full_reason = reason;
    dl->full = true;
    dl->count = 0;
}

void
damage_list_add(DamageList *dl, int x, int y, int w, int h) {
    if (dl->full) return;
    int x2 = x + w, y2 = y + h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x2 > dl->fb_w) x2 = dl->fb_w;
    if (y2 > dl->fb_h) y2 = dl->fb_h;
    if (x2 <= x || y2 <= y) return;
    // Merge with the previous rect when it spans the same columns and touches
    // or overlaps vertically: consecutive dirty rows become one band.
    if (dl->count) {
        DamageRect *r = dl->rects + dl->count - 1;
        if (r->x == x && r->w == x2 - x && y <= r->y + r->h && y2 >= r->y) {
            int top = r->y < y ? r->y : y;
            int bottom = (r->y + r->h) > y2 ? (r->y + r->h) : y2;
            r->y = top; r->h = bottom - top;
            return;
        }
    }
    if (dl->count >= DAMAGE_MAX_RECTS) { damage_list_full(dl, "too many rects"); return; }
    dl->rects[dl->count++] = (DamageRect){x, y, x2 - x, y2 - y};
}

uint64_t
damage_list_area(const DamageList *dl) {
    if (dl->full) return (uint64_t)dl->fb_w * (uint64_t)dl->fb_h;
    uint64_t a = 0;
    for (unsigned i = 0; i < dl->count; i++) a += (uint64_t)dl->rects[i].w * (uint64_t)dl->rects[i].h;
    return a;
}

DamageMode
damage_mode(void) {
    static int env_mode = -2;
    if (env_mode == -2) {
        const char *e = getenv("KITTY_DAMAGE");
        env_mode = -1;
        if (e) {
            if (strcmp(e, "no") == 0) env_mode = DAMAGE_MODE_NO;
            else if (strcmp(e, "log") == 0) env_mode = DAMAGE_MODE_LOG;
            else if (strcmp(e, "yes") == 0) env_mode = DAMAGE_MODE_YES;
        }
    }
    if (env_mode >= 0) return (DamageMode)env_mode;
    return DAMAGE_MODE_YES; // Task 6 replaces this line with OPT(damage_tracking)
}

void
damage_log_frame(const DamageList *dl, monotonic_t now) {
    static struct { monotonic_t since; unsigned frames, full_frames, rects; uint64_t area, total; const char *last_reason; } s = {0};
    if (!s.since) s.since = now;
    s.frames++;
    if (dl->full) { s.full_frames++; s.last_reason = dl->full_reason; }
    s.rects += dl->count;
    s.area += damage_list_area(dl);
    s.total += (uint64_t)dl->fb_w * (uint64_t)dl->fb_h;
    if (now - s.since >= s_to_monotonic_t(1ll)) {
        fprintf(stderr, "[damage] frames=%u full=%u (last reason: %s) rects=%u area=%.1f%%\n",
                s.frames, s.full_frames, s.last_reason ? s.last_reason : "-", s.rects,
                s.total ? 100.0 * (double)s.area / (double)s.total : 0.0);
        memset(&s, 0, sizeof(s));
        s.since = now;
    }
}

// ---- test hooks --------------------------------------------------------

static PyObject *
test_damage_list(PyObject *self UNUSED, PyObject *args) {
    int fb_w, fb_h; PyObject *rects;
    if (!PyArg_ParseTuple(args, "iiO!", &fb_w, &fb_h, &PyList_Type, &rects)) return NULL;
    DamageList dl; damage_list_reset(&dl, fb_w, fb_h);
    for (Py_ssize_t i = 0; i < PyList_GET_SIZE(rects); i++) {
        int x, y, w, h;
        if (!PyArg_ParseTuple(PyList_GET_ITEM(rects, i), "iiii", &x, &y, &w, &h)) return NULL;
        damage_list_add(&dl, x, y, w, h);
    }
    PyObject *out = PyList_New(0);
    if (!out) return NULL;
    for (unsigned i = 0; i < dl.count; i++) {
        PyObject *t = Py_BuildValue("(iiii)", dl.rects[i].x, dl.rects[i].y, dl.rects[i].w, dl.rects[i].h);
        if (!t || PyList_Append(out, t) != 0) { Py_XDECREF(t); Py_DECREF(out); return NULL; }
        Py_DECREF(t);
    }
    return Py_BuildValue("(OsN)", dl.full ? Py_True : Py_False, dl.full_reason ? dl.full_reason : "", out);
}

static bool
set_rows(DamageRows *dr, PyObject *rows) {
    for (Py_ssize_t i = 0; i < PyList_GET_SIZE(rows); i++) {
        PyObject *r = PyList_GET_ITEM(rows, i);
        if (r == Py_None) damage_rows_set_blank(dr, (unsigned)i);
        else if (PyBytes_Check(r)) damage_rows_set(dr, (unsigned)i, PyBytes_AS_STRING(r), (size_t)PyBytes_GET_SIZE(r));
        else { PyErr_SetString(PyExc_TypeError, "rows must be bytes or None"); return false; }
    }
    return true;
}

static PyObject *
test_damage_rows(PyObject *self UNUSED, PyObject *args) {
    PyObject *before, *after;
    if (!PyArg_ParseTuple(args, "O!O!", &PyList_Type, &before, &PyList_Type, &after)) return NULL;
    DamageRows dr = {0};
    damage_rows_resize(&dr, (unsigned)PyList_GET_SIZE(before));
    if (!set_rows(&dr, before)) { damage_rows_free(&dr); return NULL; }
    damage_rows_commit(&dr);
    if (PyList_GET_SIZE(after) != PyList_GET_SIZE(before)) damage_rows_resize(&dr, (unsigned)PyList_GET_SIZE(after));
    if (!set_rows(&dr, after)) { damage_rows_free(&dr); return NULL; }
    PyObject *out = PyList_New(0);
    for (unsigned i = 0; out && i < dr.count; i++) {
        if (damage_rows_is_dirty(&dr, i)) {
            PyObject *n = PyLong_FromUnsignedLong(i);
            if (!n || PyList_Append(out, n) != 0) { Py_XDECREF(n); Py_CLEAR(out); break; }
            Py_DECREF(n);
        }
    }
    damage_rows_free(&dr);
    return out;
}

static PyMethodDef module_methods[] = {
    METHODB(test_damage_list, METH_VARARGS),
    METHODB(test_damage_rows, METH_VARARGS),
    {NULL, NULL, 0, NULL}
};

bool
init_damage(PyObject *module) {
    return PyModule_AddFunctions(module, module_methods) == 0;
}
