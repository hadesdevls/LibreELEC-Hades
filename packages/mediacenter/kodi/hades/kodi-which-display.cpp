// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// kodi-which-display [<userdata of Kodi>]: before Kodi starts, the display that it is going to show itself on, for the
// notice on the others (kodi-display-notice): "card0-HDMI-A-1<tab><the name that the display gives itself>", the output as
// /sys/class/drm names it. Nothing, and status 1, where that is not sure (which-display.h says when it is), or where the
// settings that decide it are not known yet: another profile of Kodi or its login screen, or a monitor that was chosen and
// that a person has not kept yet (windowing/gbm/drm/DRMMonitorConfirm.h).
//
// It asks the kernel what it knows already (drmModeGetConnectorCurrent: no display is read again, nothing is changed).
#include "which-display.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <fcntl.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

namespace
{
using HADES::Card;
using HADES::DRMOutput;

std::string FileText(const std::string& path)
{
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// the text of the first element of a file that is opened by this ("<lastloaded", "id=\"videoscreen.monitor\"")
std::string Element(const std::string& text, const std::string& open)
{
  const std::size_t at = text.find(open);
  const std::size_t from = at == std::string::npos ? at : text.find('>', at + open.size());
  const std::size_t to = from == std::string::npos ? from : text.find('<', from);
  if (to == std::string::npos || text[from - 1] == '/')
    return {};
  return text.substr(from + 1, to - from - 1);
}

std::vector<uint8_t> Edid(int fd, const drmModeConnector* connector, bool& nonDesktop)
{
  std::vector<uint8_t> edid;
  for (int i = 0; i < connector->count_props; ++i)
  {
    const drmModePropertyPtr property = drmModeGetProperty(fd, connector->props[i]);
    if (!property)
      continue;
    const std::string name = property->name;
    drmModeFreeProperty(property);
    if (name == "non-desktop")
      nonDesktop = connector->prop_values[i] != 0;
    if (name != "EDID" || !connector->prop_values[i])
      continue;
    if (const drmModePropertyBlobPtr blob = drmModeGetPropertyBlob(fd, connector->prop_values[i]))
    {
      const uint8_t* data = static_cast<const uint8_t*>(blob->data);
      edid.assign(data, data + blob->length);
      drmModeFreePropertyBlob(blob);
    }
  }
  return edid;
}

Card Look(int fd, bool render, std::string& driver)
{
  Card card;
  if (const drmVersionPtr version = drmGetVersion(fd))
  {
    driver = version->name ? version->name : "";
    drmFreeVersion(version);
  }
  if (const drmModeResPtr resources = drmModeGetResources(fd))
  {
    for (int i = 0; i < resources->count_connectors; ++i)
    {
      const drmModeConnectorPtr connector = drmModeGetConnectorCurrent(fd, resources->connectors[i]);
      if (!connector)
        continue;
      DRMOutput output;
      const char* type = drmModeGetConnectorTypeName(connector->connector_type);
      output.type = type ? type : "Unknown";
      output.name = output.type + "-" + std::to_string(connector->connector_type_id);
      output.connected = connector->connection == DRM_MODE_CONNECTED;
      output.usable = output.connected && connector->encoder_id > 0;
      output.model = KODI::WINDOWING::GBM::EdidDisplayName(Edid(fd, connector, output.nonDesktop));
      drmModeFreeConnector(connector);
      card.outputs.push_back(output);
    }
    drmModeFreeResources(resources);
  }
  card.fit = render && drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1) == 0;
  return card;
}
} // namespace

int main(int count, char* words[])
{
  const std::string userdata = count > 1 ? words[1] : "/storage/.kodi/userdata";
  const std::string profiles = FileText(userdata + "/profiles.xml");
  const std::string last = Element(profiles, "<lastloaded");
  if (Element(profiles, "<useloginscreen") == "true" || (!last.empty() && last != "0") ||
      access((userdata + "/hades-monitor-confirm").c_str(), F_OK) == 0)
    return 1;
  std::string asked = Element(FileText(userdata + "/guisettings.xml"), "id=\"videoscreen.monitor\"");
  if (asked.empty())
    asked = "Default";

  std::vector<Card> cards;
  std::vector<std::string> nodes, drivers, places;
  const auto survey = [&]
  {
    cards.clear();
    nodes.clear();
    drivers.clear();
    places.clear();
    drmDevicePtr found[16];
    const int n = drmGetDevices2(0, found, 16);
    for (int i = 0; i < n; ++i)
    {
      if (!(found[i]->available_nodes & 1 << DRM_NODE_PRIMARY))
        continue;
      const std::string node = found[i]->nodes[DRM_NODE_PRIMARY];
      const int fd = open(node.c_str(), O_RDWR | O_CLOEXEC);
      if (fd < 0)
        return false;
      std::string driver;
      cards.push_back(Look(fd, found[i]->available_nodes & 1 << DRM_NODE_RENDER, driver));
      close(fd);
      nodes.push_back(node.substr(node.find_last_of('/') + 1));
      drivers.push_back(driver);
      char place[32] = "";
      if (found[i]->bustype == DRM_BUS_PCI)
        std::snprintf(place, sizeof(place), "%04x:%02x:%02x.%x", found[i]->businfo.pci->domain, found[i]->businfo.pci->bus,
                      found[i]->businfo.pci->dev, found[i]->businfo.pci->func);
      places.push_back(place[0] ? place : nodes.back());
    }
    if (n > 0)
      drmFreeDevices(found, n);
    return true;
  };
  if (!survey())
    return 1;
  // (as Kodi does, and for the reason that it says: a card that was closed just now has turned its displays on)
  std::vector<std::vector<DRMOutput>> seen;
  for (const Card& card : cards)
    seen.push_back(card.outputs);
  if (KODI::WINDOWING::GBM::AnyOutputOff(seen) && !survey())
    return 1;
  // (as the settings name an output where two cards have one of its name: "HDMI-A-1 (nvidia-drm)")
  const std::vector<std::string> names = KODI::WINDOWING::GBM::DeviceNames(drivers, places);
  for (std::size_t i = 0; i < cards.size(); ++i)
    for (DRMOutput& output : cards[i].outputs)
      output.device = names[i];

  const auto which = HADES::WhichDisplay(cards, asked);
  if (!which)
    return 1;
  const DRMOutput& output = cards[which->first].outputs[which->second];
  std::printf("%s-%s\t%s\n", nodes[which->first].c_str(), output.name.c_str(), output.model.c_str());
  return 0;
}
