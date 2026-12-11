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
#include "custom.h"
#include "gui.h"
#include "gui_handling.h"


const int amigawidth_values[] = { 320, 352, 384, 640, 704, 768 };
const int amigaheight_values[] = { 200, 216, 240, 256, 262, 270 };
#if defined(RASPBERRY) && !defined(USE_SDL2)
const int FullscreenRatio[] = { 80, 81, 82, 83, 84, 85, 86, 87, 88, 89,
                                90, 91, 92, 93, 94, 95, 96, 97,98, 99,100 };
#endif

static gcn::Window *grpAmigaScreen;
static gcn::Label* lblAmigaWidth;
static gcn::Label* lblAmigaWidthInfo;
static gcn::Slider* sldAmigaWidth;
static gcn::Label* lblAmigaHeight;
static gcn::Label* lblAmigaHeightInfo;
static gcn::Slider* sldAmigaHeight;
static gcn::Label* lblVertPos;
static gcn::Label* lblVertPosInfo;
static gcn::Slider* sldVertPos;
static gcn::UaeCheckBox* chkLineDbl;
static gcn::UaeCheckBox* chkFrameskip;
static gcn::UaeCheckBox* chkVertCenter;
#ifdef ANDROIDSDL
// keepAspectRatio: 0 = the whole screen, 1 = 4:3 (narrower modes keep their
// own shape), 2 = each mode in its own shape (pandora_gfx.cpp screen_shape)
static gcn::Label* lblScreenRatio;
static gcn::UaeDropDown* cboScreenRatio;
static const TCHAR* screenRatioLabels[] = { _T("Stretch"), _T("4:3"), _T("Correct") };
static gcn::GenericListModel screenRatioList(screenRatioLabels, 3);
extern void gui_set_screen_ratio(int keep);
static gcn::Label* lblOrientation;
static gcn::UaeDropDown* cboOrientation;
static const TCHAR* orientationLabels[] = { _T("Landscape"), _T("Portrait"), _T("Auto") };
static gcn::GenericListModel orientationList(orientationLabels, 3);
extern void onscreen_orientation(int orientation);
static gcn::UaeCheckBox* chkPortraitRtg;
extern void picasso_RebuildResolutions(void);
static gcn::UaeCheckBox* chkExternalMonitor;
static gcn::Label* lblExternalMonitor;
extern void onscreen_screen_size(int *w, int *h);
extern "C" void SDL_ANDROID_ExternalMonitorSize(int *w, int *h);
#endif
#if defined(RASPBERRY) && !defined(USE_SDL2)
static gcn::Label*  lblFSRatio;
static gcn::Label*  lblFSRatioInfo;
static gcn::Slider* sldFSRatio;
static gcn::UaeCheckBox* chkAspect;
#endif


static void RefreshPanelDisplay(void)
{
  int i;
  char tmp[32];
  
  for(i=0; i<6; ++i)
  {
    if(workprefs.gfx_monitor.gfx_size.width == amigawidth_values[i])
    {
      sldAmigaWidth->setValue(i);
      snprintf(tmp, 31, "%d", workprefs.gfx_monitor.gfx_size.width);
      lblAmigaWidthInfo->setCaption(tmp);
      break;
    }
  }

  for(i=0; i<6; ++i)
  {
    if(workprefs.gfx_monitor.gfx_size.height == amigaheight_values[i])
    {
      sldAmigaHeight->setValue(i);
      snprintf(tmp, 31, "%d", workprefs.gfx_monitor.gfx_size.height);
      lblAmigaHeightInfo->setCaption(tmp);
      break;
    }
  }

#if defined(RASPBERRY) && !defined(USE_SDL2)
  for(i=0; i<21; ++i)
  {
    if(workprefs.gfx_fullscreen_ratio == FullscreenRatio[i])
    {
      sldFSRatio->setValue(i);
      snprintf(tmp, 31, "%d%%", workprefs.gfx_fullscreen_ratio);
      lblFSRatioInfo->setCaption(tmp);
      break;
    }
  }

  chkAspect->setSelected(workprefs.gfx_correct_aspect);
#endif
  
  sldVertPos->setValue(workprefs.gfx_monitor.gfx_size.y - OFFSET_Y_ADJUST);
  snprintf(tmp, 31, "%d", workprefs.gfx_monitor.gfx_size.y - OFFSET_Y_ADJUST);
  lblVertPosInfo->setCaption(tmp);
  
  chkLineDbl->setSelected(workprefs.gfx_vresolution != VRES_NONDOUBLE);
  chkFrameskip->setSelected(workprefs.gfx_framerate);
  chkVertCenter->setSelected(workprefs.gfx_ycenter != 0);
#ifdef ANDROIDSDL
  cboScreenRatio->setSelected(std::min(std::max(workprefs.keepAspectRatio, 0), 2));
  chkExternalMonitor->setSelected(workprefs.externalMonitor != 0);
  cboOrientation->setSelected(std::min(std::max(gui_orientation, 0), 2));
  chkPortraitRtg->setSelected(rtg_portrait_modes != 0);
  // the Amiga takes the list of modes at boot, so not while it runs
  chkPortraitRtg->setEnabled(!emulating);
#endif
}

#ifdef ANDROIDSDL
static int shown_w = -1, shown_h = -1;

// Each round of the menu: a monitor comes and goes with no event of the menu's
// own, and once the picture moved the menu's mode has to be set for that screen.
extern int gui_mode_screen_w, gui_mode_screen_h;

void PollPanelDisplay(void)
{
  int w, h;

  onscreen_orientation(gui_orientation);
  if (chkExternalMonitor != NULL) {
    SDL_ANDROID_ExternalMonitorSize(&w, &h);
    if (w != shown_w || h != shown_h) {
      char tmp[64];
      shown_w = w;
      shown_h = h;
      if (w > 0)
        snprintf(tmp, sizeof tmp, "Connected, %dx%d", w, h);
      else
        snprintf(tmp, sizeof tmp, "Disconnected");
      lblExternalMonitor->setCaption(tmp);
      lblExternalMonitor->adjustSize();
      chkExternalMonitor->setEnabled(w > 0);
    }
  }
  // Against the size the menu's mode was set for, not the one seen last: the
  // menu may set it while the picture is still on its way from a monitor, and
  // the size seen in the menu before then would be taken as no change
  onscreen_screen_size(&w, &h);
  if (gui_mode_screen_w > 0 && (w != gui_mode_screen_w || h != gui_mode_screen_h))
    gui_set_screen_ratio(workprefs.keepAspectRatio);
}
#endif


class AmigaScreenActionListener : public gcn::ActionListener
{
  public:
    void action(const gcn::ActionEvent& actionEvent)
    {
      if (actionEvent.getSource() == sldAmigaWidth) {
        if(workprefs.gfx_monitor.gfx_size.width != amigawidth_values[(int)(sldAmigaWidth->getValue())]) {
      		workprefs.gfx_monitor.gfx_size.width = amigawidth_values[(int)(sldAmigaWidth->getValue())];
      		RefreshPanelDisplay();
    	  }

      } else if (actionEvent.getSource() == sldAmigaHeight) {
        if(workprefs.gfx_monitor.gfx_size.height != amigaheight_values[(int)(sldAmigaHeight->getValue())]) {
      		workprefs.gfx_monitor.gfx_size.height = amigaheight_values[(int)(sldAmigaHeight->getValue())];
      		RefreshPanelDisplay();
    	  }

      } else if (actionEvent.getSource() == sldVertPos) {
        if(workprefs.gfx_monitor.gfx_size.y != (int)(sldVertPos->getValue()) + OFFSET_Y_ADJUST) {
      		workprefs.gfx_monitor.gfx_size.y = (int)(sldVertPos->getValue()) + OFFSET_Y_ADJUST;
      		RefreshPanelDisplay();
    	  }

      } else if (actionEvent.getSource() == chkFrameskip) {
        workprefs.gfx_framerate = chkFrameskip->isSelected() ? 1 : 0;

      } else if (actionEvent.getSource() == chkLineDbl) {
        workprefs.gfx_vresolution = chkLineDbl->isSelected() ? VRES_DOUBLE : VRES_NONDOUBLE;

      } else if (actionEvent.getSource() == chkVertCenter) {
        workprefs.gfx_ycenter = chkVertCenter->isSelected() ? 2 : 0;

      }
#ifdef ANDROIDSDL
      else if (actionEvent.getSource() == cboScreenRatio) {
        if (workprefs.keepAspectRatio != cboScreenRatio->getSelected()) {
          workprefs.keepAspectRatio = cboScreenRatio->getSelected();
          gui_set_screen_ratio(workprefs.keepAspectRatio);
        }

      } else if (actionEvent.getSource() == chkExternalMonitor) {
        workprefs.externalMonitor = chkExternalMonitor->isSelected() ? 1 : 0;

      } else if (actionEvent.getSource() == cboOrientation) {
        // Of the app, like the menu's aspect; turns at once
        if (gui_orientation != cboOrientation->getSelected()) {
          gui_orientation = cboOrientation->getSelected();
          saveAdfDir();
        }

      } else if (actionEvent.getSource() == chkPortraitRtg) {
        // Of the app too; the list of modes is made again for the start
        rtg_portrait_modes = chkPortraitRtg->isSelected() ? 1 : 0;
        saveAdfDir();
        picasso_RebuildResolutions();

      }
#endif
#if defined(RASPBERRY) && !defined(USE_SDL2)
      else if (actionEvent.getSource() == sldFSRatio) {
        if(workprefs.gfx_fullscreen_ratio != FullscreenRatio[(int)(sldFSRatio->getValue())]) {
          workprefs.gfx_fullscreen_ratio = FullscreenRatio[(int)(sldFSRatio->getValue())];
          RefreshPanelDisplay();
        }

      } else if (actionEvent.getSource() == chkAspect) {
        workprefs.gfx_correct_aspect = chkAspect->isSelected();

      }
#endif
    }
};
AmigaScreenActionListener* amigaScreenActionListener;


void InitPanelDisplay(const struct _ConfigCategory& category)
{
  amigaScreenActionListener = new AmigaScreenActionListener();

	lblAmigaWidth = new gcn::Label("Width:");
	lblAmigaWidth->setSize(150, LABEL_HEIGHT);
  lblAmigaWidth->setAlignment(gcn::Graphics::RIGHT);
  sldAmigaWidth = new gcn::Slider(0, 5);
  sldAmigaWidth->setSize(160, SLIDER_HEIGHT);
  sldAmigaWidth->setBaseColor(gui_baseCol);
	sldAmigaWidth->setMarkerLength(20);
	sldAmigaWidth->setStepLength(1);
	sldAmigaWidth->setId("sldWidth");
  sldAmigaWidth->addActionListener(amigaScreenActionListener);
  lblAmigaWidthInfo = new gcn::Label("320");

	lblAmigaHeight = new gcn::Label("Height:");
	lblAmigaHeight->setSize(150, LABEL_HEIGHT);
  lblAmigaHeight->setAlignment(gcn::Graphics::RIGHT);
  sldAmigaHeight = new gcn::Slider(0, 5);
  sldAmigaHeight->setSize(160, SLIDER_HEIGHT);
  sldAmigaHeight->setBaseColor(gui_baseCol);
	sldAmigaHeight->setMarkerLength(20);
	sldAmigaHeight->setStepLength(1);
	sldAmigaHeight->setId("sldHeight");
  sldAmigaHeight->addActionListener(amigaScreenActionListener);
  lblAmigaHeightInfo = new gcn::Label("200");

	lblVertPos = new gcn::Label("Vert. offset:");
	lblVertPos->setSize(150, LABEL_HEIGHT);
  lblVertPos->setAlignment(gcn::Graphics::RIGHT);
  sldVertPos = new gcn::Slider(-16, 16);
  sldVertPos->setSize(160, SLIDER_HEIGHT);
  sldVertPos->setBaseColor(gui_baseCol);
	sldVertPos->setMarkerLength(20);
	sldVertPos->setStepLength(1);
	sldVertPos->setId("sldVertPos");
  sldVertPos->addActionListener(amigaScreenActionListener);
  lblVertPosInfo = new gcn::Label("000");

#if defined(RASPBERRY) && !defined(USE_SDL2)
  lblFSRatio = new gcn::Label("Fullscreen Ratio:");
  lblFSRatio->setSize(150, LABEL_HEIGHT);
  lblFSRatio->setAlignment(gcn::Graphics::RIGHT);
  sldFSRatio = new gcn::Slider(0, 20);
  sldFSRatio->setSize(160, SLIDER_HEIGHT);
  sldFSRatio->setBaseColor(gui_baseCol);
  sldFSRatio->setMarkerLength(20);
  sldFSRatio->setStepLength(1);
  sldFSRatio->setId("FSRatio");
  sldFSRatio->addActionListener(amigaScreenActionListener);
  lblFSRatioInfo = new gcn::Label("100%%");

  chkAspect = new gcn::UaeCheckBox("4/3 ratio shrink");
  chkAspect->setId("4by3Ratio");
  chkAspect->addActionListener(amigaScreenActionListener);
#endif

	chkLineDbl = new gcn::UaeCheckBox("Line doubling");
  chkLineDbl->addActionListener(amigaScreenActionListener);

	chkFrameskip = new gcn::UaeCheckBox("Frameskip");
  chkFrameskip->addActionListener(amigaScreenActionListener);

  chkVertCenter = new gcn::UaeCheckBox("Center vertically");
  chkVertCenter->setId("VertCenter");
  chkVertCenter->addActionListener(amigaScreenActionListener);

#ifdef ANDROIDSDL
  lblScreenRatio = new gcn::Label("Screen ratio:");
  cboScreenRatio = new gcn::UaeDropDown(&screenRatioList);
  cboScreenRatio->setSize(100, DROPDOWN_HEIGHT);
  cboScreenRatio->setBaseColor(gui_baseCol);
  cboScreenRatio->setId("KeepAspect");
  cboScreenRatio->addActionListener(amigaScreenActionListener);

  chkExternalMonitor = new gcn::UaeCheckBox("Use External Display");
  chkExternalMonitor->setId("ExternalMonitor");
  chkExternalMonitor->addActionListener(amigaScreenActionListener);
  lblExternalMonitor = new gcn::Label("Disconnected");
  lblExternalMonitor->adjustSize();

  lblOrientation = new gcn::Label("Orientation:");
  cboOrientation = new gcn::UaeDropDown(&orientationList);
  cboOrientation->setSize(110, DROPDOWN_HEIGHT);
  cboOrientation->setBaseColor(gui_baseCol);
  cboOrientation->setId("Orientation");
  cboOrientation->addActionListener(amigaScreenActionListener);

  chkPortraitRtg = new gcn::UaeCheckBox("Portrait RTG modes");
  chkPortraitRtg->setId("PortraitRtg");
  chkPortraitRtg->addActionListener(amigaScreenActionListener);
#endif

	grpAmigaScreen = new gcn::Window("Amiga Screen");
	grpAmigaScreen->setPosition(DISTANCE_BORDER, DISTANCE_BORDER);
  
	int posY = 10;
	grpAmigaScreen->add(lblAmigaWidth, 0, posY);
	grpAmigaScreen->add(sldAmigaWidth, 160, posY);
	grpAmigaScreen->add(lblAmigaWidthInfo, 160 + sldAmigaWidth->getWidth() + 12, posY);
	posY += sldAmigaWidth->getHeight() + DISTANCE_NEXT_Y;
	grpAmigaScreen->add(lblAmigaHeight, 0, posY);
	grpAmigaScreen->add(sldAmigaHeight, 160, posY);
	grpAmigaScreen->add(lblAmigaHeightInfo, 160 + sldAmigaHeight->getWidth() + 12, posY);
	posY += sldAmigaHeight->getHeight() + DISTANCE_NEXT_Y;
	grpAmigaScreen->add(lblVertPos, 0, posY);
	grpAmigaScreen->add(sldVertPos, 160, posY);
	grpAmigaScreen->add(lblVertPosInfo, 160 + sldVertPos->getWidth() + 12, posY);
	posY += sldVertPos->getHeight() + DISTANCE_NEXT_Y;

#if defined(RASPBERRY) && !defined(USE_SDL2)
  grpAmigaScreen->add(lblFSRatio, 0, posY);
  grpAmigaScreen->add(sldFSRatio, 160, posY);
  grpAmigaScreen->add(lblFSRatioInfo, 160 + sldFSRatio->getWidth() + 12, posY);
  posY += sldFSRatio->getHeight() + DISTANCE_NEXT_Y;
#endif
  
	grpAmigaScreen->setMovable(false);
	grpAmigaScreen->setSize(460, posY + DISTANCE_BORDER);
  grpAmigaScreen->setBaseColor(gui_baseCol);

  category.panel->add(grpAmigaScreen);
  posY = DISTANCE_BORDER + grpAmigaScreen->getHeight() + DISTANCE_NEXT_Y;

#if defined(RASPBERRY) && !defined(USE_SDL2)
  category.panel->add(chkAspect, DISTANCE_BORDER, posY);
  posY += chkAspect->getHeight() + DISTANCE_NEXT_Y;
#endif
  category.panel->add(chkLineDbl, DISTANCE_BORDER, posY);
  category.panel->add(chkVertCenter, DISTANCE_BORDER + 230, posY);
  posY += chkLineDbl->getHeight() + DISTANCE_NEXT_Y;
  category.panel->add(chkFrameskip, DISTANCE_BORDER, posY);
#ifdef ANDROIDSDL
  posY += chkFrameskip->getHeight() + DISTANCE_NEXT_Y;
  {
    // The list opens over the line below, so it is added after it
    int ratioY = posY;
    posY += cboScreenRatio->getHeight() + DISTANCE_NEXT_Y;
    category.panel->add(chkExternalMonitor, DISTANCE_BORDER, posY);
    category.panel->add(lblExternalMonitor, DISTANCE_BORDER + 230, posY);
    posY += chkExternalMonitor->getHeight() + DISTANCE_NEXT_Y;
    category.panel->add(chkPortraitRtg, DISTANCE_BORDER, posY);
    category.panel->add(lblScreenRatio, DISTANCE_BORDER, ratioY + 2);
    category.panel->add(cboScreenRatio, DISTANCE_BORDER + lblScreenRatio->getWidth() + 8, ratioY);
    category.panel->add(lblOrientation, DISTANCE_BORDER + 230, ratioY + 2);
    category.panel->add(cboOrientation, DISTANCE_BORDER + 230 + lblOrientation->getWidth() + 8, ratioY);
  }
#endif

  RefreshPanelDisplay();
#ifdef ANDROIDSDL
  shown_w = shown_h = -1;
#endif
}


void ExitPanelDisplay(const struct _ConfigCategory& category)
{
  category.panel->clear();
  
  delete lblAmigaWidth;
  delete sldAmigaWidth;
  delete lblAmigaWidthInfo;
  delete lblAmigaHeight;
  delete sldAmigaHeight;
  delete lblAmigaHeightInfo;
  delete lblVertPos;
  delete sldVertPos;
  delete lblVertPosInfo;
  delete grpAmigaScreen;
  delete chkLineDbl;
#ifdef ANDROIDSDL
  delete lblScreenRatio;
  delete cboScreenRatio;
  delete chkExternalMonitor;
  delete lblExternalMonitor;
  delete lblOrientation;
  delete cboOrientation;
  delete chkPortraitRtg;
  chkExternalMonitor = NULL;
  lblExternalMonitor = NULL;
#endif
  delete chkFrameskip;
  delete chkVertCenter;
#if defined(RASPBERRY) && !defined(USE_SDL2)
  delete lblFSRatio;
  delete sldFSRatio;
  delete lblFSRatioInfo;
  delete chkAspect;
#endif

  delete amigaScreenActionListener;
}


bool HelpPanelDisplay(std::vector<std::string> &helptext)
{
  helptext.clear();
  helptext.push_back("Select the required width and height of the Amiga screen. If you select \"NTSC\" in chipset, a value greater than");
  helptext.push_back("240 for \"Height\" makes no sense. When the game, demo or workbench uses Hires mode and you selected a");
  helptext.push_back("value for \"Width\" lower than 640, you will only see half of the pixels.");
  helptext.push_back(" ");
  helptext.push_back("With \"Vert. offset\" you can adjust the position of the first drawn line of the Amiga screen.");
  helptext.push_back("\"Center vertically\" puts the lines the Amiga shows in the middle of the screen by itself, whatever the");
  helptext.push_back("Overscan prefs; \"Vert. offset\" then moves it from there.");
  helptext.push_back(" ");
#if defined(RASPBERRY) && !defined(USE_SDL2)
  helptext.push_back("Activate \"4/3 ratio shrink\" to force display to this aspect ratio.");
  helptext.push_back(" ");
#endif
  helptext.push_back("Activate line doubling to remove flicker in interlace modes.");
  helptext.push_back(" ");
  helptext.push_back("When you activate \"Frameskip\", only every second frame is drawn. This will improve performance and some");
  helptext.push_back("more games are playable.");
#ifdef ANDROIDSDL
  helptext.push_back(" ");
  helptext.push_back("\"Screen ratio\": \"Stretch\" fills the whole screen. \"4:3\" shows a screen narrower than the device in its");
  helptext.push_back("own shape and squeezes a wider one to 4:3. \"Correct\" shows every mode in its real shape, with black bars:");
  helptext.push_back("the Amiga's screens as on a PAL or NTSC monitor, RTG modes with square pixels - except 320 or 640 wide");
  helptext.push_back("and 200, 256, 400 or 512 high, which are shown like the Amiga's own.");
  helptext.push_back(" ");
  helptext.push_back("\"Orientation\" turns the screen: \"Landscape\" or \"Portrait\" keep it that way, \"Auto\" follows the way");
  helptext.push_back("the device is held. It is kept for the app, not in the configuration.");
  helptext.push_back("\"Portrait RTG modes\" adds RTG modes in the shape of the device stood up, for the portrait orientation;");
  helptext.push_back("the Amiga takes the list of modes when it boots, so it can be changed only before the emulation starts.");
#endif
  return true;
}
