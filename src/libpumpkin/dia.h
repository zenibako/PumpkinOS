#define DIA_MODE_GRAF   1
#define DIA_MODE_LOWER  2
#define DIA_MODE_UPPER  3
#define DIA_MODE_NUMBER 4

typedef struct dia_t dia_t;

// dock positions of the controls of a known game
#define GAME_HARD1 0
#define GAME_HARD2 1
#define GAME_UP    2
#define GAME_DOWN  3
#define GAME_HARD3 4
#define GAME_HARD4 5
#define GAME_NUM   6

// dock glyphs
#define GLYPH_LEFT         1
#define GLYPH_RIGHT        2
#define GLYPH_UP           3
#define GLYPH_DOWN         4
#define GLYPH_ROTATE_LEFT  5
#define GLYPH_ROTATE_RIGHT 6
#define GLYPH_PAUSE        7
#define GLYPH_DROP         8

dia_t *dia_init(window_provider_t *wp, window_t *w, int encoding, int depth, int dbl, int trim);
void dia_set_wh(dia_t *dia, int mode, WinHandle wh, RectangleType *bounds);
void dia_refresh(dia_t *dia);
int dia_update(dia_t *dia);
int dia_stroke(dia_t *dia, int x, int y);
void dia_draw_stroke(dia_t *dia, int x1, int y1, int x2, int y2, int alpha);
int dia_clicked(dia_t *dia, int current_task, int x, int y, int down);
int dia_set_trigger(dia_t *dia, int trigger);
int dia_get_trigger(dia_t *dia);
int dia_set_state(dia_t *dia, int state);
int dia_get_state(dia_t *dia);
int dia_get_max_main_dimension(dia_t *dia, int *width, int *height);
void dia_set_native_keyboard(dia_t *dia, int on);
int dia_get_taskbar_dimension(dia_t *dia, int *width, int *height);
int dia_get_graffiti_dimension(dia_t *dia, int *width, int *height);
int dia_get_main_dimension(dia_t *dia, int *width, int *height);
void dia_set_graffiti_state(dia_t *dia, uint16_t state);
void dia_color(RGBColorType *fg, RGBColorType *bg);
int dia_finish(dia_t *dia);

void dia_set_mono(dia_t *dia, int mono);
void dia_set_game_buttons(dia_t *dia, int mask);
void dia_set_game_glyphs(dia_t *dia, const uint8_t *glyphs);
