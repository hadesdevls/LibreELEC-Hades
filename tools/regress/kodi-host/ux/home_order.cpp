// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The rows of Home.xml in another order, with the code of Kodi that does it and the file of the skin.
// home_order.py builds it, and gives it that file with the rows of the user in it.

#include "HomeOrder.h"

#include <cstdio>
#include <set>

using KODI::HOME::Order;
using KODI::HOME::OrderRows;

namespace
{
using Strings = std::vector<std::string>;
int checks{}, failed{};

void Is(const std::string& name, bool right)
{
  ++checks;
  if (!right && ++failed)
    std::fprintf(stderr, "Home order: %s\n", name.c_str());
}

std::string Text(const TiXmlNode& node)
{
  TiXmlPrinter printer;
  node.Accept(&printer);
  return printer.CStr();
}

// The list of a section, by its number in the skin
TiXmlElement* Find(TiXmlElement& parent, const std::string& id)
{
  for (auto* child = parent.FirstChildElement(); child; child = child->NextSiblingElement())
  {
    const char* its = child->Attribute("id");
    if (its && id == its && std::string(child->Attribute("type")) == "grouplist")
      return child;
    if (auto* found = Find(*child, id))
      return found;
  }
  return nullptr;
}

// A list as text: what is before its rows, and each row by its name
struct Rows
{
  std::string before;
  Strings names;
  std::map<std::string, std::string> rows;
  explicit Rows(const TiXmlElement& list)
  {
    for (const auto* node = list.FirstChild(); node; node = node->NextSibling())
    {
      const auto* element = node->ToElement();
      if (element && element->ValueStr() == "hadesrow")
      {
        names.emplace_back(element->GetText());
        rows[names.back()];
      }
      (names.empty() ? before : rows[names.back()]) += Text(*node);
    }
  }
};

Strings Named(const std::string& section, Strings rows)
{
  for (auto& row : rows)
    row = section + "." + row;
  return rows;
}
} // namespace

int main(int, char** argv)
{
  CXBMCTinyXML file;
  if (!file.LoadFile(argv[1]))
    return 2;
  const auto read = [&file] { return std::make_unique<TiXmlElement>(*file.RootElement()); };
  const auto as = Text(*read());

  const std::map<std::string, std::pair<std::string, Strings>> lists{
      {"movies", {"5001", {"categories", "inprogress", "recentlyadded", "unwatched", "random", "genres", "sets", "1", "2", "3"}}},
      {"tvshows", {"6001", {"categories", "inprogress", "recentlyaddedepisodes", "unwatched", "genres", "studios", "1", "2", "3"}}},
      {"videos", {"11001", {"categories", "sources", "playlists", "1", "2", "3"}}}};

  const auto untouched = read();
  OrderRows(*untouched, {});
  Is("without an order nothing changes", Text(*untouched) == as);
  OrderRows(*untouched, {{"music", {"1"}}});
  Is("nor with that of a section that has no rows", Text(*untouched) == as);

  for (const auto& [section, list] : lists)
  {
    const auto& [id, usual] = list;
    const auto before = read();
    const Rows was(*Find(*before, id));
    Is(section + ": its rows, in the order that Kodi knows", was.names == Named(section, usual));
    const auto same = read();
    OrderRows(*same, {{section, usual}});
    Is(section + ": the usual order is the file", Text(*same) == as);

    auto order = usual;
    for (size_t turn = 0; turn < usual.size(); ++turn)
    {
      std::ranges::rotate(order, order.begin() + 1);
      if (turn % 2)
        std::swap(order[0], order[3]);
      const auto root = read();
      OrderRows(*root, {{section, order}});
      const Rows now(*Find(*root, id));
      const auto say = section + " " + std::to_string(turn) + ": ";
      Is(say + "the order", now.names == Named(section, order));
      Is(say + "each row whole", now.rows == was.rows);
      Is(say + "what is before the rows", now.before == was.before);
      for (const auto& [other, its] : lists)
        if (other != section)
          Is(say + "nothing of " + other, Text(*Find(*root, its.first)) == Text(*Find(*before, its.first)));
      // (and back, which finds anything else that was changed)
      OrderRows(*root, {{section, usual}});
      Is(say + "back as it was", Text(*root) == as);
    }

    // A row that the order does not know stays, and one that the file does not have is nothing.
    auto fewer = usual;
    std::swap(fewer[0], fewer[1]);
    fewer.erase(fewer.begin() + 2);
    fewer.insert(fewer.begin(), {"another", "12"});
    const auto root = read();
    OrderRows(*root, {{section, fewer}});
    const Rows now(*Find(*root, id));
    auto expected = usual;
    std::swap(expected[0], expected[1]);
    expected.erase(expected.begin() + 2);
    expected.push_back(usual[2]);
    Is(section + ": one that the order does not know goes last", now.names == Named(section, expected) && now.rows == was.rows);
    // A row that is twice in the order is there once.
    auto twice = usual;
    twice.insert(twice.begin(), usual.back());
    const auto again = read();
    OrderRows(*again, {{section, twice}});
    Is(section + ": twice in the order", Rows(*Find(*again, id)).rows == was.rows &&
                                             Rows(*Find(*again, id)).names.size() == usual.size());
  }

  // All of them at once
  Order all;
  for (const auto& [section, list] : lists)
    all[section] = Strings(list.second.rbegin(), list.second.rend());
  const auto root = read();
  OrderRows(*root, all);
  for (const auto& [section, list] : lists)
    Is("all at once: " + section, Rows(*Find(*root, list.first)).names == Named(section, all[section]));

  std::printf("Home order failures: %d/%d\n", failed, checks);
  return failed != 0;
}
