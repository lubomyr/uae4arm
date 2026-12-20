#include "sysconfig.h"
#include "sysdeps.h"
#include "config.h"
#include "uae.h"
#include "options.h"
#include "gui.h"
#include "memory-uae.h"
#include "newcpu.h"
#include "custom.h"
#include "xwin.h"
#include "drawing.h"
#include "inputdevice.h"
#include "onscreen_layout.h"
#include "savestate.h"
#include "picasso96.h"
#include "statusline.h"
#include "uaenative.h"

#include <png.h>
#include <SDL.h>
#include <SDL/SDL_image.h>
#if !defined(ANDROID) && !defined(LINUX_HOST)
#include <SDL/SDL_gfxPrimitives.h>
#endif
#include <SDL/SDL_ttf.h>

#ifdef ANDROIDSDL
#include <SDL_screenkeyboard.h>
#include <SDL_android.h>
#endif

#include <linux/fb.h>
#include <sys/ioctl.h>

#ifndef OMAPFB_WAITFORVSYNC
#define OMAPFB_WAITFORVSYNC _IOW('F', 0x20, unsigned int)
#endif
#ifndef OMAPFB_WAITFORVSYNC_FRAME
#define OMAPFB_WAITFORVSYNC_FRAME _IOWR('O', 70, unsigned int)
#endif


/* SDL variable for output of emulation */
SDL_Surface *prSDLScreen = NULL;
static int fbdev = -1;
static unsigned int current_vsync_frame = 0;
uae_u32 time_per_frame = 20000; // Default for PAL (50 Hz): 20000 microsecs
static uae_u32 last_synctime;

/* Possible screen modes (x and y resolutions) */
#ifdef ANDROID
/* The low resolutions and 640x512 are the ones WinUAE always adds to its
   list, for programs written with an AGA screen in mind: Elude's Machinist
   asks for 320 wide and cannot draw into anything else. 640x200 and 640x256
   are NTSC and PAL HighRes (issue #58). Their mode IDs are fixed in
   picasso96.cpp, so adding them moves no other mode. */
#define MAX_SCREEN_MODES 17
static int x_size_table[MAX_SCREEN_MODES] = { 320, 320, 320, 640, 640, 640, 640, 640, 720, 800, 800, 960, 1024, 1024, 1280, 1280, 1920 };
static int y_size_table[MAX_SCREEN_MODES] = { 200, 240, 256, 200, 256, 400, 480, 512, 400, 480, 600, 540,  768,  600,  720,  800, 1080 };
#else
#define MAX_SCREEN_MODES 6
static int x_size_table[MAX_SCREEN_MODES] = { 640, 640, 800, 1024, 1152, 1280 };
static int y_size_table[MAX_SCREEN_MODES] = { 400, 480, 480,  768,  864,  960 };
#endif

static int red_bits, green_bits, blue_bits;
static int red_shift, green_shift, blue_shift;

struct PicassoResolution *DisplayModes;
struct MultiDisplay Displays[MAX_DISPLAYS];

int screen_is_picasso = 0;
static int nativeScreenWidth = 1024;
static int nativeScreenHeight = 800;
static int nativeScreenDepth = 16;

static SDL_Surface *current_screenshot = NULL;
static char screenshot_filename_default[MAX_DPATH]={
	'/', 't', 'm', 'p', '/', 'n', 'u', 'l', 'l', '.', 'p', 'n', 'g', '\0'
};
char *screenshot_filename=(char *)&screenshot_filename_default[0];
FILE *screenshot_file=NULL;
static void CreateScreenshot(void);
static int save_thumb(char *path);
int delay_savestate_frame = 0;
static volatile uae_atomic total_host_frames = 0;

#define VIDEO_FLAGS_INIT SDL_SWSURFACE|SDL_FULLSCREEN
#ifdef ANDROIDSDL
#define VIDEO_FLAGS VIDEO_FLAGS_INIT
#else
#define VIDEO_FLAGS VIDEO_FLAGS_INIT | SDL_DOUBLEBUF
#endif


static uae_u32 next_synctime = 0;

int graphics_setup (void)
{
#ifdef PICASSO96
  picasso_InitResolutions();
  InitPicasso96();
#endif
  return 1;
}

SDL_Surface *liveInfo = NULL;
TTF_Font *liveFont = NULL;
int liveInfoCounter = 0;

void 	statusline_updated(void)
{
  if(liveFont == NULL) {
    TTF_Init();
    liveFont = TTF_OpenFont("data/Hack-Regular.ttf", 10);
  }
  if(liveInfo != NULL) {
    SDL_FreeSurface(liveInfo);
    liveInfo = NULL;
  }
  const TCHAR *text = statusline_fetch();
  if(!text || text[0] == 0) {
    liveInfoCounter = 0;
    return;
  }
  SDL_Color col;
  col.r = 0xdf;
  col.g = 0xdf;
  col.b = 0xdf;
  liveInfo = TTF_RenderText_Solid(liveFont, text, col);
  liveInfoCounter = 50 * 5;
}

#ifdef WITH_LOGGING

void RefreshLiveInfo()
{
  if(liveInfoCounter > 0)
  {
    SDL_Rect dst, src;
    
    dst.x = 0;
    dst.y = 2;
    src.w = liveInfo->w;
    src.h = liveInfo->h;
    src.x = 0;
    src.y = 0;
    if(liveInfo != NULL)
      SDL_BlitSurface(liveInfo, &src, prSDLScreen, &dst);
    liveInfoCounter--;
    if(liveInfoCounter == 0)
    {
      if(liveInfo != NULL) {
        SDL_FreeSurface(liveInfo);
        liveInfo = NULL;
      }
    }
  }
}

#endif

void InitAmigaVidMode(struct uae_prefs *p)
{
	/* Initialize structure for Amiga video modes */
	struct amigadisplay *ad = &adisplays;
	ad->gfxvidinfo.drawbuffer.pixbytes = 2;
	ad->gfxvidinfo.drawbuffer.bufmem = (uae_u8 *)prSDLScreen->pixels;
  ad->gfxvidinfo.drawbuffer.outwidth = p->gfx_monitor.gfx_size.width;
  ad->gfxvidinfo.drawbuffer.outheight = p->gfx_monitor.gfx_size.height << p->gfx_vresolution;
	ad->gfxvidinfo.drawbuffer.rowbytes = prSDLScreen->pitch;
}


void graphics_subshutdown (void)
{
  if(prSDLScreen != NULL)
  {
    SDL_FreeSurface(prSDLScreen);
    prSDLScreen = NULL;
  }
  if(fbdev != -1)
  {
    close(fbdev);
    fbdev = -1;
  }
}


static int CalcPandoraWidth(struct uae_prefs *p)
{
  int amigaWidth = p->gfx_monitor.gfx_size.width;
  int amigaHeight = p->gfx_monitor.gfx_size.height;
  int pandHeight = 480;
  
  p->gfx_resolution = p->gfx_monitor.gfx_size.width > 600 ? 1 : 0;
  if(amigaWidth > 600)
    amigaWidth = amigaWidth / 2; // Hires selected, but we calc in lores
  int pandWidth = (amigaWidth * pandHeight) / amigaHeight;
  pandWidth = pandWidth & (~1);
  if((pandWidth * amigaHeight) / pandHeight < amigaWidth)
    pandWidth += 2;
  if(pandWidth > 800)
    pandWidth = 800;
  return pandWidth;
}
#ifdef ANDROIDSDL
// Places one on-screen control. Positions are stored as the top left corner of
// a 100% sized button, so the size is scaled around its centre - otherwise
// changing the size drags the control up-left or down-right.
//
// The rect is deliberately NOT clamped to the screen. Clamping only moves the
// controls that do not fit, which breaks the spacing of the ones that do: the
// outer column slides into the inner one and the rows stop being evenly
// spaced. Keeping every centre where the user put it preserves the layout, at
// the cost of large sizes hanging over the edge - which is a placement
// problem, to be solved in Setup position.
static void set_onscreen_button(int buttonId, int posX, int posY, float baseSize,
                                float widthScaler, float heightScaler, float sizeScaler)
{
  int size = (int)(baseSize * sizeScaler);
  int grow = size - (int)baseSize;
  SDL_Rect r;

  r.w = size;
  r.h = size;
  r.x = (int)(posX * widthScaler) - grow / 2;
  r.y = (int)(posY * heightScaler) - grow / 2;

  SDL_ANDROID_SetScreenKeyboardButtonPos(buttonId, &r);
}


// Theme, size, draw size and transparency of the on-screen controls, plus the
// 4:3 screen ratio, belong to the SDL wrapper, which owns the button graphics
// and stores all of them in its own settings file. Push our copies across, but
// only when they actually differ: every push makes the wrapper rewrite that
// file, and this runs on each screen mode change.
//
// Called before SDL_SetVideoMode(), which is where the wrapper picks up the
// screen ratio - pushing it afterwards would only take effect one mode later.
static int last_keepaspect = -1;
static int last_external_monitor = 0;
extern "C" int SDL_ANDROID_sRealWindowWidth;
extern "C" int SDL_ANDROID_sRealWindowHeight;
static int last_mouse_dpad = -1;

// Not part of the on-screen controls, but held by the wrapper the same way:
// the d-pad and the other arrow keys moving the mouse (Game ports panel).
static void push_mouse_with_dpad(int on, int speed, int accel)
{
  SDL_ANDROID_SetMouseEmulationMode(-1, -1, -1, -1, -1, -1, -1, -1, -1,
    on, speed, accel, -1, -1, -1, -1, -1, -1, -1);
}

// The wrapper's mouse: absolute, the pointer where the screen is touched, for
// mousehack; relative otherwise. Held by the wrapper across configurations, so
// set again when one starts: a restart into one without mousehack left the
// wrapper absolute, and the mouse did not move.
void set_mousehack_mode(int on)
{
  static int last = -1;
  int relative = on ? 0 : 1;
  if (relative == last)
    return;
  last = relative;
  SDL_ANDROID_SetMouseEmulationMode(relative, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1);
}

// Turns the screen: 0 = landscape, 1 = portrait, 2 = as the device is held.
// The wrapper sends a resize once the screen has turned, which sets the
// menu's mode again (PollPanelDisplay) and moves the on-screen controls.
extern int gui_orientation;
void onscreen_orientation(int orientation)
{
  static int last = -1;
  if (orientation < 0 || orientation > 2)
    orientation = 0;
  if (orientation != last) {
    last = orientation;
    SDL_ANDROID_SetConfigOption(SDL_ANDROID_CONFIG_VIDEO_ORIENTATION, orientation);
  }
}

// Asks the wrapper to show the picture on the external monitor, or not
void onscreen_external_monitor(int on)
{
  if (on != last_external_monitor) {
    last_external_monitor = on;
    SDL_ANDROID_SetConfigOption(SDL_ANDROID_CONFIG_EXTERNAL_MONITOR, on);
  }
}

// The same, waiting for the picture to get there: the move ends in a swap, and
// a mode set before it would be for the screen it came from. Between the menu
// and the emulation, where there is a screen to swap.
void onscreen_external_monitor_now(int on)
{
  int w, h, real = SDL_ANDROID_sRealWindowWidth;

  if (on == last_external_monitor)
    return;
  onscreen_external_monitor(on);
  SDL_ANDROID_ExternalMonitorSize(&w, &h);
  if (w <= 0)
    return;
  for (int i = 0; i < 100 && SDL_ANDROID_sRealWindowWidth == real; i++) {
    SDL_Surface *surface = SDL_GetVideoSurface();
    if (surface != NULL)
      SDL_Flip(surface);
    SDL_Delay(20);
  }
}

void onscreen_screen_size(int *w, int *h);

static void update_onscreen_appearance()
{
  static int last_theme = -1;
  static int last_controlsize = -1;
  static int last_drawsize = -1;
  static int last_transparency = -1;

  if (changed_prefs.onScreen_theme != last_theme) {
    last_theme = changed_prefs.onScreen_theme;
    SDL_ANDROID_SetConfigOption(SDL_ANDROID_CONFIG_SCREENKB_THEME, last_theme);
  }
  // The wrapper lays its buttons out for the size of the screen, and only
  // stretches them when the screen turns: the size is pushed again then, for
  // the layout to be made anew (custom positions are set again afterwards)
  static int layout_w = 0, layout_h = 0;
  int sw, sh;
  onscreen_screen_size(&sw, &sh);
  bool turned = layout_w > 0 && (sw != layout_w || sh != layout_h);
  layout_w = sw;
  layout_h = sh;
  if (changed_prefs.onScreen_controlsize != last_controlsize || turned) {
    last_controlsize = changed_prefs.onScreen_controlsize;
    SDL_ANDROID_SetConfigOption(SDL_ANDROID_CONFIG_SCREENKB_SIZE, last_controlsize);
  }
  if (changed_prefs.onScreen_drawsize != last_drawsize) {
    last_drawsize = changed_prefs.onScreen_drawsize;
    SDL_ANDROID_SetConfigOption(SDL_ANDROID_CONFIG_SCREENKB_DRAWSIZE, last_drawsize);
  }
  if (changed_prefs.onScreen_transparency != last_transparency) {
    last_transparency = changed_prefs.onScreen_transparency;
    SDL_ANDROID_SetConfigOption(SDL_ANDROID_CONFIG_SCREENKB_TRANSPARENCY, last_transparency);
  }
  set_mousehack_mode(changed_prefs.input_tablet == TABLET_MOUSEHACK);
  // 2 (Correct) is shown with a shape of its own, SDL_ANDROID_SetScreenAspect()
  // in open_screen(); the wrapper's own option is 4:3 for it, in case.
  if (changed_prefs.keepAspectRatio != last_keepaspect) {
    last_keepaspect = changed_prefs.keepAspectRatio;
    SDL_ANDROID_SetConfigOption(SDL_ANDROID_CONFIG_KEEP_ASPECT_RATIO, last_keepaspect != 0);
  }

  onscreen_external_monitor(changed_prefs.externalMonitor);
  onscreen_orientation(gui_orientation);

  // The time a finger held still takes to click, of the wrapper's settings
  // menu (0-4) or that menu's own (-2)
  static int last_hold_click = -1;
  static const int hold_click_ms[] = { 200, 350, 500, 700 };
  int hold = -2;
  for (int i = 0; i < 4; i++)
    if (changed_prefs.mouseHoldClick == hold_click_ms[i])
      hold = i;
  if (hold != last_hold_click) {
    last_hold_click = hold;
    SDL_ANDROID_SetMouseEmulationMode(-1, -1, -1, -1, -1, hold, -1, -1, -1,
      -1, -1, -1, -1, -1, -1, -1, -1, -1, -1);
  }

  static int last_tap_tolerance = -1;
  if (changed_prefs.mouseTapTolerance != last_tap_tolerance) {
    last_tap_tolerance = changed_prefs.mouseTapTolerance;
    SDL_ANDROID_SetTapTolerance(last_tap_tolerance);
  }

  static int last_mouse_dpad_speed = -1;
  static int last_mouse_dpad_accel = -1;
  int on = changed_prefs.mouseWithDpad ? 1 : 0;
  int speed = changed_prefs.mouseWithDpadSpeed;
  int accel = changed_prefs.mouseWithDpadAccel;
  speed = speed < 0 ? 0 : (speed > 2 ? 2 : speed);
  accel = accel < 0 ? 0 : (accel > 3 ? 3 : accel);
  if (on != last_mouse_dpad || speed != last_mouse_dpad_speed || accel != last_mouse_dpad_accel) {
    last_mouse_dpad = on;
    last_mouse_dpad_speed = speed;
    last_mouse_dpad_accel = accel;
    push_mouse_with_dpad(on, speed, accel);
  }

  // The wrapper leaves the right stick of a gamepad sending nothing. Make it a
  // second d-pad, steering the joystick - except while the d-pad moves the
  // mouse: the wrapper then moves the mouse with the right stick, and the
  // arrows would move it twice.
  static int last_right_stick = -1;
  int right_stick = !changed_prefs.mouseWithDpad;
  if (right_stick != last_right_stick) {
    last_right_stick = right_stick;
    for (int pad = 0; pad < 4; pad++) {
      if (right_stick)
        SDL_ANDROID_SetGamepadStickKeys(pad, 1, SDLK_UP, SDLK_DOWN, SDLK_LEFT, SDLK_RIGHT);
      else
        SDL_ANDROID_SetGamepadStickKeys(pad, 1, SDLK_UNKNOWN, SDLK_UNKNOWN, SDLK_UNKNOWN, SDLK_UNKNOWN);
    }
  }
}

// In the menu the d-pad moves between the items, so it must not move the
// mouse there. Called when the menu opens; open_screen() turns it back on.
void onscreen_menu_mouse_with_dpad_off()
{
  if (last_mouse_dpad != 0) {
    last_mouse_dpad = 0;
    push_mouse_with_dpad(0, -1, -1);
  }
}

// The menu is shown with the screen ratio of the preferences being edited.
// Called before each of the menu's SDL_SetVideoMode() calls, so that the ratio
// in effect is known - on the first start the wrapper would otherwise use the
// one it saved last time - and Setup position can tell how the menu is
// stretched. The next open_screen() puts the ratio of the emulation back.
void onscreen_menu_screen_ratio(int keep)
{
  SDL_ANDROID_SetScreenAspect(0, 0);
  if (keep > 1)
    keep = 1;
  if (keep != last_keepaspect) {
    last_keepaspect = keep;
    SDL_ANDROID_SetConfigOption(SDL_ANDROID_CONFIG_KEEP_ASPECT_RATIO, keep);
  }
}

int onscreen_keeps_aspect()
{
  return last_keepaspect > 0;
}

// The shape a screen of lores_w x lines is seen in on a TV or an Amiga monitor,
// as w:h. The pixels are not square: with 52 us of a line shown, a lores pixel
// is 1.04 times wider than high in PAL and 0.85 times in NTSC.
static void amiga_shape(int lores_w, int lines, int ntsc, int *aw, int *ah)
{
  if (ntsc) {
    *aw = lores_w * 11;
    *ah = lines * 13;
  } else {
    *aw = lores_w * 26;
    *ah = lines * 25;
  }
}

// The shape of an RTG mode with the Correct screen ratio. The pixels of a
// graphics card are square, but 320 or 640 wide and 200, 256, 400 or 512 high
// are the sizes of the Amiga's own screens (issue #58), and those are shown as
// such: lores or hires, NTSC or PAL, interlaced or not.
static void rtg_mode_shape(int w, int h, int *aw, int *ah)
{
  if ((w == 320 || w == 640) && (h == 200 || h == 256 || h == 400 || h == 512)) {
    amiga_shape(320, h > 256 ? h / 2 : h, h == 200 || h == 400, aw, ah);
  } else {
    *aw = w;
    *ah = h;
  }
}

// The shape the emulation is shown in with the Correct screen ratio: the native
// screen like the Amiga's, gfx_size.width is in hires pixels when over 600.
static void screen_shape(struct uae_prefs *p, int *aw, int *ah)
{
  if (screen_is_picasso) {
    rtg_mode_shape(picasso_vidinfo.width, picasso_vidinfo.height, aw, ah);
  } else {
    amiga_shape(p->gfx_monitor.gfx_size.width >> p->gfx_resolution,
      p->gfx_monitor.gfx_size.height, p->ntscmode, aw, ah);
  }
}

// Asks the wrapper for that shape, or for none with the other two ratios.
// Called right before SDL_SetVideoMode().
static void push_screen_shape(struct uae_prefs *p)
{
  int aw = 0, ah = 0;

  if (last_keepaspect == 2)
    screen_shape(p, &aw, &ah);
  SDL_ANDROID_SetScreenAspect(aw, ah);
}

// The wrapper places the on-screen controls on the whole physical screen,
// whatever the screen ratio. SDL_ListModes() cannot tell its size: the largest
// mode is worked out once, when SDL starts, and with the 4:3 ratio on at that
// point it is only the 4:3 part of the screen.

void onscreen_screen_size(int *w, int *h)
{
  *w = SDL_ANDROID_sRealWindowWidth;
  *h = SDL_ANDROID_sRealWindowHeight;
  if (*w <= 0 || *h <= 0) {
    SDL_Rect **modes = SDL_WasInit(SDL_INIT_VIDEO) ? SDL_ListModes(NULL, 0) : NULL;
    if (modes && modes != (SDL_Rect **)-1 && modes[0]) {
      *w = modes[0]->w;
      *h = modes[0]->h;
    } else {
      *w = *h = 0;
    }
  }
}

// The shape a screen of w x h pixels is seen in, on the device: with the 4:3
// setting one narrower than the device keeps its own shape, and a wider one is
// squeezed to 4:3 (see SDL_androidvideo-1.2.c); with Correct it is fitted in
// with its own shape (rtg_mode_shape); without either every one fills the
// device.
void rtg_shown_shape(int w, int h, int *shown_w, int *shown_h)
{
  int screen_w, screen_h;

  onscreen_screen_size(&screen_w, &screen_h);
  if (screen_w <= 0 || screen_h <= 0) {
    screen_w = w;
    screen_h = h;
  }
  if (last_keepaspect == 2) {
    int aw, ah;
    rtg_mode_shape(w, h, &aw, &ah);
    if ((int64_t)screen_w * ah > (int64_t)screen_h * aw) {
      *shown_w = (int)((int64_t)screen_h * aw / ah);
      *shown_h = screen_h;
    } else {
      *shown_w = screen_w;
      *shown_h = (int)((int64_t)screen_w * ah / aw);
    }
  } else if (!onscreen_keeps_aspect()) {
    *shown_w = screen_w;
    *shown_h = screen_h;
  } else if ((int64_t)w * screen_h < (int64_t)h * screen_w) {
    *shown_w = (int)((int64_t)w * screen_h / h);
    *shown_h = screen_h;
  } else {
    *shown_w = screen_h * 4 / 3;
    *shown_h = screen_h;
  }
}

// The default layout: the pad in the bottom left corner, the six buttons in
// two columns of three in the bottom right. A stored position is a share of
// the screen, but the buttons are square, so how far from the right edge the
// columns start depends on the screen's shape. The fixed numbers used before
// fitted a 16:9 screen, and put the outer column past the edge of a squarer
// one.
void onscreen_default_positions(struct uae_prefs *p)
{
  int w, h;
  onscreen_screen_size(&w, &h);
  float aspect = (w > 0 && h > 0) ? w / (float)h : 16.0f / 9.0f;
  // A button at 100% is a fifth of the screen high (see update_onscreen()).
  // The block sits right in the bottom right corner.
  int button_w = (int)(ONSCREEN_SETUP_WIDTH / 5.0f / aspect + 0.5f);
  int button_h = (int)(ONSCREEN_SETUP_HEIGHT / 5.0f + 0.5f);
  int col1 = ONSCREEN_SETUP_WIDTH - button_w;
  int col2 = col1 - button_w;
  int row1 = ONSCREEN_SETUP_HEIGHT - button_h;
  int row2 = row1 - button_h;
  int row3 = row2 - button_h;

  p->pos_x_textinput = 0;
  p->pos_y_textinput = 0;
  // Right in the corner: the pad is 1/2.5 of the screen high.
  p->pos_x_dpad = 0;
  p->pos_y_dpad = ONSCREEN_SETUP_HEIGHT - (int)(ONSCREEN_SETUP_HEIGHT / 2.5f + 0.5f);
  p->pos_x_button1 = col1;
  p->pos_y_button1 = row1;
  p->pos_x_button2 = col2;
  p->pos_y_button2 = row1;
  p->pos_x_button3 = col1;
  p->pos_y_button3 = row2;
  p->pos_x_button4 = col2;
  p->pos_y_button4 = row2;
  p->pos_x_button5 = col1;
  p->pos_y_button5 = row3;
  p->pos_x_button6 = col2;
  p->pos_y_button6 = row3;
}

void update_onscreen()
{
	update_onscreen_appearance();
	// Positions come from the "Setup position" window in PanelOnScreen, whose
	// coordinate space is ONSCREEN_SETUP_WIDTH x ONSCREEN_SETUP_HEIGHT. Scale
	// from that space to the real screen, or the buttons land nowhere near
	// where they were placed.
	int screenW, screenH;
	onscreen_screen_size(&screenW, &screenH);
	float widthScaler = screenW / (float)ONSCREEN_SETUP_WIDTH;
	float heightScaler = screenH / (float)ONSCREEN_SETUP_HEIGHT;
	float sizeScaler = changed_prefs.onScreen_size / 100.0f;
	if (sizeScaler <= 0.0f)
	  sizeScaler = 1.0f;
	SDL_ANDROID_SetScreenKeyboardFloatingJoystick(changed_prefs.floatingJoystick);
	if (changed_prefs.onScreen==0)
	{
	  SDL_ANDROID_SetScreenKeyboardShown(0);
	}
	else
	{
	  SDL_ANDROID_SetScreenKeyboardShown(1);
	  if (changed_prefs.custom_position==1) {
	    set_onscreen_button(SDL_ANDROID_SCREENKEYBOARD_BUTTON_TEXT, changed_prefs.pos_x_textinput, changed_prefs.pos_y_textinput, screenH / 10.0f,  widthScaler, heightScaler, sizeScaler);
	    set_onscreen_button(SDL_ANDROID_SCREENKEYBOARD_BUTTON_DPAD, changed_prefs.pos_x_dpad,      changed_prefs.pos_y_dpad,      screenH / 2.5f,   widthScaler, heightScaler, sizeScaler);
	    set_onscreen_button(SDL_ANDROID_SCREENKEYBOARD_BUTTON_0,    changed_prefs.pos_x_button1,   changed_prefs.pos_y_button1,   screenH / 5.0f,   widthScaler, heightScaler, sizeScaler);
	    set_onscreen_button(SDL_ANDROID_SCREENKEYBOARD_BUTTON_1,    changed_prefs.pos_x_button2,   changed_prefs.pos_y_button2,   screenH / 5.0f,   widthScaler, heightScaler, sizeScaler);
	    set_onscreen_button(SDL_ANDROID_SCREENKEYBOARD_BUTTON_2,    changed_prefs.pos_x_button3,   changed_prefs.pos_y_button3,   screenH / 5.0f,   widthScaler, heightScaler, sizeScaler);
	    set_onscreen_button(SDL_ANDROID_SCREENKEYBOARD_BUTTON_3,    changed_prefs.pos_x_button4,   changed_prefs.pos_y_button4,   screenH / 5.0f,   widthScaler, heightScaler, sizeScaler);
	    set_onscreen_button(SDL_ANDROID_SCREENKEYBOARD_BUTTON_4,    changed_prefs.pos_x_button5,   changed_prefs.pos_y_button5,   screenH / 5.0f,   widthScaler, heightScaler, sizeScaler);
	    set_onscreen_button(SDL_ANDROID_SCREENKEYBOARD_BUTTON_5,    changed_prefs.pos_x_button6,   changed_prefs.pos_y_button6,   screenH / 5.0f,   widthScaler, heightScaler, sizeScaler);
	  }
	  SDL_ANDROID_SetScreenKeyboardButtonShown(SDL_ANDROID_SCREENKEYBOARD_BUTTON_TEXT, changed_prefs.onScreen_textinput);
	  SDL_ANDROID_SetScreenKeyboardButtonShown(SDL_ANDROID_SCREENKEYBOARD_BUTTON_DPAD, changed_prefs.onScreen_dpad);
	  SDL_ANDROID_SetScreenKeyboardButtonShown(SDL_ANDROID_SCREENKEYBOARD_BUTTON_0, changed_prefs.onScreen_button1);
	  SDL_ANDROID_SetScreenKeyboardButtonShown(SDL_ANDROID_SCREENKEYBOARD_BUTTON_1, changed_prefs.onScreen_button2);
	  SDL_ANDROID_SetScreenKeyboardButtonShown(SDL_ANDROID_SCREENKEYBOARD_BUTTON_2, changed_prefs.onScreen_button3);
	  SDL_ANDROID_SetScreenKeyboardButtonShown(SDL_ANDROID_SCREENKEYBOARD_BUTTON_3, changed_prefs.onScreen_button4);
	  SDL_ANDROID_SetScreenKeyboardButtonShown(SDL_ANDROID_SCREENKEYBOARD_BUTTON_4, changed_prefs.onScreen_button5);
	  SDL_ANDROID_SetScreenKeyboardButtonShown(SDL_ANDROID_SCREENKEYBOARD_BUTTON_5, changed_prefs.onScreen_button6);
	}
}

// The size of RTG mode shown pixel for pixel, as the list of modes has it
// (see picasso_InitResolutions): the external monitor's while the emulation
// is on it, else the device's own. 0 x 0 when it is not known.
static void native_of(int sw, int sh, int *w, int *h)
{
  if (sw < sh) {
    int t = sw; sw = sh; sh = t;
  }
  if (sw <= 0 || sh <= 0) {
    *w = *h = 0;
    return;
  }
  *w = (sw + 8) & ~15;
  *h = sh;
}

static void device_native_size(int *w, int *h)
{
  const char *ew = getenv("DISPLAY_RESOLUTION_WIDTH");
  const char *eh = getenv("DISPLAY_RESOLUTION_HEIGHT");
  native_of(ew ? atoi(ew) : 0, eh ? atoi(eh) : 0, w, h);
}

void rtg_native_size(int *w, int *h)
{
  int mw, mh;

  SDL_ANDROID_ExternalMonitorSize(&mw, &mh);
  if (last_external_monitor && mw > 0 && mh > 0)
    native_of(mw, mh, w, h);
  else
    device_native_size(w, h);
}

// That size turned the way the screen is held now: the modes of a device held
// upright are there only with "Portrait RTG modes"
void rtg_device_shape(int *w, int *h)
{
  int sw, sh;

  rtg_native_size(w, h);
  onscreen_screen_size(&sw, &sh);
  if (sw > 0 && sh > sw) {
    int t = *w; *w = *h; *h = t;
  }
}

// The largest of them, the device's and a monitor's, whichever is in use
void rtg_native_size_max(int *w, int *h)
{
  int mw, mh, nw, nh;

  device_native_size(w, h);
  SDL_ANDROID_ExternalMonitorSize(&mw, &mh);
  native_of(mw, mh, &nw, &nh);
  if (nw > *w)
    *w = nw;
  if (nh > *h)
    *h = nh;
}
#else
// A window on the PC: a screen is seen the size it is
void rtg_shown_shape(int w, int h, int *shown_w, int *shown_h)
{
  *shown_w = w;
  *shown_h = h;
}

// and none is shown pixel for pixel more than another
void rtg_native_size(int *w, int *h)
{
  *w = *h = 0;
}

void rtg_native_size_max(int *w, int *h)
{
  *w = *h = 0;
}

void rtg_device_shape(int *w, int *h)
{
  *w = *h = 0;
}
#endif

extern void sync_mouse_position(void);

#ifdef ANDROIDSDL
// The size of the device's screen the Amiga's screen was opened for: once the
// screen turns, the mode is set again for the picture to fit the new shape
static int opened_screen_w = 0, opened_screen_h = 0;
#endif

#ifdef ANDROIDSDL
// SDL_SetVideoMode() for any size. SDL refuses one larger than the first of its
// list, which is the screen as it was held at the start (and grows when it is
// turned), though the driver scales whatever size it is given. Started upright
// on a screen 2136 wide, the RTG mode of its own size, 2144x3200 as the width
// comes rounded to 16, was refused, and the emulation ran on without a screen.
static SDL_Surface *set_video_mode(int w, int h, Uint32 flags)
{
  SDL_Rect **modes = SDL_ListModes(NULL, flags);
  SDL_Rect *largest = modes && modes != (SDL_Rect **)-1 ? modes[0] : NULL;
  SDL_Rect before;

  if (largest) {
    before = *largest;
    if (largest->w < w)
      largest->w = w;
    if (largest->h < h)
      largest->h = h;
  }
  SDL_Surface *s = SDL_SetVideoMode(w, h, 16, flags);
  if (largest)
    *largest = before; // the list of RTG modes is made from it too
  if (!s)
    write_log("Cannot set the video mode %dx%d: %s\n", w, h, SDL_GetError());
  return s;
}
#endif

static void open_screen(struct uae_prefs *p)
{
  char layersize[20];

#ifdef WITH_UAENATIVE
  /* SDL makes its screen with its own OpenGL context, so it must be current
     again here and not first at show_screen(): a program that ends with a
     host library (QuarkTex's MiniGL) frees its host context - the thread is
     left with none - and closes its screen, which changes the mode right
     after. SDL's screen made then stayed white until the menu set it again. */
  uaenative_restore_own_context();
#endif
  graphics_subshutdown();
  
  if(!screen_is_picasso)
  {
    int layerwidth = CalcPandoraWidth(p);
	  snprintf(layersize, 19, "%dx480", layerwidth);
  }
  else
  {
    if(picasso_vidinfo.height < 480)
	    snprintf(layersize, 19, "%dx480", picasso_vidinfo.width);
	  else
	    snprintf(layersize, 19, "%dx%d", picasso_vidinfo.width, picasso_vidinfo.height);
  }
#ifndef WIN32
	setenv("SDL_OMAP_LAYER_SIZE", layersize, 1);
	setenv("SDL_OMAP_VSYNC", "0", 1);
#endif
  
#ifdef ANDROIDSDL
	update_onscreen();
	push_screen_shape(p);
#endif

  if(!screen_is_picasso)
  {
    if(prSDLScreen == NULL || prSDLScreen->w != p->gfx_monitor.gfx_size.width || prSDLScreen->h != p->gfx_monitor.gfx_size.height << p->gfx_vresolution)
    {
#ifdef ANDROIDSDL
  	  prSDLScreen = set_video_mode(p->gfx_monitor.gfx_size.width, p->gfx_monitor.gfx_size.height << p->gfx_vresolution, SDL_SWSURFACE);
#else
  	  prSDLScreen = SDL_SetVideoMode(p->gfx_monitor.gfx_size.width, p->gfx_monitor.gfx_size.height << p->gfx_vresolution, 16, SDL_SWSURFACE|SDL_DOUBLEBUF);
#endif
    }
  }
  else
  {
    if(picasso_vidinfo.width != 0 && picasso_vidinfo.height != 0)
#ifdef ANDROIDSDL
  	    prSDLScreen = set_video_mode(picasso_vidinfo.width, picasso_vidinfo.height, SDL_SWSURFACE|SDL_FULLSCREEN);
#elif defined(LINUX_HOST)
  	    prSDLScreen = SDL_SetVideoMode(picasso_vidinfo.width, picasso_vidinfo.height, 16, SDL_SWSURFACE);
#else
    	prSDLScreen = SDL_SetVideoMode(picasso_vidinfo.width, picasso_vidinfo.height, 16, SDL_HWSURFACE|SDL_FULLSCREEN|SDL_DOUBLEBUF);
#endif
  }
#ifdef ANDROIDSDL
  opened_screen_w = SDL_ANDROID_sRealWindowWidth;
  opened_screen_h = SDL_ANDROID_sRealWindowHeight;
#endif
  if(prSDLScreen != NULL)
  {
    InitAmigaVidMode(p);
    init_row_map();
    // A new screen moves the wrapper's cursor to its middle
    sync_mouse_position();
  }
  
  current_vsync_frame = 0;
  /* machdep_init() resets the epoch that read_processor_time() counts from, and
     it runs again on every restart - so the clock starts near zero while these
     still hold timestamps from the previous session. show_screen() would then
     see a next_synctime far in the "future" and usleep() until it arrives,
     stalling for as long as the previous session had been running. The delay
     grows with each restart, which is why the first two go unnoticed. */
  next_synctime = 0;
  last_synctime = 0;

  fbdev = open("/dev/fb0", O_RDWR);
  if(fbdev != -1)
  {
    // Check if we have vsync with frame counter...
    current_vsync_frame = 0;
    ioctl(fbdev, OMAPFB_WAITFORVSYNC_FRAME, &current_vsync_frame);
    if(current_vsync_frame != 0)
      current_vsync_frame += 2;
  }
}


void update_display(struct uae_prefs *p)
{
	struct amigadisplay *ad = &adisplays;

  open_screen(p);
    
  SDL_ShowCursor(SDL_DISABLE);

  ad->framecnt = 1; // Don't draw frame before reset done
}


static int currVSyncRate = 0;
static bool SetVSyncRate(int hz)
{
	char cmd[64];

  if(currVSyncRate != hz && (hz == 50 || hz == 60))
  {
#ifndef LINUX_HOST /* the Pandora's LCD refresh, not to be touched on a PC */
    snprintf((char*)cmd, 63, "sudo /usr/pandora/scripts/op_lcdrate.sh %d", hz);
    system(cmd);
#endif
    currVSyncRate = hz;
    return true;
  }
  return false;
}


#ifdef ANDROIDSDL
// The on-screen controls changed while the Amiga runs - by UAE-Configuration
// from a script, say - are shown at once, not first when the screen is opened
// again (issue #65)
static void check_prefs_changed_onscreen(void)
{
  bool changed = false;
#define ONSCREEN_PREF(f) \
  if (currprefs.f != changed_prefs.f) { currprefs.f = changed_prefs.f; changed = true; }
  ONSCREEN_PREF(onScreen)
  ONSCREEN_PREF(onScreen_textinput)
  ONSCREEN_PREF(onScreen_dpad)
  ONSCREEN_PREF(onScreen_button1)
  ONSCREEN_PREF(onScreen_button2)
  ONSCREEN_PREF(onScreen_button3)
  ONSCREEN_PREF(onScreen_button4)
  ONSCREEN_PREF(onScreen_button5)
  ONSCREEN_PREF(onScreen_button6)
  ONSCREEN_PREF(custom_position)
  ONSCREEN_PREF(onScreen_size)
  ONSCREEN_PREF(onScreen_theme)
  ONSCREEN_PREF(onScreen_controlsize)
  ONSCREEN_PREF(onScreen_drawsize)
  ONSCREEN_PREF(onScreen_transparency)
  ONSCREEN_PREF(floatingJoystick)
  ONSCREEN_PREF(pos_x_textinput)
  ONSCREEN_PREF(pos_y_textinput)
  ONSCREEN_PREF(pos_x_dpad)
  ONSCREEN_PREF(pos_y_dpad)
  ONSCREEN_PREF(pos_x_button1)
  ONSCREEN_PREF(pos_y_button1)
  ONSCREEN_PREF(pos_x_button2)
  ONSCREEN_PREF(pos_y_button2)
  ONSCREEN_PREF(pos_x_button3)
  ONSCREEN_PREF(pos_y_button3)
  ONSCREEN_PREF(pos_x_button4)
  ONSCREEN_PREF(pos_y_button4)
  ONSCREEN_PREF(pos_x_button5)
  ONSCREEN_PREF(pos_y_button5)
  ONSCREEN_PREF(pos_x_button6)
  ONSCREEN_PREF(pos_y_button6)
  // Read from changed_prefs by the input code or update_onscreen_appearance(),
  // but nothing else brings them over to currprefs, so asking UAE-Configuration
  // for them gave the old value - and the ones update_onscreen() applies did not
  // apply at all (issue #65)
  ONSCREEN_PREF(onScreen_dpad_mode)
  ONSCREEN_PREF(keepAspectRatio)
  ONSCREEN_PREF(externalMonitor)
  ONSCREEN_PREF(mouseWithDpad)
  ONSCREEN_PREF(mouseWithDpadSpeed)
  ONSCREEN_PREF(mouseWithDpadAccel)
  ONSCREEN_PREF(mouseButtonsAB)
  ONSCREEN_PREF(mouseHoldClick)
  ONSCREEN_PREF(mouseTapTolerance)
  ONSCREEN_PREF(disableMenuVKeyb)
#undef ONSCREEN_PREF
  if (changed)
    update_onscreen();
}
#endif

int check_prefs_changed_gfx (void)
{
  int changed = 0;

	if(changed_prefs.ntscmode != currprefs.ntscmode)
	{
		if(changed_prefs.ntscmode)
			SetVSyncRate(60);
		else
			SetVSyncRate(50);
		fix_apmodes(&changed_prefs);
	}
  
  if(currprefs.gfx_monitor.gfx_size.height != changed_prefs.gfx_monitor.gfx_size.height ||
     currprefs.gfx_monitor.gfx_size.width != changed_prefs.gfx_monitor.gfx_size.width ||
     currprefs.gfx_resolution != changed_prefs.gfx_resolution ||
		 currprefs.gfx_vresolution != changed_prefs.gfx_vresolution)
  {
    currprefs.gfx_monitor.gfx_size.height = changed_prefs.gfx_monitor.gfx_size.height;
    currprefs.gfx_monitor.gfx_size.width = changed_prefs.gfx_monitor.gfx_size.width;
    currprefs.gfx_resolution = changed_prefs.gfx_resolution;
		currprefs.gfx_vresolution = changed_prefs.gfx_vresolution;
    update_display(&currprefs);
    changed = 1;
  }
  if (currprefs.leds_on_screen != changed_prefs.leds_on_screen ||
	    currprefs.leds_on_screen_mask[0] != changed_prefs.leds_on_screen_mask[0] ||
	    currprefs.leds_on_screen_mask[1] != changed_prefs.leds_on_screen_mask[1] ||
      currprefs.gfx_monitor.gfx_size.y != changed_prefs.gfx_monitor.gfx_size.y ||
      currprefs.gfx_ycenter != changed_prefs.gfx_ycenter)
  {
    currprefs.gfx_ycenter = changed_prefs.gfx_ycenter;
    currprefs.leds_on_screen = changed_prefs.leds_on_screen;
		currprefs.leds_on_screen_mask[0] = changed_prefs.leds_on_screen_mask[0];
		currprefs.leds_on_screen_mask[1] = changed_prefs.leds_on_screen_mask[1];
    currprefs.gfx_monitor.gfx_size.y = changed_prefs.gfx_monitor.gfx_size.y;
    changed = 1;
  }
  if (currprefs.chipset_refreshrate != changed_prefs.chipset_refreshrate) 
  {
  	currprefs.chipset_refreshrate = changed_prefs.chipset_refreshrate;
	  init_hz_normal ();
	  changed = 1;
  }

	// Not the correct place for this...
	currprefs.filesys_limit = changed_prefs.filesys_limit;
	currprefs.harddrive_read_only = changed_prefs.harddrive_read_only;

#ifdef ANDROIDSDL
  // The wrapper takes the screen ratio in SDL_SetVideoMode() only, so a new
  // one from UAE-Configuration needs the screen opened again (issue #65)
  bool ratio_changed = currprefs.keepAspectRatio != changed_prefs.keepAspectRatio;
  check_prefs_changed_onscreen();
  // The screen turned, or its ratio changed, while the Amiga runs
  if (!changed && prSDLScreen != NULL && opened_screen_w > 0 && (ratio_changed ||
      SDL_ANDROID_sRealWindowWidth != opened_screen_w || SDL_ANDROID_sRealWindowHeight != opened_screen_h)) {
    update_display(&currprefs);
    changed = 1;
  }
#endif

  if(changed) {
    inputdevice_unacquire();
		init_custom ();
		inputdevice_acquire(TRUE);
  }

  return changed;
}


int lockscr (void)
{
  if(SDL_LockSurface(prSDLScreen) == -1)
    return 0;
  init_row_map();
  return 1;
}


void unlockscr (void)
{
  SDL_UnlockSurface(prSDLScreen);
}

void wait_for_vsync(void)
{
  if(fbdev != -1)
  {
    unsigned int dummy;
    ioctl(fbdev, OMAPFB_WAITFORVSYNC, &dummy);
  }
}

void reset_sync(void)
{
  wait_for_vsync();
}


bool render_screen (void)
{
	if (savestate_state == STATE_DOSAVE)
	{
    if(delay_savestate_frame > 0)
      --delay_savestate_frame;
    else
    {
	    CreateScreenshot();
		  save_thumb(screenshot_filename);
	    savestate_state = 0;
    }
  }

#ifdef WITH_LOGGING
  RefreshLiveInfo();
#endif

	return true;
}


void show_screen (int mode)
{
  uae_u32 start = read_processor_time();
  if(current_vsync_frame == 0) 
  {
    // Old style for vsync and idle time calc
    if(start < next_synctime && next_synctime - start > time_per_frame - 1000)
      usleep((next_synctime - start) - 750);
    ioctl(fbdev, OMAPFB_WAITFORVSYNC, &current_vsync_frame);
  } 
  else 
  {
    // New style for vsync and idle time calc
    int wait_till = current_vsync_frame;
    do 
    {
      ioctl(fbdev, OMAPFB_WAITFORVSYNC_FRAME, &current_vsync_frame);
    } while (wait_till >= current_vsync_frame);
    
    if(wait_till + 1 != current_vsync_frame) 
    {
      // We missed a vsync...
      next_synctime = 0;
    }
    current_vsync_frame += currprefs.gfx_framerate;
  }

  last_synctime = read_processor_time();
#ifdef WITH_UAENATIVE
  uaenative_restore_own_context();
#endif
  SDL_Flip(prSDLScreen);
#ifdef ANDROIDSDL
  // A configuration that starts without the menu never shows it, so a
  // video thread on trial is also kept once the emulation runs for a while
  static int frames_until_confirm = 250;
  if (frames_until_confirm > 0 && --frames_until_confirm == 0)
    SDL_ANDROID_ConfirmConfigOptions();
#endif

  idletime += last_synctime - start;

  if(!screen_is_picasso)
  	adisplays.gfxvidinfo.drawbuffer.bufmem = (uae_u8 *)prSDLScreen->pixels;

  if (last_synctime - next_synctime > time_per_frame - 5000)
    next_synctime = last_synctime + time_per_frame * (1 + currprefs.gfx_framerate);
  else
    next_synctime = next_synctime + time_per_frame * (1 + currprefs.gfx_framerate);
}


uae_u32 target_lastsynctime(void)
{
  return last_synctime;
}


void black_screen_now(void)
{
	/* no screen when a mode could not be set */
	if (prSDLScreen == NULL)
		return;
#ifdef WITH_UAENATIVE
	uaenative_restore_own_context();
#endif
	SDL_FillRect(prSDLScreen,NULL,0);
	SDL_Flip(prSDLScreen);
}

int sleep_millis_main (int ms)
{
	int ret = 0;
	uae_u32 start = read_processor_time ();
	uae_u32 frame = total_host_frames;
	int wait = ms * 1000;
	while (wait > 0) {
    usleep(50);
    if (frame != total_host_frames) {
      ret = -1;
      break;
    }
    wait -= 50;
  }
  idletime += read_processor_time () - start;
  return ret;
}


static void graphics_subinit (void)
{
	if (prSDLScreen == NULL)
	{
		fprintf(stderr, "Unable to set video mode: %s\n", SDL_GetError());
		return;
	}
	else
	{
		SDL_Flip(prSDLScreen);
		SDL_ShowCursor(SDL_DISABLE);
    InitAmigaVidMode(&currprefs);
	}
}


static int init_colors (void)
{
  int red_bits, green_bits, blue_bits;
  int red_shift, green_shift, blue_shift;

	/* Truecolor: */
	red_bits = bits_in_mask(prSDLScreen->format->Rmask);
	green_bits = bits_in_mask(prSDLScreen->format->Gmask);
	blue_bits = bits_in_mask(prSDLScreen->format->Bmask);
	red_shift = mask_shift(prSDLScreen->format->Rmask);
	green_shift = mask_shift(prSDLScreen->format->Gmask);
	blue_shift = mask_shift(prSDLScreen->format->Bmask);
	alloc_colors64k (red_bits, green_bits, blue_bits, red_shift, green_shift, blue_shift);
	notice_new_xcolors();

	return 1;
}


/*
 * Find the colour depth of the display
 */
static int get_display_depth (void)
{
  const SDL_VideoInfo *vid_info;
  int depth = 0;

  if ((vid_info = SDL_GetVideoInfo())) {
  	depth = vid_info->vfmt->BitsPerPixel;

	  /* Don't trust the answer if it's 16 bits; the display
	   * could actually be 15 bits deep. We'll count the bits
	   * ourselves */
	  if (depth == 16)
	    depth = bits_in_mask (vid_info->vfmt->Rmask) + bits_in_mask (vid_info->vfmt->Gmask) + bits_in_mask (vid_info->vfmt->Bmask);
  }
  return depth;
}


int GetSurfacePixelFormat(void)
{
  int depth = get_display_depth();
  int unit = (depth + 1) & 0xF8;

	return (unit == 8 ? RGBFB_CHUNKY
		  : depth == 15 && unit == 16 ? RGBFB_R5G5B5
		  : depth == 16 && unit == 16 ? RGBFB_R5G6B5
		  : unit == 24 ? RGBFB_R8G8B8
		  : unit == 32 ? RGBFB_A8R8G8B8
		  : RGBFB_NONE);
}


int graphics_init (bool mousecapture)
{
	inputdevice_unacquire();

	graphics_subinit ();

  if (!init_colors ())
		return 0;
    
	inputdevice_acquire(TRUE);

  return 1;
}

void graphics_leave (void)
{
  graphics_subshutdown ();
}


#define  systemRedShift      (prSDLScreen->format->Rshift)
#define  systemGreenShift    (prSDLScreen->format->Gshift)
#define  systemBlueShift     (prSDLScreen->format->Bshift)
#define  systemRedMask       (prSDLScreen->format->Rmask)
#define  systemGreenMask     (prSDLScreen->format->Gmask)
#define  systemBlueMask      (prSDLScreen->format->Bmask)

static int save_png(SDL_Surface* surface, char *path)
{
  int w = surface->w;
  int h = surface->h;
  unsigned char * pix = (unsigned char *)surface->pixels;
  unsigned char writeBuffer[1024 * 3];
  FILE *f  = fopen(path,"wb");
  if(!f) return 0;
  png_structp png_ptr = png_create_write_struct(PNG_LIBPNG_VER_STRING,
                                                NULL,
                                                NULL,
                                                NULL);
  if(!png_ptr) {
    fclose(f);
    return 0;
  }

  png_infop info_ptr = png_create_info_struct(png_ptr);

  if(!info_ptr) {
    png_destroy_write_struct(&png_ptr,NULL);
    fclose(f);
    return 0;
  }

  png_init_io(png_ptr,f);

  png_set_IHDR(png_ptr,
               info_ptr,
               w,
               h,
               8,
               PNG_COLOR_TYPE_RGB,
               PNG_INTERLACE_NONE,
               PNG_COMPRESSION_TYPE_DEFAULT,
               PNG_FILTER_TYPE_DEFAULT);

  png_write_info(png_ptr,info_ptr);

  unsigned char *b = writeBuffer;

  int sizeX = w;
  int sizeY = h;
  int y;
  int x;

  unsigned short *p = (unsigned short *)pix;
  for(y = 0; y < sizeY; y++) 
  {
     for(x = 0; x < sizeX; x++) 
     {
       unsigned short v = p[x];
  
       *b++ = ((v & systemRedMask  ) >> systemRedShift  ) << 3; // R
       *b++ = ((v & systemGreenMask) >> systemGreenShift) << 2; // G 
       *b++ = ((v & systemBlueMask ) >> systemBlueShift ) << 3; // B
     }
     p += surface->pitch / 2;
     png_write_row(png_ptr,writeBuffer);
     b = writeBuffer;
  }

  png_write_end(png_ptr, info_ptr);

  png_destroy_write_struct(&png_ptr, &info_ptr);

  fclose(f);
  return 1;
}


static void CreateScreenshot(void)
{
	int w, h;

  if(current_screenshot != NULL)
  {
    SDL_FreeSurface(current_screenshot);
    current_screenshot = NULL;
  }

  if(prSDLScreen != NULL) {
	  w=prSDLScreen->w;
	  h=prSDLScreen->h;
	  current_screenshot = SDL_CreateRGBSurfaceFrom(prSDLScreen->pixels, w, h, prSDLScreen->format->BitsPerPixel, prSDLScreen->pitch,
	    prSDLScreen->format->Rmask, prSDLScreen->format->Gmask, prSDLScreen->format->Bmask, prSDLScreen->format->Amask);
  }
}


static int save_thumb(char *path)
{
	int ret = 0;
	if(current_screenshot != NULL)
	{
	  ret = save_png(current_screenshot, path);
	  SDL_FreeSurface(current_screenshot);
	  current_screenshot = NULL;
	}
	return ret;
}


bool vsync_switchmode (int hz)
{
	int changed_height = changed_prefs.gfx_monitor.gfx_size.height;
	struct amigadisplay *ad = &adisplays;
	
	if (hz >= 55)
		hz = 60;
	else
		hz = 50;

  if(hz == 50 && currVSyncRate == 60)
  {
    // Switch from NTSC -> PAL
    switch(changed_height) {
      case 200: changed_height = 240; break;
      case 216: changed_height = 262; break;
      case 240: changed_height = 270; break;
      case 256: changed_height = 270; break;
      case 262: changed_height = 270; break;
      case 270: changed_height = 270; break;
    }
  }
  else if(hz == 60 && currVSyncRate == 50)
  {
    // Switch from PAL -> NTSC
    switch(changed_height) {
      case 200: changed_height = 200; break;
      case 216: changed_height = 200; break;
      case 240: changed_height = 200; break;
      case 256: changed_height = 216; break;
      case 262: changed_height = 216; break;
      case 270: changed_height = 240; break;
    }
  }
  
  if(hz != currVSyncRate) 
  {
    SetVSyncRate(hz);
  	black_screen_now();
    fpscounter_reset();
    time_per_frame = 1000 * 1000 / (hz);
  }
  
  if(!ad->picasso_on && !ad->picasso_requested_on)
    changed_prefs.gfx_monitor.gfx_size.height = changed_height;
  
  return true;
}


bool target_graphics_buffer_update (void)
{
  bool rate_changed = false;
  
  if(currprefs.gfx_monitor.gfx_size.height != changed_prefs.gfx_monitor.gfx_size.height)
  {
    update_display(&changed_prefs);
    rate_changed = true;
  }

	if(rate_changed)
  {
  	black_screen_now();
    fpscounter_reset();
    time_per_frame = 1000 * 1000 / (currprefs.chipset_refreshrate);
  }

  return true;
}

void target_detect_displaysize(void)
{
	const SDL_VideoInfo *vid_info;

	if ((vid_info = SDL_GetVideoInfo())) {
    nativeScreenWidth = vid_info->current_w;
    nativeScreenHeight = vid_info->current_h;
		nativeScreenDepth = vid_info->vfmt->BitsPerPixel;
  }
#ifdef LINUX_HOST
  /* The screen is always opened with 16 bits (open_screen()), as on Android,
     where the wrapper reports 16 bits as well. A PC desktop has 32, which made
     RTG convert to 32 bits into a 16-bit surface - twice its size. */
  nativeScreenDepth = 16;
#endif
}

#ifdef PICASSO96


int picasso_palette (struct MyCLUTEntry *CLUT, uae_u32 *clut)
{
	int changed = 0;
	
	for (int i = 0; i < 256; i++) {
    int r = CLUT[i].Red;
    int g = CLUT[i].Green;
    int b = CLUT[i].Blue;
		int value = (r << 16 | g << 8 | b);
		uae_u32 v = CONVERT_RGB(value);
		if (v !=  clut[i]) {
			clut[i] = v;
			changed = 1;
		} 
	}
	return changed;
}

static int resolution_compare (const void *a, const void *b)
{
  struct PicassoResolution *ma = (struct PicassoResolution *)a;
  struct PicassoResolution *mb = (struct PicassoResolution *)b;
  // Portrait modes last, as in picasso96.cpp, for the IDs of the others
  int pa = ma->res.height > ma->res.width, pb = mb->res.height > mb->res.width;
  if (pa != pb)
    return pa - pb;
  if (ma->res.width < mb->res.width)
  	return -1;
  if (ma->res.width > mb->res.width)
  	return 1;
  if (ma->res.height < mb->res.height)
  	return -1;
  if (ma->res.height > mb->res.height)
  	return 1;
  return ma->depth - mb->depth;
}
static void sortmodes (void)
{
  int	i = 0, idx = -1;
  int pw = -1, ph = -1;
  while (DisplayModes[i].depth >= 0)
  	i++;
  qsort (DisplayModes, i, sizeof (struct PicassoResolution), resolution_compare);
  for (i = 0; DisplayModes[i].depth >= 0; i++) {
  	if (DisplayModes[i].res.height != ph || DisplayModes[i].res.width != pw) {
	    ph = DisplayModes[i].res.height;
	    pw = DisplayModes[i].res.width;
	    idx++;
	  }
	  DisplayModes[i].residx = idx;
  }
}

static void modesList (void)
{
  int i, j;

  i = 0;
  while (DisplayModes[i].depth >= 0) {
  	write_log ("%d: %s (", i, DisplayModes[i].name);
  	j = 0;
  	while (DisplayModes[i].refresh[j] > 0) {
	    if (j > 0)
	    	write_log (",");
	    write_log ("%d", DisplayModes[i].refresh[j]);
	    j++;
	  }
	  write_log (")\n");
	  i++;
  }
}

extern int rtg_portrait_modes;

void picasso_InitResolutions (void)
{
  struct MultiDisplay *md1;
  int i, count = 0;
  char tmp[200];
  int bit_idx;
  /* the fixed ones, and those in the shape of the device and of a monitor:
     five each, the last the screen's own size */
#define SHAPED_MODES 10
#define PORTRAIT_MODES 4
  int mode_width[MAX_SCREEN_MODES + SHAPED_MODES + PORTRAIT_MODES];
  int mode_height[MAX_SCREEN_MODES + SHAPED_MODES + PORTRAIT_MODES];
  int num_portrait = 0;
  int num_modes = 0;
  int bits[] = { 8, 16, 32 };
  
  Displays[0].primary = 1;
  Displays[0].disabled = 0;
  Displays[0].rect.left = 0;
  Displays[0].rect.top = 0;
  Displays[0].rect.right = 800;
  Displays[0].rect.bottom = 480;
  sprintf (tmp, "%s (%d*%d)", "Display", Displays[0].rect.right, Displays[0].rect.bottom);
  Displays[0].name = my_strdup(tmp);
  Displays[0].name2 = my_strdup("Display");

  md1 = Displays;
  DisplayModes = md1->DisplayModes = xmalloc (struct PicassoResolution, MAX_PICASSO_MODES);

  for (i = 0; i < MAX_SCREEN_MODES; i++) {
    mode_width[num_modes] = x_size_table[i];
    mode_height[num_modes] = y_size_table[i];
    num_modes++;
  }

#ifdef ANDROID
  /* Not one of the sizes above has the shape of a phone or a tablet, so an RTG
     screen is always either stretched or left with bars down the sides. Offer a
     few that match this device: shown full screen they come out right with no
     correction at all, and nothing in the scaling has to know about them. */
  {
    static const int heights[] = { 480, 600, 800, 1024 };
    /* No video mode has been set yet, so SDL_ListModes() cannot be asked -
       the wrapper puts the real screen size in the environment instead. */
    const char *env_w = getenv("DISPLAY_RESOLUTION_WIDTH");
    const char *env_h = getenv("DISPLAY_RESOLUTION_HEIGHT");
    int screen_w = env_w != NULL ? atoi(env_w) : 0;
    int screen_h = env_h != NULL ? atoi(env_h) : 0;

    if (screen_w < screen_h) {
      int t = screen_w; screen_w = screen_h; screen_h = t;
    }
    /* An external monitor connected by now gets its shape too, and its own
       size. It cannot be told to change its mode, so that one fills it pixel
       for pixel. */
    int monitor_w, monitor_h;
    SDL_ANDROID_ExternalMonitorSize(&monitor_w, &monitor_h);
    for (int shape = 0; shape < 2; shape++) {
    if (shape == 1) {
      if (monitor_w <= 0 || monitor_h <= 0)
        break;
      screen_w = monitor_w;
      screen_h = monitor_h;
    }
    if (screen_w > 0 && screen_h > 0) {
      int k;

      for (k = 0; k < 5 && num_modes < MAX_SCREEN_MODES + SHAPED_MODES; k++) {
        /* The last, the screen's own size, is the one shown pixel for
           pixel: on the device too, where HostBrowser opens its screen of
           its own in it, for pages as sharp as the device draws them */
        int h = k < 4 ? heights[k] : screen_h;
        /* Picasso96 wants the width in multiples of 16 - every size in the
           table above is one, and 600x400 came out as the one generated size
           that was not, and was the one mode that would not start. The
           fraction of a percent the rounding costs is not visible. */
        int w = ((h * screen_w / screen_h) + 8) & ~15;
        int j, already = 0;

        /* Generated shapes narrower than 640 came out as screens that
           scrolled when these were added, so a height that cannot reach 640
           across is left out. This is about the odd widths made here: the
           320 wide modes in the fixed table open as they should.
           A shape more than twice as tall as the screen is left out too:
           shown full screen it would be shrunk by more than half, and text
           on it is no longer readable. Only screens under 512 lines lose
           anything, the 1024 high shape. amiberry uses the same rule, so
           the two offer the same modes. */
        if (w < 640 || h > screen_h * 2)
          continue;
        for (j = 0; j < num_modes; j++) {
          if (mode_width[j] == w && mode_height[j] == h)
            already = 1;
        }
        if (already)
          continue;
        mode_width[num_modes] = w;
        mode_height[num_modes] = h;
        num_modes++;
      }
    }
    }

    /* The device's shape stood up, for the portrait orientation: the same
       widths as the landscape heights, from 640 up (narrower generated
       shapes scrolled), and the screen's own size. Only for the device -
       a monitor does not turn. Off by default: then the list is as before. */
    if (rtg_portrait_modes && screen_w > 0 && screen_h > 0) {
      static const int widths[] = { 640, 800, 1024 };
      for (int k = 0; k < PORTRAIT_MODES; k++) {
        int w = k < 3 ? widths[k] : ((screen_h + 8) & ~15);
        int h = k < 3 ? w * screen_w / screen_h : screen_w;
        int j, already = 0;
        if (w > screen_h + 15 || h > screen_w * 2)
          continue;
        for (j = 0; j < num_modes; j++) {
          if (mode_width[j] == w && mode_height[j] == h)
            already = 1;
        }
        if (already)
          continue;
        mode_width[num_modes] = w;
        mode_height[num_modes] = h;
        num_modes++;
        num_portrait++;
      }
    }
  }
#endif

  /* SDL's largest mode is the size of its window when it started - with the
     menu's 4:3 on, narrower than the device - and grows to the device's own
     size with the first mode set. The list is made before that, so a mode
     the device holds is taken without asking SDL: else the device's own size
     was there or not by how the app had started. */
  int device_w = 0, device_h = 0;
#ifdef ANDROIDSDL
  device_native_size(&device_w, &device_h);
#endif
  for (i = 0; i < num_modes && count < MAX_PICASSO_MODES; i++) {
    for(bit_idx = 0; bit_idx < 3; ++bit_idx) {
      int bitdepth = bits[bit_idx];
      int bit_unit = (bitdepth + 1) & 0xF8;
      int rgbFormat = (bitdepth == 8 ? RGBFB_CLUT : (bitdepth == 16 ? RGBFB_R5G6B5 : RGBFB_A8R8G8B8));
      int pixelFormat = 1 << rgbFormat;
  	  pixelFormat |= RGBFF_CHUNKY;
      
  	  // A portrait mode was made from the device's size, so it fits it turned
  	  bool portrait = i >= num_modes - num_portrait;
  	  if ((mode_width[i] <= device_w && mode_height[i] <= device_h) || portrait ||
  	      SDL_VideoModeOK (mode_width[i], mode_height[i], 16, SDL_SWSURFACE))
  	  {
  	    DisplayModes[count].res.width = mode_width[i];
  	    DisplayModes[count].res.height = mode_height[i];
  	    DisplayModes[count].depth = bit_unit >> 3;
        DisplayModes[count].refresh[0] = 50;
        DisplayModes[count].refresh[1] = 60;
        DisplayModes[count].refresh[2] = 0;
        DisplayModes[count].colormodes = pixelFormat;
        sprintf(DisplayModes[count].name, "%dx%d, %d-bit",
  	      DisplayModes[count].res.width, DisplayModes[count].res.height, DisplayModes[count].depth * 8);
  
  	    count++;
      }
    }
  }
  DisplayModes[count].depth = -1;
  sortmodes();
  modesList();
  DisplayModes = Displays[0].DisplayModes;
}


// The list again, after "Portrait RTG modes" changed in the menu. The Amiga
// takes it at boot (picasso96_alloc), so before the emulation has started
// only: the menu keeps the option disabled while it runs.
void picasso_RebuildResolutions (void)
{
  if (Displays[0].DisplayModes != NULL) {
    xfree (Displays[0].DisplayModes);
    Displays[0].DisplayModes = NULL;
  }
  xfree (Displays[0].name);
  xfree (Displays[0].name2);
  Displays[0].name = Displays[0].name2 = NULL;
  picasso_InitResolutions ();
}


void gfx_set_picasso_state (int on)
{
	if (on == screen_is_picasso)
		return;

	screen_is_picasso = on;
  open_screen(&currprefs);
  if(prSDLScreen != NULL)
    picasso_vidinfo.rowbytes	= prSDLScreen->pitch;
}

void gfx_set_picasso_modeinfo (uae_u32 w, uae_u32 h, uae_u32 depth, RGBFTYPE rgbfmt)
{
	depth >>= 3;
	if (((unsigned)picasso_vidinfo.width == w) &&
	  ((unsigned)picasso_vidinfo.height == h) &&
	  ((unsigned)picasso_vidinfo.depth == depth) &&
	  (picasso_vidinfo.selected_rgbformat == rgbfmt))
		return;

	picasso_vidinfo.selected_rgbformat = rgbfmt;
	picasso_vidinfo.width = w;
	picasso_vidinfo.height = h;
	picasso_vidinfo.depth = nativeScreenDepth;
	picasso_vidinfo.extra_mem = 1;

	picasso_vidinfo.pixbytes = nativeScreenDepth / 8;
	if (screen_is_picasso) {
		open_screen(&currprefs);
  	if(prSDLScreen != NULL)
  		picasso_vidinfo.rowbytes	= prSDLScreen->pitch;
  	if(nativeScreenDepth <= 16)
		  picasso_vidinfo.rgbformat = RGBFB_R5G6B5;
		else if(nativeScreenDepth <= 24)
		  picasso_vidinfo.rgbformat = RGBFB_R8G8B8;
    else
		  picasso_vidinfo.rgbformat = RGBFB_A8R8G8B8;
	}
}

uae_u8 *gfx_lock_picasso (void)
{
  if(prSDLScreen == NULL || screen_is_picasso == 0)
    return NULL;
  SDL_LockSurface(prSDLScreen);
  picasso_vidinfo.rowbytes = prSDLScreen->pitch;
  return (uae_u8 *)prSDLScreen->pixels;
}

void gfx_unlock_picasso (bool dorender)
{
  SDL_UnlockSurface(prSDLScreen);
  if(dorender)
  {
    render_screen();
    show_screen(0);
  }
}

void gfx_set_picasso_colors(RGBFTYPE rgbfmt)
{
	alloc_colors_picasso(red_bits, green_bits, blue_bits, red_shift, green_shift, blue_shift, rgbfmt, p96_rgbx16);
}

#endif // PICASSO96
