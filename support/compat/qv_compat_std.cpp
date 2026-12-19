#include "qv_compat_weak.h"
// qv_compat_std.cpp —— MSVC 14.4x 才引入的「向量化算法」辅助函数
//
// 14.5x 的 STL 头文件会把 std::string::find / std::search / std::mismatch 等
// 下沉到这些 extern "C" 函数（实现在 libcpmt.lib 里）。老链接器目录里的
// libcpmt 是 14.16/14.27/14.37 的，没有这些符号；VC6 的 CRT 更是没有。
// 这里用普通循环实现一遍，语义等价，只是没有 SIMD 那么快。
//
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <cstdint>
#include <cstddef>
#include <cstring>

namespace
{
template <typename T>
const void* qv_find(const void* first, const void* last, T value) noexcept
{
  T const* p = static_cast<T const*>(first);
  T const* const e = static_cast<T const*>(last);
  for (; p != e; ++p)
  {
    if (*p == value)
    {
      return p;
    }
  }
  return e;
}

template <typename T>
size_t qv_find_pos(const void* first, const void* last, T value) noexcept
{
  T const* p = static_cast<T const*>(first);
  T const* const e = static_cast<T const*>(last);
  for (; p != e; ++p)
  {
    if (*p == value)
    {
      return static_cast<size_t>(p - static_cast<T const*>(first));
    }
  }
  return static_cast<size_t>(e - static_cast<T const*>(first));
}

template <typename T>
const void* qv_search(const void* first1, const void* last1, const void* first2, size_t count2) noexcept
{
  T const* const b = static_cast<T const*>(first1);
  T const* const e = static_cast<T const*>(last1);
  T const* const n = static_cast<T const*>(first2);
  if (count2 == 0)
  {
    return b;
  }
  if (static_cast<size_t>(e - b) < count2)
  {
    return e;
  }
  for (T const* p = b; p + count2 <= e; ++p)
  {
    size_t i = 0;
    for (; i < count2; ++i)
    {
      if (p[i] != n[i])
      {
        break;
      }
    }
    if (i == count2)
    {
      return p;
    }
  }
  return e;
}

template <typename T>
const void* qv_find_end(const void* first1, const void* last1, const void* first2, size_t count2) noexcept
{
  T const* const b = static_cast<T const*>(first1);
  T const* const e = static_cast<T const*>(last1);
  T const* const n = static_cast<T const*>(first2);
  size_t const len = static_cast<size_t>(e - b);
  if (count2 == 0 || len < count2)
  {
    return e;
  }
  for (size_t start = len - count2 + 1; start-- > 0;)
  {
    size_t i = 0;
    for (; i < count2; ++i)
    {
      if (b[start + i] != n[i])
      {
        break;
      }
    }
    if (i == count2)
    {
      return b + start;
    }
  }
  return e;
}

template <typename T>
size_t qv_mismatch(const void* first1, const void* first2, size_t count) noexcept
{
  T const* a = static_cast<T const*>(first1);
  T const* b = static_cast<T const*>(first2);
  for (size_t i = 0; i < count; ++i)
  {
    if (a[i] != b[i])
    {
      return i;
    }
  }
  return count;
}

template <typename T>
size_t qv_find_first_of_pos(const void* first1, const void* last1, const void* first2, size_t count2) noexcept
{
  T const* const b = static_cast<T const*>(first1);
  T const* const e = static_cast<T const*>(last1);
  T const* const n = static_cast<T const*>(first2);
  for (T const* p = b; p != e; ++p)
  {
    for (size_t i = 0; i < count2; ++i)
    {
      if (*p == n[i])
      {
        return static_cast<size_t>(p - b);
      }
    }
  }
  return static_cast<size_t>(e - b);
}

template <typename T>
size_t qv_find_last_not_of_pos(const void* first1, const void* last1, const void* first2, size_t count2) noexcept
{
  T const* const b = static_cast<T const*>(first1);
  T const* const e = static_cast<T const*>(last1);
  T const* const n = static_cast<T const*>(first2);
  size_t const len = static_cast<size_t>(e - b);
  for (size_t idx = len; idx-- > 0;)
  {
    bool found = false;
    for (size_t i = 0; i < count2; ++i)
    {
      if (b[idx] == n[i])
      {
        found = true;
        break;
      }
    }
    if (!found)
    {
      return idx;
    }
  }
  return len;
}

template <typename T>
size_t qv_count(const void* first, const void* last, T value) noexcept
{
  T const* p = static_cast<T const*>(first);
  T const* const e = static_cast<T const*>(last);
  size_t n = 0;
  for (; p != e; ++p)
  {
    if (*p == value)
    {
      ++n;
    }
  }
  return n;
}

template <typename T>
const void* qv_adjacent_find(const void* first, const void* last) noexcept
{
  T const* p = static_cast<T const*>(first);
  T const* const e = static_cast<T const*>(last);
  if (p == e)
  {
    return e;
  }
  for (; p + 1 != e; ++p)
  {
    if (*p == *(p + 1))
    {
      return p;
    }
  }
  return e;
}

template <typename T>
bool qv_equal(const void* first1, const void* last1, const void* first2) noexcept
{
  T const* a = static_cast<T const*>(first1);
  T const* const e = static_cast<T const*>(last1);
  T const* b = static_cast<T const*>(first2);
  for (; a != e; ++a, ++b)
  {
    if (*a != *b)
    {
      return false;
    }
  }
  return true;
}

template <typename T>
void qv_reverse(void* first, void* last) noexcept
{
  T* p = static_cast<T*>(first);
  T* q = static_cast<T*>(last);
  while (p < q)
  {
    --q;
    T tmp = *p;
    *p = *q;
    *q = tmp;
    ++p;
  }
}

template <typename T>
void qv_rotate(void* first, void* mid, void* last) noexcept
{
  T* const b = static_cast<T*>(first);
  T* const m = static_cast<T*>(mid);
  T* const e = static_cast<T*>(last);
  if (b == m || m == e)
  {
    return;
  }
  size_t const n = static_cast<size_t>(e - b);
  size_t const shift = static_cast<size_t>(m - b);
  // 简单实现：用一个元素大小的临时变量做循环移动
  T* tmp = static_cast<T*>(::malloc(sizeof(T) * shift));
  if (tmp == nullptr)
  {
    return;
  }
  ::memcpy(tmp, b, sizeof(T) * shift);
  ::memmove(b, m, sizeof(T) * (n - shift));
  ::memcpy(b + (n - shift), tmp, sizeof(T) * shift);
  ::free(tmp);
}
} // namespace

#define QV_DEFINE_N(N, T)                                                                                            \
  extern "C" {                                                                                                       \
  const void* __stdcall __std_find_trivial_##N(const void* first, const void* last, T value) noexcept                \
  {                                                                                                                  \
    return qv_find<T>(first, last, value);                                                                            \
  }                                                                                                                   \
  const void* __stdcall __std_search_##N(const void* f1, const void* l1, const void* f2, size_t c2) noexcept          \
  {                                                                                                                  \
    return qv_search<T>(f1, l1, f2, c2);                                                                              \
  }                                                                                                                   \
  const void* __stdcall __std_find_end_##N(const void* f1, const void* l1, const void* f2, size_t c2) noexcept        \
  {                                                                                                                  \
    return qv_find_end<T>(f1, l1, f2, c2);                                                                            \
  }                                                                                                                   \
  size_t __stdcall __std_mismatch_##N(const void* f1, const void* f2, size_t count) noexcept                          \
  {                                                                                                                  \
    return qv_mismatch<T>(f1, f2, count);                                                                             \
  }                                                                                                                   \
  size_t __stdcall __std_find_first_of_trivial_pos_##N(const void* f1, const void* l1, const void* f2,                \
                                                       size_t c2) noexcept                                           \
  {                                                                                                                  \
    return qv_find_first_of_pos<T>(f1, l1, f2, c2);                                                                   \
  }                                                                                                                   \
  size_t __stdcall __std_find_last_not_of_trivial_pos_##N(const void* f1, const void* l1, const void* f2,             \
                                                          size_t c2) noexcept                                        \
  {                                                                                                                  \
    return qv_find_last_not_of_pos<T>(f1, l1, f2, c2);                                                                \
  }                                                                                                                   \
  size_t __stdcall __std_count_trivial_##N(const void* first, const void* last, T value) noexcept                     \
  {                                                                                                                  \
    return qv_count<T>(first, last, value);                                                                           \
  }                                                                                                                   \
  const void* __stdcall __std_adjacent_find_##N(const void* first, const void* last) noexcept                         \
  {                                                                                                                  \
    return qv_adjacent_find<T>(first, last);                                                                           \
  }                                                                                                                   \
  bool __stdcall __std_equal_##N(const void* f1, const void* l1, const void* f2) noexcept                            \
  {                                                                                                                  \
    return qv_equal<T>(f1, l1, f2);                                                                                   \
  }                                                                                                                   \
  void __stdcall __std_reverse_trivially_swappable_##N(void* first, void* last) noexcept                             \
  {                                                                                                                  \
    qv_reverse<T>(first, last);                                                                                       \
  }                                                                                                                  \
  }

QV_DEFINE_N(1, uint8_t)
QV_DEFINE_N(2, uint16_t)
QV_DEFINE_N(4, uint32_t)
QV_DEFINE_N(8, uint64_t)

extern "C" void __stdcall __std_rotate(void* first, void* mid, void* last) noexcept
{
  // 字节级三段反转 = 精确的字节轮转；因为 mid-first 一定是元素大小的整数倍，
  // 所以结果与「按元素轮转」完全一致，且每个元素的内部字节顺序不变。
  unsigned char* const b = static_cast<unsigned char*>(first);
  unsigned char* const m = static_cast<unsigned char*>(mid);
  unsigned char* const e = static_cast<unsigned char*>(last);
  if (b == m || m == e)
  {
    return;
  }
  unsigned char* p = b;
  unsigned char* q = m - 1;
  while (p < q)
  {
    unsigned char const t = *p;
    *p++ = *q;
    *q-- = t;
  }
  p = m;
  q = e - 1;
  while (p < q)
  {
    unsigned char const t = *p;
    *p++ = *q;
    *q-- = t;
  }
  p = b;
  q = e - 1;
  while (p < q)
  {
    unsigned char const t = *p;
    *p++ = *q;
    *q-- = t;
  }
}

