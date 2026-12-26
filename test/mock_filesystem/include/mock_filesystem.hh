#pragma once

#include "filesystem.hh"

#include <string_view>

// The Filesystem implementation for unit tests keeps the files in memory, shared by all
// Filesystem instances. Use these to setup files for the code under test.
namespace mock_filesystem
{

void SetFile(std::string_view path, std::string_view contents);

// The size of all files together, e.g., to test a full filesystem. Writing more fails
void SetCapacity(uint64_t bytes);

// Remove all files and restore the capacity, call between tests
void Clear();

} // namespace mock_filesystem
