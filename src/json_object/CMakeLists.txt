add_library(json_object EXCLUDE_FROM_ALL
    json_object.cc
    json_writer.cc
)

target_include_directories(json_object
PUBLIC
    include
)

target_link_libraries(json_object
PRIVATE
    cjson
)
