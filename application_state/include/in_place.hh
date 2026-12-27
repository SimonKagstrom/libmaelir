#pragma once

#include "mutex.hh"

namespace AS::storage
{

/// A parameter with "in_place: true": The only instance of the value, used with the mutex locked
template <typename T>
struct in_place
{
    T value;
    os::mutex mutex {};
};

} // namespace AS::storage
