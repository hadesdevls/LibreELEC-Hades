// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// guilib/WideWindow.cpp of the source: where each control of a window ends up in a wider screen (see wide_window.py).
#include "WideWindow.cpp"

#include <cmath>
#include <cstdio>
#include <functional>

int failures = 0, checks = 0;
void Check(const char* name, const std::string& got, const std::string& expected)
{
  ++checks;
  if (got == expected)
    return;
  ++failures;
  std::printf("Wide: %s: %s, and not %s\n", name, got.c_str(), expected.c_str());
}

constexpr int SIDE = 310;

struct CGUIDialog
{
  float x{0}, y{0};
  void SetPosition(float toX, float toY) { x = toX; y = toY; }
};
struct CGUIDialogContextMenu : CGUIDialog
{
  struct { int iWidth{1920}, iHeight{1080}; } m_coordsRes;
  int side{0};
  int ScopeSide() const { return side; }
  float GetWidth() const { return 692; }
  float GetHeight() const { return 880; }
  void SetPosition(float posX, float posY);
};
#include "menu.inc"

//! Where Kodi puts it, as CGUIControlFactory::GetDimensions() does for what the skin of Hades uses
std::pair<float, float> Dimensions(const TiXmlElement& control, float parent)
{
  const auto place = [&](const char* name) -> std::optional<float>
  {
    const auto* element = control.FirstChildElement(name);
    if (!element || !element->GetText())
      return {};
    const std::string text = element->GetText();
    if (text.starts_with("auto"))
      return static_cast<float>(std::atof(element->Attribute("min") ? element->Attribute("min") : "1"));
    const auto value = static_cast<float>(std::atof(text.c_str()));
    return text.ends_with('%') ? value * parent / 100 : value;
  };
  auto left = place("left");
  const auto width = place("width"), right = place("right");
  auto centre = place("centerleft");
  if (!left)
    left = place("posx");
  if (const auto fromRight = place("centerright"); !centre && fromRight)
    centre = parent - *fromRight;
  if (!left && centre && width)
    left = *centre - *width / 2;
  if (!left && right && width)
    left = parent - *right - *width;
  if (!width && right)
    return {left.value_or(0), parent - *right - left.value_or(0)};
  return {left.value_or(0), width.value_or(parent - left.value_or(0))};
}

//! "<id>: <from>-<to>" of each control with an id, as the units of the 16:9 window see it
void Tell(const TiXmlElement& parent, float from, float width, std::string& all)
{
  for (const auto* control = parent.FirstChildElement("control"); control; control = control->NextSiblingElement("control"))
  {
    const auto [left, size] = Dimensions(*control, width);
    if (const char* id = control->Attribute("id"))
      all += (all.empty() ? "" : " ") + std::string(id) + ":" + std::to_string(std::lround(from + left)) + "-" +
             std::to_string(std::lround(from + left + size));
    Tell(*control, from + left, size, all);
    for (const char* layout : {"itemlayout", "focusedlayout"})
      if (const auto* line = control->FirstChildElement(layout))
      {
        all += std::string(" [") + line->Attribute("width") + "]";
        Tell(*line, from + left, static_cast<float>(std::atof(line->Attribute("width"))), all);
      }
  }
}

std::string Load(const std::string& xml, bool dialog, bool* done, const std::function<void(TiXmlElement&)>& look = {}, int side = SIDE)
{
  TiXmlDocument document;
  document.Parse(xml.c_str());
  if (document.Error())
  {
    std::printf("Wide: %s in %s\n", document.ErrorDesc(), xml.c_str());
    std::exit(2);
  }
  auto& window = *document.RootElement();
  const bool wide = KODI::GUILIB::WidenWindow(window, side, dialog);
  if (done)
    *done = wide;
  std::string all;
  Tell(*window.FirstChildElement("controls"), 0, 1920, all);
  if (look)
    look(window);
  return all;
}
std::string Window(const std::string& controls, bool dialog = false, const std::function<void(TiXmlElement&)>& look = {})
{
  return Load("<window><controls>" + controls + "</controls></window>", dialog, nullptr, look);
}
std::string Control(const char* id, const std::string& inside, const char* type = "image", const std::string& more = "")
{
  return "<control type=\"" + std::string(type) + "\"" + (*id ? " id=\"" + std::string(id) + "\"" : "") + more + ">" + inside + "</control>";
}
std::string At(int left, int width)
{
  return "<left>" + std::to_string(left) + "</left><width>" + std::to_string(width) + "</width>";
}

// ---- which windows: those of the skin, and those that Hades brings for every skin
enum { WINDOW_HOME = 1, WINDOW_SCREEN_CALIBRATION, WINDOW_DIALOG_POINTER, WINDOW_FULLSCREEN_VIDEO, WINDOW_FULLSCREEN_GAME, WINDOW_VISUALISATION,
       WINDOW_SLIDESHOW, WINDOW_DIALOG_HADES_MINI_INFO, WINDOW_DIALOG_HADES_EARS, WINDOW_PYTHON_START = 100, WINDOW_PYTHON_END = 199 };
struct Skin { std::string Path() const { return "/skin/"; } };
struct Gui { const Skin* GetSkinInfo() const { static const Skin skin; return &skin; } };
struct CServiceBroker { static const Gui* GetGUI() { static const Gui gui; return &gui; } };
struct CSpecialProtocol { static std::string TranslatePath(const std::string& path) { return "/usr/" + path.substr(std::string("special://xbmc/").size()); } };
struct URIUtils { static bool PathHasParent(const std::string& path, const std::string& parent) { return path.starts_with(parent); } };
struct CGUIWindow
{
  int id;
  struct { int iWidth = 1920, iHeight = 1080; } m_coordsRes{};
  int GetID() const { return id; }
  bool CanBeWide(const std::string& path) const;
};
#include "which.inc"

void Is(bool so, const char* name)
{
  Check(name, so ? "so" : "not so", "so");
}

void Which()
{
  const auto wide = [](int id, const char* path) { return CGUIWindow{id}.CanBeWide(path); };
  Is(wide(50, "/skin/xml/Settings.xml"), "a window of the skin");
  Is(wide(WINDOW_DIALOG_HADES_EARS, "/usr/system/hades/overlays/DialogHadesEars.xml"), "one that Hades brings");
  Is(!wide(WINDOW_DIALOG_HADES_MINI_INFO, "/usr/system/hades/overlays/DialogHadesMiniInfo.xml"), "the line in a corner is placed as a whole");
  Is(!wide(WINDOW_HOME, "/skin/xml/Home.xml") && !wide(WINDOW_FULLSCREEN_VIDEO, "/skin/xml/VideoFullScreen.xml"), "Home by itself, the video never");
  Is(!wide(150, "/skin/xml/x.xml") && !wide(50, "/storage/addons/script.x/x.xml"), "the window of an add-on as it is");
}

int main()
{
  Which();
  // The screen goes from -310 to 2230.
  Check("all of it", Window(Control("1", At(0, 1920)) + Control("2", "") + Control("3", At(-20, 1960))), "1:-310-2230 2:-310-2230 3:-330-2250");
  Check("from margin to margin", Window(Control("1", At(96, 1728))), "1:-214-2134");
  Check("at the left", Window(Control("1", At(96, 500))), "1:-214-286");
  Check("at the left, and to the middle", Window(Control("1", At(96, 780)) + Control("2", At(400, 420))), "1:-214-566 2:90-510");
  Check("at the right", Window(Control("1", At(1360, 464))), "1:1670-2134");
  Check("to the margin on the right", Window(Control("1", At(560, 1264))), "1:250-2134");
  Check("in the middle", Window(Control("1", At(460, 1000)) + Control("2", At(700, 540))), "1:460-1460 2:700-1240");
  Check("on the right, and not at the margin", Window(Control("1", At(1100, 400))), "1:1410-1810");
  Check("said from the right", Window(Control("1", "<right>96</right><width>300</width>") + Control("2", "<left>96</left><right>96</right>") +
                                      Control("3", "<right>96</right>")), "1:1834-2134 2:-214-2134 3:-310-2134");
  Check("said from the middle", Window(Control("1", "<centerleft>50%</centerleft><width>800</width>")), "1:560-1360");
  // A middle that is somewhere else: by where it is, as any other, and not by a part of the new width.
  Check("said from a place that is not the middle", Window(Control("1", "<centerleft>20%</centerleft><width>400</width>") + Control("2", "<centerleft>75%</centerleft><width>400</width>") +
                                                           Control("3", "<centerright>480</centerright><width>400</width>") + Control("4", "<centerright>384</centerright><width>400</width>")),
        "1:-126-274 2:1550-1950 3:1550-1950 4:1646-2046");
  Check("around the middle, and up to a side", Window(Control("1", "<centerleft>51%</centerleft><width>800</width>") + Control("2", "<centerleft>71.5%</centerleft><width>1040</width>" + Control("3", At(0, 1040)), "group")),
        "1:579-1379 2:543-2203 3:543-2203");
  Check("a part of the width around such a place", Window(Control("1", "<centerleft>75%</centerleft><width>20%</width>") + Control("2", "<centerleft>25%</centerleft><width>20%</width>")),
        "1:1434-1942 2:-22-486");
  Check("a part of the whole", Window(Control("1", "<left>0</left><width>100%</width>") + Control("2", "<width>50%</width>")), "1:-310-2230 2:-310-960");
  Check("as they were called before", Window(Control("1", "<posx>1400</posx><width>424</width>")), "1:1710-2134");

  Check("two columns", Window(Control("1", At(96, 1160), "list") + Control("2", At(1300, 524), "group")), "1:-214-1566 2:1610-2134");
  Check("not over the one that moved", Window(Control("1", At(96, 700)) + Control("2", At(700, 300)) + Control("3", At(1300, 524))),
        "1:-214-486 2:390-690 3:1610-2134");
  Check("nor a small one, that is next to it", Window(Control("1", At(500, 440)) + Control("2", At(960, 864))), "1:190-630 2:1270-2134");
  Check("nor one that is under it", Window(Control("1", At(96, 1200)) + Control("2", At(1000, 824))), "1:-214-986 2:1310-2134");
  Check("nor one that is far from it", Window(Control("1", At(96, 200)) + Control("2", At(1000, 824))), "1:-214--14 2:1310-2134");
  Check("next to one that says where it is", Window(Control("1", At(96, 1160)) + Control("2", "<right>96</right><width>524</width>")),
        "1:-214-1566 2:1610-2134");

  Check("what a group has", Window(Control("1", Control("2", At(96, 400)) + Control("3", At(1500, 324)), "group")),
        "1:-310-2230 2:-214-186 3:1810-2134");
  Check("a group with its place", Window(Control("1", At(96, 1728) + Control("2", At(0, 1728)) + Control("3", At(1300, 428)), "group")),
        "1:-214-2134 2:-214-2134 3:1706-2134");
  Check("a group from side to side", Window(Control("1", "<left>96</left><right>96</right>" + Control("2", At(0, 1728)), "group")), "1:-214-2134 2:-214-2134");
  Check("a group of one half", Window(Control("1", "<left>0</left><width>50%</width>" + Control("2", At(0, 960)), "group")), "1:-310-960 2:-310-960");
  Check("one that moves whole", Window(Control("1", At(1360, 464) + Control("2", At(0, 464)) + Control("3", At(300, 164)), "group")),
        "1:1670-2134 2:1670-2134 3:1970-2134");
  Check("one without a width goes where what it has is",
        Window(Control("1", "<left>1360</left>" + Control("2", At(0, 464)), "group") + Control("3", "<left>460</left>" + Control("4", At(0, 1000)), "group")),
        "1:1670-2230 2:1670-2134 3:460-1920 4:460-1460");
  Check("one that starts at the left", Window(Control("1", "<left>96</left>" + Control("2", At(0, 300)) + Control("3", At(1400, 328)), "group")),
        "1:-214-2230 2:-214-86 3:1806-2134");

  const auto lines = [](const char* id, const std::string& place, int width, const char* type = "list", const char* way = "vertical")
  {
    return Control(id, place + "<orientation>" + way + "</orientation><itemlayout width=\"" + std::to_string(width) + "\">" +
                           Control("7", At(20, 300)) + Control("8", At(width - 220, 200)) + "</itemlayout>", type);
  };
  Check("longer lines", Window(lines("1", At(96, 1728), 1728)), "1:-214-2134 [2348] 7:-194-106 8:1914-2114");
  Check("more cards in a row", Window(lines("1", At(96, 1728), 400, "list", "horizontal")), "1:-214-2134 [400] 7:-194-106 8:-34-166");
  Check("more in a wall, up to its end", Window(lines("1", At(96, 1728), 288, "panel")), "1:-214-2134 [293] 7:-194-106 8:-146-54");
  Check("not where they would be far apart", Window(lines("1", At(96, 1728), 900, "panel")), "1:-214-2134 [900] 7:-194-106 8:466-666");
  Check("a wall with the same cards, wider", Window(lines("1", At(96, 1728) + "<!-- -->", 864, "panel\" hadeswide=\"share")), "1:-214-2134 [1174] 7:-194-106 8:740-940");
  Check("a row with one card at a time", Window(lines("1", At(96, 1728), 1728, "list", "horizontal")), "1:-214-2134 [1728] 7:-194-106 8:1294-1494");
  Check("a list with one card in each line", Window(lines("1", At(96, 1728), 400)), "1:-214-2134 [400] 7:-194-106 8:-34-166");
  Check("a column of buttons", Window(Control("1", At(560, 1264) + Control("2", "<width>1264</width>", "button"), "grouplist")), "1:250-2134 2:250-2134");
  Check("a row of buttons", Window(Control("1", At(96, 1728) + "<orientation>horizontal</orientation>" + Control("2", "<width>1700</width>", "button"), "grouplist")),
        "1:-214-2134 2:-214-1486");

  Check("a video", Window(Control("1", At(0, 1920), "videowindow") + Control("2", "", "visualisation")), "1:0-1920 2:0-1920");
  const auto said = [](const char* id, const std::string& place, const char* way)
  { return Control(id, place, "image", " hadeswide=\"" + std::string(way) + "\""); };
  Check("said in the skin", Window(said("1", At(1400, 424), "stay") + said("2", At(96, 1728), "middle") + said("3", At(96, 400), "move") + said("4", At(96, 400), "grow")),
        "1:1090-1514 2:96-1824 3:406-806 4:-214-806");
  Check("said that it is not to be touched", Window(Control("1", At(0, 1920) + Control("2", At(1500, 324)), "group", " hadeswide=\"keep\"")), "1:-310-1610 2:1190-1514");

  Check("nor what it has inside", Window(Control("1", "<left>96</left><right>96</right>" + Control("2", At(1300, 428)), "group", " hadeswide=\"keep\"")), "1:-214-2134 2:1086-1514");

  // A dialog is in the middle, but for what is at a side.
  Check("dialog: its box", Window(Control("1", At(0, 1920)) + Control("2", Control("3", At(300, 1200)) + Control("4", At(1300, 160)) + Control("5", At(340, 200)), "group"), true),
        "1:-310-2230 2:-310-2230 3:300-1500 4:1300-1460 5:340-540");
  // The plate of the keyboard is in the middle, and its keys and its column are on it.
  Check("dialog: what is on its plate",
        Window(Control("1", "<centerleft>50%</centerleft><width>100%</width>" + Control("2", "<centerleft>50%</centerleft><width>1728</width>") +
                                Control("3", "<centerleft>42%</centerleft><width>1196</width>" + Control("4", At(0, 1196))) + Control("5", "<centerleft>84%</centerleft><width>330</width>") +
                                Control("6", "<centerright>16%</centerright><width>500</width>"), "group"), true),
        "1:-310-2230 2:96-1824 3:208-1404 4:208-1404 5:1448-1778 6:1363-1863");
  Check("dialog: at a side", Window(Control("1", At(1240, 680), "group") + Control("2", At(0, 600), "group") + Control("3", At(96, 1728), "group"), true),
        "1:1550-2230 2:-310-290 3:-214-2134");
  Check("dialog: its text does not go up to the side", Window(Control("1", At(300, 700)) + Control("2", At(1040, 500)), true), "1:300-1000 2:1040-1540");

  const auto text = [](TiXmlElement& window, std::initializer_list<const char*> path)
  {
    TiXmlElement* at = window.FirstChildElement("controls")->FirstChildElement("control");
    for (const char* name : path)
      at = at ? at->FirstChildElement(name) : nullptr;
    return at;
  };
  std::string seen;
  const auto animated = [](const char* place, const char* type)
  {
    return Control("", std::string(place) + "<animation effect=\"zoom\" center=\"960,540\">Focus</animation>"
                       "<animation type=\"WindowOpen\"><effect type=\"zoom\" center=\"100,20\" /><effect type=\"zoom\" center=\"auto\" /></animation>", type);
  };
  const auto centres = [&](TiXmlElement& window)
  {
    const auto* first = text(window, {"control", "animation"});
    const auto* effect = first->NextSiblingElement("animation")->FirstChildElement("effect");
    seen = std::string(first->Attribute("center")) + " " + effect->Attribute("center") + " " + effect->NextSiblingElement("effect")->Attribute("center");
  };
  Window(animated("<left>0</left><width>1920</width>", "image"), false, centres);
  Check("what it grows around: one that grows", seen, "1270,540 410,20 auto");
  Window(animated("<left>1400</left><width>424</width>", "image"), false, centres);
  Check("what it grows around: one that moves", seen, "1580,540 720,20 auto");
  Window(animated("<centerleft>75%</centerleft><width>400</width>", "image"), false, centres);
  Check("what it grows around: one around a place", seen, "1580,540 720,20 auto");
  Window(animated("<left>96</left><width>424</width>", "image"), false, centres);
  Check("what it grows around: one that stays", seen, "960,540 100,20 auto");

  const auto parts = [&](TiXmlElement& window)
  {
    seen.clear();
    for (const char* name : {"radioposx", "spinposx", "textwidth"})
      seen += std::string(text(window, {"control", name})->GetText()) + " ";
  };
  Window(Control("", At(96, 1700) + "<radioposx>1600</radioposx><spinposx>40</spinposx><textwidth>1400</textwidth>", "radiobutton"), false, parts);
  Check("the parts of a button", seen, "2220 40 2020 ");
  Window(Control("", At(96, 700) + "<radioposx>600</radioposx><spinposx>640</spinposx><textwidth>500</textwidth>", "radiobutton"), false, parts);
  Check("the parts of one that stays", seen, "600 640 500 ");

  Check("one as wide as the window, in its middle", Window(Control("1", "<centerleft>50%</centerleft><width>1920</width>" + Control("2", At(592, 1232)) + Control("3", At(68, 470)), "group")),
        "1:-310-2230 2:282-2134 3:-242-228");
  Check("nearly as wide", Window(Control("1", "<centerleft>50%</centerleft><width>1820</width>" + Control("2", At(592, 1100)), "group")), "1:50-1870 2:642-1742");

  Window(Control("1", At(96, 1728)) + Control("2", "") + "<!-- and what is not a control -->", false,
         [&](TiXmlElement& window)
         {
           const auto* controls = window.FirstChildElement("controls");
           const auto* all = controls->FirstChildElement();
           seen = std::to_string(all->NextSiblingElement() == nullptr) + all->Attribute("type");
         });
  Check("one group with all of it", seen, "1group");

  bool done = true;
  const std::string one = Control("1", At(0, 1920));
  Check("one that says where it is", Load("<window><coordinates><left>10</left></coordinates><controls>" + one + "</controls></window>", true, &done), "1:0-1920");
  Check("it is one of a wide screen too", done ? "wide" : "as it was", "wide");
  CGUIDialogContextMenu menu;
  const auto at = [&menu](int side, float x, float y)
  {
    menu.side = side;
    menu.SetPosition(x, y);
    return std::to_string(std::lround(menu.x)) + "," + std::to_string(std::lround(menu.y));
  };
  Check("the menu of a thing at the left", at(310, -400, 20), "-310,20");
  Check("at the right", at(310, 1900, 400), "1538,200");
  Check("where the thing is", at(310, 1300, 100) + " " + at(310, -100, 100), "1300,100 -100,100");
  Check("on a screen that is not wide", at(0, -20, -5) + " " + at(0, 1300, 100), "0,0 1228,100");
  Load("<window><controls>" + one + "</controls></window>", false, &done, {}, 0);
  Check("nothing to win", done ? "wide" : "as it was", "as it was");
  Load("<window><controls>" + one + "</controls></window>", false, &done);
  Check("one that is wide", done ? "wide" : "as it was", "wide");

  std::printf("Wide failures: %d/%d\n", failures, checks);
  return failures ? 1 : 0;
}
