# Module thư viện miền nghiệp vụ Booking (phân hệ Nguyễn Anh Phúc).
add_library(logistics_domain_booking STATIC
    CargoItem.cpp
    Booking.cpp
    SurchargeRecord.cpp
    Shipment.cpp
    BookingShipmentService.cpp
)

target_include_directories(logistics_domain_booking PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}/../../../include
)

target_compile_features(logistics_domain_booking PUBLIC cxx_std_17)

if(TARGET logistics_domain_fees)
    target_link_libraries(logistics_domain_booking PUBLIC logistics_domain_fees)
elseif(TARGET vy_fees)
    target_link_libraries(logistics_domain_booking PUBLIC vy_fees)
else()
    target_sources(logistics_domain_booking PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/../fees/Money.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../fees/DemDetTier.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../fees/Tariff.cpp
    )
endif()

if(MSVC)
    target_compile_options(logistics_domain_booking PRIVATE /W4 /utf-8)
else()
    target_compile_options(logistics_domain_booking PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(logistics_domain_booking PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(logistics_domain_booking PUBLIC -fsanitize=address,undefined)
    endif()
endif()
