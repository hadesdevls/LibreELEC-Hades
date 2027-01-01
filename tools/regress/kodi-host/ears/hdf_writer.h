// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Files of HDF5 for the tests of the reader (xbmc/cores/AudioEngine/Utils/AEHdf.cpp), written from the "HDF5 File
// Format Specification Version 3.0" of The HDF Group, not from what the reader does. Three ways, which are those of the
// files of heads that there are around:
//  - OLD: superblock 0, a symbol table with its tree and its heap, headers of version 1, numbers together (float64);
//  - NEW: superblock 2, headers of version 2 with the links and attributes in them, numbers in chunks of a tree, shuffled
//    and packed (float32), with a header in two pieces;
//  - DENSE: superblock 3, links and attributes in fractal heaps with trees of version 2, numbers in one packed chunk, in
//    chunks one after another, or inside the header.
#pragma once

#include <zlib.h>

#include <bit>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace writer
{
constexpr uint64_t NOWHERE = ~uint64_t{0};
using Texts = std::vector<std::pair<std::string, std::string>>;

struct Data
{
  std::string name;
  std::vector<uint64_t> shape;
  std::vector<double> values;
  Texts texts;
};

struct Bytes : std::string
{
  void N(size_t bytes, uint64_t value)
  {
    for (size_t i = 0; i < bytes; ++i)
      push_back(static_cast<char>(i < 8 ? value >> (8 * i) : 0));
  }
  void Pad(size_t to)
  {
    while (size() % to)
      push_back(0);
  }
};

// The digits of the second version of the format: Jenkins, "lookup3", of 2006 (public domain).
inline uint32_t Digits(const std::string& of)
{
  uint32_t a, b, c;
  a = b = c = 0xdeadbeef + static_cast<uint32_t>(of.size());
  const auto word = [&](size_t at, size_t left)
  {
    uint32_t value = 0;
    for (size_t i = 0; i < 4 && i < left; ++i)
      value |= uint32_t{static_cast<uint8_t>(of[at + i])} << (8 * i);
    return value;
  };
  size_t at = 0, left = of.size();
  using std::rotl;
  while (left > 12)
  {
    a += word(at, 4), b += word(at + 4, 4), c += word(at + 8, 4);
    a -= c, a ^= rotl(c, 4), c += b;
    b -= a, b ^= rotl(a, 6), a += c;
    c -= b, c ^= rotl(b, 8), b += a;
    a -= c, a ^= rotl(c, 16), c += b;
    b -= a, b ^= rotl(a, 19), a += c;
    c -= b, c ^= rotl(b, 4), b += a;
    at += 12, left -= 12;
  }
  if (left == 0)
    return c;
  a += word(at, left);
  if (left > 4)
    b += word(at + 4, left - 4);
  if (left > 8)
    c += word(at + 8, left - 8);
  c ^= b, c -= rotl(b, 14);
  a ^= c, a -= rotl(c, 11);
  b ^= a, b -= rotl(a, 25);
  c ^= b, c -= rotl(b, 16);
  a ^= c, a -= rotl(c, 4);
  b ^= a, b -= rotl(a, 14);
  c ^= b, c -= rotl(b, 24);
  return c;
}

enum class Way
{
  OLD,
  NEW,
  DENSE
};

// Bytes that mean nothing, after those of each packed chunk
inline size_t filling = 0;

class File
{
public:
  File(Way way, const Texts& texts, const std::vector<Data>& all) : m_way(way)
  {
    m_file.resize(way == Way::OLD ? 96 : 48);
    std::vector<std::pair<std::string, uint64_t>> links;
    for (size_t i = 0; i < all.size(); ++i)
      links.emplace_back(all[i].name, Variable(all[i], i));
    const uint64_t root = Root(texts, links);
    Bytes start;
    start += "\x89HDF\r\n\x1a\n";
    if (way == Way::OLD)
    {
      start.N(1, 0), start.N(1, 0), start.N(1, 0), start.N(1, 0), start.N(1, 0);
      start.N(1, 8), start.N(1, 8), start.N(1, 0);
      start.N(2, 4), start.N(2, 16), start.N(4, 0);
      start.N(8, 0), start.N(8, NOWHERE), start.N(8, m_file.size()), start.N(8, NOWHERE);
      start.N(8, 0), start.N(8, root), start.N(4, 0), start.N(4, 0), start.N(16, 0);
    }
    else
    {
      start.N(1, way == Way::NEW ? 2 : 3), start.N(1, 8), start.N(1, 8), start.N(1, 0);
      start.N(8, 0), start.N(8, NOWHERE), start.N(8, m_file.size()), start.N(8, root);
      start.N(4, Digits(start));
    }
    m_file.replace(0, start.size(), start);
  }
  const std::string& Get() const { return m_file; }

private:
  struct Message
  {
    int kind;
    Bytes data;
  };

  uint64_t Put(Bytes data)
  {
    m_file.Pad(8);
    const uint64_t at = m_file.size();
    m_file += data;
    return at;
  }
  uint64_t PutSigned(Bytes data)
  {
    data.N(4, Digits(data));
    return Put(data);
  }

  static Bytes Space(const std::vector<uint64_t>& shape, bool old)
  {
    Bytes data;
    data.N(1, old ? 1 : 2), data.N(1, shape.size()), data.N(1, 0);
    if (old)
      data.N(5, 0);
    else
      data.N(1, shape.empty() ? 0 : 1);
    for (const auto one : shape)
      data.N(8, one);
    return data;
  }
  static Bytes Real(size_t size)
  {
    Bytes data;
    data.N(1, 0x11), data.N(1, 0x20), data.N(1, size == 8 ? 63 : 31), data.N(1, 0), data.N(4, size);
    data.N(2, 0), data.N(2, 8 * size);
    data.N(1, size == 8 ? 52 : 23), data.N(1, size == 8 ? 11 : 8), data.N(1, 0), data.N(1, size == 8 ? 52 : 23);
    data.N(4, size == 8 ? 1023 : 127);
    return data;
  }
  static Bytes TextType(size_t size)
  {
    Bytes data;
    data.N(1, 0x13), data.N(3, 0), data.N(4, size);
    return data;
  }
  static Bytes AnyTextType()
  {
    Bytes data;
    data.N(1, 0x19), data.N(3, 1), data.N(4, 16);
    data += TextType(1);
    return data;
  }

  Bytes Attribute(const std::string& name, const std::string& text, bool elsewhere)
  {
    const bool old = m_way == Way::OLD;
    Bytes named, typed, spaced, value;
    named += name;
    named.N(1, 0);
    if (elsewhere)
    {
      typed = AnyTextType();
      Bytes heap;
      heap += "GCOL";
      const size_t room = (text.size() + 7) / 8 * 8;
      heap.N(4, 1), heap.N(8, 16 + 16 + 8 + 16 + room + 16);
      heap.N(2, 1), heap.N(2, 1), heap.N(4, 0), heap.N(8, 5), heap += std::string("other\0\0\0", 8);
      heap.N(2, 2), heap.N(2, 1), heap.N(4, 0), heap.N(8, text.size()), heap += text, heap.Pad(8);
      heap.N(16, 0);
      value.N(4, text.size()), value.N(8, Put(heap)), value.N(4, 2);
    }
    else
    {
      typed = TextType(std::max<size_t>(text.size(), 1));
      value += text.empty() ? std::string(1, 0) : text;
    }
    spaced = Space(elsewhere ? std::vector<uint64_t>{} : std::vector<uint64_t>{1}, old);
    Bytes data;
    data.N(1, old ? 1 : 3), data.N(1, 0);
    data.N(2, named.size()), data.N(2, typed.size()), data.N(2, spaced.size());
    if (!old)
      data.N(1, 0);
    for (auto* part : {&named, &typed, &spaced})
    {
      if (old)
        part->Pad(8);
      data += *part;
    }
    data += value;
    return data;
  }

  // A header: that of version 2 in two pieces, as a library leaves it when something is added later.
  uint64_t Header(std::vector<Message> messages)
  {
    if (m_way == Way::OLD)
    {
      Bytes body;
      for (auto& one : messages)
      {
        one.data.Pad(8);
        body.N(2, one.kind), body.N(2, one.data.size()), body.N(1, 0), body.N(3, 0);
        body += one.data;
      }
      Bytes header;
      header.N(1, 1), header.N(1, 0), header.N(2, messages.size()), header.N(4, 1), header.N(4, body.size()), header.N(4, 0);
      header += body;
      return Put(header);
    }
    const auto write = [](Bytes& to, const Message& one)
    { to.N(1, one.kind), to.N(2, one.data.size()), to.N(1, 0), to += one.data; };
    Bytes more;
    more += "OCHK";
    write(more, messages.back());
    messages.pop_back();
    Message next{0x10, {}};
    const uint64_t length = more.size() + 4;
    next.data.N(8, PutSigned(more)), next.data.N(8, length);
    messages.insert(messages.begin() + static_cast<std::ptrdiff_t>(messages.size() / 2), next);
    Bytes body;
    for (const auto& one : messages)
      write(body, one);
    Bytes header;
    header += "OHDR";
    header.N(1, 2), header.N(1, 0x22), header.N(16, 0), header.N(4, body.size());
    header += body;
    return PutSigned(header);
  }

  // Many small things of an object: a heap with a first table of blocks and, if they do not fit in the first two rows,
  // blocks of twice the size; and the tree of their names.
  std::pair<uint64_t, uint64_t> Heap(const std::vector<Bytes>& objects, int type)
  {
    constexpr size_t WIDTH = 4, START = 512, LARGEST = 4096;
    struct Block
    {
      size_t offset, size;
      Bytes data;
    };
    std::vector<Block> blocks;
    size_t offset = 0;
    const auto open = [&]
    {
      const size_t row = blocks.size() / WIDTH;
      const size_t size = START << (row > 1 ? row - 1 : 0);
      Bytes head;
      head += "FHDB";
      head.N(1, 0), head.N(8, 0), head.N(4, offset);
      blocks.push_back({offset, size, head});
      offset += size;
    };
    open();
    std::vector<Bytes> ids;
    for (const auto& object : objects)
    {
      while (blocks.back().data.size() + object.size() > blocks.back().size)
        open();
      auto& block = blocks.back();
      Bytes id;
      id.N(1, 0), id.N(4, block.offset + block.data.size()), id.N(2, object.size());
      ids.push_back(id);
      block.data += object;
    }
    const size_t rows = (blocks.size() + WIDTH - 1) / WIDTH;
    m_file.Pad(8);
    std::vector<uint64_t> places;
    for (auto& block : blocks)
    {
      block.data.resize(block.size);
      places.push_back(Put(block.data));
    }
    Bytes table;
    table += "FHIB";
    table.N(1, 0), table.N(8, 0), table.N(4, 0);
    for (size_t i = 0; i < rows * WIDTH; ++i)
      table.N(8, i < places.size() ? places[i] : NOWHERE);
    const uint64_t root = PutSigned(table);

    Bytes heap;
    heap += "FRHP";
    heap.N(1, 0), heap.N(2, 7), heap.N(2, 0), heap.N(1, 0), heap.N(4, LARGEST - 64);
    heap.N(8, 0), heap.N(8, NOWHERE), heap.N(8, 0), heap.N(8, NOWHERE);
    heap.N(8, offset), heap.N(8, offset), heap.N(8, 0), heap.N(8, objects.size());
    heap.N(8, 0), heap.N(8, 0), heap.N(8, 0), heap.N(8, 0);
    heap.N(2, WIDTH), heap.N(8, START), heap.N(8, LARGEST), heap.N(2, 32), heap.N(2, 1), heap.N(8, root), heap.N(2, rows);

    // The tree: leaves of a few records under one node, with a record between each two.
    const size_t record = type == 5 ? 11 : 17;
    constexpr size_t NODE = 512;
    const size_t inLeaf = (NODE - 10) / record;
    const auto name = [&](size_t i)
    {
      Bytes one;
      if (type == 5)
        one.N(4, i), one += ids[i];
      else
        one += ids[i], one.N(1, 0), one.N(1, 0), one.N(4, i), one.N(4, i);
      one.resize(record);
      return one;
    };
    const auto leaf = [&](size_t first, size_t count)
    {
      Bytes node;
      node += "BTLF";
      node.N(1, 0), node.N(1, type);
      for (size_t i = 0; i < count; ++i)
        node += name(first + i);
      node.N(4, Digits(node));
      node.resize(NODE);
      return Put(node);
    };
    uint64_t top = 0;
    size_t atTop = ids.size(), depth = 0;
    if (ids.size() <= inLeaf)
      top = leaf(0, ids.size());
    else
    {
      depth = 1;
      Bytes between;
      std::vector<std::pair<uint64_t, size_t>> children;
      size_t at = 0;
      while (true)
      {
        const size_t some = std::min(inLeaf - 1, ids.size() - at);
        children.emplace_back(leaf(at, some), some);
        at += some;
        if (at >= ids.size())
          break;
        between += name(at++);
      }
      atTop = children.size() - 1;
      Bytes node;
      node += "BTIN";
      node.N(1, 0), node.N(1, type), node += between;
      for (const auto& [place, count] : children)
        node.N(8, place), node.N(1, count);
      node.N(4, Digits(node));
      node.resize(std::max(node.size(), NODE));
      top = Put(node);
    }
    Bytes tree;
    tree += "BTHD";
    tree.N(1, 0), tree.N(1, type), tree.N(4, NODE), tree.N(2, record), tree.N(2, depth), tree.N(1, 100), tree.N(1, 40);
    tree.N(8, top), tree.N(2, atTop), tree.N(8, ids.size());
    return {PutSigned(heap), PutSigned(tree)};
  }

  std::vector<Message> Attributes(const Texts& texts, bool dense)
  {
    std::vector<Message> messages;
    std::vector<Bytes> all;
    for (size_t i = 0; i < texts.size(); ++i)
      all.push_back(Attribute(texts[i].first, texts[i].second, i % 3 == 2));
    if (!dense || all.empty())
    {
      for (auto& one : all)
        messages.push_back({0x0c, one});
      return messages;
    }
    const auto [heap, tree] = Heap(all, 8);
    Bytes info;
    info.N(1, 0), info.N(1, 0), info.N(8, heap), info.N(8, tree);
    messages.push_back({0x15, info});
    return messages;
  }

  static Bytes Numbers(const std::vector<double>& values, size_t size)
  {
    Bytes data;
    for (const double value : values)
      data.N(size, size == 8 ? std::bit_cast<uint64_t>(value) : std::bit_cast<uint32_t>(static_cast<float>(value)));
    return data;
  }
  static Bytes Packed(const Bytes& data, size_t each)
  {
    Bytes shuffled(data);
    const size_t count = data.size() / each;
    for (size_t n = 0; n < count; ++n)
      for (size_t b = 0; b < each; ++b)
        shuffled[b * count + n] = data[n * each + b];
    uLongf size = compressBound(static_cast<uLong>(data.size()));
    Bytes out;
    out.resize(size);
    compress(reinterpret_cast<Bytef*>(out.data()), &size, reinterpret_cast<const Bytef*>(shuffled.data()),
             static_cast<uLong>(shuffled.size()));
    out.resize(size + filling);
    return out;
  }

  uint64_t Variable(const Data& data, size_t number)
  {
    const bool old = m_way == Way::OLD;
    const size_t size = old ? 8 : 4;
    std::vector<Message> messages{{0x01, Space(data.shape, old)}, {0x03, Real(size)}};
    Bytes layout, filters;
    if (old || data.values.size() < 2)
    {
      layout.N(1, 3), layout.N(1, 1), layout.N(8, Put(Numbers(data.values, size))), layout.N(8, data.values.size() * size);
    }
    else if (m_way == Way::NEW)
    {
      // chunks of a part of each side, which go past the end
      std::vector<uint64_t> chunk;
      for (const auto one : data.shape)
        chunk.push_back(one > 4 ? one / 2 + 1 : one);
      layout.N(1, 3), layout.N(1, 2), layout.N(1, chunk.size() + 1), layout.N(8, Tree(data, chunk, size));
      for (const auto one : chunk)
        layout.N(4, one);
      layout.N(4, size);
      filters = Filters(size);
    }
    else if (number % 3 == 0)
    {
      layout.N(1, 4), layout.N(1, 2), layout.N(1, 2), layout.N(1, data.shape.size() + 1), layout.N(1, 4);
      for (const auto one : data.shape)
        layout.N(4, one);
      const Bytes packed = Packed(Numbers(data.values, size), size);
      layout.N(4, size), layout.N(1, 1), layout.N(8, packed.size()), layout.N(4, 0), layout.N(8, Put(packed));
      filters = Filters(size);
    }
    else if (number % 3 == 1)
    {
      // one row of the last side in each chunk
      layout.N(1, 4), layout.N(1, 2), layout.N(1, 0), layout.N(1, data.shape.size() + 1), layout.N(1, 4);
      for (size_t i = 0; i < data.shape.size(); ++i)
        layout.N(4, i + 1 < data.shape.size() ? 1 : data.shape[i]);
      layout.N(4, size), layout.N(1, 2), layout.N(8, Put(Numbers(data.values, size)));
    }
    else
    {
      const Bytes inside = Numbers(data.values, size);
      layout.N(1, 4), layout.N(1, 0), layout.N(2, inside.size()), layout += inside;
    }
    messages.push_back({0x08, layout});
    if (!filters.empty())
      messages.push_back({0x0b, filters});
    for (auto& one : Attributes(data.texts, m_way == Way::DENSE && number % 2 == 1))
      messages.push_back(one);
    return Header(messages);
  }

  Bytes Filters(size_t size) const
  {
    Bytes data;
    if (m_way == Way::DENSE)
    {
      data.N(1, 2), data.N(1, 2);
      data.N(2, 2), data.N(2, 1), data.N(2, 1), data.N(4, size);
      data.N(2, 1), data.N(2, 1), data.N(2, 1), data.N(4, 6);
      return data;
    }
    data.N(1, 1), data.N(1, 2), data.N(6, 0);
    data.N(2, 2), data.N(2, 8), data.N(2, 1), data.N(2, 1), data += std::string("shuffle\0", 8), data.N(4, size), data.N(4, 0);
    data.N(2, 1), data.N(2, 8), data.N(2, 1), data.N(2, 1), data += std::string("deflate\0", 8), data.N(4, 6), data.N(4, 0);
    return data;
  }

  uint64_t Tree(const Data& data, const std::vector<uint64_t>& chunk, size_t size)
  {
    const size_t rank = chunk.size();
    std::vector<uint64_t> first(rank);
    Bytes entries;
    size_t count = 0;
    uint64_t inChunk = 1;
    for (const auto one : chunk)
      inChunk *= one;
    const auto key = [&](size_t bytes, const std::vector<uint64_t>& at)
    {
      entries.N(4, bytes), entries.N(4, 0);
      for (const auto one : at)
        entries.N(8, one);
      entries.N(8, 0);
    };
    while (first[0] < data.shape[0])
    {
      std::vector<double> values(inChunk);
      for (uint64_t i = 0; i < inChunk; ++i)
      {
        uint64_t rest = i, at = 0, side = 1;
        bool inside = true;
        for (size_t n = rank; n-- > 0;)
        {
          const uint64_t place = first[n] + rest % chunk[n];
          rest /= chunk[n];
          inside &= place < data.shape[n];
          at += place * side;
          side *= data.shape[n];
        }
        if (inside)
          values[i] = data.values[at];
      }
      const Bytes packed = Packed(Numbers(values, size), size);
      key(packed.size(), first);
      entries.N(8, Put(packed));
      ++count;
      for (size_t n = rank; n-- > 0;)
      {
        first[n] += chunk[n];
        if (first[n] < data.shape[n] || n == 0)
          break;
        first[n] = 0;
      }
    }
    key(0, first);
    Bytes node;
    node += "TREE";
    node.N(1, 1), node.N(1, 0), node.N(2, count), node.N(8, NOWHERE), node.N(8, NOWHERE);
    node += entries;
    return Put(node);
  }

  uint64_t Root(const Texts& texts, const std::vector<std::pair<std::string, uint64_t>>& links)
  {
    auto messages = Attributes(texts, m_way == Way::DENSE);
    if (m_way == Way::OLD)
    {
      Bytes names, table, tree, heap, both;
      names.N(8, 0);
      table += "SNOD";
      table.N(1, 1), table.N(1, 0), table.N(2, links.size());
      std::map<std::string, uint64_t> sorted(links.begin(), links.end());
      uint64_t last = 0;
      for (const auto& [name, at] : sorted)
      {
        last = names.size();
        table.N(8, names.size()), table.N(8, at), table.N(24, 0);
        names += name, names.N(1, 0), names.Pad(8);
      }
      const uint64_t child = Put(table);
      tree += "TREE";
      tree.N(1, 0), tree.N(1, 0), tree.N(2, 1), tree.N(8, NOWHERE), tree.N(8, NOWHERE);
      tree.N(8, 0), tree.N(8, child), tree.N(8, last);
      tree.resize(24 + 33 * 8 + 32 * 8);
      heap += "HEAP";
      heap.N(4, 0), heap.N(8, names.size()), heap.N(8, NOWHERE), heap.N(8, Put(names));
      const uint64_t top = Put(tree);
      both.N(8, top), both.N(8, Put(heap));
      messages.push_back({0x11, both});
      return Header(messages);
    }
    std::vector<Bytes> all;
    for (const auto& [name, at] : links)
    {
      Bytes link;
      // (one with the order it was made in and its kind of letters, as netCDF writes them)
      link.N(1, 1), link.N(1, 0x14), link.N(8, all.size()), link.N(1, 0), link.N(1, name.size()), link += name, link.N(8, at);
      all.push_back(link);
    }
    if (m_way == Way::DENSE)
    {
      const auto [heap, tree] = Heap(all, 5);
      Bytes info;
      info.N(1, 0), info.N(1, 0), info.N(8, heap), info.N(8, tree);
      messages.push_back({0x02, info});
    }
    else
      for (auto& one : all)
        messages.push_back({0x06, one});
    return Header(messages);
  }

  const Way m_way;
  Bytes m_file;
};
} // namespace writer
