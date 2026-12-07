#ifndef CCORE_CORE_H
#define CCORE_CORE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct CCADCore_engine CCADCore_engine;
typedef struct CCADCore_graphics_renderer CCADCore_graphics_renderer;
typedef struct CCADCore_point {
    double x, y;
} CCADCore_point;
typedef struct CCADCore_line {
    CCADCore_point start, end;
} CCADCore_line;
typedef struct CCADCore_color {
    float r, g, b, a;
} CCADCore_color;
typedef struct CCADCore_render_callbacks {
    void (*begin_frame)(void *user, int width, int height, CCADCore_color background);
    void (*draw_line)(void *user, CCADCore_point a, CCADCore_point b, CCADCore_color color,
                      float width);
    void (*end_frame)(void *user);
} CCADCore_render_callbacks;

typedef enum CCADCore_event {
    CCORE_STARTUP,
    CCORE_TICK,
    CCORE_POINTER_DOWN,
    CCORE_POINTER_MOVE,
    CCORE_POINTER_UP,
    CCORE_BEFORE_DRAW,
    CCORE_AFTER_DRAW,
    CCORE_DOCUMENT_NEW,
    CCORE_DOCUMENT_OPEN,
    CCORE_DOCUMENT_CLOSE,
    CCORE_MODE_CHANGED,
    CCORE_SELECTION_CHANGED,
    CCORE_COMPONENTS_CHANGED,
    CCORE_ZOOM_CHANGED
} CCADCore_event;

typedef enum CCADCore_mode {
    CCORE_MODE_ADD_POINT = 1,
    CCORE_MODE_ADD_LINE = 2,
    CCORE_MODE_ADD_CIRCLE = 3,
    CCORE_MODE_ADD_RECTANGLE = 4,
    CCORE_MODE_ADD_ARC = 5,
    CCORE_MODE_ADD_MEASURE = 6,
    CCORE_MODE_ADD_LABEL = 7,
    CCORE_MODE_ADD_SHAPE = 8,
    CCORE_MODE_ADD_PICTURE = 9,
    CCORE_MODE_ADD_POLYGON = 10,
    CCORE_MODE_ADD_BOUNDBOX = 11,
    CCORE_MODE_DELETE = 20,
    CCORE_MODE_NAVIGATE = 22,
    CCORE_MODE_MOVE = 23,
    CCORE_MODE_SELECT = 25
} CCADCore_mode;

typedef struct CCADCore_event_data {
    double seconds;
    CCADCore_point point;
    /* Valid only during draw events. Call draw_line with render_user for overlays. */
    const CCADCore_render_callbacks *render_callbacks;
    void *render_user;
} CCADCore_event_data;
typedef void (*CCADCore_event_handler)(CCADCore_engine *, CCADCore_event, const CCADCore_event_data *,
                                      void *user);
/* Returns a nonzero subscription ID, or zero on invalid input/allocation failure. */
uint64_t CCADCore_subscribe(CCADCore_engine *, CCADCore_event, CCADCore_event_handler, void *user);
int CCADCore_unsubscribe(CCADCore_engine *, uint64_t subscription);
int CCADCore_add_line(CCADCore_engine *, CCADCore_line line);

CCADCore_engine *CCADCore_create(void);
void CCADCore_destroy(CCADCore_engine *engine);
void CCADCore_startup(CCADCore_engine *engine);
void CCADCore_tick(CCADCore_engine *engine, double seconds);
void CCADCore_new_document(CCADCore_engine *engine);
/* Copies the supplied lines. Returns 0 for invalid input, 1 on success. */
int CCADCore_open_document(CCADCore_engine *engine, const CCADCore_line *lines, size_t count);
int CCADCore_open_document_json(CCADCore_engine *engine, const char *json);
/* Writes UTF-8 JSON into out_buf (always NUL-terminated when capacity > 0).
 * Returns the full JSON byte length (excluding NUL), or 0 on error. */
size_t CCADCore_export_json(const CCADCore_engine *engine, char *out_buf, size_t capacity);
void CCADCore_close_document(CCADCore_engine *engine);
int CCADCore_has_document(const CCADCore_engine *engine);
size_t CCADCore_line_count(const CCADCore_engine *engine);
int CCADCore_get_line(const CCADCore_engine *engine, size_t index, CCADCore_line *out_line);
size_t CCADCore_component_count(const CCADCore_engine *engine);
size_t CCADCore_selection_count(const CCADCore_engine *engine);

void CCADCore_set_mode(CCADCore_engine *engine, CCADCore_mode mode);
CCADCore_mode CCADCore_get_mode(const CCADCore_engine *engine);
void CCADCore_set_tool_line(CCADCore_engine *engine);
void CCADCore_set_tool_select(CCADCore_engine *engine);
void CCADCore_pointer_down(CCADCore_engine *engine, double x, double y);
void CCADCore_pointer_down_ex(CCADCore_engine *engine, double x, double y, int shift);
void CCADCore_pointer_move(CCADCore_engine *engine, double x, double y);
void CCADCore_pointer_up(CCADCore_engine *engine, double x, double y);
void CCADCore_pointer_up_ex(CCADCore_engine *engine, double x, double y, int shift);
void CCADCore_wheel(CCADCore_engine *engine, double x, double y, double delta);
void CCADCore_cancel(CCADCore_engine *engine);
int CCADCore_finish_polygon(CCADCore_engine *engine);

void CCADCore_set_snap(CCADCore_engine *engine, int enabled, double spacing);
void CCADCore_set_show_grid(CCADCore_engine *engine, int enabled);
void CCADCore_set_camera(CCADCore_engine *engine, double x, double y, double zoom);
void CCADCore_get_camera(const CCADCore_engine *engine, double *x, double *y, double *zoom);
int CCADCore_undo(CCADCore_engine *engine);
int CCADCore_redo(CCADCore_engine *engine);
int CCADCore_delete_selection(CCADCore_engine *engine);
void CCADCore_select_all(CCADCore_engine *engine);
void CCADCore_clear_selection(CCADCore_engine *engine);

void CCADCore_render(CCADCore_engine *engine, int width, int height,
                    const CCADCore_render_callbacks *callbacks, void *user);
/* The callback table is copied; user remains borrowed until replaced or destroyed. */
CCADCore_graphics_renderer *CCADCore_graphics_renderer_create(int width, int height);
void CCADCore_graphics_renderer_destroy(CCADCore_graphics_renderer *renderer);
void CCADCore_hook_renderer_to_surface(CCADCore_graphics_renderer *renderer,
                                      const CCADCore_render_callbacks *callbacks, void *user);
void CCADCore_initialize_instance(CCADCore_graphics_renderer *renderer);
void CCADCore_graphics_renderer_resize(CCADCore_graphics_renderer *renderer, int width, int height);
void CCADCore_graphics_renderer_render(CCADCore_graphics_renderer *renderer);
/* Borrowed pointer; valid until renderer destruction. Do not destroy separately. */
CCADCore_engine *CCADCore_graphics_renderer_engine(CCADCore_graphics_renderer *renderer);
#ifdef __cplusplus
}
#endif
#endif
