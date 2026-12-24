/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Files that nobody wrote: good ones, changed, cut, mixed and made longer, the same ones for the same number. */
#pragma once

#include <algorithm>
#include <cstdint>
#include <random>
#include <string>
#include <utility>
#include <vector>

class CChanged
{
public:
  CChanged(uint64_t seed, std::vector<std::string> good, std::vector<std::string> words, size_t most)
    : m_random(seed), m_good(std::move(good)), m_words(std::move(words)), m_most(most)
  {
  }

  size_t Below(size_t n) { return n ? static_cast<size_t>(m_random() % n) : 0; }
  const std::string& AnyOf(const std::vector<std::string>& all) { return all[Below(all.size())]; }

  std::string Next()
  {
    std::string out = AnyOf(m_good);
    for (size_t n = 1 + Below(1 + Below(6)); n; --n)
      Change(out);
    if (out.size() > m_most)
      out.resize(m_most);
    return out;
  }

  void Change(std::string& s)
  {
    const size_t at = Below(s.size() + 1);
    const size_t some = Below(std::min<size_t>(s.size() - at, 1 + Below(64)) + 1);
    switch (Below(11))
    {
      case 0: // one byte
        if (at < s.size())
          s[at] = static_cast<char>(m_random());
        break;
      case 1: // less
        s.erase(at, some);
        break;
      case 2: // twice, or many times
        s.insert(at, Times(s.substr(at, some), Below(4) ? 1 : Below(500)));
        break;
      case 3: // cut
        s.resize(at);
        break;
      case 4:
      case 5:
        s.insert(at, AnyOf(m_words));
        break;
      case 6: // a word many times
        s.insert(at, Times(AnyOf(m_words), 1 + Below(300)));
        break;
      case 7: // a longer number
        s.insert(at, std::string(1 + Below(Below(4) ? 20 : 400), static_cast<char>('0' + Below(10))));
        break;
      case 8: // a piece of another one
      {
        const std::string& other = AnyOf(m_good);
        const size_t from = Below(other.size() + 1);
        s.insert(at, other.substr(from, Below(512)));
        break;
      }
      case 9: // a number in the place of another
      {
        static const std::vector<std::string> numbers{"0", "-1", "1", "255", "256", "65535", "65536", "2147483647", "2147483648",
                                                      "4294967295", "99999999999999999999", "1e999", "-1e999", "1e-999", "nan", "inf",
                                                      ".", "-", "0x10", "00000000000000000001"};
        const size_t digits = s.find_first_of("0123456789", at);
        if (digits != s.npos)
          s.replace(digits, std::min(s.find_first_not_of("0123456789.", digits), s.size()) - digits, AnyOf(numbers));
        break;
      }
      default: // lines in another order, or none
        if (const size_t line = s.find('\n', at); line != s.npos)
        {
          const std::string first = s.substr(at, line + 1 - at);
          s.erase(at, first.size());
          if (Below(3))
            s.insert(Below(s.size() + 1), first);
        }
    }
  }

private:
  std::string Times(const std::string& what, size_t n)
  {
    std::string out;
    for (; n && out.size() < m_most; --n)
      out += what;
    return out;
  }

  std::mt19937_64 m_random;
  std::vector<std::string> m_good, m_words;
  size_t m_most;
};
