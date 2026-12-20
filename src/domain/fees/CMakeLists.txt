# Phạm Phương Vy
add_library(vy_fees OBJECT
    Money.cpp
    DemDetTier.cpp
    Tariff.cpp
    FreightFeeCalculator.cpp
    DemDetFeeCalculator.cpp
    TariffQueryService.cpp
)
add_library(logistics_domain_fees ALIAS vy_fees)
target_include_directories(vy_fees PUBLIC
    "${CMAKE_CURRENT_LIST_DIR}/../../../include"
)
target_compile_features(vy_fees PUBLIC cxx_std_17)
set_target_properties(vy_fees PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(vy_fees PRIVATE /W4 /utf-8)
else()
    target_compile_options(vy_fees PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(ENABLE_SANITIZERS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT MSVC)
    target_compile_options(vy_fees PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(vy_fees INTERFACE -fsanitize=address,undefined)
endif()
