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
        if(ENABLE_SANITIZERS)
            target_compile_options(${target_name} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(${target_name} PRIVATE -fsanitize=address,undefined)
        endif()
    endif()
    add_test(NAME ${target_name} COMMAND ${target_name})
endfunction()

function(logistics_add_booking_service_test target_name source_file)
    add_executable(${target_name}
        ${source_file}
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/audit/AuditLog.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/audit/AuditLogEntry.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/documents/AdjustmentNote.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/documents/DebitNote.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/transport/Container.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/transport/ShippingLine.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/transport/ShippingRoute.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/undo/UndoResult.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/undo/UndoService.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/undo/commands/AllocateContainerCommand.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/undo/commands/RecordSurchargeCommand.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../src/fakes/FakeAuditLogger.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../src/fakes/FakeClock.cpp
    )
    if(TARGET logistics_domain_customer)
        target_link_libraries(${target_name} PRIVATE
            logistics_domain_booking
            logistics_domain_customer
        )
    else()
        target_sources(${target_name} PRIVATE
            ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/customer/Customer.cpp
            ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/customer/CustomerOperation.cpp
            ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/customer/CustomerOperationService.cpp
        )
        target_link_libraries(${target_name} PRIVATE logistics_domain_booking)
    endif()
    target_include_directories(${target_name} PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/../../../../include
        ${CMAKE_CURRENT_LIST_DIR}/../../../include
    )
    target_compile_features(${target_name} PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W4 /utf-8)
    else()
        target_compile_options(${target_name} PRIVATE -Wall -Wextra)
        if(ENABLE_SANITIZERS)
            target_compile_options(${target_name} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(${target_name} PRIVATE -fsanitize=address,undefined)
        endif()
    endif()
    add_test(NAME ${target_name} COMMAND ${target_name})
endfunction()

include(${CMAKE_CURRENT_LIST_DIR}/../../../../src/infrastructure/persistence/codecs/BookingCustomerCodecs.cmake)

function(logistics_add_booking_codec_test target_name source_file)
    add_executable(${target_name} ${source_file})
    target_link_libraries(${target_name} PRIVATE
        logistics_codecs_booking_customer
        logistics_domain_booking
    )
    target_include_directories(${target_name} PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/../../../../include
        ${CMAKE_CURRENT_LIST_DIR}/../../../include
    )
    target_compile_features(${target_name} PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W4 /utf-8)
    else()
        target_compile_options(${target_name} PRIVATE -Wall -Wextra)
        if(ENABLE_SANITIZERS)
            target_compile_options(${target_name} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(${target_name} PRIVATE -fsanitize=address,undefined)
        endif()
    endif()
    add_test(NAME ${target_name} COMMAND ${target_name})
endfunction()

logistics_add_booking_unit_test(booking_status_enums_test StatusEnumsTest.cpp)
logistics_add_booking_unit_test(cargo_item_test CargoItemTest.cpp)
logistics_add_booking_unit_test(booking_test BookingTest.cpp)
logistics_add_booking_unit_test(surcharge_record_test SurchargeRecordTest.cpp)
logistics_add_booking_unit_test(shipment_test ShipmentTest.cpp)
logistics_add_booking_service_test(booking_shipment_service_test BookingShipmentServiceTest.cpp)
function(logistics_add_booking_menu_test target_name source_file)
    add_executable(${target_name}
        ${source_file}
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/audit/AuditLog.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/audit/AuditLogEntry.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/documents/AdjustmentNote.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/documents/DebitNote.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/transport/Container.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/transport/ShippingLine.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/transport/ShippingRoute.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/undo/UndoResult.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/undo/UndoService.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/undo/commands/AllocateContainerCommand.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/undo/commands/RecordSurchargeCommand.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../src/fakes/FakeAuditLogger.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../src/fakes/FakeClock.cpp
    )
    if(TARGET logistics_presentation_booking)
        target_link_libraries(${target_name} PRIVATE logistics_presentation_booking)
    else()
        target_sources(${target_name} PRIVATE
            ${CMAKE_CURRENT_LIST_DIR}/../../../../src/presentation/booking/BookingMenu.cpp
        )
        target_link_libraries(${target_name} PRIVATE logistics_domain_booking)
    endif()
    if(TARGET logistics_domain_customer)
        target_link_libraries(${target_name} PRIVATE logistics_domain_customer)
    else()
        target_sources(${target_name} PRIVATE
            ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/customer/Customer.cpp
            ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/customer/CustomerOperation.cpp
            ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/customer/CustomerOperationService.cpp
        )
    endif()
    target_include_directories(${target_name} PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/../../../../include
        ${CMAKE_CURRENT_LIST_DIR}/../../../include
    )
    target_compile_features(${target_name} PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W4 /utf-8)
    else()
        target_compile_options(${target_name} PRIVATE -Wall -Wextra)
        if(ENABLE_SANITIZERS)
            target_compile_options(${target_name} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
            target_link_options(${target_name} PRIVATE -fsanitize=address,undefined)
        endif()
    endif()
    add_test(NAME ${target_name} COMMAND ${target_name})
endfunction()

logistics_add_booking_codec_test(booking_codec_test BookingCodecTest.cpp)
logistics_add_booking_codec_test(shipment_codec_test ShipmentCodecTest.cpp)
logistics_add_booking_menu_test(booking_menu_test BookingMenuTest.cpp)
