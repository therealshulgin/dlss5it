#pragma once

#include <string_view>

namespace lens {

enum class AdapterPreference { excluded, fallback, preferred };

// DXGI provides the performance order. Prefer GeForce RTX 40 and newer
// within that order, keeping the first RTX 30 as an experimental fallback.
constexpr AdapterPreference adapterPreference(unsigned vendor, bool software, std::wstring_view name) {
    if (vendor != 0x10de || software) return AdapterPreference::excluded;
    constexpr std::wstring_view nvidia = L"NVIDIA ";
    constexpr std::wstring_view family = L"GeForce RTX ";
    if (name.starts_with(nvidia)) name.remove_prefix(nvidia.size());
    if (!name.starts_with(family)) return AdapterPreference::excluded;
    name.remove_prefix(family.size());
    // Keep the four-digit model separate from suffixes like " Ti SUPER" or " Laptop GPU".
    if (name.size() < 4 || name.substr(0, 4).find_first_not_of(L"0123456789") != std::wstring_view::npos ||
        (name.size() > 4 && name[4] != L' ')) return AdapterPreference::excluded;
    if (name.front() >= L'4') return AdapterPreference::preferred;
    if (name.front() == L'3') return AdapterPreference::fallback;
    return AdapterPreference::excluded;
}

} // namespace lens
