#include <SDL/SDL_main.h>
#include "sysconfig.h"
#include "sysdeps.h"
#include "config.h"
#include "uae.h"
#include "options.h"
#include "include/memory-uae.h"
#include "inputdevice.h"
#include "keyboard.h"
#include "rtgmodes.h"
#include "savestate.h"
#include "gfxboard.h"
#include "keybuf.h"
#ifdef ANDROIDSDL
#include <SDL_android.h>
#include <SDL_screenkeyboard.h>
#endif

extern bool input_initialize_alldevices (void);
#ifdef ANDROIDSDL
extern void onscreen_default_positions(struct uae_prefs *p);
#endif

static int delayed_mousebutton = 0;
static int doStylusRightClick = 0;

// The wrapper puts its cursor in the middle of each new screen, but SDL keeps
// the position it had before (in the menu, or on the previous screen), and the
// emulation moves the Amiga pointer by the difference between SDL's positions:
// the first touch or movement after the system started made the pointer leap
// from its corner by that distance - the screen is opened more than once at the
// start, in other sizes. Move SDL's cursor to the wrapper's and drop the motion
// events that have queued up, stale ones and the one this move makes.
#ifdef ANDROIDSDL
extern "C" int SDL_ANDROID_currentMouseX, SDL_ANDROID_currentMouseY;
#endif

void sync_mouse_position(void)
{
#ifdef ANDROIDSDL
  if (SDL_GetVideoSurface() == NULL)
    return;
  SDL_WarpMouse(SDL_ANDROID_currentMouseX, SDL_ANDROID_currentMouseY);
  SDL_PumpEvents();
  SDL_Event ev;
  while (SDL_PeepEvents(&ev, 1, SDL_GETEVENT, SDL_MOUSEMOTIONMASK) > 0)
    ;
#endif
}

int defaultCpuSpeed = 600;
static bool cpuSpeedChanged = false;
static int lastCpuSpeed = 600;


static int getDefaultCpuSpeed(void)
{
  int speed = 600;
  FILE* f = fopen ("/etc/pandora/conf/cpu.conf", "rt");
  if(f)
  {
    char line[128];
    for(int i=0; i<6; ++i)
    {
      fscanf(f, "%s\n", &line);
      if(strncmp(line, "default:", 8) == 0)
      {
        int value = 0;
        sscanf(line, "default:%d", &value);
        if(value > 500 && value < 1200)
        {
          speed = value;
        }
      }
    }
    fclose(f);
  }
  return speed;
}


static void setCpuSpeed()
{
	char speedCmd[128];

  currprefs.pandora_cpu_speed = changed_prefs.pandora_cpu_speed;

	if(currprefs.pandora_cpu_speed != lastCpuSpeed)
	{
#ifndef LINUX_HOST /* the Pandora's own CPU clock, not to be touched on a PC */
		snprintf((char*)speedCmd, 127, "unset DISPLAY; echo y | sudo -n /usr/pandora/scripts/op_cpuspeed.sh %d", currprefs.pandora_cpu_speed);
		system(speedCmd);
#endif
		lastCpuSpeed = currprefs.pandora_cpu_speed;
		cpuSpeedChanged = true;
	}
}


static void resetCpuSpeed(void)
{
  if(cpuSpeedChanged)
  {
    lastCpuSpeed = defaultCpuSpeed - 10;
    currprefs.pandora_cpu_speed = changed_prefs.pandora_cpu_speed = defaultCpuSpeed;
    setCpuSpeed();
  }
}


void target_default_options (struct uae_prefs *p, int type)
{
  p->gfx_monitor.gfx_size.y = OFFSET_Y_ADJUST;
  p->pandora_cpu_speed = defaultCpuSpeed;
  
  p->pandora_tapDelay = 5; // short: with mousehack, a tap clicks soon after the pointer is there
  p->automount_cddrives = true;

	/* The same formats amiberry offers, so a mode saved in one works in the
	   other. 16 bit is the little-endian R5G6B5PC that real boards and WinUAE
	   use too, rather than the big-endian R5G6B5. */
	p->picasso96_modeflags = RGBFF_CLUT | RGBFF_R5G6B5PC | RGBFF_R8G8B8A8;
	
#ifdef ANDROIDSDL
	p->onScreen = 1;
	p->onScreen_textinput = 1;
	p->onScreen_dpad = 1;
	p->onScreen_button1 = 1;
	p->onScreen_button2 = 1;
	p->onScreen_button3 = 1;
	p->onScreen_button4 = 1;
	p->onScreen_button5 = 0;
	p->onScreen_button6 = 0;
	p->custom_position = 0;
	p->onScreen_size = 100;
	/* Simple theme, tiny controls. The theme is also TouchscreenKeysTheme in
	   AndroidAppSettings.cfg, so that the wrapper starts with it; the sizes
	   reach the wrapper from here (update_onscreen_appearance()). */
	p->onScreen_theme = 1;
	p->onScreen_controlsize = 3;
	p->onScreen_drawsize = 2;
	p->onScreen_transparency = 2;
	p->keepAspectRatio = 1;
	p->externalMonitor = 0;
	p->orientation = 0;
	p->onScreen_dpad_mode = 0;
	onscreen_default_positions(p);
	p->extfilter = 1;
	p->quickSwitch = 0;
	p->floatingJoystick = 0;
	p->disableMenuVKeyb = 0;
	p->reset_delay = 0;
	p->mouseWithDpad = 0;
	p->mouseWithDpadSpeed = 1;
	p->mouseWithDpadAccel = 0;
	p->mouseButtonsAB = 0;
	p->mouseHoldClick = 350; // about the old drag before androidsdl 7c75c4704, without its stray drags
	p->mouseTapTolerance = 1; // small: double taps get through, with few stray drags at 350 ms
#endif
	p->midi_serial = false;
	
	p->cr[0].index = 0;
	p->cr[0].rate = 60.0;
	p->cr[0].ntsc = 1;
}


void target_fixup_options (struct uae_prefs *p)
{
	p->rtgboards[0].rtgmem_type = GFXBOARD_UAE_Z3;

	if(z3base_adr == Z3BASE_REAL) {
  	// map Z3 memory at real address (0x40000000)
  	p->z3_mapping_mode = Z3MAPPING_REAL;
    p->z3autoconfig_start = z3base_adr;
	} else {
	  // map Z3 memory at UAE address (0x10000000)
  	p->z3_mapping_mode = Z3MAPPING_UAE;
    p->z3autoconfig_start = z3base_adr;
	}

  if(p->cs_cd32cd && p->cs_cd32nvram && (p->cs_compatible == CP_GENERIC || p->cs_compatible == 0)) {
    // Old config without cs_compatible, but other cd32-flags
    p->cs_compatible = CP_CD32;
    built_in_chipset_prefs(p);
  }

  if(p->cs_cd32cd && p->cartfile[0]) {
    p->cs_cd32fmv = 1;
  }

  // The CD drive is mounted as CD0: through uaescsi.device, so that needs to
  // be on (as WinUAE does for map_cd_drives). Not on a CD32 or a CDTV, whose
  // own drive the CD is.
  if(p->automount_cddrives && p->cdslots[0].inuse && !p->cs_cd32cd && !p->cs_cdtvcd && !p->scsi)
    p->scsi = 1;
  
	p->picasso96_modeflags = RGBFF_CLUT | RGBFF_R5G6B5PC | RGBFF_R8G8B8A8;
  p->gfx_resolution = p->gfx_monitor.gfx_size.width > 600 ? 1 : 0;

  if(p->cachesize > 0)
    p->fpu_no_unimplemented = 0;
  else
    p->fpu_no_unimplemented = 1;
  
  fix_apmodes(p);

	setCpuSpeed();
}


void target_save_options (struct zfile *f, struct uae_prefs *p)
{
  cfgfile_write (f, "pandora.cpu_speed", "%d", p->pandora_cpu_speed);
  cfgfile_write (f, "pandora.tap_delay", "%d", p->pandora_tapDelay);
#ifdef ANDROIDSDL
  cfgfile_write (f, "pandora.onscreen", "%d", p->onScreen);
  cfgfile_write (f, "pandora.onscreen_textinput", "%d", p->onScreen_textinput);
  cfgfile_write (f, "pandora.onscreen_dpad", "%d", p->onScreen_dpad);
  cfgfile_write (f, "pandora.onscreen_button1", "%d", p->onScreen_button1);
  cfgfile_write (f, "pandora.onscreen_button2", "%d", p->onScreen_button2);
  cfgfile_write (f, "pandora.onscreen_button3", "%d", p->onScreen_button3);
  cfgfile_write (f, "pandora.onscreen_button4", "%d", p->onScreen_button4);
  cfgfile_write (f, "pandora.onscreen_button5", "%d", p->onScreen_button5);
  cfgfile_write (f, "pandora.onscreen_button6", "%d", p->onScreen_button6);
  cfgfile_write (f, "pandora.custom_position", "%d", p->custom_position);
  cfgfile_write (f, "pandora.onscreen_size", "%d", p->onScreen_size);
  cfgfile_write (f, "pandora.onscreen_theme", "%d", p->onScreen_theme);
  cfgfile_write (f, "pandora.onscreen_controlsize", "%d", p->onScreen_controlsize);
  cfgfile_write (f, "pandora.onscreen_drawsize", "%d", p->onScreen_drawsize);
  cfgfile_write (f, "pandora.onscreen_transparency", "%d", p->onScreen_transparency);
  cfgfile_write (f, "pandora.keepaspectratio", "%d", p->keepAspectRatio);
  cfgfile_write (f, "pandora.external_monitor", "%d", p->externalMonitor);
  cfgfile_write (f, "pandora.orientation", "%d", p->orientation);
  cfgfile_write (f, "pandora.onscreen_dpad_mode", "%d", p->onScreen_dpad_mode);
  cfgfile_write (f, "pandora.pos_x_textinput", "%d", p->pos_x_textinput);
  cfgfile_write (f, "pandora.pos_y_textinput", "%d", p->pos_y_textinput);
  cfgfile_write (f, "pandora.pos_x_dpad", "%d", p->pos_x_dpad);
  cfgfile_write (f, "pandora.pos_y_dpad", "%d", p->pos_y_dpad);
  cfgfile_write (f, "pandora.pos_x_button1", "%d", p->pos_x_button1);
  cfgfile_write (f, "pandora.pos_y_button1", "%d", p->pos_y_button1);
  cfgfile_write (f, "pandora.pos_x_button2", "%d", p->pos_x_button2);
  cfgfile_write (f, "pandora.pos_y_button2", "%d", p->pos_y_button2);
  cfgfile_write (f, "pandora.pos_x_button3", "%d", p->pos_x_button3);
  cfgfile_write (f, "pandora.pos_y_button3", "%d", p->pos_y_button3);
  cfgfile_write (f, "pandora.pos_x_button4", "%d", p->pos_x_button4);
  cfgfile_write (f, "pandora.pos_y_button4", "%d", p->pos_y_button4);
  cfgfile_write (f, "pandora.pos_x_button5", "%d", p->pos_x_button5);
  cfgfile_write (f, "pandora.pos_y_button5", "%d", p->pos_y_button5);
  cfgfile_write (f, "pandora.pos_x_button6", "%d", p->pos_x_button6);
  cfgfile_write (f, "pandora.pos_y_button6", "%d", p->pos_y_button6);
  cfgfile_write (f, "pandora.floating_joystick", "%d", p->floatingJoystick);
  cfgfile_write (f, "pandora.disable_menu_vkeyb", "%d", p->disableMenuVKeyb);
  cfgfile_write (f, "pandora.reset_delay", "%d", p->reset_delay);
  cfgfile_write (f, "pandora.mouse_with_dpad", "%d", p->mouseWithDpad);
  cfgfile_write (f, "pandora.mouse_with_dpad_speed", "%d", p->mouseWithDpadSpeed);
  cfgfile_write (f, "pandora.mouse_with_dpad_accel", "%d", p->mouseWithDpadAccel);
  cfgfile_write (f, "pandora.mouse_buttons_ab", "%d", p->mouseButtonsAB);
  cfgfile_write (f, "pandora.mouse_hold_click", "%d", p->mouseHoldClick);
  cfgfile_write (f, "pandora.mouse_tap_tolerance", "%d", p->mouseTapTolerance);
#endif
  cfgfile_write_bool (f, "pandora.midi", p->midi_serial);
  cfgfile_write_bool (f, "pandora.map_cd_drives", p->automount_cddrives);
}


int target_parse_option (struct uae_prefs *p, const char *option, const char *value)
{
  int result = (cfgfile_intval (option, value, "cpu_speed", &p->pandora_cpu_speed, 1)
    || cfgfile_intval (option, value, "tap_delay", &p->pandora_tapDelay, 1)
    || cfgfile_yesno (option, value, "map_cd_drives", &p->automount_cddrives)
#ifdef ANDROIDSDL
    || cfgfile_intval (option, value, "onscreen", &p->onScreen, 1)
    || cfgfile_intval (option, value, "onscreen_textinput", &p->onScreen_textinput, 1)
    || cfgfile_intval (option, value, "onscreen_dpad", &p->onScreen_dpad, 1)
    || cfgfile_intval (option, value, "onscreen_button1", &p->onScreen_button1, 1)
    || cfgfile_intval (option, value, "onscreen_button2", &p->onScreen_button2, 1)
    || cfgfile_intval (option, value, "onscreen_button3", &p->onScreen_button3, 1)
    || cfgfile_intval (option, value, "onscreen_button4", &p->onScreen_button4, 1)
    || cfgfile_intval (option, value, "onscreen_button5", &p->onScreen_button5, 1)
    || cfgfile_intval (option, value, "onscreen_button6", &p->onScreen_button6, 1)
    || cfgfile_intval (option, value, "custom_position", &p->custom_position, 1)
    || cfgfile_intval (option, value, "onscreen_size", &p->onScreen_size, 1)
    || cfgfile_intval (option, value, "onscreen_theme", &p->onScreen_theme, 1)
    || cfgfile_intval (option, value, "onscreen_controlsize", &p->onScreen_controlsize, 1)
    || cfgfile_intval (option, value, "onscreen_drawsize", &p->onScreen_drawsize, 1)
    || cfgfile_intval (option, value, "onscreen_transparency", &p->onScreen_transparency, 1)
    || cfgfile_intval (option, value, "keepaspectratio", &p->keepAspectRatio, 1)
    || cfgfile_intval (option, value, "external_monitor", &p->externalMonitor, 1)
    || cfgfile_intval (option, value, "orientation", &p->orientation, 1)
    || cfgfile_intval (option, value, "onscreen_dpad_mode", &p->onScreen_dpad_mode, 1)
    || cfgfile_intval (option, value, "pos_x_textinput", &p->pos_x_textinput, 1)
    || cfgfile_intval (option, value, "pos_y_textinput", &p->pos_y_textinput, 1)
    || cfgfile_intval (option, value, "pos_x_dpad", &p->pos_x_dpad, 1)
    || cfgfile_intval (option, value, "pos_y_dpad", &p->pos_y_dpad, 1)
    || cfgfile_intval (option, value, "pos_x_button1", &p->pos_x_button1, 1)
    || cfgfile_intval (option, value, "pos_y_button1", &p->pos_y_button1, 1)
    || cfgfile_intval (option, value, "pos_x_button2", &p->pos_x_button2, 1)
    || cfgfile_intval (option, value, "pos_y_button2", &p->pos_y_button2, 1)
    || cfgfile_intval (option, value, "pos_x_button3", &p->pos_x_button3, 1)
    || cfgfile_intval (option, value, "pos_y_button3", &p->pos_y_button3, 1)
    || cfgfile_intval (option, value, "pos_x_button4", &p->pos_x_button4, 1)
    || cfgfile_intval (option, value, "pos_y_button4", &p->pos_y_button4, 1)
    || cfgfile_intval (option, value, "pos_x_button5", &p->pos_x_button5, 1)
    || cfgfile_intval (option, value, "pos_y_button5", &p->pos_y_button5, 1)
    || cfgfile_intval (option, value, "pos_x_button6", &p->pos_x_button6, 1)
    || cfgfile_intval (option, value, "pos_y_button6", &p->pos_y_button6, 1)
    || cfgfile_intval (option, value, "floating_joystick", &p->floatingJoystick, 1)
    || cfgfile_intval (option, value, "disable_menu_vkeyb", &p->disableMenuVKeyb, 1)
    || cfgfile_intval (option, value, "reset_delay", &p->reset_delay, 1)
    || cfgfile_intval (option, value, "mouse_with_dpad", &p->mouseWithDpad, 1)
    || cfgfile_intval (option, value, "mouse_with_dpad_speed", &p->mouseWithDpadSpeed, 1)
    || cfgfile_intval (option, value, "mouse_with_dpad_accel", &p->mouseWithDpadAccel, 1)
    || cfgfile_intval (option, value, "mouse_buttons_ab", &p->mouseButtonsAB, 1)
    || cfgfile_intval (option, value, "mouse_hold_click", &p->mouseHoldClick, 1)
    || cfgfile_intval (option, value, "mouse_tap_tolerance", &p->mouseTapTolerance, 1)
#endif
    );
  if(!result)
    result = cfgfile_yesno (option, value, "midi", &p->midi_serial);
  if(!result) {
    result = cfgfile_intval (option, value, "move_y", &p->gfx_monitor.gfx_size.y, 1); // For compatibility only
    if(result)
      p->gfx_monitor.gfx_size.y += OFFSET_Y_ADJUST;
  }

  return result;
}


static void moveVertical(int value)
{
	changed_prefs.gfx_monitor.gfx_size.y += value;
	if(changed_prefs.gfx_monitor.gfx_size.y < -16 + OFFSET_Y_ADJUST)
		changed_prefs.gfx_monitor.gfx_size.y = -16 + OFFSET_Y_ADJUST;
	else if(changed_prefs.gfx_monitor.gfx_size.y > 16 + OFFSET_Y_ADJUST)
		changed_prefs.gfx_monitor.gfx_size.y = 16 + OFFSET_Y_ADJUST;
}


static bool handle_internal_functions(int sdlkeycode, int sdlmodifier)
{
  int i;
#if defined(ANDROIDSDL) || defined(LINUX_HOST)
  if (sdlkeycode == SDLK_F12) { // Select key
#else
  if (sdlkeycode == SDLK_LCTRL) { // Select key
#endif
    inputdevice_add_inputcode (AKS_ENTERGUI, 1, NULL);
    return true;
  }

  if(sdlmodifier == (KMOD_RCTRL | KMOD_RSHIFT)) {
    // Left and right shoulder
    switch(sdlkeycode) {
      case SDLK_UP:  // Left and right shoulder + UP -> move display up
        moveVertical(1);
        return true;
  				        
      case SDLK_DOWN:  // Left and right shoulder + DOWN -> move display down
        moveVertical(-1);
        return true;
  				        
      case SDLK_1:
      case SDLK_2:
      case SDLK_3:
      case SDLK_4:
      case SDLK_5:
      case SDLK_6:
        // Change display height direct
        changed_prefs.gfx_monitor.gfx_size.height = amigaheight_values[sdlkeycode - SDLK_1];
        update_display(&changed_prefs);
        return true;

      case SDLK_9:  // Select next lower display height
  			for(i=0; i<AMIGAHEIGHT_COUNT; ++i) {
  			  if(currprefs.gfx_monitor.gfx_size.height == amigaheight_values[i]) {
  		      if(i > 0)
  		        changed_prefs.gfx_monitor.gfx_size.height = amigaheight_values[i - 1];
  		      else
  		        changed_prefs.gfx_monitor.gfx_size.height = amigaheight_values[AMIGAHEIGHT_COUNT - 1];
  		      break;
  		    }
  			}
  			update_display(&changed_prefs);
        return true;

      case SDLK_0:  // Select next higher display height
  			for(i=0; i<AMIGAHEIGHT_COUNT; ++i) {
  			  if(currprefs.gfx_monitor.gfx_size.height == amigaheight_values[i]) {
  		      if(i < AMIGAHEIGHT_COUNT - 1)
  		        changed_prefs.gfx_monitor.gfx_size.height = amigaheight_values[i + 1];
  		      else
  		        changed_prefs.gfx_monitor.gfx_size.height = amigaheight_values[0];
  		      break;
  		    }
  			}
  			update_display(&changed_prefs);
        return true;

      case SDLK_w:  // Select next display width
  			for(i=0; i<AMIGAWIDTH_COUNT; ++i) {
  			  if(currprefs.gfx_monitor.gfx_size.width == amigawidth_values[i]) {
  		      if(i < AMIGAWIDTH_COUNT - 1)
  		        changed_prefs.gfx_monitor.gfx_size.width = amigawidth_values[i + 1];
  		      else
  		        changed_prefs.gfx_monitor.gfx_size.width = amigawidth_values[0];
  		      break;
  		    }
  			}
  			update_display(&changed_prefs);
        return true;

      case SDLK_r:
  		  // Toggle resolution (lores/hires)
  		  if(currprefs.gfx_monitor.gfx_size.width > 600)
  		    changed_prefs.gfx_monitor.gfx_size.width = currprefs.gfx_monitor.gfx_size.width / 2;
  		  else
  		    changed_prefs.gfx_monitor.gfx_size.width = currprefs.gfx_monitor.gfx_size.width * 2;
  			update_display(&changed_prefs);
        return true;
    }
  }

  if(sdlmodifier == KMOD_RSHIFT)
  {
    // Left shoulder
    switch(sdlmodifier) {
      case SDLK_d:  // Left shoulder + d -> toggle "Status line"
        changed_prefs.leds_on_screen = !changed_prefs.leds_on_screen;
        return true;
        
      case SDLK_f:  // Left shoulder + f -> toggle frameskip
        changed_prefs.gfx_framerate ? changed_prefs.gfx_framerate = 0 : changed_prefs.gfx_framerate = 1;
        set_config_changed();
        return true;
        
      case SDLK_s:  // Left shoulder + s -> store savestate
        savestate_initsave(savestate_fname);
  			save_state (savestate_fname, "...");
        savestate_state = STATE_DOSAVE;
        return true;
        
      case SDLK_l:  // Left shoulder + l -> load savestate
      	{
      		FILE *f=fopen(savestate_fname, "rb");
      		if(f)
      		{
      			fclose(f);
      			savestate_state = STATE_DORESTORE;
      		}
      	}
        return true;

#ifdef ACTION_REPLAY
      case SDLK_a:  // Left shoulder + a -> activate cardridge (Action Replay)
	      if(currprefs.cartfile[0] != '\0') {
		      inputdevice_add_inputcode (AKS_FREEZEBUTTON, 1, NULL);
          return true;
	      }
      	break;
#endif
    }
  }

  return false;
}


// This functions returns the Amiga key code (AK_...) and maybe changes modifier
static int translate_pandora_keys(int sdlkeycode, int *sdlmodifier)
{
  /* In cursor key mode the d-pad has to reach the Amiga as cursor keys on its
     own. Until now that only happened while the right shoulder was held, which
     is the sole path that ever produced AK_UP and friends - so switching the
     joystick feed off alone left the d-pad doing nothing at all. */
#ifdef ANDROIDSDL
  if (changed_prefs.onScreen_dpad_mode == 1) {
#else
  if (false) {
#endif
    switch(sdlkeycode) {
      case SDLK_UP:
        return AK_UP;
      case SDLK_DOWN:
        return AK_DN;
      case SDLK_LEFT:
        return AK_LF;
      case SDLK_RIGHT:
        return AK_RT;
    }
  }

  if (*sdlmodifier == KMOD_RCTRL) {
    // Right shoulder button pressed
    switch(sdlkeycode) {
      // Right shoulder + dPad -> cursor keys
      case SDLK_UP:
        *sdlmodifier = KMOD_NONE;
        return AK_UP;
      case SDLK_DOWN:
        *sdlmodifier = KMOD_NONE;
        return AK_DN;
      case SDLK_LEFT:
        *sdlmodifier = KMOD_NONE;
        return AK_LF;
      case SDLK_RIGHT:
        *sdlmodifier = KMOD_NONE;
        return AK_RT;

      case SDLK_HOME: // Right shoulder + button A -> CTRL
        *sdlmodifier = KMOD_NONE;
        return AK_CTRL;

      case SDLK_END:  // Right shoulder + button B -> left ALT
        *sdlmodifier = KMOD_NONE;
        return AK_LALT;

      case SDLK_PAGEDOWN: // Right shoulder + button X -> HELP
        *sdlmodifier = KMOD_NONE;
        return AK_HELP;
    }
  }

#if !defined(ANDROIDSDL) && !defined(LINUX_HOST)
  /* The Pandora's own keyboard gives brackets and the tilde with Shift and a
     digit. Any other keyboard means @, #, $, ( and ) by that (issue #52). */
  if(*sdlmodifier == KMOD_LSHIFT) {
    // Shift button pressed
    switch(sdlkeycode) {
      case SDLK_2:              // '{'
        *sdlmodifier = KMOD_SHIFT;
        return AK_LBRACKET;
      
      case SDLK_3:              // '}'
        *sdlmodifier = KMOD_SHIFT;
        return AK_RBRACKET;
      
      case SDLK_4:              // '~'
        *sdlmodifier = KMOD_SHIFT;
        return AK_BACKQUOTE;

      case SDLK_9:              // '['
        *sdlmodifier = KMOD_NONE;
        return AK_LBRACKET;

      case SDLK_0:              // ']'
        *sdlmodifier = KMOD_NONE;
        return AK_RBRACKET;
    }
  }
#endif
  
  switch(sdlkeycode) {
    case SDLK_PAGEUP: // button Y -> Space
      // only as the Game Ports panel has it: Configuration #1-#3 map Y
      // themselves, as joystick button.3 or the Keyboard's BUTTON Y (issue #65)
      if (currprefs.input_selected_setting != GAMEPORT_INPUT_SETTINGS)
        return 0;
      *sdlmodifier = KMOD_NONE;
      return AK_SPC;

    case SDLK_EXCLAIM:
      *sdlmodifier = KMOD_SHIFT;
      return AK_1;

    case SDLK_QUOTEDBL:
      *sdlmodifier = KMOD_SHIFT;
      return AK_QUOTE;

    case SDLK_HASH:
      *sdlmodifier = KMOD_SHIFT;
      return AK_3;

    case SDLK_DOLLAR:
      *sdlmodifier = KMOD_SHIFT;
      return AK_4;

    case SDLK_AMPERSAND:
      *sdlmodifier = KMOD_SHIFT;
      return AK_7;

    case SDLK_LEFTPAREN:
      *sdlmodifier = KMOD_SHIFT;
      return AK_9;

    case SDLK_RIGHTPAREN:
      *sdlmodifier = KMOD_SHIFT;
      return AK_0;

    case SDLK_ASTERISK:
      *sdlmodifier = KMOD_SHIFT;
      return AK_8;

    case SDLK_PLUS:
      *sdlmodifier = KMOD_SHIFT;
      return AK_EQUAL;

    case SDLK_COLON:
      *sdlmodifier = KMOD_SHIFT;
      return AK_SEMICOLON;

    case SDLK_QUESTION:
      *sdlmodifier = KMOD_SHIFT;
      return AK_SLASH;

    case SDLK_AT:
      *sdlmodifier = KMOD_SHIFT;
      return AK_2;

    case SDLK_CARET:
      *sdlmodifier = KMOD_SHIFT;
      return AK_6;

    case SDLK_UNDERSCORE:
      *sdlmodifier = KMOD_SHIFT;
      return AK_MINUS;
          
    case 124: // code for '|'
      *sdlmodifier = KMOD_SHIFT;
      return AK_BACKSLASH;
  }  

  return 0;
}


/* "Keyboard: no joystick keys" (keyboard_amiga_only, of the app): the keys that
   stand in for the Pandora's controls - the cursor keys for its d-pad, Home,
   End, PgDn and PgUp for its A, B, X and Y, right Ctrl and left Alt for a
   shoulder button and Start - are Amiga keys and nothing else when they come
   from a keyboard, and the PC keys the Amiga lacks get WinUAE's meaning. The
   on-screen buttons and gamepads send the same keys and still work the
   joystick. The keys held down this way are kept out of read_joystick(). */
extern int keyboard_amiga_only;
bool keyboard_key_held[SDLK_LAST];

static bool key_from_keyboard(const SDL_KeyboardEvent &key)
{
#ifdef ANDROIDSDL
  return key.which == SDL_ANDROID_KEY_FROM_KEYBOARD;
#else
  return true;
#endif
}

/* The Amiga key for a keyboard key in that mode, 0 for none, -1 to treat it
   as before */
static int keyboard_amiga_key(int sym)
{
  switch(sym) {
    case SDLK_UP:         return AK_UP;
    case SDLK_DOWN:       return AK_DN;
    case SDLK_LEFT:       return AK_LF;
    case SDLK_RIGHT:      return AK_RT;
    case SDLK_LSHIFT:     return AK_LSH;
    case SDLK_RSHIFT:     return AK_RSH;
    case SDLK_LCTRL:
    case SDLK_RCTRL:      return AK_CTRL;
    case SDLK_LALT:       return AK_LALT;
    case SDLK_RALT:       return AK_RALT;
    case SDLK_LMETA:
    case SDLK_LSUPER:     return AK_LAMI;
    case SDLK_RMETA:
    case SDLK_RSUPER:
    case SDLK_MENU:       return AK_RAMI;
    case SDLK_CAPSLOCK:   return AK_CAPSLOCK;
    case SDLK_DELETE:     return AK_DEL;
    case SDLK_INSERT:     return AK_HELP;
    case SDLK_HOME:       return AK_RAMI;  // as in WinUAE
    case SDLK_PAGEDOWN:   return AK_HELP;  // as in WinUAE
    case SDLK_END:
    case SDLK_PAGEUP:     return 0;
    case SDLK_KP0:        return AK_NP0;
    case SDLK_KP1:        return AK_NP1;
    case SDLK_KP2:        return AK_NP2;
    case SDLK_KP3:        return AK_NP3;
    case SDLK_KP4:        return AK_NP4;
    case SDLK_KP5:        return AK_NP5;
    case SDLK_KP6:        return AK_NP6;
    case SDLK_KP7:        return AK_NP7;
    case SDLK_KP8:        return AK_NP8;
    case SDLK_KP9:        return AK_NP9;
    case SDLK_KP_DIVIDE:  return AK_NPDIV;
    case SDLK_KP_MULTIPLY: return AK_NPMUL;
    case SDLK_KP_MINUS:   return AK_NPSUB;
    case SDLK_KP_PLUS:    return AK_NPADD;
    case SDLK_KP_ENTER:   return AK_ENT;
    case SDLK_KP_PERIOD:  return AK_NPDEL;
  }
  return -1;
}

static void keyboard_as_amiga(const SDL_keysym &keysym, int state)
{
  int sym = keysym.sym;
  if (sym > 0 && sym < SDLK_LAST)
    keyboard_key_held[sym] = state;

  int ak = keyboard_amiga_key(sym);
  if (ak > 0) {
    inputdevice_do_keyboard(ak, state);
    return;
  }
  if (ak == 0)
    return;

  // Symbols the wrapper hands over as keys of their own, like '@'
  int modifier = keysym.mod;
  int keycode = translate_pandora_keys(sym, &modifier);
  if (keycode) {
    if (state) {
      inputdevice_do_keyboard(AK_LSH, modifier == KMOD_SHIFT);
      inputdevice_do_keyboard(keycode, 1);
    } else {
      inputdevice_do_keyboard(keycode, 0);
      if (modifier == KMOD_SHIFT)
        inputdevice_do_keyboard(AK_LSH, 0);
    }
  } else {
    inputdevice_translatekeycode(get_sdlkbd(), sym, state, !state);
  }
}

int handle_msgpump (void)
{
	int got = 0;
  SDL_Event rEvent;
  int keycode;
  int modifier;
  int handled = 0;
  int i;
  int sdlmouse = get_sdlmouse();
  int sdlkbd = get_sdlkbd();

#ifdef ANDROIDSDL
  // Keyboard arrows are cursor keys then, not the mouse with the d-pad
  static int arrows_move_mouse = -1;
  if (arrows_move_mouse != !keyboard_amiga_only) {
    arrows_move_mouse = !keyboard_amiga_only;
    SDL_ANDROID_SetKeyboardArrowsMoveMouse(arrows_move_mouse);
  }
#endif

  if(delayed_mousebutton) {
    --delayed_mousebutton;
    if(delayed_mousebutton == 0)
      setmousebuttonstate (0, 0, 1);
  }
  
	while (SDL_PollEvent(&rEvent)) {
		got = 1;
		
		switch (rEvent.type)
		{
  		case SDL_QUIT:
  			uae_quit();
  			break;
  			
  		case SDL_KEYDOWN:
#ifdef ANDROIDSDL
  		  // Android's Paste key (the Clipboard key of the built-in keyboard)
  		  if (rEvent.key.keysym.sym == SDLK_COMPOSE) {
  		    inputdevice_add_inputcode(AKS_PASTE, 1, NULL);
  		    break;
  		  }
#endif
  		  if (keyboard_amiga_only && key_from_keyboard(rEvent.key) && rEvent.key.keysym.sym != SDLK_F12) {
  		    if (sdlkbd >= 0)
  		      keyboard_as_amiga(rEvent.key.keysym, 1);
  		    break;
  		  }
  		  if (handle_internal_functions(rEvent.key.keysym.sym, rEvent.key.keysym.mod))
  		    continue;
        
  		  if (sdlkbd < 0)
  		    continue;
  		  
  		  switch(rEvent.key.keysym.sym)
  		  {
				  case SDLK_LSHIFT: // Shift key
            inputdevice_do_keyboard(AK_LSH, 1);
            break;
#if defined(ANDROID) || defined(LINUX_HOST)
		    case SDLK_LCTRL:
                        inputdevice_do_keyboard(AK_CTRL, 1);
                        break;
		    case SDLK_RSHIFT:
                        inputdevice_do_keyboard(AK_RSH, 1);
                        break;
		    case SDLK_LALT:
                        inputdevice_do_keyboard(AK_LALT, 1);
                        break;
		    case SDLK_RALT:
                        inputdevice_do_keyboard(AK_RALT, 1);
                        break;
		    case SDLK_LMETA:
		    case SDLK_LSUPER: // Meta keys of the built-in keyboard
                        inputdevice_do_keyboard(AK_LAMI, 1);
                        break;
		    case SDLK_RMETA:
		    case SDLK_RSUPER:
		    case SDLK_MENU:
                        inputdevice_do_keyboard(AK_RAMI, 1);
                        break;
		    case SDLK_CAPSLOCK:
                        inputdevice_do_keyboard(AK_CAPSLOCK, 1);
                        break;
		    case SDLK_INSERT:
                        inputdevice_do_keyboard(AK_HELP, 1);
                        break;
		    case SDLK_DELETE:
                        inputdevice_do_keyboard(AK_DEL, 1);
                        break;
		    case SDLK_KP_DIVIDE:
                        inputdevice_do_keyboard(AK_NPDIV, 1);
                        break;
		    case SDLK_KP_MINUS:
                        inputdevice_do_keyboard(AK_NPSUB, 1);
                        break;
		    case SDLK_KP_ENTER:
                        inputdevice_do_keyboard(AK_ENT, 1);
                        break;
		    case SDLK_KP_PERIOD:
                        inputdevice_do_keyboard(AK_NPDEL, 1);
                        break;
		    case SDLK_KP0:
                        inputdevice_do_keyboard(AK_NP0, 1);
                        break;
		    case SDLK_KP1:
                        inputdevice_do_keyboard(AK_NP1, 1);
                        break;
		    case SDLK_KP2:
                        inputdevice_do_keyboard(AK_NP2, 1);
                        break;
		    case SDLK_KP3:
                        inputdevice_do_keyboard(AK_NP3, 1);
                        break;
		    case SDLK_KP4:
                        inputdevice_do_keyboard(AK_NP4, 1);
                        break;
		    case SDLK_KP5:
                        inputdevice_do_keyboard(AK_NP5, 1);
                        break;
		    case SDLK_KP6:
                        inputdevice_do_keyboard(AK_NP6, 1);
                        break;
		    case SDLK_KP7:
                        inputdevice_do_keyboard(AK_NP7, 1);
                        break;
		    case SDLK_KP8:
                        inputdevice_do_keyboard(AK_NP8, 1);
                        break;
		    case SDLK_KP9:
                        inputdevice_do_keyboard(AK_NP9, 1);
                        break;
#endif           
#if defined(ANDROIDSDL) || defined(LINUX_HOST)
				  case SDLK_F13: // Left shoulder button
#else
				  case SDLK_RSHIFT: // Left shoulder button
#endif
				  case SDLK_RCTRL:  // Right shoulder button
  					if(currprefs.input_tablet > TABLET_OFF) {
  					  // Holding left or right shoulder button -> stylus does right mousebutton
  					  doStylusRightClick = 1;
            }
            // Fall through...
            
  				default:
  				  modifier = rEvent.key.keysym.mod;
  				  keycode = translate_pandora_keys(rEvent.key.keysym.sym, &modifier);
  				  if(keycode) {
				      if(modifier == KMOD_SHIFT)
  				      inputdevice_do_keyboard(AK_LSH, 1);
  				    else
  				      inputdevice_do_keyboard(AK_LSH, 0);
				      inputdevice_do_keyboard(keycode, 1);
  				  } else {
			        inputdevice_translatekeycode(sdlkbd, rEvent.key.keysym.sym, 1, false);
				    }
            				    				  
  				  break;
				}
        break;
        
  	  case SDL_KEYUP:
  		  if (sdlkbd < 0)
  		    continue;
  		  // As it went down, even if the option changed meanwhile
  		  if (rEvent.key.keysym.sym > 0 && rEvent.key.keysym.sym < SDLK_LAST &&
  		      keyboard_key_held[rEvent.key.keysym.sym] && key_from_keyboard(rEvent.key)) {
  		    keyboard_as_amiga(rEvent.key.keysym, 0);
  		    break;
  		  }

  	    switch(rEvent.key.keysym.sym) {
#if defined(ANDROIDSDL) || defined(LINUX_HOST)
  		    case SDLK_F12: // Select key
#else
  		    case SDLK_LCTRL: // Select key
#endif
  		      break;

				  case SDLK_LSHIFT: // Shift key
            inputdevice_do_keyboard(AK_LSH, 0);
            break;
#if defined(ANDROID) || defined(LINUX_HOST)
		    case SDLK_LCTRL:
                        inputdevice_do_keyboard(AK_CTRL, 0);
                        break;
		    case SDLK_RSHIFT:
                        inputdevice_do_keyboard(AK_RSH, 0);
                        break;
		    case SDLK_LALT:
                        inputdevice_do_keyboard(AK_LALT, 0);
                        break;
		    case SDLK_RALT:
                        inputdevice_do_keyboard(AK_RALT, 0);
                        break;
		    case SDLK_LMETA:
		    case SDLK_LSUPER: // Meta keys of the built-in keyboard
                        inputdevice_do_keyboard(AK_LAMI, 0);
                        break;
		    case SDLK_RMETA:
		    case SDLK_RSUPER:
		    case SDLK_MENU:
                        inputdevice_do_keyboard(AK_RAMI, 0);
                        break;
		    case SDLK_CAPSLOCK:
                        inputdevice_do_keyboard(AK_CAPSLOCK, 0);
                        break;
		    case SDLK_INSERT:
                        inputdevice_do_keyboard(AK_HELP, 0);
                        break;
		    case SDLK_DELETE:
                        inputdevice_do_keyboard(AK_DEL, 0);
                        break;
		    case SDLK_KP_DIVIDE:
                        inputdevice_do_keyboard(AK_NPDIV, 0);
                        break;
		    case SDLK_KP_MINUS:
                        inputdevice_do_keyboard(AK_NPSUB, 0);
                        break;
		    case SDLK_KP_ENTER:
                        inputdevice_do_keyboard(AK_ENT, 0);
                        break;
		    case SDLK_KP_PERIOD:
                        inputdevice_do_keyboard(AK_NPDEL, 0);
                        break;
		    case SDLK_KP0:
                        inputdevice_do_keyboard(AK_NP0, 0);
                        break;
		    case SDLK_KP1:
                        inputdevice_do_keyboard(AK_NP1, 0);
                        break;
		    case SDLK_KP2:
                        inputdevice_do_keyboard(AK_NP2, 0);
                        break;
		    case SDLK_KP3:
                        inputdevice_do_keyboard(AK_NP3, 0);
                        break;
		    case SDLK_KP4:
                        inputdevice_do_keyboard(AK_NP4, 0);
                        break;
		    case SDLK_KP5:
                        inputdevice_do_keyboard(AK_NP5, 0);
                        break;
		    case SDLK_KP6:
                        inputdevice_do_keyboard(AK_NP6, 0);
                        break;
		    case SDLK_KP7:
                        inputdevice_do_keyboard(AK_NP7, 0);
                        break;
		    case SDLK_KP8:
                        inputdevice_do_keyboard(AK_NP8, 0);
                        break;
		    case SDLK_KP9:
                        inputdevice_do_keyboard(AK_NP9, 0);
                        break;
#endif           
#if defined(ANDROIDSDL) || defined(LINUX_HOST)
				  case SDLK_F13: // Left shoulder button
#else
				  case SDLK_RSHIFT: // Left shoulder button
#endif
				  case SDLK_RCTRL:  // Right shoulder button
  					if(currprefs.input_tablet > TABLET_OFF) {
  					  // Release left or right shoulder button -> stylus does left mousebutton
    					doStylusRightClick = 0;
            }
            // Fall through...
  				
  				default:
  				  modifier = rEvent.key.keysym.mod;
  				  keycode = translate_pandora_keys(rEvent.key.keysym.sym, &modifier);
  				  if(keycode) {
				      inputdevice_do_keyboard(keycode, 0);
				      if(modifier == KMOD_SHIFT)
  				      inputdevice_do_keyboard(AK_LSH, 0);
            } else {
	  		      inputdevice_translatekeycode(sdlkbd, rEvent.key.keysym.sym, 0, true);
				    }
  				  break;
  	    }
  	    break;
  	    
  	  case SDL_MOUSEBUTTONDOWN:
        if(sdlmouse >= 0) {
    	    if(rEvent.button.button == SDL_BUTTON_LEFT) {
    	      if(currprefs.input_tablet > TABLET_OFF && !doStylusRightClick) {
    	        // Delay mousebutton, we need new position first...
    	        delayed_mousebutton = currprefs.pandora_tapDelay << 1;
    	      } else {
    	        setmousebuttonstate (sdlmouse, doStylusRightClick, 1);
      	    }
    	    }
    	    else if(rEvent.button.button == SDL_BUTTON_RIGHT)
    	      setmousebuttonstate (sdlmouse, 1, 1);
        }
  	    break;

  	  case SDL_MOUSEBUTTONUP:
        if(sdlmouse >= 0) {
    	    if(rEvent.button.button == SDL_BUTTON_LEFT) {
  	        setmousebuttonstate (sdlmouse, doStylusRightClick, 0);
          }
    	    else if(rEvent.button.button == SDL_BUTTON_RIGHT)
    	      setmousebuttonstate (sdlmouse, 1, 0);
        }
  	    break;
  	    
  		case SDL_MOUSEMOTION:
  		  if(currprefs.input_tablet == TABLET_OFF) {
          if(sdlmouse >= 0) {
  			    int x, y;
    		    int mouseScale = currprefs.input_joymouse_multiplier / 2;
            x = rEvent.motion.xrel;
    				y = rEvent.motion.yrel;
            /* No movement at all, as the system sends again after a view over
               the screen was laid out: nothing to push along the edge either.
               With the video window open the cursor crept to the left by it. */
            if(x == 0 && y == 0)
              break;

            /* A cursor pinned against the edge of the window reports no
               motion in that axis, and the Amiga pointer would stop with it,
               so push it along to let it carry on past the edge. Only when
               the axis really has stopped: the old test fired whenever the
               cursor merely touched an edge and overwrote genuine movement
               with it. A mouse starts in the corner and sits on x = 0, so
               every stroke was turned into "up and left" no matter which way
               it was actually going, and the pointer never left the corner. */
    				/* The edges are those of the SDL screen: on an RTG screen, or
    				   interlaced, it is not the size of the Amiga's native screen
    				   in the configuration, and a cursor pinned against the right
    				   or bottom edge stopped the Amiga pointer wherever it was - an
    				   invisible wall, once the two had drifted apart. */
    				SDL_Surface *screen = SDL_GetVideoSurface();
    				int maxx = screen ? screen->w - 1 : currprefs.gfx_monitor.gfx_size.width - 1;
    				int maxy = screen ? screen->h - 1 : currprefs.gfx_monitor.gfx_size.height - 1;
    				if(x == 0 && rEvent.motion.x == 0)
    					x = -4;
    				if(y == 0 && rEvent.motion.y == 0)
    					y = -4;
    				if(x == 0 && rEvent.motion.x >= maxx)
    					x = 4;
    				if(y == 0 && rEvent.motion.y >= maxy)
    					y = 4;

  				  setmousestate(sdlmouse, 0, x * mouseScale, 0);
        	  setmousestate(sdlmouse, 1, y * mouseScale, 0);
          }
        }
        break;
		}
	}
	return got;
}


/* Types the text in the host's clipboard in as key presses */
void target_paste_to_keyboard(void)
{
#ifdef ANDROIDSDL
  char *txt = SDL_GetClipboardText();
  if (txt) {
    write_log(_T("Paste: %d bytes from the clipboard\n"), (int)strlen(txt));
    keybuf_inject(txt);
    SDL_free(txt);
  }
#elif defined(LINUX_HOST)
  static const char *cmds[] = {
    "xclip -selection clipboard -o 2>/dev/null",
    "xsel --clipboard --output 2>/dev/null",
    "wl-paste --no-newline 2>/dev/null",
    NULL
  };
  const int maxlen = 64 * 1024;
  char *txt = xmalloc(char, maxlen + 1);
  for (int i = 0; cmds[i]; i++) {
    FILE *f = popen(cmds[i], "r");
    if (f == NULL)
      continue;
    size_t len = fread(txt, 1, maxlen, f);
    int status = pclose(f);
    if (status == 0 && len > 0) {
      txt[len] = 0;
      write_log(_T("Paste: %d bytes from the clipboard\n"), (int)len);
      keybuf_inject(txt);
      break;
    }
  }
  xfree(txt);
#endif
}


int main (int argc, char *argv[])
{
  defaultCpuSpeed = getDefaultCpuSpeed();
  
  if(!input_initialize_alldevices()) {
		printf("Failed to initialize input devices.\n");
		abort();
	};
  
  generic_main(argc, argv);
  
	resetCpuSpeed();

  /* SDL renames main() to SDL_main(), so this is an ordinary function and
     running off its end is undefined - clang -O2 emits no epilogue at all and
     execution falls into the padding, raising SIGILL on every clean exit. */
  return 0;
}
