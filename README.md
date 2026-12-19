# Logistics-FCL — Quản lý Lô hàng & Vận tải đường biển (OOPR230279)

Đồ án nhóm học phần **Lập trình Hướng đối tượng (OOPR230279)** — hệ thống quản lý vận chuyển đường biển nguyên container (FCL) cho doanh nghiệp giao nhận vận tải.

## Kiến trúc 3 tầng

Hệ thống tách biệt rõ header (`include/`) và implementation (`src/`), phản chiếu theo tầng và cụm nghiệp vụ:

- **Presentation** (`include/presentation/`, `src/presentation/`): nhận input, hiển thị output, gọi Domain Core; không chứa quy tắc nghiệp vụ.
- **Domain Core** (`include/domain/`, `src/domain/`): chứa Entity, Value Object, Service, invariant và các interface (`IClock`, `IDataRepository`, `IAuditLogger`, `ICsvReader`); không `#include` lớp Infrastructure, không truy cập trực tiếp file hay đồng hồ hệ thống.
- **Infrastructure** (`include/infrastructure/`, `src/infrastructure/`): hiện thực các interface của Domain Core và quản lý tài nguyên (file, log, CSV, clock) theo RAII.
- **Composition Root** (`src/main.cpp`): nơi duy nhất khởi tạo và tiêm phụ thuộc qua constructor.
- **Kiểm thử** (`tests/include/fakes/`, `tests/src/fakes/`, `tests/src/unit/`, `tests/src/integration/`, `tests/fixtures/`): bộ Fake và kiểm thử tự động độc lập với Infrastructure thật.
- **Khác**: `data/` (`seed/`, `demo/`, `runtime/`), `translation/` (phần dịch sang ngôn ngữ thứ hai), `docs/` (`contracts/`, `test-evidence/`, `debug-logs/`, `contribution-logs/`).

> **Lưu ý:** Interface thuần, enum và type alias chỉ đặt file `.h` trong `include/domain/interfaces/` hoặc `include/domain/common/`; không tạo file `.cpp` rỗng (do đó không có `src/domain/common/` và `src/domain/interfaces/`).

## Phân công quyền sở hữu

| Thành viên | Cụm nghiệp vụ | Thư mục / Thành phần phụ trách chính |
| --- | --- | --- |
| **Nguyễn Anh Phúc** | YCTC1 — Booking, Shipment, Customer | `domain/booking/`, `domain/customer/`, `presentation/booking/`, `presentation/customer/`, `tests/src/unit/booking/`, `tests/src/unit/customer/`, codec tương ứng |
| **Nguyễn Thị Hồng Vân** | YCTC3 — Vận tải, Container, cảnh báo lịch | `domain/transport/`, `infrastructure/persistence/`, `tests/{include,src}/fakes/FakeDataRepository.*`, `presentation/transport/`, `tests/src/unit/transport/` |
| **Phạm Phương Vy** | YCTC2 / MC3 — Money, Tariff, Fee, Import | `domain/fees/`, `domain/import/`, `infrastructure/csv/`, `domain/interfaces/ICsvReader.h`, `tests/{include,src}/fakes/FakeCsvReader.*`, `presentation/{fees,import}/`, `tests/src/unit/{fees,import}/` |
| **Lâm Thanh Trúc** | YCTC4 — Debit Note, Adjustment, cảnh báo DEM/DET | `domain/documents/`, `presentation/documents/`, `tests/src/unit/documents/`, codec chứng từ tương ứng |
| **Trần Văn Phú** | YCTC5 — Clock, Audit, Undo, contracts | `domain/{audit,undo,common}/`, `domain/interfaces/{IClock,IDataRepository,IAuditLogger}.h`, `infrastructure/{clock,logging}/`, `tests/{include,src}/fakes/{FakeClock,FakeAuditLogger}.*`, `presentation/undo/`, `src/main.cpp`, `CMakeLists.txt`, `CONTRIBUTING.md`, `.gitignore`, `.gitattributes` |

## Build và kiểm thử

Yêu cầu: **CMake >= 3.16** và trình biên dịch hỗ trợ **C++17** (GCC/Clang/MSVC).

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

Bật sanitizer (GCC/Clang trên nền tảng hỗ trợ):

```bash
cmake -S . -B build -DENABLE_SANITIZERS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

Xem quy trình Git, quy chuẩn code và Definition of Done trong [CONTRIBUTING.md](CONTRIBUTING.md).
