# Kiểm thử đơn vị cho phân hệ Customer (phân hệ Nguyễn Anh Phúc).
function(logistics_add_customer_unit_test target_name source_file)
    add_executable(${target_name} ${source_file})
    target_link_libraries(${target_name} PRIVATE logistics_domain_customer)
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

function(logistics_add_customer_service_test target_name source_file)
    add_executable(${target_name}
        ${source_file}
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/audit/AuditLog.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/audit/AuditLogEntry.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/documents/AdjustmentNote.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/documents/DebitNote.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/transport/Container.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../src/fakes/FakeAuditLogger.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../src/fakes/FakeClock.cpp
    )
    target_link_libraries(${target_name} PRIVATE logistics_domain_customer)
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

function(logistics_add_customer_codec_test target_name source_file)
    add_executable(${target_name} ${source_file})
    target_link_libraries(${target_name} PRIVATE
        logistics_codecs_booking_customer
        logistics_domain_customer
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

logistics_add_customer_unit_test(string_utils_test StringUtilsTest.cpp)
logistics_add_customer_unit_test(customer_test CustomerTest.cpp)
logistics_add_customer_unit_test(customer_operation_status_test CustomerOperationStatusTest.cpp)
logistics_add_customer_unit_test(customer_operation_test CustomerOperationTest.cpp)
logistics_add_customer_unit_test(customer_operation_view_test CustomerOperationViewTest.cpp)
logistics_add_customer_unit_test(customer_operation_query_result_test CustomerOperationQueryResultTest.cpp)

logistics_add_customer_service_test(customer_profile_service_test CustomerProfileServiceTest.cpp)
logistics_add_customer_service_test(customer_operation_service_test CustomerOperationServiceTest.cpp)
logistics_add_customer_service_test(customer_operation_query_service_test CustomerOperationQueryServiceTest.cpp)

function(logistics_add_customer_menu_test target_name source_file)
    add_executable(${target_name}
        ${source_file}
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/audit/AuditLog.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/audit/AuditLogEntry.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/documents/AdjustmentNote.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/documents/DebitNote.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/transport/Container.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../src/fakes/FakeAuditLogger.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../../../src/fakes/FakeClock.cpp
    )
    if(TARGET logistics_presentation_customer)
        target_link_libraries(${target_name} PRIVATE logistics_presentation_customer)
    else()
        target_sources(${target_name} PRIVATE
            ${CMAKE_CURRENT_LIST_DIR}/../../../../src/presentation/customer/CustomerMenu.cpp
        )
        target_link_libraries(${target_name} PRIVATE logistics_domain_customer)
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

logistics_add_customer_codec_test(customer_codec_test CustomerCodecTest.cpp)
logistics_add_customer_codec_test(customer_operation_codec_test CustomerOperationCodecTest.cpp)
logistics_add_customer_menu_test(customer_menu_test CustomerMenuTest.cpp)
