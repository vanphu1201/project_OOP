# Module giao diện console phân hệ Booking (Nguyễn Anh Phúc).
add_library(logistics_presentation_booking STATIC
    BookingMenu.cpp
)

target_link_libraries(logistics_presentation_booking PUBLIC
    logistics_domain_booking
)

target_include_directories(logistics_presentation_booking PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}/../../../include
)

target_compile_features(logistics_presentation_booking PUBLIC cxx_std_17)

if(MSVC)
    target_compile_options(logistics_presentation_booking PRIVATE /W4 /utf-8)
else()
    target_compile_options(logistics_presentation_booking PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(logistics_presentation_booking PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(logistics_presentation_booking PUBLIC -fsanitize=address,undefined)
    endif()
endif()
