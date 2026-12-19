# Kiểm thử đơn vị cho phân hệ Booking (phân hệ Nguyễn Anh Phúc).
function(logistics_add_booking_unit_test target_name source_file)
    add_executable(${target_name} ${source_file})
    target_link_libraries(${target_name} PRIVATE logistics_domain_booking)
    target_include_directories(${target_name} PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/../../../../include
        ${CMAKE_CURRENT_LIST_DIR}/../../../include
    )
    target_compile_features(${target_name} PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W4 /utf-8)
    else()
        target_compile_options(${target_name} PRIVATE -Wall -Wextra)
    endif()
    add_test(NAME ${target_name} COMMAND ${target_name})
endfunction()

logistics_add_booking_unit_test(booking_status_enums_test StatusEnumsTest.cpp)
logistics_add_booking_unit_test(cargo_item_test CargoItemTest.cpp)
logistics_add_booking_unit_test(booking_test BookingTest.cpp)
logistics_add_booking_unit_test(surcharge_record_test SurchargeRecordTest.cpp)
logistics_add_booking_unit_test(shipment_test ShipmentTest.cpp)
