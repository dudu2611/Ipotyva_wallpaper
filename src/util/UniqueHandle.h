// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// RAII wrappers for raw Win32 handles. Header-only, no exceptions, no allocations.
#pragma once

#include <windows.h>

#include <utility>

namespace ipotyva::util
{

// Traits contract:
//   using Type = <handle type>;
//   static Type Invalid() noexcept;
//   static void Close(Type) noexcept;
template <typename Traits>
class UniqueResource
{
public:
    using Type = typename Traits::Type;

    UniqueResource() noexcept = default;
    explicit UniqueResource(Type value) noexcept : value_(value) {}
    ~UniqueResource() { Reset(); }

    UniqueResource(const UniqueResource&) = delete;
    UniqueResource& operator=(const UniqueResource&) = delete;

    UniqueResource(UniqueResource&& other) noexcept : value_(other.Release()) {}
    UniqueResource& operator=(UniqueResource&& other) noexcept
    {
        if (this != &other)
        {
            Reset(other.Release());
        }
        return *this;
    }

    [[nodiscard]] Type Get() const noexcept { return value_; }
    [[nodiscard]] bool IsValid() const noexcept { return value_ != Traits::Invalid(); }
    explicit operator bool() const noexcept { return IsValid(); }

    [[nodiscard]] Type Release() noexcept { return std::exchange(value_, Traits::Invalid()); }

    void Reset(Type value = Traits::Invalid()) noexcept
    {
        const Type old = std::exchange(value_, value);
        if (old != Traits::Invalid())
        {
            Traits::Close(old);
        }
    }

private:
    Type value_ = Traits::Invalid();
};

struct KernelHandleTraits
{
    using Type = HANDLE;
    static Type Invalid() noexcept { return nullptr; }
    static void Close(Type h) noexcept { ::CloseHandle(h); }
};

// For APIs that return INVALID_HANDLE_VALUE on failure (CreateFileW, ...).
struct FileHandleTraits
{
    using Type = HANDLE;
    static Type Invalid() noexcept { return INVALID_HANDLE_VALUE; }
    static void Close(Type h) noexcept { ::CloseHandle(h); }
};

struct WindowTraits
{
    using Type = HWND;
    static Type Invalid() noexcept { return nullptr; }
    static void Close(Type h) noexcept { ::DestroyWindow(h); }
};

using UniqueHandle = UniqueResource<KernelHandleTraits>;
using UniqueFile = UniqueResource<FileHandleTraits>;
using UniqueWindow = UniqueResource<WindowTraits>;

} // namespace ipotyva::util
