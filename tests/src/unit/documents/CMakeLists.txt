function(logistics_add_documents_header_test target_name source_file)
    add_executable(${target_name} ${source_file})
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

function(logistics_add_documents_unit_test target_name source_file)
    add_executable(${target_name} ${source_file})
    target_link_libraries(${target_name} PRIVATE logistics_domain_documents)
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

logistics_add_documents_header_test(dem_det_status_test DemDetStatusTest.cpp)
logistics_add_documents_header_test(missing_tariff_alert_item_test MissingTariffAlertItemTest.cpp)
logistics_add_documents_header_test(dem_det_alert_item_test DemDetAlertItemTest.cpp)
logistics_add_documents_header_test(dem_det_alert_report_test DemDetAlertReportTest.cpp)

logistics_add_documents_unit_test(adjustment_note_test AdjustmentNoteTest.cpp)
logistics_add_documents_unit_test(debit_note_test DebitNoteTest.cpp)

# Test service YC4 (DemDetAlertService)
add_executable(dem_det_alert_service_test
    DemDetAlertServiceTest.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/documents/DemDetAlertService.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/booking/Booking.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/booking/CargoItem.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/booking/Shipment.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/booking/SurchargeRecord.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/fees/Money.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/fees/DemDetTier.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/fees/Tariff.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../src/fakes/FakeClock.cpp
)
target_include_directories(dem_det_alert_service_test PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/../../../../include
    ${CMAKE_CURRENT_LIST_DIR}/../../../include
)
target_compile_features(dem_det_alert_service_test PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(dem_det_alert_service_test PRIVATE /W4 /utf-8)
else()
    target_compile_options(dem_det_alert_service_test PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(dem_det_alert_service_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(dem_det_alert_service_test PRIVATE -fsanitize=address,undefined)
    endif()
endif()
add_test(NAME dem_det_alert_service_test COMMAND dem_det_alert_service_test)

# Test service DebitNoteService (tích hợp AuditLog + UndoService + FakeFeeCalculator)
add_executable(debit_note_service_test
    DebitNoteServiceTest.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/documents/AdjustmentNote.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/documents/DebitNote.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/documents/DebitNoteService.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/customer/CustomerOperation.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/customer/CustomerOperationService.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/audit/AuditLog.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/audit/AuditLogEntry.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/undo/UndoResult.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/undo/UndoService.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/undo/commands/CreateDraftDebitNoteCommand.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/undo/commands/CreateAdjustmentCommand.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/booking/Booking.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/booking/CargoItem.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/booking/Shipment.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/booking/SurchargeRecord.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/transport/ShippingRoute.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/fees/Money.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/fees/DemDetTier.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/fees/Tariff.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../src/fakes/FakeClock.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../src/fakes/FakeAuditLogger.cpp
)
target_include_directories(debit_note_service_test PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/../../../../include
    ${CMAKE_CURRENT_LIST_DIR}/../../../include
)
target_compile_features(debit_note_service_test PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(debit_note_service_test PRIVATE /W4 /utf-8)
else()
    target_compile_options(debit_note_service_test PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(debit_note_service_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(debit_note_service_test PRIVATE -fsanitize=address,undefined)
    endif()
endif()
add_test(NAME debit_note_service_test COMMAND debit_note_service_test)

# Test tầng Presentation DocumentsMenu (YCTC4 & YC4)
add_executable(documents_menu_test
    DocumentsMenuTest.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/presentation/documents/DocumentsMenu.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/documents/AdjustmentNote.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/documents/DebitNote.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/documents/DebitNoteService.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/customer/CustomerOperation.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/customer/CustomerOperationService.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/documents/DemDetAlertService.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/audit/AuditLog.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/audit/AuditLogEntry.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/undo/UndoResult.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/undo/UndoService.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/undo/commands/CreateDraftDebitNoteCommand.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/undo/commands/CreateAdjustmentCommand.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/booking/Booking.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/booking/CargoItem.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/booking/Shipment.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/booking/SurchargeRecord.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/transport/ShippingRoute.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/fees/Money.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/fees/DemDetTier.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/fees/Tariff.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../src/fakes/FakeClock.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../src/fakes/FakeAuditLogger.cpp
)
target_include_directories(documents_menu_test PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/../../../../include
    ${CMAKE_CURRENT_LIST_DIR}/../../../include
)
target_compile_features(documents_menu_test PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(documents_menu_test PRIVATE /W4 /utf-8)
else()
    target_compile_options(documents_menu_test PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(documents_menu_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(documents_menu_test PRIVATE -fsanitize=address,undefined)
    endif()
endif()
add_test(NAME documents_menu_test COMMAND documents_menu_test)

# Test Codec lưu/đọc DebitNote (DebitNoteCodec)
add_executable(debit_note_codec_test
    DebitNoteCodecTest.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/infrastructure/persistence/codecs/DebitNoteCodec.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/documents/AdjustmentNote.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/documents/DebitNote.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/fees/Money.cpp
)
target_include_directories(debit_note_codec_test PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/../../../../include
    ${CMAKE_CURRENT_LIST_DIR}/../../../include
)
target_compile_features(debit_note_codec_test PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(debit_note_codec_test PRIVATE /W4 /utf-8)
else()
    target_compile_options(debit_note_codec_test PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(debit_note_codec_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(debit_note_codec_test PRIVATE -fsanitize=address,undefined)
    endif()
endif()
add_test(NAME debit_note_codec_test COMMAND debit_note_codec_test)

# Test Lifetime Log bắt buộc cho DebitNote nháp / AdjustmentNote khi phát hành
add_executable(debit_note_lifetime_test
    DebitNoteLifetimeTest.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/documents/AdjustmentNote.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/documents/DebitNote.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../../../src/domain/fees/Money.cpp
)
target_include_directories(debit_note_lifetime_test PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/../../../../include
    ${CMAKE_CURRENT_LIST_DIR}/../../../include
)
target_compile_features(debit_note_lifetime_test PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(debit_note_lifetime_test PRIVATE /W4 /utf-8)
else()
    target_compile_options(debit_note_lifetime_test PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(debit_note_lifetime_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(debit_note_lifetime_test PRIVATE -fsanitize=address,undefined)
    endif()
endif()
add_test(NAME debit_note_lifetime_test COMMAND debit_note_lifetime_test)
