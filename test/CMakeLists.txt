include(FetchContent)

FetchContent_Declare(
  doctest
  GIT_REPOSITORY https://github.com/doctest/doctest.git
  GIT_TAG        v2.5.3
)
FetchContent_Declare(
  trompeloeil
  GIT_REPOSITORY https://github.com/rollbear/trompeloeil.git
  GIT_TAG        v49
)
FetchContent_MakeAvailable(doctest trompeloeil)


add_subdirectory(../ libmaelir)
add_subdirectory(mock_filesystem)
add_subdirectory(mock_https_client)
add_subdirectory(unittest_messages)

add_library(os_implementation_unittest EXCLUDE_FROM_ALL
  os/mutex_unittest.cc
  os/os_implementation.cc
  os/shared_ptr_unittest.cc
)

# See https://github.com/rollbear/trompeloeil/issues/342
target_compile_options(trompeloeil
INTERFACE
    $<$<CXX_COMPILER_ID:Clang,AppleClang>:-Wno-deprecated-this-capture>
    $<$<CXX_COMPILER_ID:GNU>:-Wno-deprecated>
)

target_link_libraries(os_implementation_unittest
PUBLIC
  trompeloeil::trompeloeil
  libmaelir_interface
)

target_include_directories(os_implementation_unittest
PUBLIC
    include
)

add_library(os_unittest EXCLUDE_FROM_ALL
    os/semaphore_unittest.cc
    # Maybe move to it's own library...
    mock_time.cc
)

target_link_libraries(os_unittest
    base_thread
    job_pool_thread
    os
    os_implementation_unittest
    doctest::doctest
    trompeloeil::trompeloeil
)

target_include_directories(os_unittest
PUBLIC
    .
    include
)

add_library(os_implementation ALIAS os_implementation_unittest)
