# Phạm Phương Vy
add_library(vy_csv OBJECT
    CSVReader.cpp
)
target_include_directories(vy_csv PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../../../include"
)
target_compile_features(vy_csv PUBLIC cxx_std_17)
set_target_properties(vy_csv PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(vy_csv PRIVATE /W4 /utf-8)
else()
    target_compile_options(vy_csv PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(ENABLE_SANITIZERS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT MSVC)
    target_compile_options(vy_csv PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(vy_csv INTERFACE -fsanitize=address,undefined)
endif()
