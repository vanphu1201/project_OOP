# Phạm Phương Vy
add_library(vy_fee_tests OBJECT
    MoneyTest.cpp
    DemDetTierTest.cpp
    TariffTest.cpp
    TariffCodecTest.cpp
    TariffQueryServiceTest.cpp
    FreightFeeCalculatorTest.cpp
    DemDetFeeCalculatorTest.cpp
)
target_include_directories(vy_fee_tests PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../../../../include"
    "${CMAKE_CURRENT_LIST_DIR}/../../../../tests/include"
)
target_compile_features(vy_fee_tests PUBLIC cxx_std_17)
set_target_properties(vy_fee_tests PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(vy_fee_tests PRIVATE /W4 /utf-8)
else()
    target_compile_options(vy_fee_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(ENABLE_SANITIZERS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT MSVC)
    target_compile_options(vy_fee_tests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(vy_fee_tests INTERFACE -fsanitize=address,undefined)
endif()
