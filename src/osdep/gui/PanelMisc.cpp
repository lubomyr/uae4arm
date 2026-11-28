#ifdef USE_SDL2
#include <guisan.hpp>
#include <SDL_ttf.h>
#include <guisan/sdl.hpp>
#include <guisan/sdl/sdltruetypefont.hpp>
#else
#include <guichan.hpp>
#include <SDL/SDL_ttf.h>
#include <guichan/sdl.hpp>
#include "sdltruetypefont.hpp"
#endif
#include "SelectorEntry.hpp"
#include "UaeCheckBox.hpp"
#include "UaeDropDown.hpp"
#include "GenericListModel.h"

#include "sysconfig.h"
#include "sysdeps.h"
#include "config.h"
#include "options.h"
#include "include/memory-uae.h"
#include "uae.h"
#include "autoconf.h"
#include "filesys.h"
#include "statusline.h"
#include "gui.h"
#include "gui_handling.h"
#include "midi_host.h"
#ifdef ANDROIDSDL
#include <SDL_android.h>
extern "C" int SDL_ANDROID_VideoMultithreaded;
#endif

/* "Pandora Speed" clocks the Pandora handheld's own CPU - nothing to do on
   Android or a PC */
#if defined(ANDROID) || defined(LINUX_HOST)
#undef PANDORA
#endif


static gcn::UaeCheckBox* chkStatusLine;
static gcn::UaeCheckBox* chkStatusLineRTG;
static gcn::UaeCheckBox* chkShowIdleLed;
static gcn::UaeCheckBox* chkShowFPSLed;
static gcn::UaeCheckBox* chkShowHDLed;
static gcn::UaeCheckBox* chkShowCDLed;
static gcn::UaeCheckBox* chkShowDFxLed;

static gcn::UaeCheckBox* chkShowGUI;
#ifdef PANDORA
static gcn::Label* lblPandoraSpeed;
static gcn::Label* lblPandoraSpeedInfo;
static gcn::Slider* sldPandoraSpeed;
#endif
static gcn::Label* lblMenuTheme;
static gcn::UaeDropDown* cboMenuTheme;
static const TCHAR* menuThemeLabels[] = { _T("Light"), _T("Dark") };
static gcn::GenericListModel menuThemeList(menuThemeLabels, 2);
static gcn::UaeCheckBox* chkBSDSocket;
static gcn::UaeCheckBox* chkNativeCode;
static gcn::UaeCheckBox* chkMasterWP;
static gcn::UaeCheckBox* chkMidi;
static gcn::UaeCheckBox* chkKeyboardAmiga;

static gcn::Label* lblMidiCounts;

/* What MIDI goes to under its checkbox; a device can come or go while the
   menu shows, so it looks again now and then. Below it, the bytes sent,
   received and read by the Amiga, to see where they stop. */
class MidiStatusLabel : public gcn::Label
{
public:
  MidiStatusLabel() : gcn::Label(""), frames(0) {}
  void update(void)
  {
    TCHAR out[128], in[128], text[300], counts[100];
    frames = 30;
    counts[0] = 0;
    if (!workprefs.midi_serial)
      text[0] = 0;
    else if (!midi_host_is_open())
      _tcscpy(text, _T("MIDI is not available"));
    else {
      midi_host_device(false, out, sizeof out);
      midi_host_device(true, in, sizeof in);
      if (!out[0] && !in[0])
#ifdef ANDROIDSDL
        _tcscpy(text, _T("No device, waiting for one"));
#else
        _tcscpy(text, _T("Not connected, see aconnect"));
#endif
      else if (!_tcscmp(out, in))
        _sntprintf(text, sizeof text, _T("Device: %s"), out);
      else if (!in[0])
        _sntprintf(text, sizeof text, _T("Out: %s"), out);
      else if (!out[0])
        _sntprintf(text, sizeof text, _T("In: %s"), in);
      else
        _sntprintf(text, sizeof text, _T("Out: %s, in: %s"), out, in);
      unsigned int nout, nin, nlost, ntaken;
      midi_host_counts(&nout, &nin, &nlost, &ntaken);
      if (nlost)
        _sntprintf(counts, sizeof counts, _T("Out %u  In %u  Read %u  Lost %u"), nout, nin, ntaken, nlost);
      else
        _sntprintf(counts, sizeof counts, _T("Out %u  In %u  Read %u"), nout, nin, ntaken);
    }
    if (getCaption() != text)
      setCaption(text);
    if (lblMidiCounts->getCaption() != counts)
      lblMidiCounts->setCaption(counts);
  }
  virtual void logic(void)
  {
    if (--frames <= 0)
      update();
  }
private:
  int frames;
};
static MidiStatusLabel* lblMidiStatus;

/* Open MIDI as soon as it is ticked, to show what it reaches; the emulation
   keeps it open or closes it again when it goes on */
static void sync_midi(void)
{
  if (workprefs.midi_serial)
    midi_host_open();
  else
    midi_host_close();
  lblMidiStatus->update();
}
#ifdef ANDROIDSDL
static gcn::Label* lblResetDelay;
static gcn::UaeDropDown* cboResetDelay;
static const TCHAR* resetDelayLabels[] = { _T("Off"), _T("1 s"), _T("2 s"), _T("3 s") };
static gcn::GenericListModel resetDelayList(resetDelayLabels, 4);
static gcn::UaeCheckBox* chkVideoThread;
static gcn::Label* lblMenuAspect;
static gcn::UaeDropDown* cboMenuAspect;
static const TCHAR* menuAspectLabels[] = { _T("Like config"), _T("Full screen"), _T("4:3") };
static gcn::GenericListModel menuAspectList(menuAspectLabels, 3);
extern void gui_set_screen_ratio(int keep);
#endif


static void RefreshPanelMisc(void)
{
  chkStatusLine->setSelected(workprefs.leds_on_screen & STATUSLINE_CHIPSET);
  chkStatusLineRTG->setSelected(workprefs.leds_on_screen & STATUSLINE_RTG);
  chkShowIdleLed->setSelected(workprefs.leds_on_screen_mask[0] & (1 << LED_CPU));
  chkShowFPSLed->setSelected(workprefs.leds_on_screen_mask[0] & (1 << LED_FPS));
  chkShowHDLed->setSelected(workprefs.leds_on_screen_mask[0] & (1 << LED_HD));
  chkShowCDLed->setSelected(workprefs.leds_on_screen_mask[0] & (1 << LED_CD));
  chkShowDFxLed->setSelected(workprefs.leds_on_screen_mask[0] & (1 << LED_DF0));

  chkShowGUI->setSelected(workprefs.start_gui);
  chkBSDSocket->setSelected(workprefs.socket_emu);
  chkNativeCode->setSelected(workprefs.native_code);
  chkMasterWP->setSelected(workprefs.floppy_read_only);
  chkMidi->setSelected(workprefs.midi_serial);
  sync_midi();
  cboMenuTheme->setSelected(gui_theme == 1 ? 1 : 0);
  chkKeyboardAmiga->setSelected(keyboard_amiga_only != 0);
#ifdef ANDROIDSDL
  cboResetDelay->setSelected(std::min(std::max(workprefs.reset_delay, 0), 3));
  chkVideoThread->setSelected(SDL_ANDROID_VideoMultithreaded != 0);
  cboMenuAspect->setSelected(std::min(std::max(gui_aspect, 0), 2));
#endif

#ifdef PANDORA
  TCHAR tmp[20];
  sldPandoraSpeed->setValue(workprefs.pandora_cpu_speed);
  snprintf(tmp, 20, "%d MHz", workprefs.pandora_cpu_speed);
  lblPandoraSpeedInfo->setCaption(tmp);
#endif
}


static void SetClearLED(int mask, bool state)
{
  if(state) {
    workprefs.leds_on_screen_mask[0] = workprefs.leds_on_screen_mask[0] | mask;
    workprefs.leds_on_screen_mask[1] = workprefs.leds_on_screen_mask[1] | mask;
  } else {
    workprefs.leds_on_screen_mask[0] = workprefs.leds_on_screen_mask[0] & ~mask;
    workprefs.leds_on_screen_mask[1] = workprefs.leds_on_screen_mask[1] & ~mask;
  }
}


class MiscActionListener : public gcn::ActionListener
{
  public:
    void action(const gcn::ActionEvent& actionEvent)
    {
      if (actionEvent.getSource() == chkStatusLine) {
        if(chkStatusLine->isSelected())
          workprefs.leds_on_screen = workprefs.leds_on_screen | STATUSLINE_CHIPSET;
        else
          workprefs.leds_on_screen = workprefs.leds_on_screen & ~STATUSLINE_CHIPSET;

      } else if (actionEvent.getSource() == chkStatusLineRTG) {
        if(chkStatusLineRTG->isSelected())
          workprefs.leds_on_screen = workprefs.leds_on_screen | STATUSLINE_RTG;
        else
          workprefs.leds_on_screen = workprefs.leds_on_screen & ~STATUSLINE_RTG;
      
      } else if (actionEvent.getSource() == chkShowIdleLed)
        SetClearLED(1 << LED_CPU, chkShowIdleLed->isSelected());

      else if (actionEvent.getSource() == chkShowFPSLed)
        SetClearLED(1 << LED_FPS, chkShowFPSLed->isSelected());

      else if (actionEvent.getSource() == chkShowHDLed)
        SetClearLED(1 << LED_HD, chkShowHDLed->isSelected());

      else if (actionEvent.getSource() == chkShowCDLed)
        SetClearLED(1 << LED_CD, chkShowCDLed->isSelected());

      else if (actionEvent.getSource() == chkShowDFxLed)
        SetClearLED((1 << LED_DF0) | (1 << LED_DF1) | (1 << LED_DF2) | (1 << LED_DF3), chkShowDFxLed->isSelected());
  
      else if (actionEvent.getSource() == chkShowGUI)
        workprefs.start_gui = chkShowGUI->isSelected();

      else if (actionEvent.getSource() == chkBSDSocket)
        workprefs.socket_emu = chkBSDSocket->isSelected();
      else if (actionEvent.getSource() == chkNativeCode)
        workprefs.native_code = chkNativeCode->isSelected();
        
      else if (actionEvent.getSource() == chkMasterWP) {
        workprefs.floppy_read_only = chkMasterWP->isSelected();
      }

      else if (actionEvent.getSource() == chkMidi) {
        workprefs.midi_serial = chkMidi->isSelected();
        sync_midi();
      }
#ifdef ANDROIDSDL
      else if (actionEvent.getSource() == cboMenuAspect) {
        // Of the app, like the theme; shows at once
        int aspect = cboMenuAspect->getSelected();
        if (aspect != gui_aspect) {
          gui_aspect = aspect;
          saveAdfDir();
          gui_set_screen_ratio(workprefs.keepAspectRatio);
        }
      }
#endif
      else if (actionEvent.getSource() == chkKeyboardAmiga) {
        // Of the app: a keyboard belongs to the device, not to a game
        keyboard_amiga_only = chkKeyboardAmiga->isSelected() ? 1 : 0;
        saveAdfDir();
      }
      else if (actionEvent.getSource() == cboMenuTheme) {
        // Of the app, not of the configuration. The menu is made again in
        // the new colors once this action is over.
        int theme = cboMenuTheme->getSelected();
        if (theme != gui_theme) {
          gui_theme = theme;
          saveAdfDir();
          RegisterRefreshFunc(gui_rebuild_for_theme);
        }
      }
#ifdef ANDROIDSDL
      else if (actionEvent.getSource() == cboResetDelay)
        workprefs.reset_delay = cboResetDelay->getSelected();
      else if (actionEvent.getSource() == chkVideoThread) {
        // An option of the SDL wrapper, not of the configuration: it takes a
        // restart, and if the app does not come up with the thread, the next
        // start turns it off again.
        int on = chkVideoThread->isSelected();
        if (ShowMessage("Separate thread for video", "uae4arm restarts to apply this.",
            "Changes not saved to a configuration are lost.", "Restart", "Cancel")) {
          SDL_ANDROID_SetConfigOption(SDL_ANDROID_CONFIG_VIDEO_MULTITHREADED, on);
          SDL_ANDROID_RestartMyself(NULL);
        } else {
          chkVideoThread->setSelected(!on);
        }
      }
#endif

#ifdef PANDORA
      else if (actionEvent.getSource() == sldPandoraSpeed)
      {
        int newspeed = (int) sldPandoraSpeed->getValue();
        newspeed = newspeed - (newspeed % 20);
        if(workprefs.pandora_cpu_speed != newspeed)
        {
          workprefs.pandora_cpu_speed = newspeed;
          RefreshPanelMisc();
        }
      }
#endif
    }
};
static MiscActionListener* miscActionListener;


void InitPanelMisc(const struct _ConfigCategory& category)
{
  miscActionListener = new MiscActionListener();

	chkStatusLine = new gcn::UaeCheckBox("Status line native");
	chkStatusLine->setId("StatusLine");
  chkStatusLine->addActionListener(miscActionListener);

	chkStatusLineRTG = new gcn::UaeCheckBox("Status line RTG");
	chkStatusLineRTG->setId("StatusLineRTG");
  chkStatusLineRTG->addActionListener(miscActionListener);

	chkShowIdleLed = new gcn::UaeCheckBox("Idle led");
	chkShowIdleLed->setId("ShowIdle");
  chkShowIdleLed->addActionListener(miscActionListener);

	chkShowFPSLed = new gcn::UaeCheckBox("FPS led");
	chkShowFPSLed->setId("ShowFPS");
  chkShowFPSLed->addActionListener(miscActionListener);

	chkShowHDLed = new gcn::UaeCheckBox("HD led");
	chkShowHDLed->setId("ShowHD");
  chkShowHDLed->addActionListener(miscActionListener);

	chkShowCDLed = new gcn::UaeCheckBox("CD leds");
	chkShowCDLed->setId("ShowCD");
  chkShowCDLed->addActionListener(miscActionListener);

	chkShowDFxLed = new gcn::UaeCheckBox("Disk led");
	chkShowDFxLed->setId("ShowDisk");
  chkShowDFxLed->addActionListener(miscActionListener);

	chkShowGUI = new gcn::UaeCheckBox("Show GUI on startup");
	chkShowGUI->setId("ShowGUI");
  chkShowGUI->addActionListener(miscActionListener);

#ifdef PANDORA
	lblPandoraSpeed = new gcn::Label("Pandora Speed:");
  lblPandoraSpeed->setSize(110, LABEL_HEIGHT);
  lblPandoraSpeed->setAlignment(gcn::Graphics::RIGHT);
  sldPandoraSpeed = new gcn::Slider(500, 1260);
  sldPandoraSpeed->setSize(200, SLIDER_HEIGHT);
  sldPandoraSpeed->setBaseColor(gui_baseCol);
	sldPandoraSpeed->setMarkerLength(20);
	sldPandoraSpeed->setStepLength(20);
	sldPandoraSpeed->setId("PandSpeed");
  sldPandoraSpeed->addActionListener(miscActionListener);
  lblPandoraSpeedInfo = new gcn::Label("1000 MHz");
#endif

	chkBSDSocket = new gcn::UaeCheckBox("bsdsocket.library");
  chkBSDSocket->setId("BSDSocket");
  chkBSDSocket->addActionListener(miscActionListener);

	chkNativeCode = new gcn::UaeCheckBox("uaenative.library");
  chkNativeCode->setId("NativeCode");
  chkNativeCode->addActionListener(miscActionListener);

	chkMasterWP = new gcn::UaeCheckBox("Master floppy write protection");
  chkMasterWP->setId("MasterWP");
  chkMasterWP->addActionListener(miscActionListener);

	chkMidi = new gcn::UaeCheckBox("MIDI on serial port");
  chkMidi->setId("Midi");
  chkMidi->addActionListener(miscActionListener);
  lblMidiStatus = new MidiStatusLabel();
  lblMidiStatus->setSize(230, LABEL_HEIGHT);
  lblMidiCounts = new gcn::Label("");
  lblMidiCounts->setSize(230, LABEL_HEIGHT);

  chkKeyboardAmiga = new gcn::UaeCheckBox("Keyboard: no joystick keys");
  chkKeyboardAmiga->setId("KeyboardAmiga");
  chkKeyboardAmiga->addActionListener(miscActionListener);

  lblMenuTheme = new gcn::Label("Menu theme:");
  cboMenuTheme = new gcn::UaeDropDown(&menuThemeList);
  cboMenuTheme->setSize(80, DROPDOWN_HEIGHT);
  cboMenuTheme->setBaseColor(gui_baseCol);
  cboMenuTheme->setId("MenuTheme");
  cboMenuTheme->addActionListener(miscActionListener);
#ifdef ANDROIDSDL
  lblMenuAspect = new gcn::Label("Menu aspect:");
  cboMenuAspect = new gcn::UaeDropDown(&menuAspectList);
  cboMenuAspect->setSize(110, DROPDOWN_HEIGHT);
  cboMenuAspect->setBaseColor(gui_baseCol);
  cboMenuAspect->setId("MenuAspect");
  cboMenuAspect->addActionListener(miscActionListener);
#endif

#ifdef ANDROIDSDL
  lblResetDelay = new gcn::Label("Reset delay:");
  cboResetDelay = new gcn::UaeDropDown(&resetDelayList);
  cboResetDelay->setSize(60, DROPDOWN_HEIGHT);
  cboResetDelay->setBaseColor(gui_baseCol);
  cboResetDelay->setId("ResetDelay");
  cboResetDelay->addActionListener(miscActionListener);
  chkVideoThread = new gcn::UaeCheckBox("Separate thread for video");
  chkVideoThread->setId("VideoThread");
  chkVideoThread->addActionListener(miscActionListener);
#endif
  
  int posY = DISTANCE_BORDER;
  category.panel->add(chkShowGUI, DISTANCE_BORDER, posY);
  posY += chkShowGUI->getHeight() + DISTANCE_NEXT_Y;
  category.panel->add(chkBSDSocket, DISTANCE_BORDER, posY);
  posY += chkBSDSocket->getHeight() + DISTANCE_NEXT_Y;
  category.panel->add(chkMasterWP, DISTANCE_BORDER, posY);
  posY += chkMasterWP->getHeight() + DISTANCE_NEXT_Y;
  category.panel->add(chkMidi, DISTANCE_BORDER, posY);
  posY += chkMidi->getHeight() + 4;
  category.panel->add(lblMidiStatus, DISTANCE_BORDER + 24, posY);
  posY += lblMidiStatus->getHeight() + 2;
  category.panel->add(lblMidiCounts, DISTANCE_BORDER + 24, posY);
  posY += lblMidiCounts->getHeight() + DISTANCE_NEXT_Y;
#ifdef ANDROIDSDL
  category.panel->add(lblResetDelay, DISTANCE_BORDER, posY + 2);
  category.panel->add(cboResetDelay, DISTANCE_BORDER + lblResetDelay->getWidth() + 8, posY);
  posY += cboResetDelay->getHeight() + DISTANCE_NEXT_Y;
  category.panel->add(chkVideoThread, DISTANCE_BORDER, posY);
  posY += chkVideoThread->getHeight() + DISTANCE_NEXT_Y;
#endif
  category.panel->add(chkKeyboardAmiga, DISTANCE_BORDER, posY);
  posY += chkKeyboardAmiga->getHeight() + DISTANCE_NEXT_Y;
  category.panel->add(lblMenuTheme, DISTANCE_BORDER, posY + 2);
  category.panel->add(cboMenuTheme, DISTANCE_BORDER + lblMenuTheme->getWidth() + 8, posY);
  posY += cboMenuTheme->getHeight() + DISTANCE_NEXT_Y;
#ifdef ANDROIDSDL
  category.panel->add(lblMenuAspect, DISTANCE_BORDER, posY + 2);
  category.panel->add(cboMenuAspect, DISTANCE_BORDER + lblMenuAspect->getWidth() + 8, posY);
  posY += cboMenuAspect->getHeight() + DISTANCE_NEXT_Y;
#endif

	posY = DISTANCE_BORDER;
  category.panel->add(chkStatusLine, DISTANCE_BORDER + 260, posY);
  posY += chkStatusLine->getHeight() + DISTANCE_NEXT_Y;
  category.panel->add(chkStatusLineRTG, DISTANCE_BORDER + 260, posY);
  posY += chkStatusLineRTG->getHeight() + DISTANCE_NEXT_Y;
  category.panel->add(chkShowIdleLed, DISTANCE_BORDER + 260, posY);
  posY += chkShowIdleLed->getHeight() + DISTANCE_NEXT_Y;
  category.panel->add(chkShowFPSLed, DISTANCE_BORDER + 260, posY);
  posY += chkShowFPSLed->getHeight() + DISTANCE_NEXT_Y;
  category.panel->add(chkShowHDLed, DISTANCE_BORDER + 260, posY);
  posY += chkShowHDLed->getHeight() + DISTANCE_NEXT_Y;
  category.panel->add(chkShowCDLed, DISTANCE_BORDER + 260, posY);
  posY += chkShowCDLed->getHeight() + DISTANCE_NEXT_Y;
  category.panel->add(chkShowDFxLed, DISTANCE_BORDER + 260, posY);
  posY += chkShowDFxLed->getHeight() + DISTANCE_NEXT_Y;
  category.panel->add(chkNativeCode, DISTANCE_BORDER + 260, posY);
  posY += chkNativeCode->getHeight() + DISTANCE_NEXT_Y;

#ifdef PANDORA
  category.panel->add(lblPandoraSpeed, DISTANCE_BORDER, posY);
  category.panel->add(sldPandoraSpeed, DISTANCE_BORDER + lblPandoraSpeed->getWidth() + 8, posY);
  category.panel->add(lblPandoraSpeedInfo, sldPandoraSpeed->getX() + sldPandoraSpeed->getWidth() + 12, posY);
  posY += sldPandoraSpeed->getHeight() + DISTANCE_NEXT_Y;
#endif
  
  RefreshPanelMisc();
}


void ExitPanelMisc(const struct _ConfigCategory& category)
{
  category.panel->clear();
  
  delete chkStatusLine;
  delete chkStatusLineRTG;
  delete chkShowIdleLed;
  delete chkShowFPSLed;
  delete chkShowHDLed;
  delete chkShowCDLed;
  delete chkShowDFxLed;

  delete chkShowGUI;
#ifdef PANDORA
  delete lblPandoraSpeed;
  delete sldPandoraSpeed;
  delete lblPandoraSpeedInfo;
#endif
  delete chkBSDSocket;
  delete chkNativeCode;
  delete chkMasterWP;
  delete chkMidi;
  delete chkKeyboardAmiga;
  delete lblMidiStatus;
  delete lblMidiCounts;
  delete lblMenuTheme;
  delete cboMenuTheme;
#ifdef ANDROIDSDL
  delete lblMenuAspect;
  delete cboMenuAspect;
#endif
#ifdef ANDROIDSDL
  delete lblResetDelay;
  delete cboResetDelay;
  delete chkVideoThread;
#endif

  delete miscActionListener;
}


bool HelpPanelMisc(std::vector<std::string> &helptext)
{
  helptext.clear();
  helptext.push_back("\"Status Line\" shows/hides the status line indicator.");
  helptext.push_back("The first value in the status line shows the idle time of the host CPU in %, the second value is the current frame");
  helptext.push_back("rate. When you have a HDD in your Amiga emulation, the HD indicator shows read (blue) and write (red) access");
  helptext.push_back("to the HDD. The next values are showing the track number for each disk drive and indicates disk access.");
  helptext.push_back(" ");
  helptext.push_back("When you deactivate the option \"Show GUI on startup\" and use this configuration by specifying it with the");
  helptext.push_back("command line parameter \"-config=<file>\", the emulation starts directly without showing the GUI.");
  helptext.push_back(" ");
#ifdef PANDORA
  helptext.push_back("Set the speed for the Pandora CPU to overclock it for games which need more power. Be careful with this");
  helptext.push_back("parameter.");
  helptext.push_back(" ");
#endif	
  helptext.push_back("\"bsdsocket.library\" enables network functions (i.e. for web browsers in OS3.9).");
  helptext.push_back("\"uaenative.library\" lets Amiga programs call libraries of the host, as WinUAE's \"Allow native code\" - for");
  helptext.push_back("QuarkTex NG's 3D. It needs a reset.");
  helptext.push_back(" ");
  helptext.push_back("\"Master floppy drive protection\" will disable all write access to floppy disks.");
  helptext.push_back(" ");
#ifdef ANDROIDSDL
  helptext.push_back("\"MIDI on serial port\" connects the Amiga's serial port to MIDI, as an Amiga MIDI interface does, for");
  helptext.push_back("sequencers and music programs: a USB MIDI device, or an app with a MIDI synthesizer (Android 6 and later).");
  helptext.push_back("Below it shows the device it reaches, or that it waits for one to be plugged in or installed.");
#else
  helptext.push_back("\"MIDI on serial port\" connects the Amiga's serial port to MIDI, as an Amiga MIDI interface does, for");
  helptext.push_back("sequencers and music programs: the ALSA port \"uae4arm\" is connected to the first synthesizer found.");
  helptext.push_back("Below it shows what the port is connected to.");
#endif
  helptext.push_back(" ");
  helptext.push_back("\"Keyboard: no joystick keys\" is for a real keyboard. Without it some of its keys also work the joystick,");
  helptext.push_back("as the controls of the Pandora handheld did: the cursor keys, Home, End, PgUp, PgDn, right Ctrl and left Alt.");
  helptext.push_back("With it all keys of the keyboard are only keys of the Amiga: the cursor keys are cursor keys, right Ctrl is");
  helptext.push_back("Ctrl, Home is right Amiga, PgDn and Insert are Help, and End and PgUp do nothing. The on-screen buttons and");
  helptext.push_back("gamepads still work the joystick. It is kept for the app, not in the configuration.");
  helptext.push_back(" ");
  helptext.push_back("\"Menu theme\" chooses light or dark colors for this menu. It is kept for the app, not in the configuration.");
#ifdef ANDROIDSDL
  helptext.push_back("\"Menu aspect\" shows this menu with the 4:3 setting of the configuration, always on the whole screen, or");
  helptext.push_back("always in 4:3. It is kept for the app too.");
#endif
#ifdef ANDROIDSDL
  helptext.push_back(" ");
  helptext.push_back("\"Reset delay\" holds the Amiga for a moment after each reset, so that mouse buttons or keys can be held");
  helptext.push_back("down before the Kickstart looks at them - both mouse buttons open the Early Startup Menu of Kickstart 2.0");
  helptext.push_back("and later. The \"Boot menu\" button at the bottom does that for you: it resets the Amiga with both buttons held.");
  helptext.push_back(" ");
  helptext.push_back("\"Separate thread for video\" draws the screen on a thread of its own, which makes the emulation faster.");
  helptext.push_back("It is the same option as in the SDL settings and takes a restart of the app. It crashes on some devices:");
  helptext.push_back("if the app does not get to the menu with it, the next start turns it off again.");
#endif
  return true;
}
