#include <algorithm>
#include <iostream>
#ifdef ANDROID
#include <android/log.h>
#endif
#include <vector>
#include <sstream>
#ifdef USE_SDL2
#include <guisan.hpp>
#include <guisan/sdl.hpp>
#include <guisan/sdl/sdltruetypefont.hpp>
#else
#include <guichan.hpp>
#include <guichan/sdl.hpp>
#include "gui/sdltruetypefont.hpp"
#endif
#include "sysconfig.h"
#include "sysdeps.h"
#include "config.h"
#include "uae.h"
#include "options.h"
#include "keybuf.h"
#include "zfile.h"
#include "gui.h"
#include "gui/SelectorEntry.hpp"
#include "gui/gui_handling.h"
#include "memory-uae.h"
#include "rommgr.h"
#include "newcpu.h"
#include "custom.h"
#include "inputdevice.h"
#include "xwin.h"
#include "drawing.h"
#include "sounddep/sound.h"
#include "audio.h"
#include "keybuf.h"
#include "keyboard.h"
#include "disk.h"
#include "savestate.h"
#include "filesys.h"
#include "autoconf.h"
#include <SDL.h>
#include "threaddep/thread.h"

#ifdef RASPBERRY
#include <linux/kd.h>
#include <sys/ioctl.h>
#endif

int emulating = 0;
struct uae_prefs workprefs;

struct gui_msg {
  int num;
  const char *msg;
};
struct gui_msg gui_msglist[] = {
  { NUMSG_NEEDEXT2,       "The software uses a non-standard floppy disk format. You may need to use a custom floppy disk image file instead of a standard one. This message will not appear again." },
  { NUMSG_NOROM,          "Could not load system ROM, trying system ROM replacement." },
  { NUMSG_NOROMKEY,       "Could not find system ROM key file." },
  { NUMSG_KSROMCRCERROR,  "System ROM checksum incorrect. The system ROM image file may be corrupt." },
  { NUMSG_KSROMREADERROR, "Error while reading system ROM." },
  { NUMSG_NOEXTROM,       "No extended ROM found." },
  { NUMSG_KS68EC020,      "The selected system ROM requires a 68EC020 or later CPU." },
  { NUMSG_KS68020,        "The selected system ROM requires a 68020 or later CPU." },
  { NUMSG_KS68030,        "The selected system ROM requires a 68030 CPU." },
  { NUMSG_STATEHD,        "WARNING: Current configuration is not fully compatible with state saves." },
  { NUMSG_KICKREP,        "You need to have a floppy disk (image file) in DF0: to use the system ROM replacement." },
  { NUMSG_KICKREPNO,      "The floppy disk (image file) in DF0: is not compatible with the system ROM replacement functionality." },
  { NUMSG_ROMNEED,        "One of the following system ROMs is required:\n\n%s\n\nCheck the System ROM path in the Paths panel and click Rescan ROMs." },
  { NUMSG_EXPROMNEED,     "One of the following expansion boot ROMs is required:\n\n%s\n\nCheck the System ROM path in the Paths panel and click Rescan ROMs." },
  { NUMSG_NOMEMORY,       "Out of memory or too much Z3 autoconfig space configured." },
  { NUMSG_NOCAPS,         "capsimg.so not found. CAPS/IPF support not available." },
  { NUMSG_OLDCAPS,        "Old version of capsimg.so found." },

  { -1, "" }
};

std::vector<ConfigFileInfo*> ConfigFilesList;
std::vector<AvailableROM*> lstAvailableROMs;
std::vector<std::string> lstMRUDiskList;
std::vector<std::string> lstMRUCDList;


void AddFileToDiskList(const char *file, int moveToTop)
{
  int i;
  
  for(i=0; i<lstMRUDiskList.size(); ++i)
  {
    if(!strcasecmp(lstMRUDiskList[i].c_str(), file))
    {
      if(moveToTop)
      {
        lstMRUDiskList.erase(lstMRUDiskList.begin() + i);
        lstMRUDiskList.insert(lstMRUDiskList.begin(), file);
      }
      break;
    }
  }
  if(i >= lstMRUDiskList.size())
    lstMRUDiskList.insert(lstMRUDiskList.begin(), file);

  while(lstMRUDiskList.size() > MAX_MRU_DISKLIST)
    lstMRUDiskList.pop_back();
}


void AddFileToCDList(const char *file, int moveToTop)
{
  int i;
  
  for(i=0; i<lstMRUCDList.size(); ++i)
  {
    if(!strcasecmp(lstMRUCDList[i].c_str(), file))
    {
      if(moveToTop)
      {
        lstMRUCDList.erase(lstMRUCDList.begin() + i);
        lstMRUCDList.insert(lstMRUCDList.begin(), file);
      }
      break;
    }
  }
  if(i >= lstMRUCDList.size())
    lstMRUCDList.insert(lstMRUCDList.begin(), file);

  while(lstMRUCDList.size() > MAX_MRU_CDLIST)
    lstMRUCDList.pop_back();
}


void ClearAvailableROMList(void)
{
  while(lstAvailableROMs.size() > 0)
  {
    AvailableROM *tmp = lstAvailableROMs[0];
    lstAvailableROMs.erase(lstAvailableROMs.begin());
    delete tmp;
  }
}

static void addrom(struct romdata *rd, const char *path)
{
  AvailableROM *tmp;
  char tmpName[MAX_DPATH];
  tmp = new AvailableROM();
  getromname(rd, tmpName);
  strncpy(tmp->Name, tmpName, MAX_PATH - 1);
  if(path != NULL)
    strncpy(tmp->Path, path, MAX_PATH - 1);
  tmp->ROMType = rd->type;
  lstAvailableROMs.push_back(tmp);
  romlist_add(path, rd);
}

struct romscandata {
    uae_u8 *keybuf;
    int keysize;
};

static struct romdata *scan_single_rom_2 (struct zfile *f)
{
  uae_u8 buffer[20] = { 0 };
  uae_u8 *rombuf;
  int cl = 0, size;
  struct romdata *rd = 0;

  zfile_fseek (f, 0, SEEK_END);
  size = zfile_ftell (f);
  zfile_fseek (f, 0, SEEK_SET);
  if (size > 524288 * 2) /* don't skip KICK disks or 1M ROMs */
  	return 0;
  zfile_fread (buffer, 1, 11, f);
  if (!memcmp (buffer, "KICK", 4)) {
	  zfile_fseek (f, 512, SEEK_SET);
	  if (size > 262144)
	    size = 262144;
  } else if (!memcmp (buffer, "AMIROMTYPE1", 11)) {
  	cl = 1;
	  size -= 11;
  } else {
	  zfile_fseek (f, 0, SEEK_SET);
  }
  rombuf = xcalloc (uae_u8, size);
  if (!rombuf)
  	return 0;
  zfile_fread (rombuf, 1, size, f);
  if (cl > 0) {
  	decode_cloanto_rom_do (rombuf, size, size);
	  cl = 0;
  }
  if (!cl) {
  	rd = getromdatabydata (rombuf, size);
  	if (!rd && (size & 65535) == 0) {
	    /* check byteswap */
	    int i;
	    for (i = 0; i < size; i+=2) {
    		uae_u8 b = rombuf[i];
    		rombuf[i] = rombuf[i + 1];
    		rombuf[i + 1] = b;
 	    }
 	    rd = getromdatabydata (rombuf, size);
  	}
  }
  free (rombuf);
  return rd;
}

static int isromext(char *path)
{
  char *ext;
  int i;

  if (!path)
	  return 0;
  ext = strrchr (path, '.');
  if (!ext)
  	return 0;
  ext++;

  if (!stricmp (ext, "rom") ||  !stricmp (ext, "adf") || !stricmp (ext, "key")
	|| !stricmp (ext, "a500") || !stricmp (ext, "a1200") || !stricmp (ext, "a4000"))
    return 1;
  for (i = 0; uae_archive_extensions[i]; i++) {
	  if (!stricmp (ext, uae_archive_extensions[i]))
	    return 1;
  }
  return 0;
}

static int scan_rom_2 (struct zfile *f, void *dummy)
{
  char *path = zfile_getname(f);
  struct romdata *rd;

  if (!isromext(path))
	  return 0;
  rd = scan_single_rom_2(f);
  if (rd)
    addrom (rd, path);
  return 0;
}

static void scan_rom(char *path)
{
  if (!isromext(path)) {
	  //write_log("ROMSCAN: skipping file '%s', unknown extension\n", path);
	  return;
  }
  zfile_zopen (path, scan_rom_2, 0);
}


void RescanROMs(void)
{
  std::vector<std::string> files;
  char path[MAX_DPATH];
  
  romlist_clear();
  
  ClearAvailableROMList();
  fetch_rompath(path, MAX_DPATH);
  
  load_keyring(&changed_prefs, path);
  ReadDirectory(path, NULL, &files);
  for(int i=0; i<files.size(); ++i)
  {
    char tmppath[MAX_PATH];
    strncpy(tmppath, path, MAX_PATH - 1);
    strncat(tmppath, files[i].c_str(), MAX_PATH - 1);
    scan_rom (tmppath);
  }
  
	int id = 1;
	for (int id = 1; id < 300; ++id) {
		struct romdata *rd = getromdatabyid (id);
		if (!rd)
			continue;
		if (rd->crc32 == 0xffffffff && strncmp(rd->model, "AROS", 4) == 0)
			addrom (rd, ":AROS");
    if (rd->crc32 == 0xffffffff && rd->id == 63) {
      addrom (rd, ":HRTMon");
    }
	}
}

static void ClearConfigFileList(void)
{
  while(ConfigFilesList.size() > 0)
  {
    ConfigFileInfo *tmp = ConfigFilesList[0];
    ConfigFilesList.erase(ConfigFilesList.begin());
    delete tmp;
  }
}


void ReadConfigFileList(void)
{
  char path[MAX_PATH];
  std::vector<std::string> files;
  const char *filter_rp9[] = { ".rp9", "\0" };
  const char *filter_uae[] = { ".uae", "\0" };
    
  ClearConfigFileList();
  
  // Read rp9 files
  fetch_rp9path(path, MAX_PATH);
  ReadDirectory(path, NULL, &files);
  FilterFiles(&files, filter_rp9);
  for (int i=0; i<files.size(); ++i)
  {
    ConfigFileInfo *tmp = new ConfigFileInfo();
    strncpy(tmp->FullPath, path, MAX_DPATH - 1);
    strncat(tmp->FullPath, files[i].c_str(), MAX_DPATH - 1);
    strncpy(tmp->Name, files[i].c_str(), MAX_DPATH - 1);
    removeFileExtension(tmp->Name);
    strncpy(tmp->Description, _T("rp9"), MAX_PATH - 1);
    ConfigFilesList.push_back(tmp);
  }
  
  // Read standard config files
  fetch_configurationpath(path, MAX_PATH);
  ReadDirectory(path, NULL, &files);
  FilterFiles(&files, filter_uae);
  for (int i=0; i<files.size(); ++i)
  {
    ConfigFileInfo *tmp = new ConfigFileInfo();
    strncpy(tmp->FullPath, path, MAX_DPATH - 1);
    strncat(tmp->FullPath, files[i].c_str(), MAX_DPATH - 1);
    strncpy(tmp->Name, files[i].c_str(), MAX_DPATH - 1);
    removeFileExtension(tmp->Name);
		struct uae_prefs *p = cfgfile_open(tmp->FullPath, NULL);
		if (p) {
			cfgfile_get_description(p, NULL, tmp->Description, tmp->Category, NULL);
			cfgfile_close(p);
		}
    ConfigFilesList.push_back(tmp);
  }
}

ConfigFileInfo* SearchConfigInList(const char *name)
{
  for(int i=0; i<ConfigFilesList.size(); ++i)
  {
    if(!strncasecmp(ConfigFilesList[i]->Name, name, MAX_DPATH))
      return ConfigFilesList[i];
  }
  return NULL;
}


static void clearallkeys (void)
{
	inputdevice_updateconfig (&changed_prefs, &currprefs);
}


static void setmouseactive(int active)
{
	if (active) {
		inputdevice_acquire(TRUE);
	} else {
		inputdevice_acquire (FALSE);
		inputdevice_releasebuttons();
	}
}


static void prefs_to_gui(struct uae_prefs *p)
{
	default_prefs(&workprefs, false, 0);
	copy_prefs(p, &workprefs);
  /* filesys hack */
  changed_prefs.mountitems = currprefs.mountitems;
  memcpy(&changed_prefs.mountconfig, &currprefs.mountconfig, MOUNT_CONFIG_SIZE * sizeof (struct uaedev_config_info));
	set_config_changed ();
}


static void gui_to_prefs (void)
{
	/* Always copy our prefs to changed_prefs, ... */
	copy_prefs(&workprefs, &changed_prefs);
  /* filesys hack */
  currprefs.mountitems = changed_prefs.mountitems;
  memcpy(&currprefs.mountconfig, &changed_prefs.mountconfig, MOUNT_CONFIG_SIZE * sizeof (struct uaedev_config_info));
	fixup_prefs (&changed_prefs, true);
}


static void get_settings(void)
{
	memset (&workprefs, 0, sizeof (struct uae_prefs));
  prefs_to_gui(&changed_prefs);

  run_gui();
  gui_to_prefs();

	if(quit_program)
		screen_is_picasso = 0;

  update_display(&changed_prefs);
}


int gui_init (void)
{
  int ret = 0;
  
	emulating=0;
	
  if(lstAvailableROMs.size() == 0)
    RescanROMs();

  graphics_subshutdown();

	prefs_to_gui(&changed_prefs);
	inputdevice_updateconfig(NULL, &workprefs);

  get_settings();
  
  if(quit_program < 0)
    quit_program = -quit_program;
  if(quit_program == UAE_QUIT)
    ret = -2; // Quit without start of emulator

	getcapslock();
	inputdevice_acquire (TRUE);

	emulating=1;
  return ret;
}

void gui_exit(void)
{
	sync();
	stop_sound();
	saveAdfDir();
	ClearConfigFileList();
	ClearAvailableROMList();
}


static void gui_purge_events(void)
{
	int counter = 0;

	SDL_Event event;
	SDL_Delay(150);
	// Strangely PS3 controller always send events, so we need a maximum number of event to purge.
	while (SDL_PollEvent(&event) && counter < 50)
	{
		counter++;
		SDL_Delay(10);
	}
}


/* The folder previews were written to before they moved next to the state. */
char screenshot_filename_legacy[MAX_DPATH];

int gui_update (void)
{
  char tmp[MAX_PATH];

  fetch_savestatepath(savestate_fname, MAX_DPATH);
  /* The preview belongs to the savestate, so keep the two together. They used
     to be split - the state in the savestates folder, the picture in one of
     its own - which was harmless while both sat inside the app's directory,
     but that folder can now be chosen, and the halves would end up in
     different places. fetch_screenshotpath() had no other caller. */
  fetch_savestatepath(screenshot_filename, MAX_DPATH);
  /* And where it used to be written, so a preview saved by an older version
     is still found rather than silently lost. */
  fetch_screenshotpath(screenshot_filename_legacy, MAX_DPATH);
  
  if(strlen(currprefs.floppyslots[0].df) > 0)
    extractFileName(currprefs.floppyslots[0].df, tmp);
  else
    strncpy(tmp, last_loaded_config, MAX_PATH - 1);

  strncat(savestate_fname, tmp, MAX_DPATH - 1);
  strncat(screenshot_filename, tmp, MAX_DPATH - 1);
  strncat(screenshot_filename_legacy, tmp, MAX_DPATH - 1);
  removeFileExtension(savestate_fname);
  removeFileExtension(screenshot_filename);
  removeFileExtension(screenshot_filename_legacy);

  switch(currentStateNum)
  {
    case 1:
  		strncat(savestate_fname,"-1.uss", MAX_PATH - 1);
	    strncat(screenshot_filename,"-1.png", MAX_PATH - 1);
	    strncat(screenshot_filename_legacy,"-1.png", MAX_PATH - 1);
	    break;
    case 2:
  		strncat(savestate_fname,"-2.uss", MAX_PATH - 1);
  		strncat(screenshot_filename,"-2.png", MAX_PATH - 1);
  		strncat(screenshot_filename_legacy,"-2.png", MAX_PATH - 1);
  		break;
    case 3:
  		strncat(savestate_fname,"-3.uss", MAX_PATH - 1);
  		strncat(screenshot_filename,"-3.png", MAX_PATH - 1);
  		strncat(screenshot_filename_legacy,"-3.png", MAX_PATH - 1);
  		break;
    default: 
	   	strncat(savestate_fname,".uss", MAX_PATH - 1);
  		strncat(screenshot_filename,".png", MAX_PATH - 1);
  		strncat(screenshot_filename_legacy,".png", MAX_PATH - 1);
  }

  return 0;
}


void gui_display (void)
{
	if (quit_program != 0)
		return;
	emulating=1;

	setpaused (7);
	inputdevice_unacquire ();
  //wait_keyrelease(); ToDo: implement in host spezific xy_input.cpp
  clearallkeys ();
  setmouseactive(0);
  pause_emulation = 7; // Force continue after exit gui
  
  graphics_subshutdown();

  get_settings();

	/* Clear menu garbage at the bottom of the screen */
	black_screen_now();
  gui_update ();
  gui_purge_events();

	reset_sound();
  inputdevice_copyconfig (&changed_prefs, &currprefs);
  inputdevice_config_change_test();
	clearallkeys ();

  getcapslock();
	resumepaused (7);
	inputdevice_acquire (TRUE);
	setmouseactive(1);
	
	reset_sync();
  fpscounter_reset();
}

  
void gui_led(int led, int on, int brightness)
{
#ifdef RASPBERRY
	unsigned char kbd_led_status;
   
	// Check current prefs/ update if changed
	if (currprefs.kbd_led_num != changed_prefs.kbd_led_num) 
	  currprefs.kbd_led_num = changed_prefs.kbd_led_num;
	if (currprefs.kbd_led_scr != changed_prefs.kbd_led_scr) 
	  currprefs.kbd_led_scr = changed_prefs.kbd_led_scr;
	if (currprefs.kbd_led_cap != changed_prefs.kbd_led_cap) 
	  currprefs.kbd_led_cap = changed_prefs.kbd_led_cap;
   
	ioctl(0, KDGETLED, &kbd_led_status);
   
	// Handle floppy led status
	if (led == LED_DF0 || led == LED_DF1 || led == LED_DF2 || led == LED_DF3)
	{ 
		if (currprefs.kbd_led_num == led)
		{  
			if (on) 
			  kbd_led_status |= LED_NUM;
			else 
			  kbd_led_status &= ~LED_NUM;
		}
		if (currprefs.kbd_led_scr == led)
		{  
			if (on) 
			  kbd_led_status |= LED_SCR;
			else 
			  kbd_led_status &= ~LED_SCR;
		}
	}
   
	// Handle power, hd/cd led status
	if (led == LED_POWER || led == LED_HD || led == LED_CD)
	{ 
		if (currprefs.kbd_led_num == led)
		{   
			if (on) 
			  kbd_led_status |= LED_NUM;
			else 
			  kbd_led_status &= ~LED_NUM;
		}
		if (currprefs.kbd_led_scr == led)
		{   
			if (on) 
			  kbd_led_status |= LED_SCR;
			else 
			  kbd_led_status &= ~LED_SCR;
		}
	}
  
	ioctl(0, KDSETLED, kbd_led_status);
#endif
}


static void gui_flicker_led2 (int led, int unitnum, int status)
{
	static int resetcounter[LED_MAX];
	uae_s8 old;
	uae_s8 *p;

	if (led == LED_HD)
		p = &gui_data.hd;
	else if (led == LED_CD)
		p = &gui_data.cd;
	else
		return;
	old = *p;
	if (status < 0) {
#ifdef RASPBERRY
		if (old < 0) {
			gui_led (led, -1, -1);
		} else {
			gui_led (led, 0, -1);
		}
#endif
		return;
	}
	if (status == 0 && old < 0) {
		*p = 0;
		resetcounter[led] = 0;
#ifdef RASPBERRY
		gui_led (led, 0, -1);
#endif
		return;
	}
	if (status == 0) {
		resetcounter[led]--;
		if (resetcounter[led] > 0)
			return;
	}
	*p = status;
	resetcounter[led] = 4;
#ifdef RASPBERRY
	if (old != *p)
		gui_led (led, *p, -1);
#endif
}

void gui_flicker_led (int led, int unitnum, int status)
{
	if (led < 0) {
		gui_flicker_led2(LED_HD, 0, 0);
		gui_flicker_led2(LED_CD, 0, 0);
	} else {
		gui_flicker_led2(led, unitnum, status);
	}
}


void gui_message (const char *format,...)
{
  char msg[2048];
  va_list parms;

  va_start (parms, format);
  vsprintf( msg, format, parms );
  va_end (parms);

#ifdef ANDROID
  __android_log_print(ANDROID_LOG_ERROR, "uae4arm", "gui_message: %s", msg);
#endif
  target_startup_msg("Error", msg);
  uae_restart(1, NULL);
}

void notify_user (int msg)
{
  int i=0;
  while(gui_msglist[i].num >= 0)
  {
    if(gui_msglist[i].num == msg)
    {
      gui_message(gui_msglist[i].msg);
      break;
    }
    ++i;
  }
}

void notify_user_parms (int msg, const TCHAR *parms, ...)
{
	TCHAR msgtxt[MAX_DPATH];
	TCHAR tmp[MAX_DPATH];
	int c = 0;
	va_list parms2;

  int i=0;
  while(gui_msglist[i].num >= 0)
  {
    if(gui_msglist[i].num == msg)
    {
      strncpy(tmp, gui_msglist[i].msg, MAX_DPATH - 1);
    	va_start (parms2, parms);
    	_vsntprintf (msgtxt, sizeof msgtxt / sizeof (TCHAR), tmp, parms2);
      gui_message(msgtxt);
    	va_end (parms2);
      break;
    }
    ++i;
  }
}


int translate_message (int msg,	TCHAR *out)
{
  int i=0;
  while(gui_msglist[i].num >= 0)
  {
    if(gui_msglist[i].num == msg)
    {
      strncpy(out, gui_msglist[i].msg, MAX_DPATH - 1);
      return 1;
    }
    ++i;
  }
  return 0;
}


void FilterFiles(std::vector<std::string> *files, const char *filter[])
{
  for (int q=0; q<files->size(); q++)
  {
    std::string tmp = (*files)[q];
    
    bool bRemove = true;
    for(int f=0; filter[f] != NULL && strlen(filter[f]) > 0; ++f)
    {
      if(tmp.size() >= strlen(filter[f]))
      {
        if(!strcasecmp(tmp.substr(tmp.size() - strlen(filter[f])).c_str(), filter[f]))
        {
          bRemove = false;
          break;
        }
      }
    }
    
    if(bRemove)
    {
      files->erase(files->begin() + q);
      --q;
    }
  }  
}


static bool DevicenameExists(const char *name)
{
  int i;
  struct uaedev_config_data *uci;
  struct uaedev_config_info *ci;
  
  /* The panel edits workprefs, and changed_prefs only catches up with it when
     emulation starts - so a drive added a moment ago in the GUI was invisible
     here and every new one was offered DH0 again. Count from mountitems too:
     entries past it are leftovers and must not reserve a name. */
  for(i=0; i<workprefs.mountitems; ++i)
  {
    uci = &workprefs.mountconfig[i];
    ci = &uci->ci;
    
    if(ci->devname && ci->devname[0])
    {
      if(!strcmp(ci->devname, name))
        return true;
      if(ci->volname != 0 && !strcmp(ci->volname, name))
        return true;
    }
  }
  return false;
}


void CreateDefaultDevicename(char *name)
{
  int freeNum = 0;
  bool foundFree = false;
  
  while(!foundFree && freeNum < 10)
  {
    sprintf(name, "DH%d", freeNum);
    foundFree = !DevicenameExists(name);
    ++freeNum;
  }
}


int tweakbootpri (int bp, int ab, int dnm)
{
  if (dnm)
  	return BOOTPRI_NOAUTOMOUNT;
  if (!ab)
  	return BOOTPRI_NOAUTOBOOT;
  if (bp < -127)
  	bp = -127;
  return bp;
}


struct fsvdlg_vals current_fsvdlg;
struct hfdlg_vals current_hfdlg;

void hardfile_testrdb (struct hfdlg_vals *hdf)
{
	uae_u8 id[512];
	int i;
	struct hardfiledata hfd;

	memset (id, 0, sizeof id);
	memset (&hfd, 0, sizeof hfd);
	hfd.ci.readonly = true;
	hfd.ci.blocksize = 512;
	if (hdf_open (&hfd, hdf->ci.rootdir) > 0) {
		for (i = 0; i < 16; i++) {
			hdf_read_rdb (&hfd, id, i * 512, 512);
			bool babe = id[0] == 0xBA && id[1] == 0xBE; // A2090
			if (!memcmp (id, "RDSK\0\0\0", 7) || !memcmp (id, "CDSK\0\0\0", 7) || !memcmp (id, "DRKS\0\0", 6) ||
				(id[0] == 0x53 && id[1] == 0x10 && id[2] == 0x9b && id[3] == 0x13 && id[4] == 0 && id[5] == 0) || babe) {
				// RDSK or ADIDE "encoded" RDSK
				int blocksize = 512;
				if (!babe)
					blocksize = (id[16] << 24)  | (id[17] << 16) | (id[18] << 8) | (id[19] << 0);
				hdf->ci.cyls = hdf->ci.highcyl = hdf->forcedcylinders = 0;
				hdf->ci.sectors = 0;
				hdf->ci.surfaces = 0;
				hdf->ci.reserved = 0;
				hdf->ci.bootpri = 0;
				hdf->ci.devname[0] = 0;
				if (blocksize >= 512)
					hdf->ci.blocksize = blocksize;
				break;
			}
		}
		hdf_close (&hfd);
	}
}

void default_fsvdlg (struct fsvdlg_vals *f)
{
	memset (f, 0, sizeof (struct fsvdlg_vals));
	f->ci.type = UAEDEV_DIR;
}

void default_hfdlg (struct hfdlg_vals *f)
{
	int ctrl = f->ci.controller_type;
	int unit = f->ci.controller_unit;
	memset (f, 0, sizeof (struct hfdlg_vals));
	uci_set_defaults (&f->ci);
	f->original = true;
	f->ci.type = UAEDEV_HDF;
	f->ci.controller_type = ctrl;
	f->ci.controller_unit = unit;
	f->ci.unit_feature_level = 1;
}
