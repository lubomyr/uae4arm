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
#include "UaeListBox.hpp"

#include "sysconfig.h"
#include "sysdeps.h"
#include "config.h"
#include "options.h"
#include "uae.h"
#include "blkdev.h"
#include "inputdevice.h"
#include "gui.h"
#include "gui_handling.h"
#include "GenericListModel.h"
#include <algorithm>
#include <set>
#include <string>


static int ensureVisible = -1;

static gcn::Button *cmdLoad;
static gcn::Button *cmdSave;
static gcn::Button *cmdDelete;
static gcn::Label *lblName;
static gcn::TextField *txtName;
static gcn::Label *lblDesc;
static gcn::TextField *txtDesc;
static gcn::Label *lblCategory;
static gcn::TextField *txtCategory;
static gcn::UaeListBox* lstConfigs;
static gcn::ScrollArea* scrAreaConfigs;


static gcn::GenericListModel configsList;


// Configurations with config_category= are shown in groups (issue #69).
// Each row of the list is either a group header (config < 0) or a
// configuration (index into ConfigFilesList).
#define UNGROUPED_NAME "Ungrouped"

struct ConfigRow {
  int config;
  std::string category;
};
static std::vector<ConfigRow> configRows;

struct CaseLess {
  bool operator()(const std::string& a, const std::string& b) const {
    return strcasecmp(a.c_str(), b.c_str()) < 0;
  }
};
// Collapsed groups; kept while uae4arm runs
static std::set<std::string, CaseLess> collapsedGroups;

static std::string ConfigGroupName(int config)
{
  const char *cat = ConfigFilesList[config]->Category;
  if(!cat[0] || !strcasecmp(cat, UNGROUPED_NAME))
    return UNGROUPED_NAME;
  return cat;
}

static std::string ConfigRowText(int config)
{
  std::string text = ConfigFilesList[config]->Name;
  if(ConfigFilesList[config]->Description[0]) {
    text += " (";
    text += ConfigFilesList[config]->Description;
    text += ")";
  }
  return text;
}

static void InitConfigsList(void)
{
  configsList.clear();
  configRows.clear();

  bool grouped = false;
  for(int i=0; i<ConfigFilesList.size(); ++i) {
    if(ConfigFilesList[i]->Category[0]) {
      grouped = true;
      break;
    }
  }

  if(!grouped) {
    for(int i=0; i<ConfigFilesList.size(); ++i) {
      configRows.push_back({ i, "" });
      configsList.add(ConfigRowText(i));
    }
    return;
  }

  // Groups sorted by name, "Ungrouped" last; inside a group the order of
  // ConfigFilesList is kept
  std::vector<std::string> groups;
  for(int i=0; i<ConfigFilesList.size(); ++i) {
    std::string name = ConfigGroupName(i);
    bool found = false;
    for(int j=0; j<groups.size(); ++j) {
      if(!strcasecmp(groups[j].c_str(), name.c_str())) {
        found = true;
        break;
      }
    }
    if(!found)
      groups.push_back(name);
  }
  std::stable_sort(groups.begin(), groups.end(), [](const std::string& a, const std::string& b) {
    bool ua = (a == UNGROUPED_NAME), ub = (b == UNGROUPED_NAME);
    if(ua != ub)
      return ub;
    return strcasecmp(a.c_str(), b.c_str()) < 0;
  });

  for(int g=0; g<groups.size(); ++g) {
    std::vector<int> members;
    for(int i=0; i<ConfigFilesList.size(); ++i) {
      if(!strcasecmp(ConfigGroupName(i).c_str(), groups[g].c_str()))
        members.push_back(i);
    }
    bool collapsed = collapsedGroups.count(groups[g]) > 0;
    char header[MAX_DPATH];
    snprintf(header, sizeof(header), "%c%s (%d)", collapsed ? UAELISTBOX_CLOSED : UAELISTBOX_OPEN,
      groups[g].c_str(), (int)members.size());
    configRows.push_back({ -1, groups[g] });
    configsList.add(header);
    if(collapsed)
      continue;
    for(int k=0; k<members.size(); ++k) {
      configRows.push_back({ members[k], groups[g] });
      configsList.add("    " + ConfigRowText(members[k]));
    }
  }
}

// Index into ConfigFilesList of the selected row, -1 for a group header
static int SelectedConfig(void)
{
  int row = lstConfigs->getSelected();
  if(row < 0 || row >= configRows.size())
    return -1;
  return configRows[row].config;
}

static int RowOfConfig(int config)
{
  for(int r=0; r<configRows.size(); ++r) {
    if(configRows[r].config == config)
      return r;
  }
  return -1;
}

static int RowOfGroup(const std::string& group)
{
  for(int r=0; r<configRows.size(); ++r) {
    if(configRows[r].config < 0 && configRows[r].category == group)
      return r;
  }
  return -1;
}

static void TrimCategory(char *s)
{
  char *start = s;
  while(*start == ' ' || *start == '\t')
    start++;
  size_t len = strlen(start);
  while(len > 0 && (start[len - 1] == ' ' || start[len - 1] == '\t'))
    len--;
  memmove(s, start, len);
  s[len] = '\0';
}


static void MakeCurrentVisible(void)
{
  if(ensureVisible >= 0) {
    scrAreaConfigs->setVerticalScrollAmount(ensureVisible * 19);
    ensureVisible = -1;
  }
}


static void RefreshPanelConfig(void)
{
  ReadConfigFileList();
  InitConfigsList();

  txtName->setText(last_active_config);
  txtDesc->setText("");
  txtCategory->setText("");

  // Search current entry
  if(!txtName->getText().empty()) {
    for(int i=0; i<ConfigFilesList.size(); ++i) {
      if(!_tcscmp(ConfigFilesList[i]->Name, last_active_config)) {
        // Open the group of the current entry
        if(collapsedGroups.erase(ConfigGroupName(i)) > 0)
          InitConfigsList();
        // Select current entry
        txtDesc->setText(ConfigFilesList[i]->Description);
        txtCategory->setText(ConfigFilesList[i]->Category);
        int row = RowOfConfig(i);
        lstConfigs->setSelected(row);
        ensureVisible = row;
        RegisterRefreshFunc(MakeCurrentVisible);
        break;
      }
    }
  }
}


class ConfigActionListener : public gcn::ActionListener
{
  public:
    void action(const gcn::ActionEvent& actionEvent)
    {
      int i;
      if (actionEvent.getSource() == cmdLoad) {
        //-----------------------------------------------
        // Load selected configuration
        //-----------------------------------------------
        i = SelectedConfig();
        if(i < 0)
          return;
        if(emulating) {
  			  uae_restart(-1, ConfigFilesList[i]->FullPath);
        } else {
          target_cfgfile_load(&workprefs, ConfigFilesList[i]->FullPath, 0, 0);
          strncpy(last_active_config, ConfigFilesList[i]->Name, MAX_PATH - 1);
          DisableResume();
  				inputdevice_updateconfig (NULL, &workprefs);
          RefreshPanelConfig();
        }

      } else if(actionEvent.getSource() == cmdSave) {
        //-----------------------------------------------
        // Save current configuration
        //-----------------------------------------------
        char filename[MAX_DPATH];
        if(!txtName->getText().empty())
        {
          fetch_configurationpath(filename, MAX_DPATH);
          strncat(filename, txtName->getText().c_str(), MAX_DPATH - 1);
          strncat(filename, ".uae", MAX_DPATH - 1);
          strncpy(workprefs.description, txtDesc->getText().c_str(), 255);
          strncpy(workprefs.category, txtCategory->getText().c_str(), 255);
          workprefs.category[255] = '\0';
          TrimCategory(workprefs.category);
          if(cfgfile_save(&workprefs, filename, 0)) {
            strncpy(last_active_config, txtName->getText().c_str(), MAX_PATH - 1);
            RefreshPanelConfig();
          }
        }

      } else if(actionEvent.getSource() == cmdDelete) {
        //-----------------------------------------------
        // Delete selected config
        //-----------------------------------------------
        char msg[256];
        i = SelectedConfig();
        if(i >= 0) {
          // uaeconfig is the one loaded at start; without it uae4arm starts
          // with the default settings, so it may go like any other (issue #54)
          bool startup = !strcmp(ConfigFilesList[i]->Name, OPTIONSFILENAME);
          snprintf(msg, 255, "Do you want to delete '%s' ?", ConfigFilesList[i]->Name);
          if(ShowMessage("Delete Configuration", msg,
              startup ? "uae4arm then starts with the default settings." : "", "Yes", "No")) {
            remove(ConfigFilesList[i]->FullPath);
            if(!strcmp(last_active_config, ConfigFilesList[i]->Name)) {
              txtName->setText("");
              txtDesc->setText("");
              txtCategory->setText("");
              last_active_config[0] = '\0';
            }
            ConfigFilesList.erase(ConfigFilesList.begin() + i);
            RefreshPanelConfig();
          }
          cmdDelete->requestFocus();
        }

      } else if(actionEvent.getSource() == lstConfigs) {
        int selected_item;
        selected_item = SelectedConfig();
        if(selected_item < 0) {
          //-----------------------------------------------
          // Group header -> open or close the group
          //-----------------------------------------------
          int row = lstConfigs->getSelected();
          if(row >= 0 && row < configRows.size()) {
            std::string group = configRows[row].category;
            if(collapsedGroups.erase(group) == 0)
              collapsedGroups.insert(group);
            InitConfigsList();
            lstConfigs->setSelected(RowOfGroup(group));
          }
          return;
        }
        if(!txtName->getText().compare(ConfigFilesList[selected_item]->Name))
        {
          //-----------------------------------------------
          // Selected same config again -> load and start it
          //-----------------------------------------------
    			if(emulating) {
    			  uae_restart(0, ConfigFilesList[selected_item]->FullPath);
    			} else {
            target_cfgfile_load(&workprefs, ConfigFilesList[selected_item]->FullPath, 0, 0);
            strncpy(last_active_config, ConfigFilesList[selected_item]->Name, MAX_PATH - 1);
            DisableResume();
    				inputdevice_updateconfig (NULL, &workprefs);
            RefreshPanelConfig();
    			  uae_reset(0, 1);
    			}
    			gui_running = false;
        } else {
          txtName->setText(ConfigFilesList[selected_item]->Name);
          txtDesc->setText(ConfigFilesList[selected_item]->Description);
          txtCategory->setText(ConfigFilesList[selected_item]->Category);
        }

      }
    }
};
static ConfigActionListener* configActionListener;


void InitPanelConfig(const struct _ConfigCategory& category)
{
  configActionListener = new ConfigActionListener();

  cmdLoad = new gcn::Button("Load");
  cmdLoad->setSize(BUTTON_WIDTH, BUTTON_HEIGHT);
  cmdLoad->setBaseColor(gui_baseCol);
  cmdLoad->setId("ConfigLoad");
  cmdLoad->addActionListener(configActionListener);

  cmdSave = new gcn::Button("Save");
  cmdSave->setSize(BUTTON_WIDTH, BUTTON_HEIGHT);
  cmdSave->setBaseColor(gui_baseCol);
  cmdSave->setId("ConfigSave");
  cmdSave->addActionListener(configActionListener);

  cmdDelete = new gcn::Button("Delete");
  cmdDelete->setSize(BUTTON_WIDTH, BUTTON_HEIGHT);
  cmdDelete->setBaseColor(gui_baseCol);
  cmdDelete->setId("CfgDelete");
  cmdDelete->addActionListener(configActionListener);

  int buttonX = DISTANCE_BORDER;
  int buttonY = category.panel->getHeight() - DISTANCE_BORDER - BUTTON_HEIGHT;
  category.panel->add(cmdLoad, buttonX, buttonY);
  buttonX += BUTTON_WIDTH + DISTANCE_NEXT_X;
  category.panel->add(cmdSave, buttonX, buttonY);
  buttonX += BUTTON_WIDTH + 3 * DISTANCE_NEXT_X;
  buttonX += BUTTON_WIDTH + DISTANCE_NEXT_X;
  buttonX = category.panel->getWidth() - DISTANCE_BORDER - BUTTON_WIDTH;
  category.panel->add(cmdDelete, buttonX, buttonY);

  lblName = new gcn::Label("Name:");
  lblName->setSize(90, LABEL_HEIGHT);
  lblName->setAlignment(gcn::Graphics::RIGHT);
  txtName = new gcn::TextField();
  txtName->setSize(200, TEXTFIELD_HEIGHT);
  txtName->setId("ConfigName");

  lblCategory = new gcn::Label("Category:");
  lblCategory->setSize(80, LABEL_HEIGHT);
  lblCategory->setAlignment(gcn::Graphics::RIGHT);
  txtCategory = new gcn::TextField();
  txtCategory->setId("ConfigCategory");

  lblDesc = new gcn::Label("Description:");
  lblDesc->setSize(90, LABEL_HEIGHT);
  lblDesc->setAlignment(gcn::Graphics::RIGHT);
  txtDesc = new gcn::TextField();
  txtDesc->setSize(300, TEXTFIELD_HEIGHT);
  txtDesc->setId("ConfigDesc");
  
  lstConfigs = new gcn::UaeListBox(&configsList);
  lstConfigs->setSize(category.panel->getWidth() - 2 * DISTANCE_BORDER - 22, 232);
  lstConfigs->setBaseColor(gui_baseCol);
  lstConfigs->setWrappingEnabled(true);
  lstConfigs->setId("ConfigList");
  lstConfigs->addActionListener(configActionListener);
  
  scrAreaConfigs = new gcn::ScrollArea(lstConfigs);
#ifdef USE_SDL2
	scrAreaConfigs->setBorderSize(1);
#else
  scrAreaConfigs->setFrameSize(1);
#endif
  scrAreaConfigs->setPosition(DISTANCE_BORDER, DISTANCE_BORDER);
  scrAreaConfigs->setSize(category.panel->getWidth() - 2 * DISTANCE_BORDER - 2, 252);
  scrAreaConfigs->setScrollbarWidth(20);
  scrAreaConfigs->setBaseColor(gui_baseCol);
  category.panel->add(scrAreaConfigs);

  category.panel->add(lblName, DISTANCE_BORDER, 2 + buttonY - DISTANCE_NEXT_Y - 2 * TEXTFIELD_HEIGHT - 10);
  category.panel->add(txtName, DISTANCE_BORDER + lblName->getWidth() + 8, buttonY - DISTANCE_NEXT_Y - 2 * TEXTFIELD_HEIGHT - 10);
  int catX = txtName->getX() + txtName->getWidth() + 8;
  category.panel->add(lblCategory, catX, 2 + buttonY - DISTANCE_NEXT_Y - 2 * TEXTFIELD_HEIGHT - 10);
  catX += lblCategory->getWidth() + 8;
  txtCategory->setSize(category.panel->getWidth() - DISTANCE_BORDER - catX, TEXTFIELD_HEIGHT);
  category.panel->add(txtCategory, catX, buttonY - DISTANCE_NEXT_Y - 2 * TEXTFIELD_HEIGHT - 10);
  category.panel->add(lblDesc, DISTANCE_BORDER, 2 + buttonY - DISTANCE_NEXT_Y - TEXTFIELD_HEIGHT);
  category.panel->add(txtDesc, DISTANCE_BORDER + lblName->getWidth() + 8, buttonY - DISTANCE_NEXT_Y - TEXTFIELD_HEIGHT);

  if(strlen(last_active_config) == 0)
    strncpy(last_active_config, OPTIONSFILENAME, MAX_PATH - 1);
  txtName->setText(last_active_config);
  txtDesc->setText(workprefs.description);
  txtCategory->setText(workprefs.category);
  ensureVisible = -1;
  
  RefreshPanelConfig();
}


void ExitPanelConfig(const struct _ConfigCategory& category)
{
  category.panel->clear();
  
  delete lstConfigs;
  delete scrAreaConfigs;
  
  delete cmdLoad;
  delete cmdSave;
  delete cmdDelete;

  delete lblName;
  delete txtName;
  delete lblDesc;
  delete txtDesc;
  delete lblCategory;
  delete txtCategory;

  delete configActionListener;
}


bool HelpPanelConfig(std::vector<std::string> &helptext)
{
  helptext.clear();
  helptext.push_back("To load a configuration, select the entry in the list and then click on \"Load\". If you doubleclick on an entry in the");
  helptext.push_back("list, the emulation starts with this configuration.");
  helptext.push_back(" ");
  helptext.push_back("If you want to create a new configuration, setup all options, enter a new name in \"Name\", provide a short");
  helptext.push_back("description and then click on \"Save\".");
  helptext.push_back(" ");
  helptext.push_back("\"Delete\" will delete the selected configuration.");
  helptext.push_back(" ");
  helptext.push_back("Enter a name in \"Category\" before \"Save\" to put the configuration in a group. When any configuration has a");
  helptext.push_back("category, the list shows groups; tap a group's title to open or close it. Configurations without a category");
  helptext.push_back("are in \"Ungrouped\". The category is stored in the file as config_category=, like in WinUAE.");
  return true;
}
