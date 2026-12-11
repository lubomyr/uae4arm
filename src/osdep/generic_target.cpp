/*
 * UAE - The Un*x Amiga Emulator
 *
 * Generic interface
 *
 */

#include <algorithm>
#include <iostream>
#include <vector>
#include <stdlib.h>
#include <stdarg.h>
#ifndef LINUX_HOST
#include <asm/sigcontext.h>
#endif
#include <signal.h>
#include <dlfcn.h>
#ifndef ANDROID
#include <execinfo.h>
#endif
#include "sysconfig.h"
#include "sysdeps.h"
#include "config.h"
#include "uae.h"
#include "options.h"
#include "uaenative.h"
#include "custom.h"
#include "inputdevice.h"
#include "disk.h"
#include "savestate.h"
#include "rommgr.h"
#include "zfile.h"
#include <SDL.h>
#include "generic_rp9.h"
#include "machdep/rpt.h"
#include "blkdev.h"
#include "sounddep/sound.h"
#include "gui.h"
#include "xwin.h"
#include "drawing.h"
#include "picasso96.h"
#include "driveclick.h"
#include "fsdb.h"
#ifdef WITH_UAENATIVE
#include <dlfcn.h>
#include <EGL/egl.h>
#endif


#ifdef WITH_LOGGING
extern FILE *debugfile;
#endif

int pause_emulation = 0;

#ifdef ANDROIDSDL
/* Pause priority of the reset delay (see target_reset()): below the GUI's 7,
   so that going into the GUI during the delay just ends it. */
#define RESET_DELAY_PAUSE 3
static uae_s64 reset_delay_end;   /* in ms, 0 when there is no delay */
bool boot_menu_request;

static uae_s64 host_millis (void)
{
  struct timespec ts;
  clock_gettime (CLOCK_MONOTONIC, &ts);
  return ((uae_s64) ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}
#endif

int quickstart_start = 1;
int gui_theme = 0;
int gui_aspect = 2;
/* screen orientation of the app: 0 = landscape, 1 = portrait, 2 = follows the device */
int gui_orientation = 0;
/* RTG modes in the device's shape stood up as well; taken at the next start */
int rtg_portrait_modes = 0;
int keyboard_amiga_only = 0;
int quickstart_model = 0;
int quickstart_conf = 0;
bool host_poweroff = false;

extern void signal_segv(int signum, siginfo_t* info, void*ptr);
extern void init_crash_report(void);
extern void signal_buserror(int signum, siginfo_t* info, void*ptr);
extern void signal_abort(int signum, siginfo_t* info, void*ptr);
extern void signal_term(int signum, siginfo_t* info, void*ptr);
#ifdef LINUX_HOST
/* sigsegv_handler.cpp is ARM only and not built for the PC */
void init_max_signals(void) {}
#endif
extern void gui_force_rtarea_hdchange(void);

extern void SetLastActiveConfig(const char *filename);

char start_path_data[MAX_DPATH];
char currentDir[MAX_DPATH];

static char config_path[MAX_DPATH];
static char rom_path[MAX_DPATH];
static char rp9_path[MAX_DPATH];
static char savestate_path[MAX_DPATH];
// Where the browser window saves the files of web pages: Android's Download folder at first
static char download_path[MAX_DPATH];
char last_loaded_config[MAX_DPATH] = { '\0' };

int max_uae_width;
int max_uae_height;

extern "C" int main( int argc, char *argv[] );


void sleep_micros (int ms)
{
  usleep(ms);
}

void sleep_millis (int ms)
{
  usleep(ms * 1000);
}

bool resumepaused(int priority)
{
	if (pause_emulation > priority)
		return false;
	if (!pause_emulation)
		return false;
  blkdev_exitgui();
  resume_sound();
	pause_emulation = 0;
	return true;
}
bool setpaused(int priority)
{
	if (pause_emulation > priority)
		return false;
	pause_emulation = priority;
	blkdev_entergui();
	pause_sound();
	return true;
}


bool handle_events (void)
{
	static int was_paused = 0;

	if (pause_emulation) {
		if (was_paused == 0) {
			setpaused (pause_emulation);
			was_paused = pause_emulation;
      gui_data.fps = 0;
      gui_data.idle = 0;
    	struct amigadisplay *ad = &adisplays;
    	if (ad->picasso_on)
        rtg_render();
      else
        redraw_frame();
			return 1;
		}
    while(handle_msgpump()) {
      usleep(10);
    }
		inputdevicefunc_keyboard.read ();
		inputdevicefunc_mouse.read ();
		inputdevicefunc_joystick.read ();
		inputdevice_handle_inputcode ();
#ifdef ANDROIDSDL
		if (reset_delay_end) {
			if (pause_emulation != RESET_DELAY_PAUSE || host_millis () >= reset_delay_end) {
				reset_delay_end = 0;
				if (pause_emulation == RESET_DELAY_PAUSE)
					pause_emulation = 0;
			} else {
				sleep_millis (5);
			}
		}
#endif
  }
	if (was_paused && (!pause_emulation || quit_program)) {
		pause_emulation = was_paused;
		resumepaused (was_paused);
		was_paused = 0;
		reset_sync();
	}
	return pause_emulation != 0;
}


void logging_init( void )
{
#ifdef WITH_LOGGING
  static int started;
  static int first;
  char debugfilename[MAX_DPATH];

  if (first > 1) {
  	write_log ("***** RESTART *****\n");
	  return;
  }
  if (first == 1) {
  	if (debugfile)
	    fclose (debugfile);
    debugfile = 0;
  }

	sprintf(debugfilename, "%s/uae4arm_log.txt", start_path_data);
	if(!debugfile)
    debugfile = fopen(debugfilename, "wt");

  first++;
  write_log ( "UAE4ARM Logfile\n\n");
#endif
}

void logging_cleanup( void )
{
#ifdef WITH_LOGGING
  if(debugfile)
    fclose(debugfile);
  debugfile = 0;
#endif
}


void fixtrailing (TCHAR *p)
{
	if (_tcslen(p) == 0)
		return;
	if (p[_tcslen(p) - 1] == '/' || p[_tcslen(p) - 1] == '\\')
		return;
	_tcscat(p, "/");
}

bool samepath(const TCHAR *p1, const TCHAR *p2)
{
  if (!_tcsicmp(p1, p2))
		return true;
  return false;
}

void getpathpart (TCHAR *outpath, int size, const TCHAR *inpath)
{
	_tcscpy (outpath, inpath);
	TCHAR *p = _tcsrchr (outpath, '/');
	if (p)
		p[0] = 0;
	fixtrailing (outpath);
}
void getfilepart (TCHAR *out, int size, const TCHAR *path)
{
	out[0] = 0;
	const TCHAR *p = _tcsrchr (path, '/');
	if (p)
		_tcscpy (out, p + 1);
	else
		_tcscpy (out, path);
}


uae_u8 *target_load_keyfile (struct uae_prefs *p, const char *path, int *sizep, char *name)
{
  return 0;
}


void target_run (void)
{
  // Reset counter for access violations
  init_max_signals();
}

void target_quit (void)
{
}


void fix_apmodes(struct uae_prefs *p)
{
  if(p->ntscmode)
  {
    p->gfx_apmode[0].gfx_refreshrate = 60;
    p->gfx_apmode[1].gfx_refreshrate = 60;
  }  
  else
  {
    p->gfx_apmode[0].gfx_refreshrate = 50;
    p->gfx_apmode[1].gfx_refreshrate = 50;
  }  

	fixup_prefs_dimensions (p);
}


void target_restart (void)
{
  emulating = 0;
  gui_restart();
}


TCHAR *target_expand_environment (const TCHAR *path, TCHAR *out, int maxlen)
{
  if(out == NULL) {
    return strdup(path);
  } else {
    _tcscpy(out, path);
    return out;
  }
}


void fetch_datapath (char *out, int size)
{
  strncpy(out, start_path_data, size - 1);
  strncat(out, "/", size - 1);
}


void fetch_saveimagepath (char *out, int size, int dir)
{
  strncpy(out, start_path_data, size - 1);
  strncat(out, "/savestates/", size - 1);
}


void fetch_configurationpath (char *out, int size)
{
  strncpy(out, config_path, size - 1);
}


void set_configurationpath(char *newpath)
{
  strncpy(config_path, newpath, MAX_DPATH - 1);
}


void fetch_rompath (char *out, int size)
{
  strncpy(out, rom_path, size - 1);
}


void set_rompath(char *newpath)
{
  strncpy(rom_path, newpath, MAX_DPATH - 1);
}


void fetch_rp9path (char *out, int size)
{
  strncpy(out, rp9_path, size - 1);
}


void fetch_savestatepath(char *out, int size)
{
  strncpy(out, savestate_path, size - 1);
}


void set_savestatepath(char *newpath)
{
  strncpy(savestate_path, newpath, MAX_DPATH - 1);
  savestate_path[MAX_DPATH - 1] = '\0';
}


#ifdef WITH_UAENATIVE
/* Where uaenative.library looks for libraries of the host: the app's own
   ones - inside the APK on Android - and a plugins folder beside its data */
const TCHAR **uaenative_get_library_dirs(void)
{
  static const TCHAR *dirs[4];
  static TCHAR plugins[MAX_DPATH];
  int n = 0;
  if (getenv("LIBDIR"))
    dirs[n++] = getenv("LIBDIR");
  snprintf(plugins, sizeof plugins, "%s/plugins", start_path_data);
  dirs[n++] = plugins;
  dirs[n++] = start_path_data;
  dirs[n] = NULL;
  return dirs;
}

/* Only the old way of calling, of WinUAE on Windows, hands this over */
void *uaenative_get_uaevar(void)
{
  return NULL;
}

/* A host library such as QuarkTex NG leaves its OpenGL context current in
   this thread from one call to the next, and QuarkTex makes it current again
   itself whenever it finds another one there. Before the emulator draws its
   screen or menu, the thread gets back the context it had before that: on
   the PC none - while one is current, the NVIDIA driver keeps the window
   from showing anything SDL_Flip() puts there - and on Android the one SDL
   draws with. That one is noted while no host library is being called, as
   SDL may make a new one. libEGL is looked up once a library has loaded it
   (on Android, SDL has). */
bool uaenative_host_called;

void uaenative_restore_own_context(void)
{
#ifdef ANDROIDSDL
  static const char egl_name[] = "libEGL.so";
#else
  static const char egl_name[] = "libEGL.so.1";
#endif
  static EGLDisplay (*get_display)(void);
  static EGLContext (*get_context)(void);
  static EGLSurface (*get_surface)(EGLint);
  static EGLBoolean (*make_current)(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
  static EGLDisplay own_display = EGL_NO_DISPLAY;
  static EGLSurface own_draw = EGL_NO_SURFACE, own_read = EGL_NO_SURFACE;
  static EGLContext own_context = EGL_NO_CONTEXT;

  if (make_current == NULL) {
    void *egl = dlopen(egl_name, RTLD_NOW | RTLD_NOLOAD);
    if (egl == NULL)
      return;
    get_display = (EGLDisplay (*)(void))dlsym(egl, "eglGetCurrentDisplay");
    get_context = (EGLContext (*)(void))dlsym(egl, "eglGetCurrentContext");
    get_surface = (EGLSurface (*)(EGLint))dlsym(egl, "eglGetCurrentSurface");
    if (get_display == NULL || get_context == NULL || get_surface == NULL)
      return;
    make_current = (EGLBoolean (*)(EGLDisplay, EGLSurface, EGLSurface, EGLContext))dlsym(egl, "eglMakeCurrent");
    if (make_current == NULL)
      return;
  }

  if (!uaenative_host_called) {
    own_display = get_display();
    own_draw = get_surface(EGL_DRAW);
    own_read = get_surface(EGL_READ);
    own_context = get_context();
    return;
  }
  uaenative_host_called = false;
  if (get_context() == own_context)
    return;
  if (own_context == EGL_NO_CONTEXT)
    make_current(get_display(), EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  else
    make_current(own_display, own_draw, own_read, own_context);
}
#endif


void fetch_downloadpath(char *out, int size)
{
  strncpy(out, download_path, size - 1);
  out[size - 1] = '\0';
}


void set_downloadpath(char *newpath)
{
  strncpy(download_path, newpath, MAX_DPATH - 1);
  download_path[MAX_DPATH - 1] = '\0';
}


void fetch_screenshotpath(char *out, int size)
{
  strncpy(out, start_path_data, size - 1);
  strncat(out, "/screenshots/", size - 1);
}

bool get_plugin_path (TCHAR *out, int len, const TCHAR *path)
{
	strncpy(out, start_path_data, len - 1);
	strncat(out, "/", len - 1);
	strncat(out, path, len - 1);
	strncat(out, "/", len - 1);
	return my_existsfile(out);
}

int target_cfgfile_load (struct uae_prefs *p, const char *filename, int type, int isdefault)
{
  int i;
  int result = 0;

  write_log(_T("target_cfgfile_load(): load file %s\n"), filename);
  
  discard_prefs(p, 0);
  default_prefs(p, true, 0);

	const char *ptr = strstr((char *)filename, ".rp9");
  if(ptr != NULL)
  {
    // Load rp9 config
    result = rp9_parse_file(p, filename);
    if(result)
      extractFileName(filename, last_loaded_config);
  }
  else 
	{
  	ptr = strstr((char *)filename, ".uae");
    if(ptr != NULL)
    {
      int type = 0;
      result = cfgfile_load(p, filename, &type, isdefault ? 0 : 1);
    }
    if(result)
      extractFileName(filename, last_loaded_config);
  }

  if(result)
  {
    for(i=0; i < p->nr_floppies; ++i)
    {
      if(!DISK_validate_filename(p, p->floppyslots[i].df, NULL, 0, NULL, NULL, NULL))
        p->floppyslots[i].df[0] = 0;
      disk_insert(i, p->floppyslots[i].df);
      if(strlen(p->floppyslots[i].df) > 0)
        AddFileToDiskList(p->floppyslots[i].df, 1);
    }

#ifdef WITH_LOGGING
    p->leds_on_screen = true;
#endif
    SetLastActiveConfig(filename);
  }

  return result;
}


void extractFileName(const char * str,char *buffer)
{
	const char *p=str+strlen(str)-1;
	while(*p != '/' && p > str)
		p--;
	p++;
	strncpy(buffer,p, MAX_PATH - 1);
}


void extractPath(char *str, char *buffer)
{
	strncpy(buffer, str, MAX_PATH - 1);
	char *p = buffer + strlen(buffer) - 1;
	while(*p != '/' && p > buffer)
		p--;
	p[1] = '\0';
}


void removeFileExtension(char *filename)
{
  char *p = filename + strlen(filename) - 1;
  while(p > filename && *p != '.')
  {
    *p = '\0';
    --p;
  }
  *p = '\0';
}


#ifdef ANDROID
// The file dialogs open inside the private app directory, and its parent
// /storage/emulated/0/Android/data cannot be opened since Android 11, so
// walking up with ".." dead ends there and drops back to the start path.
// Give the dialogs a way to jump straight to the storage root instead.
const char *GetInternalStoragePath(void)
{
  static char path[MAX_DPATH];
  const char *candidates[3];
  int i;

  candidates[0] = getenv("EXTERNAL_STORAGE");
  candidates[1] = "/storage/emulated/0";
  candidates[2] = "/sdcard";

  for(i = 0; i < 3; ++i)
  {
    DIR *dir;
    if(candidates[i] == NULL || candidates[i][0] == '\0')
      continue;
    dir = opendir(candidates[i]);
    if(dir == NULL)
      continue;
    closedir(dir);
    strncpy(path, candidates[i], MAX_DPATH - 1);
    path[MAX_DPATH - 1] = '\0';
    return path;
  }
  return NULL;
}
#endif


void ReadDirectory(const char *path, std::vector<std::string> *dirs, std::vector<std::string> *files)
{
  DIR *dir;
  struct dirent *dent;

  if(dirs != NULL)
    dirs->clear();
  if(files != NULL)
    files->clear();
  
  dir = opendir(path);
  if(dir != NULL)
  {
    while((dent = readdir(dir)) != NULL)
    {
      if(dent->d_type == DT_DIR)
      {
        /* The old code dropped "." only when readdir happened to return it
           first, which is not guaranteed - drop it wherever it turns up. */
        if(dirs != NULL && strcmp(dent->d_name, ".") != 0)
          dirs->push_back(dent->d_name);
      }
      else if (files != NULL)
        files->push_back(dent->d_name);
    }
    closedir(dir);
  }

  /* Android's emulated storage does not return "." and ".." from readdir at
     all, so outside the app's own directory there was no way back up: the
     caller only added ".." when the listing came out completely empty, which
     never happens in a folder that has subfolders. */
  if(dirs != NULL && strcmp(path, "/") != 0 &&
     std::find(dirs->begin(), dirs->end(), "..") == dirs->end())
    dirs->push_back("..");
  
  if(dirs != NULL)
    std::sort(dirs->begin(), dirs->end());
  if(files != NULL)
    std::sort(files->begin(), files->end());
}


void saveAdfDir(void)
{
	char path[MAX_DPATH];
	int i;
	
	snprintf(path, MAX_DPATH - 1, "%s/conf/adfdir.conf", start_path_data);
	FILE *f=fopen(path,"w");
	if (!f)
	  return;
	  
	char buffer[MAX_DPATH];
	snprintf(buffer, MAX_DPATH - 1, "path=%s\n", currentDir);
	fputs(buffer,f);

	snprintf(buffer, MAX_DPATH - 1, "config_path=%s\n", config_path);
	fputs(buffer, f);

	snprintf(buffer, MAX_DPATH - 1, "rom_path=%s\n", rom_path);
	fputs(buffer, f);

	snprintf(buffer, MAX_DPATH - 1, "savestate_path=%s\n", savestate_path);
	fputs(buffer, f);
	snprintf(buffer, MAX_DPATH - 1, "download_path=%s\n", download_path);
	fputs(buffer, f);

  snprintf(buffer, MAX_DPATH - 1, "ROMs=%d\n", lstAvailableROMs.size());
  fputs(buffer, f);
  for(i=0; i<lstAvailableROMs.size(); ++i)
  {
    snprintf(buffer, MAX_DPATH - 1, "ROMName=%s\n", lstAvailableROMs[i]->Name);
    fputs(buffer, f);
    snprintf(buffer, MAX_DPATH - 1, "ROMPath=%s\n", lstAvailableROMs[i]->Path);
    fputs(buffer, f);
    snprintf(buffer, MAX_DPATH - 1, "ROMType=%d\n", lstAvailableROMs[i]->ROMType);
    fputs(buffer, f);
  }
  
  snprintf(buffer, MAX_DPATH - 1, "MRUDiskList=%d\n", lstMRUDiskList.size());
  fputs(buffer, f);
  for(i=0; i<lstMRUDiskList.size(); ++i)
  {
    snprintf(buffer, MAX_DPATH - 1, "Diskfile=%s\n", lstMRUDiskList[i].c_str());
    fputs(buffer, f);
  }

  snprintf(buffer, MAX_DPATH - 1, "MRUCDList=%d\n", lstMRUCDList.size());
  fputs(buffer, f);
  for(i=0; i<lstMRUCDList.size(); ++i)
  {
    snprintf(buffer, MAX_DPATH - 1, "CDfile=%s\n", lstMRUCDList[i].c_str());
    fputs(buffer, f);
  }

  snprintf(buffer, MAX_DPATH - 1, "Quickstart=%d\n", quickstart_start);
  fputs(buffer, f);
  snprintf(buffer, MAX_DPATH - 1, "MenuTheme=%d\n", gui_theme);
  fputs(buffer, f);
  snprintf(buffer, MAX_DPATH - 1, "MenuAspect=%d\n", gui_aspect);
  fputs(buffer, f);
  snprintf(buffer, MAX_DPATH - 1, "Orientation=%d\n", gui_orientation);
  fputs(buffer, f);
  snprintf(buffer, MAX_DPATH - 1, "PortraitRTG=%d\n", rtg_portrait_modes);
  fputs(buffer, f);
  snprintf(buffer, MAX_DPATH - 1, "KeyboardAmigaOnly=%d\n", keyboard_amiga_only);
  fputs(buffer, f);

	fclose(f);
}


static void trimwsa (char *s)
{
  /* Delete trailing whitespace.  */
  int len = strlen (s);
  while (len > 0 && strcspn (s + len - 1, "\t \r\n") == 0)
    s[--len] = '\0';
}


#ifdef ANDROID
extern bool HaveFullStorageAccess(void);

/* A path still at its default is switched to the matching folder under
   <internal storage>/Amiga/ when that exists and the app can read it. A
   reinstall wipes both adfdir.conf and the all-files permission, so this
   runs on every start rather than only the first: the permission is often
   granted only after the first run, and a path the user chose is left alone. */
static void use_amiga_folders(const char *def_config, const char *def_rom, const char *def_savestate)
{
	const char *sdcard = getenv("SDCARD");
	if(sdcard == NULL || sdcard[0] == '\0')
		return;

	struct {
		char *path;
		const char *def;
		const char *dir;
	} folders[] = {
		{ config_path, def_config, "configs" },
		{ rom_path, def_rom, "kickstarts" },
		{ savestate_path, def_savestate, "savestates" },
	};
	const int count = sizeof(folders) / sizeof(folders[0]);

	int i;
	for(i = 0; i < count; ++i) {
		if(!strcmp(folders[i].path, folders[i].def))
			break;
	}
	if(i == count || !HaveFullStorageAccess())
		return;

	const char *sep = sdcard[strlen(sdcard) - 1] == '/' ? "" : "/";
	for(i = 0; i < count; ++i) {
		char candidate[MAX_DPATH];
		if(strcmp(folders[i].path, folders[i].def))
			continue;
		snprintf(candidate, MAX_DPATH - 1, "%s%sAmiga/%s/", sdcard, sep, folders[i].dir);
		DIR *dir = opendir(candidate);
		if(dir == NULL)
			continue;
		closedir(dir);
		strncpy(folders[i].path, candidate, MAX_DPATH - 1);
		folders[i].path[MAX_DPATH - 1] = '\0';
		/* ROMs found in the old folder are not the ones to use now; an empty
		   list makes the GUI scan the new one when it opens. */
		if(folders[i].path == rom_path)
			ClearAvailableROMList();
	}
}
#endif

void loadAdfDir(void)
{
	char path[MAX_DPATH];
  int i;
#ifdef ANDROID
	strncpy(currentDir, getenv("SDCARD"), MAX_DPATH - 1);
#else
	strncpy(currentDir, start_path_data, MAX_DPATH - 1);
#endif
	snprintf(config_path, MAX_DPATH - 1, "%s/conf/", start_path_data);
#ifdef ANDROID
    char afepath[MAX_DPATH];
    snprintf(afepath, MAX_DPATH - 1, "%s/Android/data/com.cloanto.amigaforever.essentials/files/rom/", getenv("SDCARD"));
    DIR *afedir = opendir(afepath);
    if (afedir) {
        snprintf(rom_path, MAX_DPATH - 1, "%s", afepath);
        closedir(afedir);
    }
	else
        snprintf(rom_path, MAX_DPATH - 1, "%s/kickstarts/", start_path_data);
#else
	snprintf(rom_path, MAX_DPATH - 1, "%s/kickstarts/", start_path_data);
#endif
	snprintf(rp9_path, MAX_DPATH - 1, "%s/rp9/", start_path_data);
	snprintf(savestate_path, MAX_DPATH - 1, "%s/savestates/", start_path_data);
	if (getenv("SDCARD_DOWNLOADS"))
		snprintf(download_path, MAX_DPATH - 1, "%s/", getenv("SDCARD_DOWNLOADS"));
	else if (getenv("HOME"))
		snprintf(download_path, MAX_DPATH - 1, "%s/Downloads/", getenv("HOME"));
	else
		snprintf(download_path, MAX_DPATH - 1, "%s/downloads/", start_path_data);

#ifdef ANDROID
	char def_config[MAX_DPATH], def_rom[MAX_DPATH], def_savestate[MAX_DPATH];
	strncpy(def_config, config_path, MAX_DPATH);
	strncpy(def_rom, rom_path, MAX_DPATH);
	strncpy(def_savestate, savestate_path, MAX_DPATH);
#endif

	snprintf(path, MAX_DPATH - 1, "%s/conf/adfdir.conf", start_path_data);
  struct zfile *fh;
  fh = zfile_fopen (path, _T("r"), ZFD_NORMAL);
  if (fh) {
    char linea[CONFIG_BLEN];
    TCHAR option[CONFIG_BLEN], value[CONFIG_BLEN];
    int numROMs, numDisks, numCDs;
    int romType = -1;
    char romName[MAX_PATH] = { '\0' };
    char romPath[MAX_PATH] = { '\0' };
    char tmpFile[MAX_PATH];
    
    while (zfile_fgetsa (linea, sizeof (linea), fh) != 0) {
    	trimwsa (linea);
    	if (strlen (linea) > 0) {
  	    if (!cfgfile_separate_linea (path, linea, option, value))
      		continue;
        
        if(cfgfile_string(option, value, "ROMName", romName, sizeof(romName))
        || cfgfile_string(option, value, "ROMPath", romPath, sizeof(romPath))
        || cfgfile_intval(option, value, "ROMType", &romType, 1)) {
          if(strlen(romName) > 0 && strlen(romPath) > 0 && romType != -1) {
            AvailableROM *tmp = new AvailableROM();
            strncpy(tmp->Name, romName, sizeof(tmp->Name) - 1);
            strncpy(tmp->Path, romPath, sizeof(tmp->Path) - 1);
            tmp->ROMType = romType;
            lstAvailableROMs.push_back(tmp);
            strncpy(romName, "", sizeof(romName) - 1);
            strncpy(romPath, "", sizeof(romPath) - 1);
            romType = -1;
          }
        } else if (cfgfile_string(option, value, "Diskfile", tmpFile, sizeof(tmpFile))) {
          FILE *f = fopen(tmpFile, "rb");
          if(f != NULL) {
            fclose(f);
            lstMRUDiskList.push_back(tmpFile);
          }
        } else if (cfgfile_string(option, value, "CDfile", tmpFile, sizeof(tmpFile))) {
          FILE *f = fopen(tmpFile, "rb");
          if(f != NULL) {
            fclose(f);
            lstMRUCDList.push_back(tmpFile);
          }
        } else {
          cfgfile_string(option, value, "path", currentDir, sizeof(currentDir));
          cfgfile_string(option, value, "config_path", config_path, sizeof(config_path));
          cfgfile_string(option, value, "rom_path", rom_path, sizeof(rom_path));
          cfgfile_string(option, value, "savestate_path", savestate_path, sizeof(savestate_path));
          cfgfile_string(option, value, "download_path", download_path, sizeof(download_path));
          cfgfile_intval(option, value, "ROMs", &numROMs, 1);
          cfgfile_intval(option, value, "MRUDiskList", &numDisks, 1);
          cfgfile_intval(option, value, "MRUCDList", &numCDs, 1);
          cfgfile_intval(option, value, "Quickstart", &quickstart_start, 1);
          cfgfile_intval(option, value, "MenuTheme", &gui_theme, 1);
          cfgfile_intval(option, value, "MenuAspect", &gui_aspect, 1);
          cfgfile_intval(option, value, "Orientation", &gui_orientation, 1);
          cfgfile_intval(option, value, "PortraitRTG", &rtg_portrait_modes, 1);
          cfgfile_intval(option, value, "KeyboardAmigaOnly", &keyboard_amiga_only, 1);
        }
    	}
    }
    zfile_fclose (fh);
  }

#ifdef ANDROID
	use_amiga_folders(def_config, def_rom, def_savestate);
#endif
}


void target_getdate(int *y, int *m, int *d)
{
	*y = GETBDY(UAE4ARMDATE);
	*m = GETBDM(UAE4ARMDATE);
	*d = GETBDD(UAE4ARMDATE);
}


void target_addtorecent (const TCHAR *name, int t)
{
}


void target_reset (void)
{
#ifdef ANDROIDSDL
  if (savestate_state)
    return;
  /* The Early Startup Menu of Kickstart 2.0 and later opens when both mouse
     buttons are down while it boots. Hard to get right with fingers, and the
     menu's own "Boot menu" button does it for you. The buttons stay down in
     the menu for as long as they are held, so hold them no longer than the
     Kickstart takes to get to them - which is almost at once on a fast CPU,
     but not at 7 MHz, where the older 2.x Kickstarts need more than three
     seconds. The frames are counted in emulated time, which stands still
     during the reset delay below: this comes after it. */
  if (boot_menu_request) {
    int tenths = currprefs.m68k_speed == 0 ? 35 : 20;
    boot_menu_request = false;
    inputdevice_hold_mouse_buttons (tenths * (currprefs.ntscmode ? 60 : 50) / 10);
  }
  /* Hold the Amiga just after the reset for a moment, still reading the
     input, so that the buttons or keys can be held down in time. */
  int delay = std::min (std::max (currprefs.reset_delay, 0), 3);
  if (delay > 0 && pause_emulation <= RESET_DELAY_PAUSE) {
    pause_emulation = RESET_DELAY_PAUSE;   /* handle_events() pauses at vsync */
    reset_delay_end = host_millis () + delay * 1000;
  }
#endif
}


uae_u32 emulib_target_getcpurate (uae_u32 v, uae_u32 *low)
{
  *low = 0;
  if (v == 1) {
    *low = 1e+9; /* We have nano seconds */
    return 0;
  } else if (v == 2) {
    int64_t time;
    struct timespec ts;
    clock_gettime (CLOCK_MONOTONIC, &ts);
    time = (((int64_t) ts.tv_sec) * 1000000000) + ts.tv_nsec;
    *low = (uae_u32) (time & 0xffffffff);
    return (uae_u32)(time >> 32);
  }
  return 0;
}

static void target_shutdown(void)
{
#ifndef LINUX_HOST /* switching off the Pandora - never the PC */
	system("sudo poweroff");
#endif
}


bool target_isrelativemode(void)
{
	return true;
}


int driveclick_loadresource (struct drvsample *sp, int drivetype)
{
  for (int type = 0; type < DS_END; type++) {
    char name[MAX_DPATH];
    fetch_datapath(name, MAX_DPATH  -1);
    switch (type) {
      case 0:
        strncat(name, "data/drive_click.wav", MAX_DPATH  -1);
        break;
      case 1:
        strncat(name, "data/drive_spin.wav", MAX_DPATH  -1);
        break;
      case 2:
        strncat(name, "data/drive_spinnd.wav", MAX_DPATH  -1);
        break;
      case 3:
        strncat(name, "data/drive_startup.wav", MAX_DPATH  -1);
        break;
      case 4:
        strncat(name, "data/drive_snatch.wav", MAX_DPATH  -1);
        break;
      default:
        continue;
    }
    
    struct zfile *fh;
    fh = zfile_fopen (name, _T("r"), ZFD_NORMAL);
    if (fh) {
      int size = zfile_size(fh);
      uae_u8 *data = xmalloc (uae_u8, size);
      zfile_fread (data, size, 1, fh);
      
      struct drvsample* s = sp + type;
      int len = size;
      s->p = decodewav(data, &len);
      s->len = len;
      xfree(data);

      zfile_fclose (fh);
    }
  }
  return 1;
}


int generic_main (int argc, char *argv[])
{
  struct sigaction action;
  int ret;
  
	max_uae_width = 768;
	max_uae_height = 625;

  // Get startup path
	getcwd(start_path_data, MAX_DPATH);
	loadAdfDir();
  rp9_init();

  snprintf(savestate_fname, MAX_PATH - 1, "%s/saves/default.ads", start_path_data);
	logging_init ();
  
#ifndef LINUX_HOST
  init_crash_report();

  memset(&action, 0, sizeof(action));
  action.sa_sigaction = signal_segv;
  action.sa_flags = SA_SIGINFO;
  if(sigaction(SIGSEGV, &action, NULL) < 0)
  {
    printf("Failed to set signal handler (SIGSEGV).\n");
    abort();
  }
  if(sigaction(SIGILL, &action, NULL) < 0)
  {
    printf("Failed to set signal handler (SIGILL).\n");
    abort();
  }

  memset(&action, 0, sizeof(action));
  action.sa_sigaction = signal_abort;
  action.sa_flags = SA_SIGINFO;
  if(sigaction(SIGABRT, &action, NULL) < 0)
  {
    printf("Failed to set signal handler (SIGABRT).\n");
    abort();
  }

  memset(&action, 0, sizeof(action));
  action.sa_sigaction = signal_buserror;
  action.sa_flags = SA_SIGINFO;
  if(sigaction(SIGBUS, &action, NULL) < 0)
  {
    printf("Failed to set signal handler (SIGBUS).\n");
    abort();
  }

  memset(&action, 0, sizeof(action));
  action.sa_sigaction = signal_term;
  action.sa_flags = SA_SIGINFO;
  if(sigaction(SIGTERM, &action, NULL) < 0)
  {
    printf("Failed to set signal handler (SIGTERM).\n");
    abort();
  }
#endif /* !LINUX_HOST: no crash handler on the PC, gdb and ASan see the crash */

  alloc_AmigaMem();
  RescanROMs();

#ifdef USE_SDL2
  ret = SDL_Init(SDL_INIT_EVERYTHING);
#else
#ifdef PANDORA
  ret = SDL_Init(SDL_INIT_NOPARACHUTE | SDL_INIT_VIDEO);
#else 
	ret = SDL_Init(SDL_INIT_NOPARACHUTE | SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_JOYSTICK);
#endif
#endif
  if (ret < 0)
	{
		printf("SDL could not initialize! SDL_Error: %s\n", SDL_GetError());
		abort();
	};
  target_detect_displaysize();
  
	keyboard_settrans();
  real_main (argc, argv);
  
  input_closeall();

#if defined(RASPBERRY) && !defined(USE_SDL2)
  graphics_thread_leave();
#else
	SDL_VideoQuit();
#endif
	SDL_Quit();
    
  ClearAvailableROMList();
  romlist_clear();
  free_keyring();
  free_AmigaMem();
  lstMRUDiskList.clear();
  lstMRUCDList.clear();
  rp9_cleanup();
  
  logging_cleanup();

  if(host_poweroff)
	  target_shutdown();

  return 0;
}
