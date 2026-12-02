#include <PalmOS.h>

#include "sys.h"
#include "script.h"
#include "thread.h"
#include "mutex.h"
#include "media.h"
#include "storage.h"
#include "pumpkin.h"
#include "grail.h"
#include "dia.h"
#include "debug.h"
#include "xalloc.h"
#include "rgb.h"
#include <math.h>
#include "dia_glyphs.h"

#define DIA_WIDTH     160
#define DIA_HEIGHT    272
#define DIA_GHEIGHT   112
#define ALPHA_WIDTH   97
#define ALPHA_HEIGHT  65

#define CODE_CAPS   157
#define CODE_SHIFT  158

#define ICON_HOME     0
#define ICON_MENU     1
#define ICON_FIND     2
#define ICON_KBD      3
#define ICON_SHIFT    4
#define ICON_UP_DOWN 10

#define ICON_HARD1    1
#define ICON_HARD2    2
#define ICON_UPDOWN   3
#define ICON_HARD3    4
#define ICON_HARD4    5

#define TRIGGER_UP   27
#define TRIGGER_DOWN 28

struct dia_t {
  window_provider_t *wp;
  window_t *w;
  int first, mode, sel;
  int pressed; // highlighted dock or toolbar button, or -1
  int width, height;
  int graffiti_height;
  int alpha_width;
  int alpha_height;
  int taskbar_height;
  int button_width;
  int dock_left; // x of the first dock button (hard 1)
  int button_height;
  int trim;
  int native_kbd;
  int game_buttons; // hard buttons 1-4 (bits 0-3) the app in front reads itself
  uint8_t game_glyphs[GAME_NUM]; // controls of a known game, GLYPH_xxx, 0 for none
  int icon_width;
  int graffiti_alpha;
  uint64_t graffiti_t0;
  uint64_t last;
  int graffiti_drawn;
  int stroke_dirty;
  int graffiti_dirty;
  int redraw;
  int graffiti_state;
  int grail_state;
  int trigger, state;
  int dbl;
  uint32_t fg, bg;
  surface_t *surface;
  surface_t *msurface; // 1-bit copy shown on E Ink (mono mode)
  int mono;
  WinHandle graffiti_wh;
  WinHandle lower_wh;
  WinHandle upper_wh;
  WinHandle number_wh;
  WinHandle mode_wh;
  WinHandle wh;
  texture_t *graffiti;
  int xmin, xmax, ymin, ymax;
  RectangleType bounds_lower[256];
  RectangleType bounds_upper[256];
  RectangleType bounds_number[256];
  RectangleType *bounds;
};

// Returns the pixels to upload to the input area texture. In mono mode
// (E Ink) the area, drawn light on dark like a Palm T|X, is shown as
// dark on white in grey levels: dark pixels become white and light ones
// black. The source surface is left untouched, so a region can be
// converted again after more is drawn on it.
static uint8_t *dia_buffer(dia_t *dia, int x, int y, int w, int h) {
  uint32_t black, white, c;
  int i, j, red, green, blue, alpha, len, g;

  if (!dia->mono || dia->msurface == NULL) {
    return (uint8_t *)dia->surface->getbuffer(dia->surface->data, &len);
  }

  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > dia->surface->width) w = dia->surface->width - x;
  if (y + h > dia->surface->height) h = dia->surface->height - y;

  black = dia->msurface->color_rgb(dia->msurface->data, 0x00, 0x00, 0x00, 0xff);
  white = dia->msurface->color_rgb(dia->msurface->data, 0xff, 0xff, 0xff, 0xff);

  for (i = 0; i < h; i++) {
    for (j = 0; j < w; j++) {
      c = dia->surface->getpixel(dia->surface->data, x + j, y + i);
      dia->surface->rgb_color(dia->surface->data, c, &red, &green, &blue, &alpha);
      // greys are kept, so antialiased art stays smooth: the taskbar
      // color (49) becomes white and white becomes black
      g = rgb2gray(red, green, blue);
      g = g <= 49 ? 0 : ((g - 49) * 255) / (255 - 49);
      g = 255 - g;
      dia->msurface->setpixel(dia->msurface->data, x + j, y + i, dia->msurface->color_rgb(dia->msurface->data, g, g, g, 0xff));
    }
  }

  return (uint8_t *)dia->msurface->getbuffer(dia->msurface->data, &len);
}

void dia_set_native_keyboard(dia_t *dia, int on) {
  if (dia) dia->native_kbd = on;
}

void dia_set_mono(dia_t *dia, int mono) {
  if (dia) {
    dia->mono = mono;
    if (mono && dia->msurface == NULL) {
      dia->msurface = surface_create(dia->width, dia->graffiti_height, dia->surface->encoding);
    }
    dia->first = 1;
  }
}

static void update_area(dia_t *dia, RectangleType *r, UInt16 y0) {
  uint8_t *raw;

  BmpDrawSurface(WinGetBitmap(dia->wh), r->topLeft.x, r->topLeft.y, r->extent.x, r->extent.y, dia->surface, r->topLeft.x, r->topLeft.y, true, false);
  raw = dia_buffer(dia, r->topLeft.x, r->topLeft.y, r->extent.x, r->extent.y);
  dia->wp->update_texture_rect(dia->w, dia->graffiti, raw, r->topLeft.x, r->topLeft.y, r->extent.x, r->extent.y);
  dia->wp->draw_texture_rect(dia->w, dia->graffiti,
    r->topLeft.x, r->topLeft.y,
    r->extent.x,  r->extent.y,
    r->topLeft.x, y0 + r->topLeft.y);
  //if (dia->wp->render) dia->wp->render(dia->w);
}

static void dia_invert_button(dia_t *dia, int i) {
  RectangleType rect;
  UInt16 prev;

  prev = WinSetCoordinateSystem(dia->dbl ? kCoordinatesDouble : kCoordinatesStandard);
  WinHandle old = WinSetDrawWindow(dia->wh);
  RctSetRectangle(&rect, i * dia->icon_width, dia->alpha_height, dia->icon_width, dia->taskbar_height - dia->button_height);
  WinInvertRectangle(&rect, 0);
  WinSetDrawWindow(old);
  WinSetCoordinateSystem(prev);
  update_area(dia, &rect, dia->height - dia->graffiti_height);
}

// x and width of dock cell i (ICON_HARD1..ICON_HARD4). At double density
// the up/down button is wider (a bigger target), the hard buttons fit the
// 50 pixel Palm app icons.
#define UPDOWN_WIDTH 72
static void dock_cell(dia_t *dia, int i, int *x, int *w) {
  int bw = dia->button_width;

  if (!dia->dbl) {
    *x = dia->dock_left + (i - 1) * bw;
    *w = bw;
    return;
  }
  *x = dia->dock_left + (i - 1) * bw + (i > ICON_UPDOWN ? UPDOWN_WIDTH - bw : 0);
  *w = i == ICON_UPDOWN ? UPDOWN_WIDTH : bw;
}

// dock cell index at x, or -1
static int dock_cell_at(dia_t *dia, int x) {
  int i, cx, cw;

  for (i = ICON_HARD1; i <= ICON_HARD4; i++) {
    dock_cell(dia, i, &cx, &cw);
    if (x >= cx && x < cx + cw) return i;
  }

  return -1;
}

static void dia_invert_hard_button(dia_t *dia, int i) {
  RectangleType rect;
  UInt16 prev;

  prev = WinSetCoordinateSystem(dia->dbl ? kCoordinatesDouble : kCoordinatesStandard);
  WinHandle old = WinSetDrawWindow(dia->wh);
  int cx, cw;
  dock_cell(dia, i, &cx, &cw);
  RctSetRectangle(&rect, cx, dia->alpha_height + dia->taskbar_height - dia->button_height, cw, dia->button_height);
  WinInvertRectangle(&rect, 0);
  WinSetDrawWindow(old);
  WinSetCoordinateSystem(prev);
  update_area(dia, &rect, dia->height - dia->graffiti_height);
}

static void dia_invert_updown_button(dia_t *dia, int i) {
  RectangleType rect;
  UInt16 prev;

  prev = WinSetCoordinateSystem(dia->dbl ? kCoordinatesDouble : kCoordinatesStandard);
  WinHandle old = WinSetDrawWindow(dia->wh);
  int cx, cw;
  dock_cell(dia, ICON_UPDOWN, &cx, &cw);
  RctSetRectangle(&rect, cx, dia->alpha_height + dia->taskbar_height - dia->button_height + i * dia->button_height / 2, cw, dia->button_height / 2);
  WinInvertRectangle(&rect, 0);
  WinSetDrawWindow(old);
  WinSetCoordinateSystem(prev);
  update_area(dia, &rect, dia->height - dia->graffiti_height);
}

static void dia_invert_key(dia_t *dia, int i) {
  RectangleType rect;
  UInt16 prev;

  prev = WinSetCoordinateSystem(dia->dbl ? kCoordinatesDouble : kCoordinatesStandard);
  WinHandle old = WinSetDrawWindow(dia->wh);
  MemMove(&rect, &dia->bounds[i], sizeof(RectangleType));
  WinInvertRectangle(&rect, 0);
  WinSetDrawWindow(old);
  WinSetCoordinateSystem(prev);
  update_area(dia, &rect, dia->height - dia->graffiti_height);
}

// A pressed dock or toolbar button is shown inverted until the pen is
// lifted. Pressed buttons are coded as PRESS_xxx + index. The highlight is
// taken off the button that was pressed, wherever the pen is lifted, so
// a finger that slides off the button doesn't leave it (or a second one)
// inverted.
#define PRESS_TOOLBAR 0x100
#define PRESS_HARD    0x200
#define PRESS_UPDOWN  0x300

static void dia_invert_pressed(dia_t *dia, int code) {
  int i = code & 0xff;

  switch (code & 0xf00) {
    case PRESS_TOOLBAR: dia_invert_button(dia, i); break;
    case PRESS_HARD:    dia_invert_hard_button(dia, i); break;
    case PRESS_UPDOWN:  dia_invert_updown_button(dia, i); break;
  }
}

static void dia_press(dia_t *dia, int code) {
  if (dia->pressed != -1) dia_invert_pressed(dia, dia->pressed);
  dia_invert_pressed(dia, code);
  dia->pressed = code;
}

static void dia_release(dia_t *dia) {
  if (dia->pressed != -1) {
    dia_invert_pressed(dia, dia->pressed);
    dia->pressed = -1;
  }
}

dia_t *dia_init(window_provider_t *wp, window_t *w, int encoding, int depth, int dbl, int trim) {
  dia_t *dia = NULL;
  RGBColorType fg, bg;

  debug(DEBUG_INFO, "DIA", "init DIA");

  if ((dia = xcalloc(1, sizeof(dia_t))) != NULL) {
    dia->wp = wp;
    dia->w = w;
    dia->pressed = -1;
    dia->dbl = dbl;
    dia->width = DIA_WIDTH;
    dia->height = DIA_HEIGHT;
    dia->graffiti_height = DIA_GHEIGHT;
    dia->alpha_width = ALPHA_WIDTH;
    dia->alpha_height = ALPHA_HEIGHT;
    dia->button_height = BUTTONS_HEIGHT / 2;
    if (dbl) {
      dia->width *= 2;
      dia->height *= 2;
      dia->graffiti_height *= 2;
      dia->alpha_width *= 2;
      dia->alpha_height *= 2;
      dia->button_height *= 2;
      dia->button_width = 56; // room for 50 pixel wide Palm app icons
      dia->button_width = 52;
      dia->dock_left = (dia->width - 4 * dia->button_width - UPDOWN_WIDTH) / 2;
      dia->icon_width = 29;  // 11*29 + 1 = 320
    } else {
      dia->button_width = 22;
      dia->dock_left = 22;
      dia->icon_width = 14;  // 11*14 + 1 = 155
    }

    // trim: rows taken out of the button row (the blank rows above and below
    // the dock), so the whole screen scales exactly on the host display
    dia->trim = trim;
    dia->height -= trim;
    dia->graffiti_height -= trim;
    dia->button_height -= trim;

    dia_color(&fg, &bg);
    dia->surface = surface_create(dia->width, dia->graffiti_height, encoding);
    dia->fg = surface_color_rgb(encoding, dia->surface->palette, dia->surface->npalette, fg.r, fg.g, fg.b, 0xff);
    dia->bg = surface_color_rgb(encoding, dia->surface->palette, dia->surface->npalette, bg.r, bg.g, bg.b, 0xff);
    surface_rectangle(dia->surface, 0, 0, dia->width - 1, dia->graffiti_height - 1, 1, dia->bg);

    dia->graffiti = wp->create_texture(w, dia->width, dia->graffiti_height);
    dia->taskbar_height = dia->graffiti_height - dia->alpha_height;
    dia->graffiti_alpha = -1;
    dia->trigger = 1;
    dia->state = 1;
    dia->sel = -1;
    dia->mode = DIA_MODE_GRAF;
    dia->graffiti_dirty = 1;
    dia->xmin = dia->width;
    dia->ymin = dia->height;
    dia->xmax = dia->ymax = 0;
    dia->stroke_dirty = 0;
    dia->first = 1;
  }

  return dia;
}

static void dia_draw_bmp(UInt16 resID, Coord x, Coord y) {
  MemHandle h;
  BitmapType *bmp;

  if ((h = DmGetResource(bitmapRsc, resID)) != NULL) {
    if ((bmp = MemHandleLock(h)) != NULL) {
      WinPaintBitmap(bmp, x, y);
      MemHandleUnlock(h);
    }
    DmReleaseResource(h);
  }
}

// A filled triangle pointing left (0), right (1), up (2) or down (3),
// centered at (cx,cy), drawn with the foreground color.
static void dia_triangle(int cx, int cy, int s, int dir) {
  int k;

  for (k = 0; k <= s / 2; k++) {
    switch (dir) {
      case 0: WinDrawLine(cx - s / 4 + k, cy - k, cx - s / 4 + k, cy + k); break;
      case 1: WinDrawLine(cx + s / 4 - k, cy - k, cx + s / 4 - k, cy + k); break;
      case 2: WinDrawLine(cx - k, cy - s / 4 + k, cx + k, cy - s / 4 + k); break;
      case 3: WinDrawLine(cx - k, cy + s / 4 - k, cx + k, cy + s / 4 - k); break;
    }
  }
}

// Line icons drawn at the input area's own resolution with 2 pixel strokes
// (3 pixels on the Kompakt's 1.5x screen), in the light foreground color:
// mono mode shows them dark on white. The dock uses them for an app whose
// Palm icon can't be read, and the fold arrow uses one.

static void pen_rect(int x, int y, int w, int h) {
  RectangleType r;
  RctSetRectangle(&r, x, y, w, h);
  WinDrawRectangle(&r, 0);
}

// 2 pixel outline of a rectangle
static void pen_frame(int x, int y, int w, int h) {
  pen_rect(x, y, w, 2);
  pen_rect(x, y + h - 2, w, 2);
  pen_rect(x, y, 2, h);
  pen_rect(x + w - 2, y, 2, h);
}

// 2 pixel line
static void pen_line(int x0, int y0, int x1, int y1) {
  int dx = x1 > x0 ? x1 - x0 : x0 - x1;
  int dy = y1 > y0 ? y1 - y0 : y0 - y1;
  WinDrawLine(x0, y0, x1, y1);
  if (dx >= dy) WinDrawLine(x0, y0 + 1, x1, y1 + 1);
  else WinDrawLine(x0 + 1, y0, x1 + 1, y1);
  if (dx && dy && dx < 2 * dy && dy < 2 * dx) {
    // a diagonal is thinner across: as thick as the straight strokes
    if (dx >= dy) WinDrawLine(x0 + 1, y0, x1 + 1, y1);
    else WinDrawLine(x0, y0 + 1, x1, y1 + 1);
    WinDrawLine(x0 + 1, y0 + 1, x1 + 1, y1 + 1);
  }
}

// ring of radius r and thickness t; part: 0 whole, 1 upper half only
static void pen_ring(int cx, int cy, int r, int t, int part) {
  int x, y, d2;
  for (y = -r; y <= r; y++) {
    if (part == 1 && y > 0) break;
    for (x = -r; x <= r; x++) {
      d2 = x * x + y * y;
      if (d2 <= r * r + r && d2 >= (r - t) * (r - t) - (r - t)) WinDrawPixel(cx + x, cy + y);
    }
  }
}

// Icons fit a 28x28 box at (ox,oy)
static void icon_datebook(int ox, int oy) {
  int r, c;
  pen_frame(ox + 2, oy + 4, 24, 22);
  pen_rect(ox + 2, oy + 4, 24, 6);
  pen_rect(ox + 7, oy + 1, 2, 5);
  pen_rect(ox + 19, oy + 1, 2, 5);
  for (r = 0; r < 2; r++) {
    for (c = 0; c < 3; c++) {
      pen_rect(ox + 7 + c * 6, oy + 13 + r * 6, 3, 3);
    }
  }
}

static void icon_address(int ox, int oy) {
  pen_frame(ox + 1, oy + 4, 26, 21);
  pen_ring(ox + 10, oy + 11, 4, 2, 0);
  pen_ring(ox + 10, oy + 22, 6, 2, 1);
  pen_rect(ox + 18, oy + 10, 6, 2);
  pen_rect(ox + 18, oy + 15, 6, 2);
}

static void icon_todo(int ox, int oy) {
  int k;
  for (k = 0; k < 3; k++) {
    pen_frame(ox + 2, oy + 2 + k * 9, 7, 7);
    pen_rect(ox + 12, oy + 5 + k * 9, 14, 2);
  }
}

static void icon_memo(int ox, int oy) {
  pen_frame(ox + 4, oy + 1, 20, 26);
  pen_rect(ox + 8, oy + 7, 12, 2);
  pen_rect(ox + 8, oy + 12, 12, 2);
  pen_rect(ox + 8, oy + 17, 12, 2);
  pen_rect(ox + 8, oy + 22, 7, 2);
}

// the input area fold arrow: up to open, down to fold
static void icon_fold(int cx, int cy, int down) {
  pen_rect(cx - 1, cy - 9, 2, 19);
  if (down) {
    pen_line(cx - 8, cy + 1, cx - 1, cy + 8);
    pen_line(cx, cy + 8, cx + 7, cy + 1);
  } else {
    pen_line(cx - 8, cy - 1, cx - 1, cy - 8);
    pen_line(cx, cy - 8, cx + 7, cy - 1);
  }
}

// A ring with a gap at the top, ending in an arrowhead at the gap that
// points the way it turns: left for rotate left (counterclockwise), right
// for rotate right. Radius r.
static void dia_rotate_glyph(int cx, int cy, int r, int ccw) {
  int a, t, x, y, end;
  double rad;

  // the ring leaves 75..105 degrees (the top) open
  for (a = 105; a <= 435; a += 2) {
    rad = a * 3.14159265 / 180.0;
    for (t = 0; t < 2 + r / 8; t++) {
      x = cx + (int)((r - t) * cos(rad));
      y = cy - (int)((r - t) * sin(rad));
      WinDrawPixel(x, y);
    }
  }
  // counterclockwise the ring ends at its top right end (75 degrees) going
  // left; clockwise it ends at its top left end (105 degrees) going right
  end = ccw ? 75 : 105;
  rad = end * 3.14159265 / 180.0;
  x = cx + (int)((r - r / 16) * cos(rad));
  y = cy - (int)((r - r / 16) * sin(rad));
  dia_triangle(x, y, r, ccw ? 0 : 1);
}

// Draws a Lucide glyph mask (dia_glyphs.h) centered at (cx,cy), blending
// from the taskbar color to white by coverage: mono mode shows it dark on
// white with smooth edges. Double density only; returns false otherwise.
static Boolean dia_draw_mask(int glyph, int cx, int cy) {
  RGBColorType c;
  const uint8_t *d;
  int x, y, w, h, x0, y0, level, a;

  if (glyph <= 0 || glyph >= (int)(sizeof(dia_glyphs) / sizeof(dia_glyphs[0]))) return false;
  if (WinGetCoordinateSystem() != kCoordinatesDouble) return false;
  w = dia_glyphs[glyph].width;
  h = dia_glyphs[glyph].height;
  d = dia_glyphs[glyph].data;
  x0 = cx - w / 2;
  y0 = cy - h / 2;

  // 16 coverage levels, one color each
  for (level = 1; level < 16; level++) {
    c.r = c.g = c.b = 49 + ((255 - 49) * level) / 15;
    WinSetForeColorRGB(&c, NULL);
    for (y = 0; y < h; y++) {
      for (x = 0; x < w; x++) {
        a = d[y * w + x];
        if (((a * 15 + 127) / 255) == level) WinDrawPixel(x0 + x, y0 + y);
      }
    }
  }

  return true;
}

// Draws one dock glyph centered at (cx,cy), size s, in the foreground color.
static void dia_draw_glyph(int glyph, int cx, int cy, int s) {
  RectangleType r;
  int k;

  switch (glyph) {
    case GLYPH_LEFT:  dia_triangle(cx, cy, s, 0); break;
    case GLYPH_RIGHT: dia_triangle(cx, cy, s, 1); break;
    case GLYPH_UP:    dia_triangle(cx, cy, s, 2); break;
    case GLYPH_DOWN:  dia_triangle(cx, cy, s, 3); break;
    case GLYPH_ROTATE_LEFT:  dia_rotate_glyph(cx, cy, s / 2, 1); break;
    case GLYPH_ROTATE_RIGHT: dia_rotate_glyph(cx, cy, s / 2, 0); break;
    case GLYPH_PAUSE:
      k = s / 5 > 2 ? s / 5 : 2;
      RctSetRectangle(&r, cx - s / 4 - k / 2, cy - s / 3, k, (2 * s) / 3);
      WinDrawRectangle(&r, 0);
      RctSetRectangle(&r, cx + s / 4 - k / 2, cy - s / 3, k, (2 * s) / 3);
      WinDrawRectangle(&r, 0);
      break;
    case GLYPH_DROP:
      // a down arrow onto a bar
      dia_triangle(cx, cy - s / 8, s, 3);
      k = s / 8 > 2 ? s / 8 : 2;
      RctSetRectangle(&r, cx - s / 2, cy + s / 4, s, k);
      WinDrawRectangle(&r, 0);
      break;
  }
}

// Paints the large Palm icon (tAIB 1000) of the app hard button b (0-3)
// launches, centered in rect, the way the taskbar draws: light on dark, so
// the icon is drawn on white and inverted. Returns false when the app or
// its icon can't be found.
static Boolean dia_app_icon(dia_t *dia, int b, RectangleType *rect) {
  static const UInt16 prefs[4] = { prefHard1CharAppCreator, prefHard2CharAppCreator, prefHard3CharAppCreator, prefHard4CharAppCreator };
  DmSearchStateType state;
  RGBColorType white;
  DmOpenRef dbRef;
  BitmapType *bmp;
  MemHandle h;
  LocalID dbID;
  UInt32 creator;
  UInt16 cardNo;
  Coord w, hh;
  Boolean r = false;

  if (!dia->dbl) return false;
  if ((creator = PrefGetPreference(prefs[b])) == 0) return false;
  if (DmGetNextDatabaseByTypeCreator(true, &state, sysFileTApplication, creator, true, &cardNo, &dbID) != errNone) return false;
  if ((dbRef = DmOpenDatabase(cardNo, dbID, dmModeReadOnly)) == NULL) return false;

  if ((h = DmGet1Resource(iconType, 1000)) != NULL) {
    if ((bmp = MemHandleLock(h)) != NULL) {
      BmpGetDimensions(bmp, &w, &hh, NULL);
      // dimensions are in standard coordinates, drawing is in double ones
      w *= 2;
      hh *= 2;
      WinPushDrawState();
      white.r = white.g = white.b = 255;
      WinSetBackColorRGB(&white, NULL);
      WinEraseRectangle(rect, 0);
      WinPaintBitmap(bmp, rect->topLeft.x + (rect->extent.x - w) / 2, rect->topLeft.y + (rect->extent.y - hh) / 2);
      WinInvertRectangle(rect, 0);
      WinPopDrawState();
      MemHandleUnlock(h);
      r = true;
    }
    DmReleaseResource(h);
  }
  DmCloseDatabase(dbRef);

  return r;
}

// A subtle outline around a dock button so its touch area shows, in the
// style of MMD's outlined buttons but light: a 1 pixel mid grey rounded
// rectangle (radius 6) inset 2 pixels in the cell. With split set, a dashed
// line (2 on, 2 off, like MMD's dividers) separates the top and bottom
// halves (the up/down button). Double density only.
static void dia_cell_border(RectangleType *cell, Boolean split) {
  RGBColorType c;
  int x0, y0, x1, y1, r, k, x;
  static const int8_t arc[6] = { 6, 4, 3, 2, 1, 1 }; // corner inset by row

  if (WinGetCoordinateSystem() != kCoordinatesDouble) return;

  // light on the taskbar color: mono mode shows it mid grey on white
  c.r = c.g = c.b = 49 + ((255 - 49) * 9) / 20;
  WinSetForeColorRGB(&c, NULL);

  x0 = cell->topLeft.x + 2;
  y0 = cell->topLeft.y + 2;
  x1 = cell->topLeft.x + cell->extent.x - 3;
  y1 = cell->topLeft.y + cell->extent.y - 3;
  r = 6;

  WinDrawLine(x0 + r, y0, x1 - r, y0);
  WinDrawLine(x0 + r, y1, x1 - r, y1);
  WinDrawLine(x0, y0 + r, x0, y1 - r);
  WinDrawLine(x1, y0 + r, x1, y1 - r);
  for (k = 0; k < r; k++) {
    WinDrawPixel(x0 + arc[k], y0 + k);
    WinDrawPixel(x1 - arc[k], y0 + k);
    WinDrawPixel(x0 + arc[k], y1 - k);
    WinDrawPixel(x1 - arc[k], y1 - k);
    WinDrawPixel(x0 + k, y0 + arc[k]);
    WinDrawPixel(x1 - k, y0 + arc[k]);
    WinDrawPixel(x0 + k, y1 - arc[k]);
    WinDrawPixel(x1 - k, y1 - arc[k]);
  }

  if (split) {
    k = cell->topLeft.y + cell->extent.y / 2;
    for (x = x0 + 8; x <= x1 - 8; x += 4) {
      WinDrawLine(x, k, x + 1, k);
    }
  }
}

// Draws the dock row. A known game (dia_set_game_glyphs) gets its own
// controls drawn on the buttons. Otherwise a hard button the app in front
// reads itself (KeySetMask) shows an arrow instead of the app it would
// launch: left for buttons 1 and 2, right for 3 and 4, as Palm games
// usually use them; the up/down button always shows its arrows (its grey
// rocker vanishes in mono mode). Light shapes on the dark taskbar color
// come out black on white in mono mode.
static void dia_draw_dock(dia_t *dia) {
  RGBColorType fg, bg;
  RectangleType rect, row;
  WinHandle old;
  UInt16 prev;
  int i, y0, h, bw, s, b, glyph, up, down, ox, oy, cx;
  (void)bw;

  if (dia->wh == NULL) return;

  prev = WinSetCoordinateSystem(dia->dbl ? kCoordinatesDouble : kCoordinatesStandard);
  old = WinSetDrawWindow(dia->wh);
  WinPushDrawState();
  dia_color(&fg, &bg);
  WinSetForeColorRGB(&fg, NULL);
  WinSetBackColorRGB(&bg, NULL);

  bw = dia->button_width;
  h = dia->button_height;
  y0 = dia->alpha_height + dia->taskbar_height - h;

  // the whole row: the cells don't cover the taskbar bitmap's own buttons
  if (dia->dbl) {
    RctSetRectangle(&row, 0, y0, dia->width, h);
    WinEraseRectangle(&row, 0);
  }

  for (i = ICON_HARD1; i <= ICON_HARD4; i++) {
    dock_cell(dia, i, &cx, &bw);
    RctSetRectangle(&rect, cx, y0, bw, h);
    if (i == ICON_UPDOWN) {
      up = dia->game_glyphs[GAME_UP] ? dia->game_glyphs[GAME_UP] : GLYPH_UP;
      down = dia->game_glyphs[GAME_DOWN] ? dia->game_glyphs[GAME_DOWN] : GLYPH_DOWN;
      WinEraseRectangle(&rect, 0);
      s = h / 4;
      if (!dia_draw_mask(up, cx + bw / 2, y0 + h / 4) || !dia_draw_mask(down, cx + bw / 2, y0 + (3 * h) / 4)) {
        WinEraseRectangle(&rect, 0);
        dia_draw_glyph(up, cx + bw / 2, y0 + h / 2 - s / 2 - 2, s + 4);
        dia_draw_glyph(down, cx + bw / 2, y0 + h / 2 + s / 2 + 2, s + 4);
      }
      dia_cell_border(&rect, true);
      continue;
    }
    b = i < ICON_UPDOWN ? i - ICON_HARD1 : i - ICON_HARD1 - 1; // hard button 0-3
    glyph = dia->game_glyphs[b < 2 ? GAME_HARD1 + b : GAME_HARD3 + b - 2];
    if (!glyph && (dia->game_buttons & (1 << b))) glyph = b < 2 ? GLYPH_LEFT : GLYPH_RIGHT;
    WinEraseRectangle(&rect, 0);
    if (glyph) {
      // Lucide glyphs at double density; at standard density cells are 22
      // wide and get the drawn shapes
      if (!dia_draw_mask(glyph, cx + bw / 2, y0 + h / 2)) {
        dia_draw_glyph(glyph, cx + bw / 2, y0 + h / 2, (bw < h ? bw : h) - 4);
      }
    } else if (dia_app_icon(dia, b, &rect)) {
      // the Palm icon of the app the button launches
    } else if (dia->dbl) {
      // the app the button launches by default, until its icon can be read
      ox = cx + (bw - 28) / 2;
      oy = y0 + (h - 28) / 2;
      switch (b) {
        case 0: icon_datebook(ox, oy); break;
        case 1: icon_address(ox, oy); break;
        case 2: icon_todo(ox, oy); break;
        case 3: icon_memo(ox, oy); break;
      }
    } else {
      // the button as the taskbar bitmap draws it
      WinSetClip(&rect);
      dia_draw_bmp(32501, 0, dia->trim ? dia->alpha_height - dia->trim / 2 : dia->alpha_height);
      WinResetClip();
    }
    dia_cell_border(&rect, false);
  }

  WinPopDrawState();
  WinSetDrawWindow(old);
  WinSetCoordinateSystem(prev);

  RctSetRectangle(&row, 0, y0, dia->width, h);
  update_area(dia, &row, dia->height - dia->graffiti_height);
}

void dia_set_game_glyphs(dia_t *dia, const uint8_t *glyphs) {
  static const uint8_t none[GAME_NUM] = { 0 };
  int i, changed = 0;

  if (dia == NULL) return;
  if (glyphs == NULL) glyphs = none;
  for (i = 0; i < GAME_NUM; i++) {
    if (dia->game_glyphs[i] != glyphs[i]) {
      dia->game_glyphs[i] = glyphs[i];
      changed = 1;
    }
  }
  if (changed) {
    if (dia->pressed != -1) dia_release(dia);
    dia_draw_dock(dia);
  }
}

void dia_set_game_buttons(dia_t *dia, int mask) {
  if (dia && mask != dia->game_buttons) {
    debug(DEBUG_INFO, "DIA", "game buttons 0x%X", mask);
    dia->game_buttons = mask;
    if (dia->pressed != -1) dia_release(dia);
    dia_draw_dock(dia);
  }
}

void dia_set_wh(dia_t *dia, int mode, WinHandle wh, RectangleType *bounds) {
  RectangleType clip;
  WinHandle old;
  UInt16 prev;
  Err err;

  switch (mode) {
    case DIA_MODE_LOWER:
      dia->lower_wh = wh;
      xmemcpy(dia->bounds_lower, bounds, sizeof(RectangleType)*256);
      break;
    case DIA_MODE_UPPER:
      dia->upper_wh = wh;
      xmemcpy(dia->bounds_upper, bounds, sizeof(RectangleType)*256);
      break;
    case DIA_MODE_NUMBER:
      dia->number_wh = wh;
      xmemcpy(dia->bounds_number, bounds, sizeof(RectangleType)*256);
      break;
  }

  prev = WinSetCoordinateSystem(dia->dbl ? kCoordinatesDouble : kCoordinatesStandard);
  if (dia->wh == NULL) {
    if ((dia->wh = WinCreateOffscreenWindow(dia->width, dia->graffiti_height, nativeFormat, &err)) != NULL) {
      old = WinSetDrawWindow(dia->wh);
      if (dia->trim) {
        // toolbar row as is, then the dock trim/2 rows higher: this drops
        // blank rows between the toolbar and the dock and below the dock
        RctSetRectangle(&clip, 0, 0, dia->width, dia->alpha_height + dia->taskbar_height - dia->button_height);
        WinSetClip(&clip);
        dia_draw_bmp(32501, 0, dia->alpha_height);
        RctSetRectangle(&clip, 0, dia->alpha_height + dia->taskbar_height - dia->button_height, dia->width, dia->button_height);
        WinSetClip(&clip);
        dia_draw_bmp(32501, 0, dia->alpha_height - dia->trim / 2);
        WinResetClip();
      } else {
        dia_draw_bmp(32501, 0, dia->alpha_height);
      }
      WinSetDrawWindow(old);
      WinSetCoordinateSystem(prev);
      dia_draw_dock(dia);
      prev = WinSetCoordinateSystem(dia->dbl ? kCoordinatesDouble : kCoordinatesStandard);
    }
  }

  if (dia->graffiti_wh == NULL) {
    if ((dia->graffiti_wh = WinCreateOffscreenWindow(dia->width, dia->graffiti_height - dia->taskbar_height, nativeFormat, &err)) != NULL) {
      old = WinSetDrawWindow(dia->graffiti_wh);
      dia_draw_bmp(32500, 0, 0);
      WinSetDrawWindow(old);
    }
  }
  WinSetCoordinateSystem(prev);
}

void dia_color(RGBColorType *fg, RGBColorType *bg) {
  fg->r = 255;
  fg->g = 255;
  fg->b = 255;
  bg->r = 49;
  bg->g = 48;
  bg->b = 49;
}

static void draw_symbol(dia_t *dia, int cond, int s, int i) {
  WinHandle prev;
  RGBColorType fg, bg;
  RectangleType rect;
  uint16_t fw, fh;
  uint8_t *raw;
  int x, y;

  prev = WinSetDrawWindow(dia->wh);
  WinPushDrawState();
  dia_color(&fg, &bg);
  WinSetTextColorRGB(&fg, NULL);
  WinSetBackColorRGB(&bg, NULL);
  if (dia->dbl) WinSetCoordinateSystem(kCoordinatesDouble);
  FntSetFont(symbolFont);
  fw = FntCharWidth(GRAFFITI_CAPS);
  fh = FntCharHeight();
  x = i * dia->icon_width + (dia->icon_width - fw) / 2;
  y = dia->alpha_height + (dia->taskbar_height - dia->button_height - fh) / 2;
  RctSetRectangle(&rect, x, y, fw, fh);
  WinEraseRectangle(&rect, 0);
  if (cond) {
    WinPaintChar(s, x, y);
  }
  WinPopDrawState();
  WinSetDrawWindow(prev);

  BmpDrawSurface(WinGetBitmap(dia->wh), x, y, fw, fh, dia->surface, x, y, true, false);

  raw = dia_buffer(dia, x, y, fw, fh);
  dia->wp->update_texture_rect(dia->w, dia->graffiti, raw, x, y, fw, fh);
  dia->wp->draw_texture_rect(dia->w, dia->graffiti, x, y, fw, fh, x, dia->height - dia->graffiti_height + y);
}

static void draw_graffiti_state(dia_t *dia) {
  draw_symbol(dia, dia->graffiti_state, dia->graffiti_state, ICON_SHIFT);
}

static void draw_trigger(dia_t *dia) {
  RGBColorType fg, bg;
  RectangleType rect;
  WinHandle old;
  UInt16 prev;
  int th;

  if (!dia->dbl) {
    draw_symbol(dia, dia->trigger, dia->state ? TRIGGER_DOWN : TRIGGER_UP, ICON_UP_DOWN);
    return;
  }

  // a 2 pixel line arrow, like the other toolbar icons
  th = dia->taskbar_height - dia->button_height;
  prev = WinSetCoordinateSystem(kCoordinatesDouble);
  old = WinSetDrawWindow(dia->wh);
  WinPushDrawState();
  dia_color(&fg, &bg);
  WinSetForeColorRGB(&fg, NULL);
  WinSetBackColorRGB(&bg, NULL);
  RctSetRectangle(&rect, ICON_UP_DOWN * dia->icon_width, dia->alpha_height, dia->width - ICON_UP_DOWN * dia->icon_width, th);
  WinEraseRectangle(&rect, 0);
  if (dia->trigger) {
    icon_fold(ICON_UP_DOWN * dia->icon_width + dia->icon_width / 2, dia->alpha_height + th / 2, dia->state);
  }
  WinPopDrawState();
  WinSetDrawWindow(old);
  WinSetCoordinateSystem(prev);
  update_area(dia, &rect, dia->height - dia->graffiti_height);
}

static void dia_set_mode(dia_t *dia, int mode) {
  switch (mode) {
    case DIA_MODE_GRAF:
      dia->bounds = NULL;
      break;
    case DIA_MODE_LOWER:
      dia->bounds = dia->bounds_lower;
      break;
    case DIA_MODE_UPPER:
      dia->bounds = dia->bounds_upper;
      break;
    case DIA_MODE_NUMBER:
      dia->bounds = dia->bounds_number;
      break;
  }

  dia->mode = mode;
  dia->graffiti_dirty = 1;
  dia->first = 1;
}

void dia_set_graffiti_state(dia_t *dia, uint16_t state) {
  dia->graffiti_state = state;
  dia->graffiti_dirty = 1;
}

// Puts the input area on the screen again, for renderers that do not keep
// the previous frame. The texture is current, so the area is not rebuilt
// from its bitmaps: that would also erase a Graffiti stroke being drawn.
// Its symbols are in the texture too and are not drawn again: drawing them
// on every frame changed the Window Manager state while an app was drawing
// and garbled its screen (Rally 1000's board came out black).
void dia_refresh(dia_t *dia) {
  dia->redraw = 1;
}

int dia_update(dia_t *dia) {
  uint64_t now;
  uint8_t *raw;
  UInt16 prev;
  WinHandle old;
  BitmapType *bmp;
  int r = 0;

  now = sys_get_clock();

  if (dia->graffiti_drawn && (now - dia->graffiti_t0) > 500000) {
    dia->graffiti_drawn = 0;
    dia->first = 1;
  }

  if (dia->first) {
    dia->stroke_dirty = 0;

    switch (dia->mode) {
      case DIA_MODE_GRAF:
        bmp = WinGetBitmap(dia->graffiti_wh);
        break;
      case DIA_MODE_LOWER:
        bmp = WinGetBitmap(dia->lower_wh);
        break;
      case DIA_MODE_UPPER:
        bmp = WinGetBitmap(dia->upper_wh);
        break;
      case DIA_MODE_NUMBER:
        bmp = WinGetBitmap(dia->number_wh);
        break;
      default:
        bmp = NULL;
        break;
    }

    if (bmp) {
      prev = WinSetCoordinateSystem(dia->dbl ? kCoordinatesDouble : kCoordinatesStandard);
      old = WinSetDrawWindow(dia->wh);
      WinPaintBitmap(bmp, 0, 0);
      WinSetDrawWindow(old);
      WinSetCoordinateSystem(prev);
    }

    draw_graffiti_state(dia);
    draw_trigger(dia);

    BmpDrawSurface(WinGetBitmap(dia->wh), 0, 0, dia->width, dia->graffiti_height, dia->surface, 0, 0, true, false);

    raw = dia_buffer(dia, 0, 0, dia->width, dia->graffiti_height);
    dia->wp->update_texture(dia->w, dia->graffiti, raw);
    if (dia->state) {
      // show whole DIA
      dia->wp->draw_texture(dia->w, dia->graffiti, 0, dia->height - dia->graffiti_height);
    } else {
      // show only taskbar
      dia->wp->draw_texture_rect(dia->w, dia->graffiti, 0, dia->graffiti_height - dia->taskbar_height, dia->width, dia->taskbar_height, 0, dia->height - dia->taskbar_height);
    }
    dia->first = 0;
    dia->redraw = 0;
    r = 1;

  } else if (dia->redraw) {
    if (dia->state) {
      dia->wp->draw_texture(dia->w, dia->graffiti, 0, dia->height - dia->graffiti_height);
    } else {
      dia->wp->draw_texture_rect(dia->w, dia->graffiti, 0, dia->graffiti_height - dia->taskbar_height, dia->width, dia->taskbar_height, 0, dia->height - dia->taskbar_height);
    }
    dia->redraw = 0;
    r = 1;
  }

  if (dia->stroke_dirty) {
    if (dia->xmax > dia->xmin && dia->ymax > dia->ymin) {
      raw = dia_buffer(dia, dia->xmin, dia->ymin, dia->xmax-dia->xmin+1, dia->ymax-dia->ymin+1);
      dia->wp->update_texture_rect(dia->w, dia->graffiti, raw, dia->xmin, dia->ymin, dia->xmax-dia->xmin+1, dia->ymax-dia->ymin+1);
      dia->wp->draw_texture_rect(dia->w, dia->graffiti, dia->xmin, dia->ymin, dia->xmax-dia->xmin+1, dia->ymax-dia->ymin+1, 0 + dia->xmin, dia->height - dia->graffiti_height + dia->ymin);
      dia->xmin = dia->width;
      dia->ymin = dia->height;
      dia->xmax = dia->ymax = 0;
      r = 1;
    }
    dia->stroke_dirty = 0;
  }

  if (dia->graffiti_dirty) {
    draw_graffiti_state(dia);
    draw_trigger(dia);
    dia->graffiti_dirty = 0;
    r = 1;
  }

  return r;
}

int dia_finish(dia_t *dia) {
  int r = -1;

  if (dia) {
    debug(DEBUG_INFO, "DIA", "finish DIA");
    if (dia->graffiti) dia->wp->destroy_texture(dia->w, dia->graffiti);
    if (dia->surface) surface_destroy(dia->surface);
    if (dia->msurface) surface_destroy(dia->msurface);

    if (dia->lower_wh) WinDeleteWindow(dia->lower_wh, false);
    if (dia->upper_wh) WinDeleteWindow(dia->upper_wh, false);
    if (dia->number_wh) WinDeleteWindow(dia->number_wh, false);
    if (dia->graffiti_wh) WinDeleteWindow(dia->graffiti_wh, false);
    if (dia->wh) WinDeleteWindow(dia->wh, false);

    xfree(dia);
    r = 0;
  }

  return r;
}

int dia_clicked(dia_t *dia, int current_task, int x, int y, int down) {
  uint32_t aux;
  int i, c, glyph, r = -1;

  if (!down && dia->pressed != -1) {
    // the pen was lifted: the pressed button is drawn normal again
    dia_release(dia);
    r = 0;
  }

  if (y >= (dia->height - dia->button_height) && y < dia->height && dock_cell_at(dia, x) != -1) {
    // hard button area
    i = dock_cell_at(dia, x);

    if (down) {
      switch (i) {
        case ICON_HARD1:
        case ICON_HARD2:
        case ICON_HARD3:
        case ICON_HARD4:
          dia_press(dia, PRESS_HARD + i);
          break;
        case ICON_UPDOWN:
          dia_press(dia, PRESS_UPDOWN + (y < dia->height - dia->button_height / 2 ? 0 : 1));
          break;
      }
    }

    if (down) {
      switch (i) {
        case ICON_HARD1:
          pumpkin_forward_msg(current_task, MSG_KEYDOWN, WINDOW_KEY_F1, 0, 0);
          pumpkin_set_key(WINDOW_KEY_F1);
          break;
        case ICON_HARD2:
          pumpkin_forward_msg(current_task, MSG_KEYDOWN, WINDOW_KEY_F2, 0, 0);
          pumpkin_set_key(WINDOW_KEY_F2);
          break;
        case ICON_UPDOWN:
          if (y < dia->height - dia->button_height / 2) {
            pumpkin_forward_msg(current_task, MSG_KEYDOWN, WINDOW_KEY_UP, 0, 0);
            pumpkin_set_key(WINDOW_KEY_UP);
          } else {
            pumpkin_forward_msg(current_task, MSG_KEYDOWN, WINDOW_KEY_DOWN, 0, 0);
            pumpkin_set_key(WINDOW_KEY_DOWN);
          }
          break;
        case ICON_HARD3:
          pumpkin_forward_msg(current_task, MSG_KEYDOWN, WINDOW_KEY_F3, 0, 0);
          pumpkin_set_key(WINDOW_KEY_F3);
          break;
        case ICON_HARD4:
          pumpkin_forward_msg(current_task, MSG_KEYDOWN, WINDOW_KEY_F4, 0, 0);
          pumpkin_set_key(WINDOW_KEY_F4);
          break;
      }
    } else {
      if (dia->sel != -1) {
        dia_invert_key(dia, dia->sel);
        dia->sel = -1;
      }

      switch (i) {
        case ICON_HARD1:
          pumpkin_forward_msg(current_task, MSG_KEYUP, WINDOW_KEY_F1, 0, 0);
          pumpkin_reset_key(WINDOW_KEY_F1);
          break;
        case ICON_HARD2:
          pumpkin_forward_msg(current_task, MSG_KEYUP, WINDOW_KEY_F2, 0, 0);
          pumpkin_reset_key(WINDOW_KEY_F2);
          break;
        case ICON_UPDOWN:
          if (y < dia->height - dia->button_height / 2) {
            pumpkin_forward_msg(current_task, MSG_KEYUP, WINDOW_KEY_UP, 0, 0);
            pumpkin_reset_key(WINDOW_KEY_UP);
          } else {
            pumpkin_forward_msg(current_task, MSG_KEYUP, WINDOW_KEY_DOWN, 0, 0);
            pumpkin_reset_key(WINDOW_KEY_DOWN);
          }
          break;
        case ICON_HARD3:
          pumpkin_forward_msg(current_task, MSG_KEYUP, WINDOW_KEY_F3, 0, 0);
          pumpkin_reset_key(WINDOW_KEY_F3);
          break;
        case ICON_HARD4:
          pumpkin_forward_msg(current_task, MSG_KEYUP, WINDOW_KEY_F4, 0, 0);
          pumpkin_reset_key(WINDOW_KEY_F4);
          break;
      }
    }
    r = 0;

  } else if (y >= (dia->height - dia->taskbar_height) && y < dia->height && x >= 0 && x < dia->width) {
    // taskbar area
    i = x / dia->icon_width;

    if (down) {
      switch (i) {
        case ICON_HOME:
        case ICON_MENU:
        case ICON_FIND:
        case ICON_KBD:
        case ICON_UP_DOWN:
          dia_press(dia, PRESS_TOOLBAR + i);
          break;
      }
    }

    if (down) {
      switch (i) {
        case ICON_HOME:
          if (current_task >= 0) {
            pumpkin_forward_msg(current_task, MSG_KEYUP, WINDOW_KEY_HOME, 0, 0);
          }
          break;
        case ICON_MENU:
          if (current_task >= 0) {
            pumpkin_forward_msg(current_task, MSG_KEYUP, WINDOW_KEY_F5, 0, 0);
          }
          break;
      }
    } else {
      if (dia->sel != -1) {
        dia_invert_key(dia, dia->sel);
        dia->sel = -1;
      }

      switch (i) {
        case ICON_HOME:
          if (current_task >= 0) {
            pumpkin_forward_msg(current_task, MSG_KEYDOWN, WINDOW_KEY_HOME, 0, 0);
          }
          break;
        case ICON_MENU:
          if (current_task >= 0) {
            pumpkin_forward_msg(current_task, MSG_KEYDOWN, WINDOW_KEY_F5, 0, 0);
          }
          break;
        case ICON_FIND:
          // not implemented
          //if (current_task >= 0) {
          //  pumpkin_forward_msg(current_task, MSG_KEY, WINDOW_KEY_F6, 0, 0);
          //}
          break;
        case ICON_KBD:
          if (dia->native_kbd && dia->wp->text_input) {
            // the host's keyboard (Android) instead of the Palm one
            dia->wp->text_input(dia->w, -1);
            break;
          }
          switch (dia->mode) {
            case DIA_MODE_GRAF:
              dia_set_mode(dia, (dia->graffiti_state == GRAFFITI_SHIFT || dia->graffiti_state == GRAFFITI_CAPS) ? DIA_MODE_UPPER : DIA_MODE_LOWER);
              break;
            case DIA_MODE_LOWER:
            case DIA_MODE_UPPER:
              dia_set_mode(dia, DIA_MODE_NUMBER);
              break;
            case DIA_MODE_NUMBER:
              dia_set_mode(dia, DIA_MODE_GRAF);
              break;
          }
          break;
        case ICON_UP_DOWN:
          if (dia->trigger) {
            pumpkin_dia_user_set_state(!dia->state);
          }
          break;
      }
    }
    r = 0;

  } else if (dia->state && y >= (dia->height - dia->graffiti_height) && y < (dia->height - dia->taskbar_height) && x >= 0 && x < dia->width) {

    if (dia->mode == DIA_MODE_GRAF) {
      // graffiti area

      if (down) {
        if (dia->graffiti_alpha == -1) {
          dia->graffiti_alpha = x < dia->alpha_width;
          grail_begin(x < dia->alpha_width);
        }
      } else {
        if (dia->sel != -1) {
          dia_invert_key(dia, dia->sel);
          dia->sel = -1;
        }
        if (dia->graffiti_alpha != -1) {
          glyph = grail_end(&aux);
          if (aux != dia->grail_state) {
            dia->grail_state = aux;
            if (dia->grail_state & GRAIL_CAPSLOCK) {
              if (dia->mode == DIA_MODE_LOWER) dia_set_mode(dia, DIA_MODE_UPPER);
              KbdGrfSetState(GRAFFITI_CAPS);
            } else if (dia->grail_state & GRAIL_CAPS) {
              if (dia->mode == DIA_MODE_LOWER) dia_set_mode(dia, DIA_MODE_UPPER);
              KbdGrfSetState(GRAFFITI_SHIFT);
            } else if (dia->grail_state & GRAIL_PUNCT) {
              KbdGrfSetState(GRAFFITI_PUNCT);
            } else {
              if (dia->mode == DIA_MODE_UPPER) dia_set_mode(dia, DIA_MODE_LOWER);
              KbdGrfSetState(0);
            }
          }
          if (glyph) {
            debug(DEBUG_TRACE, "DIA", "glyph '%c'", glyph);
            if (current_task >= 0) {
              pumpkin_forward_msg(current_task, MSG_KEY, glyph, 0, 0);
            }
          }
        }
      }
      r = 0;

    } else {
      // keyboard area
      y -= (dia->height - dia->graffiti_height);

      if (down) {
        for (i = 0; i < 256; i++) {
          if (dia->bounds[i].extent.x && RctPtInRectangle(x, y, &dia->bounds[i])) {
            dia_invert_key(dia, i);
            dia->sel = i;
            break;
          }
        }
      } else {
        if (dia->sel != -1) {
          dia_invert_key(dia, dia->sel);
        }

        for (i = 0; i < 256; i++) {
          if (dia->bounds[i].extent.x && RctPtInRectangle(x, y, &dia->bounds[i]) && i == dia->sel) {
            switch (i) {
              case CODE_CAPS:
                grail_reset();
                dia->grail_state = 0;
                KbdGrfSetState(dia->graffiti_state == GRAFFITI_CAPS ? 0 : GRAFFITI_CAPS);
                dia_set_mode(dia, dia->graffiti_state == GRAFFITI_CAPS ? DIA_MODE_UPPER : DIA_MODE_LOWER);
                break;
              case CODE_SHIFT:
                grail_reset();
                dia->grail_state = 0;
                KbdGrfSetState(dia->graffiti_state == GRAFFITI_SHIFT ? 0 : GRAFFITI_SHIFT);
                dia_set_mode(dia, dia->graffiti_state == GRAFFITI_SHIFT ? DIA_MODE_UPPER : DIA_MODE_LOWER);
                break;
              default:
                c = i;
                if (current_task >= 0) {
                  pumpkin_forward_msg(current_task, MSG_KEY, c, 0, 0);
                }
                if (dia->graffiti_state == GRAFFITI_SHIFT) {
                  KbdGrfSetState(0);
                  dia_set_mode(dia, DIA_MODE_LOWER);
                }
                break;
            }
            break;
          }
        }
        dia->sel = -1;
      }
      r = 0;
    }
  }

  if (!down) {
    dia->graffiti_alpha = -1;
  }

  return r;
}

int dia_set_trigger(dia_t *dia, int trigger) {
  int r = -1;

  if (dia) {
    if (dia->trigger != trigger) {
      dia->trigger = trigger;
      dia->graffiti_dirty = 1;
    }
    r = 0;
  }

  return r;
}

int dia_get_trigger(dia_t *dia) {
  return dia ? dia->trigger : -1;
}

int dia_set_state(dia_t *dia, int state) {
  uint8_t *raw;
  int r = -1;

  if (dia) {
    if (dia->state != state) {
      dia->state = state;
      if (dia->state == 0) {
        // erase DIA (minus taskbar) with white
        surface_rectangle(dia->surface, 0, 0, dia->width - 1, dia->graffiti_height - dia->taskbar_height - 1, 1, dia->bg);
        raw = dia_buffer(dia, 0, 0, dia->width, dia->graffiti_height - dia->taskbar_height);
        dia->wp->update_texture_rect(dia->w, dia->graffiti, raw, 0, 0, dia->width, dia->graffiti_height - dia->taskbar_height);
        dia->wp->draw_texture_rect(dia->w, dia->graffiti, 0, 0, dia->width, dia->graffiti_height - dia->taskbar_height, 0, dia->height - dia->graffiti_height);
      }
      debug(DEBUG_INFO, "DIA", "dia_set_state %d", state);
      dia->first = 1;
    }
    r = 0;
  }

  return r;
}

int dia_get_state(dia_t *dia) {
  return dia ? dia->state : -1;
}

int dia_get_main_dimension(dia_t *dia, int *width, int *height) {
  int r = -1;

  if (dia && width && height) {
    *width = dia->width;
    *height = dia->state ? dia->height - dia->graffiti_height : dia->height - dia->taskbar_height;
    r = 0;
  }

  return r;
}

int dia_get_graffiti_dimension(dia_t *dia, int *width, int *height) {
  int r = -1;

  if (dia && width && height) {
    *width = dia->width;
    *height = dia->graffiti_height - dia->taskbar_height;
    r = 0;
  }

  return r;
}

// The largest the main screen gets: with the input area folded.
int dia_get_max_main_dimension(dia_t *dia, int *width, int *height) {
  int r = -1;

  if (dia && width && height) {
    *width = dia->width;
    *height = dia->height - dia->taskbar_height;
    r = 0;
  }

  return r;
}

int dia_get_taskbar_dimension(dia_t *dia, int *width, int *height) {
  int r = -1;

  if (dia && width && height) {
    *width = dia->width;
    *height = dia->taskbar_height;
    r = 0;
  }

  return r;
}

int dia_stroke(dia_t *dia, int x, int y) {
  int r = 0;

  if (dia->graffiti_alpha != -1 &&
      y >= (dia->height - dia->graffiti_height) &&
      y <  (dia->height - dia->taskbar_height) && x < dia->width) {

    switch (dia->graffiti_alpha) {
      case 1:
        if (x < dia->alpha_width) {
          // alpha graffiti area
          grail_stroke(x, y - (dia->height - dia->graffiti_height));
        }
        break;
      case 0:
        if (x >= dia->alpha_width) {
          // numeric graffiti area
          grail_stroke(x - dia->alpha_width, y - (dia->height - dia->graffiti_height));
        }
        break;
    }
    r = 1;
  }

  return r;
}

void dia_draw_stroke(dia_t *dia, int x1, int y1, int x2, int y2, int alpha) {
  uint32_t c;
  int dx, rx, ry;

  dx = alpha ? 0 : dia->alpha_width;
  rx = x2 - x1;
  ry = y2 - y1;
  if (rx < 0) rx = -rx;
  if (ry < 0) ry = -ry;

  if (dia->mono) {
    // mono mode inverts the area: a light stroke shows up black
    c = surface_color_rgb(dia->surface->encoding, dia->surface->palette, dia->surface->npalette, 0xff, 0xff, 0xff, 0xff);
  } else {
    c = surface_color_rgb(dia->surface->encoding, dia->surface->palette, dia->surface->npalette, 0xff, 0x00, 0x00, 0xff);
  }
  surface_line(dia->surface, dx+x1, y1, dx+x2, y2, c);
  if (rx > ry) {
    surface_line(dia->surface, dx+x1, y1-1, dx+x2, y2-1, c);
    surface_line(dia->surface, dx+x1, y1+1, dx+x2, y2+1, c);
  } else {
    surface_line(dia->surface, dx+x1-1, y1, dx+x1-1, y1, c);
    surface_line(dia->surface, dx+x1+1, y1, dx+x1+1, y1, c);
  }
  if (dx+x1 < dia->xmin) dia->xmin = dx+x1;
  else if (dx+x1 > dia->xmax) dia->xmax = dx+x1;
  if (dx+x2 < dia->xmin) dia->xmin = dx+x2;
  else if (dx+x2 > dia->xmax) dia->xmax = dx+x2;
  if (y1 < dia->ymin) dia->ymin = y1;
  else if (y1 > dia->ymax) dia->ymax = y1;
  if (y2 < dia->ymin) dia->ymin = y2;
  else if (y2 > dia->ymax) dia->ymax = y2;

  dia->graffiti_t0 = sys_get_clock();
  dia->graffiti_drawn = 1;
  dia->stroke_dirty = 1;
}
