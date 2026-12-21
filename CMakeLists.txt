cmake_minimum_required(VERSION 3.16)
project(LogisticsFCL VERSION 0.1.0 LANGUAGES CXX)

# Chuẩn ngôn ngữ bắt buộc: C++17
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Tùy chọn bật AddressSanitizer và UndefinedBehaviorSanitizer (GCC/Clang)
option(ENABLE_SANITIZERS "Enable ASan and UBSan when supported" OFF)

# Target thực thi chính (Composition Root — đầy đủ 3 tầng Presentation / Domain Core / Infrastructure)
add_executable(logistics_fcl
    src/main.cpp
    # Domain: Audit & Undo (Trần Văn Phú)
    src/domain/audit/AuditLogEntry.cpp
    src/domain/audit/AuditLog.cpp
    src/domain/undo/UndoResult.cpp
    src/domain/undo/UndoService.cpp
    src/domain/undo/commands/RecordSurchargeCommand.cpp
    src/domain/undo/commands/AllocateContainerCommand.cpp
    src/domain/undo/commands/CreateDraftDebitNoteCommand.cpp
    src/domain/undo/commands/CreateAdjustmentCommand.cpp
    # Domain: Booking & Customer (Nguyễn Anh Phúc)
    src/domain/booking/CargoItem.cpp
    src/domain/booking/Booking.cpp
    src/domain/booking/SurchargeRecord.cpp
    src/domain/booking/Shipment.cpp
    src/domain/booking/BookingShipmentService.cpp
    src/domain/customer/Customer.cpp
    src/domain/customer/CustomerOperation.cpp
    src/domain/customer/CustomerOperationView.cpp
    src/domain/customer/CustomerOperationQueryResult.cpp
    src/domain/customer/CustomerProfileService.cpp
    src/domain/customer/CustomerOperationService.cpp
    src/domain/customer/CustomerOperationQueryService.cpp
    # Domain: Transport (Nguyễn Thị Hồng Vân)
    src/domain/transport/Container.cpp
    src/domain/transport/ShippingLine.cpp
    src/domain/transport/ShippingRoute.cpp
    src/domain/transport/ContainerService.cpp
    src/domain/transport/DelaySummaryReport.cpp
    src/domain/transport/ScheduleDelayWarning.cpp
    src/domain/transport/ShipmentScheduleMonitor.cpp
    # Domain: Fees & Import (Phạm Phương Vy)
    src/domain/fees/Money.cpp
    src/domain/fees/DemDetTier.cpp
    src/domain/fees/Tariff.cpp
    src/domain/fees/FreightFeeCalculator.cpp
    src/domain/fees/DemDetFeeCalculator.cpp
    src/domain/fees/TariffQueryService.cpp
    src/domain/import/ImportReport.cpp
    src/domain/import/ImportValidator.cpp
    src/domain/import/ImportService.cpp
    # Domain: Documents (Lâm Thanh Trúc)
    src/domain/documents/AdjustmentNote.cpp
    src/domain/documents/DebitNote.cpp
    src/domain/documents/DemDetAlertService.cpp
    src/domain/documents/DebitNoteService.cpp
    # Infrastructure
    src/infrastructure/clock/SystemClock.cpp
    src/infrastructure/clock/SimulatedClock.cpp
    src/infrastructure/logging/FileAuditLogger.cpp
    src/infrastructure/csv/CSVReader.cpp
    src/infrastructure/persistence/codecs/FileDataRepository.cpp
    src/infrastructure/persistence/codecs/BookingCustomerCodecUtils.cpp
    src/infrastructure/persistence/codecs/CustomerCodec.cpp
    src/infrastructure/persistence/codecs/CustomerOperationCodec.cpp
    src/infrastructure/persistence/codecs/BookingCodec.cpp
    src/infrastructure/persistence/codecs/ShipmentCodec.cpp
    src/infrastructure/persistence/codecs/DebitNoteCodec.cpp
    src/infrastructure/persistence/codecs/TariffCodec.cpp
    src/infrastructure/persistence/codecs/ContainerCodec.cpp       
    src/infrastructure/persistence/codecs/ShippingLineCodec.cpp    
    src/infrastructure/persistence/codecs/ShippingRouteCodec.cpp   
    # Presentation
    src/presentation/undo/UndoAuditMenu.cpp
    src/presentation/booking/BookingMenu.cpp
    src/presentation/customer/CustomerMenu.cpp
    src/presentation/transport/TransportMenu.cpp
    src/presentation/documents/DocumentsMenu.cpp
    src/presentation/fees/TariffMenu.cpp
    src/presentation/import/ImportMenu.cpp
)

target_include_directories(logistics_fcl PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(MSVC)
    target_compile_options(logistics_fcl PRIVATE /W4 /utf-8)
else()
    target_compile_options(logistics_fcl PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(logistics_fcl PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(logistics_fcl PRIVATE -fsanitize=address,undefined)
    endif()
endif()

# Kiểm thử tự động với CTest
include(CTest)
enable_testing()

# Test Bước 1 (Trần Văn Phú): Role và DateTime
add_executable(datetime_role_test
    tests/src/unit/clock/DateTimeRoleTest.cpp
)

target_include_directories(datetime_role_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(MSVC)
    target_compile_options(datetime_role_test PRIVATE /W4 /utf-8)
else()
    target_compile_options(datetime_role_test PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(datetime_role_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(datetime_role_test PRIVATE -fsanitize=address,undefined)
    endif()
endif()

add_test(NAME DateTimeRoleTest COMMAND datetime_role_test)

# Test Bước 2 (Trần Văn Phú): IClock, SystemClock, SimulatedClock, FakeClock
add_executable(clock_test
    tests/src/unit/clock/ClockTest.cpp
    src/infrastructure/clock/SystemClock.cpp
    src/infrastructure/clock/SimulatedClock.cpp
    tests/src/fakes/FakeClock.cpp
)

target_include_directories(clock_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/include
)

if(MSVC)
    target_compile_options(clock_test PRIVATE /W4 /utf-8)
else()
    target_compile_options(clock_test PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(clock_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(clock_test PRIVATE -fsanitize=address,undefined)
    endif()
endif()

add_test(NAME ClockTest COMMAND clock_test)

# Test Bước 3 (Trần Văn Phú): Value Object AuditLogEntry
add_executable(audit_log_entry_test
    tests/src/unit/audit/AuditLogEntryTest.cpp
    src/domain/audit/AuditLogEntry.cpp
)

target_include_directories(audit_log_entry_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(MSVC)
    target_compile_options(audit_log_entry_test PRIVATE /W4 /utf-8)
else()
    target_compile_options(audit_log_entry_test PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(audit_log_entry_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(audit_log_entry_test PRIVATE -fsanitize=address,undefined)
    endif()
endif()

add_test(NAME AuditLogEntryTest COMMAND audit_log_entry_test)

# Test Bước 4 (Trần Văn Phú): IAuditLogger, FileAuditLogger (RAII), FakeAuditLogger
add_executable(audit_logger_test
    tests/src/unit/audit/AuditLoggerTest.cpp
    src/domain/audit/AuditLogEntry.cpp
    src/infrastructure/logging/FileAuditLogger.cpp
    tests/src/fakes/FakeAuditLogger.cpp
)

target_include_directories(audit_logger_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/include
)

if(MSVC)
    target_compile_options(audit_logger_test PRIVATE /W4 /utf-8)
else()
    target_compile_options(audit_logger_test PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(audit_logger_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(audit_logger_test PRIVATE -fsanitize=address,undefined)
    endif()
endif()

add_test(NAME AuditLoggerTest COMMAND audit_logger_test)

# Test Bước 5 (Trần Văn Phú): Service AuditLog (cô lập với FakeClock + FakeAuditLogger)
add_executable(audit_log_test
    tests/src/unit/audit/AuditLogTest.cpp
    src/domain/audit/AuditLog.cpp
    src/domain/audit/AuditLogEntry.cpp
    tests/src/fakes/FakeClock.cpp
    tests/src/fakes/FakeAuditLogger.cpp
)

target_include_directories(audit_log_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/include
)

if(MSVC)
    target_compile_options(audit_log_test PRIVATE /W4 /utf-8)
else()
    target_compile_options(audit_log_test PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(audit_log_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(audit_log_test PRIVATE -fsanitize=address,undefined)
    endif()
endif()

add_test(NAME AuditLogTest COMMAND audit_log_test)

# Test Bước 6 (Trần Văn Phú): UndoResult và IUndoableCommand
add_executable(undo_result_test
    tests/src/unit/undo/UndoResultTest.cpp
    src/domain/undo/UndoResult.cpp
    src/domain/audit/AuditLogEntry.cpp
)

target_include_directories(undo_result_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(MSVC)
    target_compile_options(undo_result_test PRIVATE /W4 /utf-8)
else()
    target_compile_options(undo_result_test PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(undo_result_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(undo_result_test PRIVATE -fsanitize=address,undefined)
    endif()
endif()

add_test(NAME UndoResultTest COMMAND undo_result_test)

# Test Bước 7 (Trần Văn Phú): Hợp đồng IDataRepository và RAII TransactionScope
add_executable(transaction_scope_test
    tests/src/unit/undo/TransactionScopeTest.cpp
)

target_include_directories(transaction_scope_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(MSVC)
    target_compile_options(transaction_scope_test PRIVATE /W4 /utf-8)
else()
    target_compile_options(transaction_scope_test PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(transaction_scope_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(transaction_scope_test PRIVATE -fsanitize=address,undefined)
    endif()
endif()

add_test(NAME TransactionScopeTest COMMAND transaction_scope_test)

# Test Bước 8 (Trần Văn Phú): Service UndoService (cô lập với StubRepo + FakeClock + FakeAuditLogger)
add_executable(undo_service_test
    tests/src/unit/undo/UndoServiceTest.cpp
    src/domain/undo/UndoService.cpp
    src/domain/undo/UndoResult.cpp
    src/domain/audit/AuditLog.cpp
    src/domain/audit/AuditLogEntry.cpp
    tests/src/fakes/FakeClock.cpp
    tests/src/fakes/FakeAuditLogger.cpp
)

target_include_directories(undo_service_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/include
)

if(MSVC)
    target_compile_options(undo_service_test PRIVATE /W4 /utf-8)
else()
    target_compile_options(undo_service_test PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(undo_service_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(undo_service_test PRIVATE -fsanitize=address,undefined)
    endif()
endif()

add_test(NAME UndoServiceTest COMMAND undo_service_test)

# Test Bước 9a (Trần Văn Phú): 2 lệnh hoàn tác của NVDH (RecordSurchargeCommand, AllocateContainerCommand)
add_executable(nvdh_undo_commands_test
    tests/src/unit/undo/NvdhUndoCommandsTest.cpp
    src/domain/undo/commands/RecordSurchargeCommand.cpp
    src/domain/undo/commands/AllocateContainerCommand.cpp
    src/domain/undo/UndoService.cpp
    src/domain/undo/UndoResult.cpp
    src/domain/audit/AuditLog.cpp
    src/domain/audit/AuditLogEntry.cpp
    src/domain/booking/Shipment.cpp
    src/domain/booking/SurchargeRecord.cpp
    src/domain/transport/Container.cpp
    src/domain/documents/DebitNote.cpp
    src/domain/documents/AdjustmentNote.cpp
    src/domain/fees/Money.cpp
    tests/src/fakes/FakeClock.cpp
    tests/src/fakes/FakeAuditLogger.cpp
)

target_include_directories(nvdh_undo_commands_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/include
)

if(MSVC)
    target_compile_options(nvdh_undo_commands_test PRIVATE /W4 /utf-8)
else()
    target_compile_options(nvdh_undo_commands_test PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(nvdh_undo_commands_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(nvdh_undo_commands_test PRIVATE -fsanitize=address,undefined)
    endif()
endif()

add_test(NAME NvdhUndoCommandsTest COMMAND nvdh_undo_commands_test)

# Test Bước 9b (Trần Văn Phú): 2 lệnh hoàn tác của NVCT (CreateDraftDebitNoteCommand, CreateAdjustmentCommand)
add_executable(nvct_undo_commands_test
    tests/src/unit/undo/NvctUndoCommandsTest.cpp
    src/domain/undo/commands/CreateDraftDebitNoteCommand.cpp
    src/domain/undo/commands/CreateAdjustmentCommand.cpp
    src/domain/undo/UndoService.cpp
    src/domain/undo/UndoResult.cpp
    src/domain/audit/AuditLog.cpp
    src/domain/audit/AuditLogEntry.cpp
    src/domain/documents/DebitNote.cpp
    src/domain/documents/AdjustmentNote.cpp
    src/domain/fees/Money.cpp
    tests/src/fakes/FakeClock.cpp
    tests/src/fakes/FakeAuditLogger.cpp
)

target_include_directories(nvct_undo_commands_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/include
)

if(MSVC)
    target_compile_options(nvct_undo_commands_test PRIVATE /W4 /utf-8)
else()
    target_compile_options(nvct_undo_commands_test PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(nvct_undo_commands_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(nvct_undo_commands_test PRIVATE -fsanitize=address,undefined)
    endif()
endif()

add_test(NAME NvctUndoCommandsTest COMMAND nvct_undo_commands_test)

# Test Bước 10a (Trần Văn Phú): Menu Presentation UndoAuditMenu (YCTC5)
add_executable(undo_audit_menu_test
    tests/src/unit/undo/UndoAuditMenuTest.cpp
    src/presentation/undo/UndoAuditMenu.cpp
    src/domain/undo/UndoService.cpp
    src/domain/undo/UndoResult.cpp
    src/domain/audit/AuditLog.cpp
    src/domain/audit/AuditLogEntry.cpp
    src/infrastructure/clock/SimulatedClock.cpp
    src/infrastructure/clock/SystemClock.cpp
    tests/src/fakes/FakeAuditLogger.cpp
)

target_include_directories(undo_audit_menu_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/include
)

if(MSVC)
    target_compile_options(undo_audit_menu_test PRIVATE /W4 /utf-8)
else()
    target_compile_options(undo_audit_menu_test PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(undo_audit_menu_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(undo_audit_menu_test PRIVATE -fsanitize=address,undefined)
    endif()
endif()

add_test(NAME UndoAuditMenuTest COMMAND undo_audit_menu_test)

# Các module đã sẵn sàng của nhóm (booking, customer, documents và codecs tương ứng)
add_subdirectory(src/domain/booking)
add_subdirectory(src/domain/customer)
# Xử lý tham chiếu chéo: BookingShipmentService gọi CustomerOperationService
target_link_libraries(logistics_domain_booking PUBLIC logistics_domain_customer)

add_subdirectory(src/domain/documents)

include(src/infrastructure/persistence/codecs/BookingCustomerCodecs.cmake)
include(src/infrastructure/persistence/codecs/DocumentsCodecs.cmake)

add_subdirectory(src/presentation/booking)
add_subdirectory(src/presentation/customer)
add_subdirectory(src/presentation/documents)

# Nơi đăng ký các module con tiếp theo khi thành viên hoàn thiện code:
# Lưu ý: tests/include/ chỉ dùng cho target kiểm thử (target_include_directories).

# --- Unit Tests: Transport & Repository (Nguyễn Thị Hồng Vân - YCTC3) ---

# 1. ContainerServiceTest
add_executable(container_service_test
    tests/src/unit/transport/ContainerServiceTest.cpp
    src/domain/transport/Container.cpp
    src/domain/transport/ShippingLine.cpp
    src/domain/transport/ShippingRoute.cpp
    src/domain/transport/ContainerService.cpp
    src/domain/booking/Booking.cpp
    src/domain/booking/CargoItem.cpp
    src/domain/booking/Shipment.cpp
    src/domain/booking/SurchargeRecord.cpp
    src/domain/customer/Customer.cpp
    src/domain/customer/CustomerOperation.cpp
    src/domain/documents/DebitNote.cpp
    src/domain/documents/AdjustmentNote.cpp
    src/domain/fees/Money.cpp
    src/domain/fees/DemDetTier.cpp
    src/domain/fees/Tariff.cpp
    src/infrastructure/persistence/codecs/BookingCustomerCodecUtils.cpp
    src/infrastructure/persistence/codecs/CustomerCodec.cpp
    src/infrastructure/persistence/codecs/CustomerOperationCodec.cpp
    src/infrastructure/persistence/codecs/BookingCodec.cpp
    src/infrastructure/persistence/codecs/ShipmentCodec.cpp
    src/infrastructure/persistence/codecs/DebitNoteCodec.cpp
    src/infrastructure/persistence/codecs/TariffCodec.cpp
    src/infrastructure/persistence/codecs/ContainerCodec.cpp
    src/infrastructure/persistence/codecs/ShippingLineCodec.cpp
    src/infrastructure/persistence/codecs/ShippingRouteCodec.cpp
    tests/src/fakes/FakeDataRepository.cpp
    src/domain/audit/AuditLog.cpp
    src/domain/audit/AuditLogEntry.cpp
    src/infrastructure/persistence/codecs/FileDataRepository.cpp
)

target_include_directories(container_service_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/include
)

if(MSVC)
    target_compile_options(container_service_test PRIVATE /W4 /utf-8)
else()
    target_compile_options(container_service_test PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(container_service_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(container_service_test PRIVATE -fsanitize=address,undefined)
    endif()
endif()

add_test(NAME ContainerServiceTest COMMAND container_service_test)

# 2. ShipmentScheduleMonitorTest
add_executable(shipment_schedule_monitor_test
    tests/src/unit/transport/ShipmentScheduleMonitorTest.cpp
    src/domain/transport/DelaySummaryReport.cpp
    src/domain/transport/ScheduleDelayWarning.cpp
    src/domain/transport/ShipmentScheduleMonitor.cpp
    src/domain/booking/Shipment.cpp
    src/domain/booking/SurchargeRecord.cpp
    src/domain/fees/Money.cpp
)

target_include_directories(shipment_schedule_monitor_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/include
)

if(MSVC)
    target_compile_options(shipment_schedule_monitor_test PRIVATE /W4 /utf-8)
else()
    target_compile_options(shipment_schedule_monitor_test PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(shipment_schedule_monitor_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(shipment_schedule_monitor_test PRIVATE -fsanitize=address,undefined)
    endif()
endif()

add_test(NAME ShipmentScheduleMonitorTest COMMAND shipment_schedule_monitor_test)

# 3. TransportCodecTest
add_executable(transport_codec_test
    tests/src/unit/transport/TransportCodecTest.cpp
    src/domain/transport/Container.cpp
    src/domain/transport/ShippingLine.cpp
    src/domain/transport/ShippingRoute.cpp
    src/domain/booking/Booking.cpp
    src/domain/booking/CargoItem.cpp
    src/domain/booking/Shipment.cpp
    src/domain/booking/SurchargeRecord.cpp
    src/domain/customer/Customer.cpp
    src/domain/customer/CustomerOperation.cpp
    src/domain/documents/DebitNote.cpp
    src/domain/documents/AdjustmentNote.cpp
    src/domain/fees/Money.cpp
    src/domain/fees/DemDetTier.cpp
    src/domain/fees/Tariff.cpp
    src/infrastructure/persistence/codecs/FileDataRepository.cpp
    src/infrastructure/persistence/codecs/BookingCustomerCodecUtils.cpp
    src/infrastructure/persistence/codecs/CustomerCodec.cpp
    src/infrastructure/persistence/codecs/CustomerOperationCodec.cpp
    src/infrastructure/persistence/codecs/BookingCodec.cpp
    src/infrastructure/persistence/codecs/ShipmentCodec.cpp
    src/infrastructure/persistence/codecs/DebitNoteCodec.cpp
    src/infrastructure/persistence/codecs/TariffCodec.cpp
    src/infrastructure/persistence/codecs/ContainerCodec.cpp
    src/infrastructure/persistence/codecs/ShippingLineCodec.cpp
    src/infrastructure/persistence/codecs/ShippingRouteCodec.cpp
)

target_include_directories(transport_codec_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/include
)

if(MSVC)
    target_compile_options(transport_codec_test PRIVATE /W4 /utf-8)
else()
    target_compile_options(transport_codec_test PRIVATE -Wall -Wextra)
    if(ENABLE_SANITIZERS)
        target_compile_options(transport_codec_test PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(transport_codec_test PRIVATE -fsanitize=address,undefined)
    endif()
endif()

add_test(NAME TransportCodecTest COMMAND transport_codec_test)
