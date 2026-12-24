#pragma once

// An unordered_map with the places found last in front of it, by some of the key's bits: the map alone divides at every look, which some
// processors do by a program. A value stays where it is until it is taken out, as the map's do.

#include <array>
#include <cstddef>
#include <unordered_map>

namespace t4r {

template <class K, class V, unsigned kBits> class NearMap { // 1 << kBits places

  public:
    V& operator[](K key) {
        Seen& s = front_[unsigned(key) * 0x9E3779B1u >> (32 - kBits)];
        if (!s.at || s.key != key)
            s = {key, &all_[key]};
        return *s.at;
    }
    size_t size() const { return all_.size(); }
    template <class F> void erase_if(F gone) { // gone(value)
        if (std::erase_if(all_, [&](const auto& e) { return gone(e.second); }))
            front_.fill({});
    }
    void clear() { all_.clear(), front_.fill({}); }

  private:
    struct Seen {
        K key{};
        V* at = nullptr;
    };
    std::array<Seen, size_t(1) << kBits> front_{};
    std::unordered_map<K, V> all_;
};

} // namespace t4r
