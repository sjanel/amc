// Times operator==, erase_if, merge and erase(first, last) of the amc hash maps, with the steady clock.
// bench <type> <passes>: prints "op type size mode slots ns_per_element checksum" (median of the passes).
// Modes: hot = the same tables again and again; cold = as many tables as needed to exceed the caches, in turn.
#include <algorithm>
#include <amc/hashmap.hpp>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#ifdef __APPLE__
#include <pthread/qos.h>
#endif
using u32 = std::uint32_t;
using u64 = std::uint64_t;

static u64 state = 0x1234567;
static u64 rnd() {
  u64 z = (state += 0x9e3779b97f4a7c15ULL);
  z = (z ^ (z >> 30U)) * 0xbf58476d1ce4e5b9ULL;
  z = (z ^ (z >> 27U)) * 0x94d049bb133111ebULL;
  return z ^ (z >> 31U);
}
static u32 counter = 1;
static u32 mix32(u32 x) {  // bijective: the keys never collide
  x ^= x >> 16U; x *= 0x7feb352dU; x ^= x >> 15U; x *= 0x846ca68bU; x ^= x >> 16U;
  return x;
}
template <class K> K makeKey();
template <> u32 makeKey<u32>() { return mix32(counter++); }
template <> u64 makeKey<u64>() { return rnd(); }
template <> std::string makeKey<std::string>() { return std::to_string(mix32(counter++)) + "-abcdefghijklmnopqrst"; }

static double now() {
  return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
template <class T> static void keep(const T& v) { __asm__ volatile("" : : "r"(&v) : "memory"); }
template <class V> static void shuffle(V& v) {
  for (std::size_t i = v.size(); i > 1; --i) std::swap(v[i - 1], v[static_cast<std::size_t>(rnd() % i)]);
}

template <class M> struct Runner {
  const char* type;
  int passes;

  // prepare(i) is not timed, op(i) is: all the tables are prepared before any is timed, so that "cold" tables left the caches
  template <class Prepare, class Op>
  void measure(const char* name, std::size_t n, const char* mode, std::size_t nbTables, std::size_t slots, double nbElems, Prepare prepare, Op op) {
    std::vector<double> times;
    u64 sum = 0;
    for (int p = 0; p <= passes; ++p) {
      for (std::size_t i = 0; i < nbTables; ++i) prepare(i);
      double t = 0;
      for (std::size_t i = 0; i < nbTables; ++i) {
        const double start = now();
        const u64 r = op(i);
        keep(r);
        t += now() - start;
        sum += r;
      }
      if (p != 0) times.push_back(t / (static_cast<double>(nbTables) * nbElems));
    }
    std::nth_element(times.begin(), times.begin() + static_cast<long>(times.size() / 2), times.end());
    std::printf("%s %s %zu %s %zu %.4f %llu\n", name, type, n, mode, slots, times[times.size() / 2], static_cast<unsigned long long>(sum));
    std::fflush(stdout);
  }
};

template <class M, bool kFlat> static void runAll(const char* type, int passes, std::size_t elemBytes) {
  using K = typename M::key_type;
  using T = typename M::mapped_type;
  Runner<M> r{type, passes};
  auto build = [](const std::vector<K>& keys) {
    std::unique_ptr<M> m(new M);
    for (std::size_t i = 0; i < keys.size(); ++i) m->try_emplace(keys[i], static_cast<T>(i));
    return m;
  };
  // 2^13 to 2^16 groups in the index of the dense maps (at most 9 elements per group)
  const std::vector<std::size_t> sizes = kFlat ? std::vector<std::size_t>{10000, 98304}
                                               : std::vector<std::size_t>{49152, 98304, 140000, 160000, 196608, 280000, 393216};
  for (const std::size_t n : sizes) {
    // about 96 MB of tables: beyond any L2 cache
    const std::size_t nbCold = std::min<std::size_t>(64, std::max<std::size_t>(3, (std::size_t{96} << 20U) / (n * (elemBytes + 6U))));
    std::vector<std::vector<K>> keys(nbCold);
    std::vector<std::unique_ptr<M>> a(nbCold), b(nbCold), w(nbCold), s(nbCold);
    for (std::size_t i = 0; i < nbCold; ++i) {
      for (std::size_t j = 0; j < n; ++j) keys[i].push_back(makeKey<K>());
      a[i] = build(keys[i]);
    }
    const std::size_t slots = a[0]->bucket_count();
    for (const bool cold : {false, true}) {
      const char* mode = cold ? "cold" : "hot";
      const std::size_t nb = cold ? nbCold : 1;
      const auto copyA = [&](std::size_t i) { w[i].reset(); w[i].reset(new M(*a[i])); };
      if (std::getenv("RANGE") != nullptr) {  // erase(first, last): measured on the first machine, off by default
        std::vector<std::pair<typename M::const_iterator, typename M::const_iterator>> middle(nb);
        r.measure("range", n, mode, nb, slots, static_cast<double>(n / 4U * 2U), [&](std::size_t i) {
          copyA(i);
          const auto q = static_cast<std::ptrdiff_t>(n / 4U);
          middle[i].first = std::next(w[i]->cbegin(), q);
          middle[i].second = std::next(middle[i].first, 2 * q);
        }, [&](std::size_t i) { w[i]->erase(middle[i].first, middle[i].second); return static_cast<u64>(w[i]->size()); });
      }
      if (kFlat) continue;
      r.measure("eraseif", n, mode, nb, slots, static_cast<double>(n), copyA, [&](std::size_t i) {
        return static_cast<u64>(erase_if(*w[i], [](const auto& kv) { return ((static_cast<u32>(kv.second) * 2654435761U) >> 31U) != 0U; }));
      });
      // the source: half as many elements, 9 in 10 already in the destination, so that it does not grow
      r.measure("merge", n, mode, nb, slots, static_cast<double>(n / 2U), [&](std::size_t i) {
        copyA(i);
        s[i].reset(new M);
        for (std::size_t j = 0; j < n / 2U; ++j) s[i]->try_emplace(j % 10U == 0 ? makeKey<K>() : keys[i][static_cast<std::size_t>(rnd() % n)], T{});
      }, [&](std::size_t i) { w[i]->merge(*s[i]); return static_cast<u64>(w[i]->size() != 0); });
      for (std::size_t i = 0; i < nbCold; ++i) { w[i].reset(); s[i].reset(); }
      if (!b[0]) for (std::size_t i = 0; i < nbCold; ++i) {  // the same elements, inserted in another order
        std::vector<std::pair<K, T>> kv(a[i]->begin(), a[i]->end());
        shuffle(kv);
        b[i].reset(new M);
        for (const auto& x : kv) b[i]->try_emplace(x.first, x.second);
        if (!(*a[i] == *b[i])) { std::fprintf(stderr, "the maps differ\n"); std::exit(3); }
      }
      r.measure("equal", n, mode, nb, slots, static_cast<double>(n), [](std::size_t) {}, [&](std::size_t i) { return static_cast<u64>(*a[i] == *b[i]); });
    }
  }
}

int main(int argc, char** argv) {
  if (argc != 3) return 2;
#ifdef __APPLE__
  pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);  // the fast cores
#endif
  const std::string t = argv[1];
  const int passes = std::atoi(argv[2]);
  if (t == "u32") runAll<amc::HashMap<u32, u32>, false>("u32", passes, 8);
  else if (t == "u64") runAll<amc::HashMap<u64, u64>, false>("u64", passes, 16);
  else if (t == "string") runAll<amc::HashMap<std::string, u32>, false>("string", passes, 40);
  else if (t == "flat32") runAll<amc::FlatHashMap<u32, u32>, true>("flat32", passes, 8);
  else if (t == "flat64") runAll<amc::FlatHashMap<u64, u64>, true>("flat64", passes, 16);
  else return 2;
}
