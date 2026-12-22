# Logistics-FCL — Quản lý Lô hàng & Vận tải đường biển (OOPR230279)

Đồ án nhóm học phần **Lập trình Hướng đối tượng (OOPR230279)** — hệ thống quản lý vận chuyển đường biển nguyên container (FCL) cho doanh nghiệp giao nhận vận tải, cài đặt bằng **C++17** theo **kiến trúc 3 tầng**, kèm **phần dịch sang Python 3** (`translation/`), **bộ dữ liệu mẫu** (`data/seed/`), **bộ kiểm thử tự động** (`tests/`) và **giao diện web demo** (`web/`).

---

## 1. Tính năng & Yêu cầu nghiệp vụ

- **MC1 — Đối tượng luôn hợp lệ (Invariant):** Mọi Entity và Value Object xác thực dữ liệu ngay tại constructor/factory, không có setter tùy tiện; thao tác vi phạm bị từ chối an toàn và không làm dở dang trạng thái (`Booking`, `Shipment`, `Customer`, `CustomerOperation`, `Container`, `DebitNote`, `AdjustmentNote`, `Tariff`, `Money`, `DateTime`, `AuditLogEntry`, `UndoResult`).
- **MC2 — Vòng đời, sở hữu tường minh & RAII:** `FileDataRepository` sở hữu độc quyền các Entity qua `std::unique_ptr`; `TransactionScope` tự động `rollback()` khi thoát scope chưa `commit()`; `FileAuditLogger` đóng tệp tự động theo RAII; `UndoService` sở hữu độc quyền các lệnh hoàn tác qua `std::vector<std::unique_ptr<IUndoableCommand>>` (chuyển giao bằng `std::move`).
- **MC3 — Chính sách tính phí mở rộng được:** `IFeeCalculator` (Strategy Pattern) tách biệt các công thức tính phí qua `FreightFeeCalculator` và `DemDetFeeCalculator`.
- **5 cụm yêu cầu tự lựa chọn (`YCTC1–YCTC5`):**
  - **YCTC1 (`NVDH`/`NVCT`):** Quản lý hồ sơ khách hàng, cặp `Booking–Shipment` 1–1, ghi phụ phí theo biểu phí, đồng bộ và tra cứu chỉ đọc `CustomerOperation`.
  - **YCTC2 (`NVDH`):** Nhập dữ liệu hàng loạt từ CSV (`Container`, `Booking`) có bước **Xem trước (Preview)** kiểm tra hợp lệ trước khi xác nhận nhập.
  - **YCTC3 (`NVDH`):** Quản lý hãng tàu, tuyến, vỏ container và giám sát chậm lịch trình chỉ đọc (`ShipmentScheduleMonitor`).
  - **YCTC4 (`NVDH`/`NVCT`):** Quét cảnh báo DEM/DET chỉ đọc (`DemDetAlertService`), lập bản nháp `DebitNote`, thêm phiếu điều chỉnh `AdjustmentNote` và phát hành bất biến (`ISSUED`).
  - **YCTC5 (`NVDH`/`NVCT`):** Đồng hồ thay thế được (`IClock`), nhật ký nghiệp vụ chỉ-bổ-sung (`AuditLog`, bảo toàn chuỗi vai trò sai theo `C-44` / `EC3`) và hoàn tác LIFO theo 2 ngăn xếp độc lập cho đúng 4 lệnh (`RecordSurchargeCommand`, `AllocateContainerCommand`, `CreateDraftDebitNoteCommand`, `CreateAdjustmentCommand`).

---

## 2. Kiến trúc 3 tầng & Cấu trúc thư mục

Hệ thống tách biệt rõ header (`include/`) và implementation (`src/`), đảo chiều phụ thuộc qua các interface đặt tại Domain Core:

```text
project_OOP/
├── include/
│   ├── domain/
│   │   ├── common/          # Role, DateTime, StringUtils
│   │   ├── interfaces/      # IClock, IDataRepository (+ TransactionScope), IAuditLogger, ICsvReader
│   │   ├── audit/           # AuditLogEntry, AffectedObjectChange, AuditLog
│   │   ├── undo/            # UndoResult, IUndoableCommand, UndoService, commands/
│   │   ├── booking/         # Booking, Shipment, CargoItem, SurchargeRecord, BookingShipmentService
│   │   ├── customer/        # Customer, CustomerOperation*, CustomerProfileService
│   │   ├── transport/       # Container, ShippingLine, ShippingRoute, ContainerService, ShipmentScheduleMonitor
│   │   ├── fees/            # Money, DemDetTier, Tariff, IFeeCalculator, Freight/DemDetFeeCalculator, TariffQueryService
│   │   ├── import/          # ImportReport, ImportValidator, ImportService
│   │   └── documents/       # DebitNote, AdjustmentNote, DebitNoteService, DemDetAlertService
│   ├── infrastructure/      # SystemClock, SimulatedClock, FileAuditLogger, CSVReader, FileDataRepository + 9 Codecs
│   └── presentation/        # 7 menu console (Booking, Customer, Transport, Documents, Tariff, Import, UndoAudit)
├── src/                     # Cài đặt tương ứng + Composition Root: src/main.cpp (63 file .cpp)
├── tests/
│   ├── include/fakes/       # FakeClock, FakeAuditLogger, FakeDataRepository, FakeCsvReader
│   ├── src/fakes/           # Hiện thực các Fake in-memory
│   └── src/unit/            # Bộ test tự động theo từng cụm (audit, booking, clock, customer, documents, fees, import, transport, undo)
├── data/
│   ├── seed/                # Bộ dữ liệu mẫu gốc (9 tệp .txt phân tách ký tự '|')
│   ├── demo/                # Dữ liệu cho chế độ Demo (SimulatedClock) + các tệp CSV mẫu
│   └── runtime/             # Dữ liệu cho chế độ Thực thi (SystemClock)
├── translation/             # Bản dịch Python 3 (thuần thư viện chuẩn, 7 file)
├── web/                     # Giao diện web demo nội bộ (server.py + index.html) gọi trực tiếp logistics_fcl.exe
├── docs/                    # Bằng chứng test & ASan/UBSan (docs/test-evidence/)
├── CMakeLists.txt           # Cấu hình build target logistics_fcl (63 file .cpp) và 14 test CTest
└── CONTRIBUTING.md          # Quy trình Git & quy chuẩn code của nhóm
```

> **Lưu ý:** Interface thuần, enum và tiện ích inline chỉ đặt file `.h` trong `include/domain/interfaces/` hoặc `include/domain/common/` (không tạo `.cpp` rỗng).

---

## 3. Phân công quyền sở hữu

| Thành viên | Cụm phụ trách | Thành phần chính |
| --- | --- | --- |
| **Nguyễn Anh Phúc** | **YCTC1** — Booking, Shipment, Customer | `domain/{booking,customer}/`, `presentation/{booking,customer}/`, codec tương ứng, `tests/src/unit/{booking,customer}/` |
| **Nguyễn Thị Hồng Vân** | **YCTC3** — Vận tải, Container, chậm lịch | `domain/transport/`, `infrastructure/persistence/`, `FakeDataRepository`, `presentation/transport/`, `tests/src/unit/transport/` |
| **Phạm Phương Vy** | **YCTC2 / MC3** — Tiền tệ, Biểu phí, Import CSV | `domain/{fees,import}/`, `infrastructure/csv/`, `ICsvReader`, `FakeCsvReader`, `presentation/{fees,import}/`, `tests/src/unit/{fees,import}/` |
| **Lâm Thanh Trúc** | **YCTC4** — Debit Note, Adjustment, DEM/DET | `domain/documents/`, `presentation/documents/`, codec chứng từ, `tests/src/unit/documents/` |
| **Trần Văn Phú** | **YCTC5** — Clock, Audit, Undo, Tích hợp | `domain/{audit,undo,common}/`, `{IClock,IDataRepository,IAuditLogger}.h`, `infrastructure/{clock,logging}/`, `{FakeClock,FakeAuditLogger}`, `presentation/undo/`, `src/main.cpp`, `CMakeLists.txt`, `web/` |

---

## 4. Build, chạy chương trình và chạy test

Yêu cầu: trình biên dịch hỗ trợ **C++17** (GCC/Clang/MSVC); khuyến nghị **CMake >= 3.16**.

> **Quan trọng:** Luôn đứng tại **thư mục gốc `project_OOP`** khi chạy chương trình để tìm đúng đường dẫn `data/seed/`, `data/demo/`, `data/runtime/`.

### Cách 1: Build bằng CMake (khuyến nghị)

**Bước 1 — Build:**

```bash
cmake -S . -B build
cmake --build build
```

**Bước 2 — Chạy chương trình:**

- **Linux / macOS / WSL:**
  ```bash
  ./build/logistics_fcl
  ```
- **Windows (PowerShell/CMD với MinGW hoặc Ninja):**
  ```powershell
  .\build\logistics_fcl.exe
  ```
- **Windows (Visual Studio / MSVC multi-config):**
  ```powershell
  .\build\Debug\logistics_fcl.exe
  ```

**Bước 3 — Chạy bộ test tự động:**

```bash
ctest --test-dir build --output-on-failure
```

**Chạy kèm AddressSanitizer + UndefinedBehaviorSanitizer (GCC/Clang trên Linux/WSL):**

```bash
cmake -S . -B build-asan -DENABLE_SANITIZERS=ON
cmake --build build-asan
ctest --test-dir build-asan --output-on-failure
```

### Cách 2: Build trực tiếp bằng `g++` trên Windows (tạo 1 file `.exe` độc lập `-static`)

Dùng khi máy chưa cài CMake (hoặc muốn xuất 1 file `.exe` mang sang máy Windows khác không cần kèm DLL MinGW):

**Bước 1 — Build (PowerShell tại thư mục gốc `project_OOP`):**

```powershell
$srcs = @()
$inTarget = $false
foreach ($line in Get-Content CMakeLists.txt) {
    if ($line -match 'add_executable\(logistics_fcl') { $inTarget = $true; continue }
    if ($inTarget) {
        if ($line -match '^\s*\)') { break }
        $item = ($line -replace '#.*', '').Trim()
        if ($item -like '*.cpp') { $srcs += $item }
    }
}
New-Item -ItemType Directory -Path web\build -Force | Out-Null
g++ -std=c++17 -O2 -Wall -Wextra -static -Iinclude @srcs -o web/build/logistics_fcl.exe
```

**Bước 2 — Chạy chương trình:**

```powershell
.\web\build\logistics_fcl.exe
```

### Chế độ khởi động (Console)

Khi chạy `logistics_fcl` / `web/build/logistics_fcl.exe`:
- **`1. Che do Thuc thi`** — `SystemClock` + dữ liệu `data/runtime/`.
- **`2. Che do Demo / Mo phong`** — `SimulatedClock` (mặc định `2026-12-20 08:00:00`, cho phép tua tiến ngày) + dữ liệu `data/demo/`.

Menu chính gồm 9 chức năng: `(1)` Khách hàng, `(2)` Booking & Shipment, `(3)` Vận tải & Container, `(4)` Chứng từ & Cảnh báo DEM/DET, `(5)` Xem biểu phí, `(6)` Nhập dữ liệu CSV, `(7)` Hoàn tác / Nhật ký / Đồng hồ, `(8)` Đổi vai trò (`NVDH`, `NVCT` hoặc chuỗi bất kỳ để kiểm thử `EC3`), `(9)` Lưu dữ liệu ngay, `(0)` Lưu & thoát.

---

## 5. Giao diện Web Demo (tùy chọn trình bày)

Thư mục `web/` tách biệt hoàn toàn với lõi C++17 (backend Python 3 chỉ dùng thư viện chuẩn, điều khiển trực tiếp file thực thi **`web/build/logistics_fcl.exe`** trên Windows hoặc **`web/build/logistics_fcl`** trên Linux/macOS/WSL).

> **Lưu ý:** File thực thi trong `web/build/` **không có sẵn trên GitHub** (được loại khỏi Git trong `web/.gitignore`). Bạn **phải build/copy** file này ở **Bước 1** trước khi chạy `server.py`.

**Bước 1 — Đảm bảo tồn tại file thực thi trong `web/build/`:**
- Nếu bạn đã build bằng **Cách 2 (`g++`)** ở Mục 4: file đã nằm sẵn đúng chỗ `web/build/logistics_fcl.exe`, bỏ qua bước này.
- Nếu bạn đã build bằng **Cách 1 (`CMake`)** ở Mục 4: copy file thực thi sang `web/build/`:
  - **Windows (PowerShell — MinGW/Ninja):**
    ```powershell
    New-Item -ItemType Directory -Path web\build -Force | Out-Null
    Copy-Item .\build\logistics_fcl.exe .\web\build\logistics_fcl.exe -Force
    ```
  - **Windows (PowerShell — Visual Studio/MSVC):**
    ```powershell
    New-Item -ItemType Directory -Path web\build -Force | Out-Null
    Copy-Item .\build\Debug\logistics_fcl.exe .\web\build\logistics_fcl.exe -Force
    ```
  - **Linux / macOS / WSL:**
    ```bash
    mkdir -p web/build
    cp build/logistics_fcl web/build/logistics_fcl
    ```

**Bước 2 — Khởi chạy web server (tại thư mục gốc `project_OOP`):**

```bash
python web/server.py
```

*(Trên Linux/macOS nếu không có lệnh `python`, dùng `python3 web/server.py`.)*

**Bước 3 — Mở trình duyệt:**
Truy cập **`http://127.0.0.1:8080`**, bấm **`Nạp lại Data Seed`** trên thanh trên cùng để đưa `data/demo/` về đúng trạng thái sạch từ `data/seed/`.

**Bước 4 — Dừng server:** nhấn `Ctrl + C` trong cửa sổ terminal đang chạy `server.py`.

---

## 6. Kiểm thử & Lưu trữ dữ liệu

### Kiểm thử tự động (CTest)

14 test target đã đăng ký trong `CMakeLists.txt` gốc:
- **YCTC5 (Trần Văn Phú — 11 bộ test):** `DateTimeRoleTest`, `ClockTest`, `AuditLogEntryTest`, `AuditLoggerTest`, `AuditLogTest`, `UndoResultTest`, `TransactionScopeTest`, `UndoServiceTest`, `NvdhUndoCommandsTest`, `NvctUndoCommandsTest`, `UndoAuditMenuTest`.
- **YCTC3 (Nguyễn Thị Hồng Vân — 3 bộ test):** `ContainerServiceTest`, `ShipmentScheduleMonitorTest`, `TransportCodecTest`.
- Các test module của **YCTC1, YCTC2/MC3, YCTC4** nằm trong các thư mục tương ứng dưới `tests/src/unit/`.

Bằng chứng chạy test và ASan/UBSan được lưu tại `docs/test-evidence/` (`Phu_ASan_UBSan_Pass.txt`, `Phuc_01..10_*.txt`, `01..05_*.txt`).

### Lưu trữ 9 tệp dữ liệu (`FileDataRepository` + 9 Codecs)

Mỗi dòng là một bản ghi phân tách bằng ký tự `|` (UTF-8):
`customers.txt`, `bookings.txt`, `shipments.txt`, `customer_operations.txt`, `containers.txt`, `shipping_lines.txt`, `shipping_routes.txt`, `tariffs.txt`, `debit_notes.txt` — kèm nhật ký chỉ-bổ-sung `audit.log`.

---

## 7. Phần dịch sang Python 3 (`translation/`)

Thuần thư viện chuẩn Python 3, giữ nguyên các cam kết (invariant) từ C++17:

| File | Thành phần dịch | Tác giả |
| --- | --- | --- |
| `translation/CustomerOperation.py` | `CustomerOperation`, `CustomerOperationStatus` | Nguyễn Anh Phúc |
| `translation/Container.py` | `Container`, `ContainerStatus` | Nguyễn Thị Hồng Vân |
| `translation/Money.py` | `Money` | Phạm Phương Vy |
| `translation/DemDetTier.py` | `DemDetTier` | Phạm Phương Vy |
| `translation/DebitNote.py` | `DebitNote`, `AdjustmentNote` và kiểu phụ trợ | Lâm Thanh Trúc |
| `translation/UndoResult.py` | `UndoResult`, `AffectedObjectChange` | Trần Văn Phú |
| `translation/IUndoableCommand.py` | `IUndoableCommand`, `UndoableOperationType`, `Role` | Trần Văn Phú |

Xem quy trình làm việc nhóm, quy tắc commit và Definition of Done trong [CONTRIBUTING.md](CONTRIBUTING.md).
