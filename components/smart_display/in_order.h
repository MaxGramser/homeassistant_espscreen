#pragma once
// Puts a short list in order: a day's events, the devices of an energy card. Equal ones keep their places, as with
// std::stable_sort, which brings over 1 KB of code for every list it is used on and asks for memory while it works.
// These lists hold tens of items and mostly arrive in order, so each item only looks back at the ones before it.
// What proves it: tests/test_in_order.cpp.
#include <cstddef>
#include <utility>

template <class List, class Before>
void in_order(List &list, Before before) {
  auto *items = list.data();
  for (size_t i = 1, n = list.size(); i < n; ++i) {
    if (!before(items[i], items[i - 1])) continue;
    auto item = std::move(items[i]);
    size_t k = i;
    do {
      items[k] = std::move(items[k - 1]);
    } while (--k && before(item, items[k - 1]));
    items[k] = std::move(item);
  }
}
