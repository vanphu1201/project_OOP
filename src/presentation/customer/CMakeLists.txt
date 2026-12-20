# Module giao diện console phân hệ Customer (Nguyễn Anh Phúc).
add_library(logistics_presentation_customer STATIC
    CustomerMenu.cpp
)

target_link_libraries(logistics_presentation_customer PUBLIC
    logistics_domain_customer
)

target_include_directories(logistics_presentation_customer PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}/../../../include
)

target_compile_features(logistics_presentation_customer PUBLIC cxx_std_17)

if(MSVC)
    target_compile_options(logistics_presentation_customer PRIVATE /W4 /utf-8)
else()
    target_compile_options(logistics_presentation_customer PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(logistics_presentation_customer PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(logistics_presentation_customer PUBLIC -fsanitize=address,undefined)
    endif()
endif()
