// The short sort of the calendar and energy cards does what std::stable_sort does (components/smart_display/in_order.h).
#include "components/smart_display/in_order.h"
#include <algorithm>
#include <cassert>
#include <random>
#include <string>
#include <vector>

struct Item {
  int key;
  std::string name;
  bool operator==(const Item &o) const { return key == o.key && name == o.name; }
};

int main() {
  std::mt19937 dice(7);
  const auto before = [](const Item &a, const Item &b) { return a.key < b.key; };
  for (int size = 0; size <= 90; ++size)
    for (int keys : {1, 3, 1000}) {
      std::vector<Item> list;
      for (int i = 0; i < size; ++i) list.push_back({int(dice() % keys), "an event with a name of its own " + std::to_string(i)});
      auto wanted = list;
      std::stable_sort(wanted.begin(), wanted.end(), before);
      in_order(list, before);
      assert(list == wanted);
      in_order(list, before);
      assert(list == wanted);
      std::reverse(list.begin(), list.end());
      wanted = list;
      std::stable_sort(wanted.begin(), wanted.end(), before);
      in_order(list, before);
      assert(list == wanted);
    }
}
