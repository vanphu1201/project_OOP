# Hợp đồng tích hợp – Phạm Phương Vy

Phạm vi: Money, DemDetTier, Tariff, IFeeCalculator, FreightFeeCalculator, DemDetFeeCalculator, ICsvReader, CSVReader, ImportValidator, ImportService, ImportReport và FakeCsvReader.

Căn cứ: D2 (MC1–MC3, C-04, C-21–C-29, C-21A, YC2), D3, quy chuẩn triển khai code của nhóm và mã nguồn trong project_OOP-main (2).zip ngày 20/12/2026. Tài liệu này mô tả API hiện tại; các mục chưa hoàn thành được ghi riêng.

## 1. Hợp đồng Money và biểu phí

- Money: kiểu giá trị `std::int64_t`, không âm. Constructor `explicit Money(std::int64_t value = 0)`; `getValue()`; hỗ trợ cộng, trừ, nhân với số nguyên và so sánh. Phép toán trả Money mới; từ chối kết quả âm hoặc tràn số. Giá trị điều chỉnh có dấu của AdjustmentNote dùng int64_t riêng, thuộc phạm vi Trúc.
- DemDetTier: `DemDetTier(int startDay, std::optional<int> endDay, Money dailyRate)`. Ngày bắt đầu dương, hai đầu phạm vi được tính, đơn giá dương; endDay = nullopt biểu diễn bậc cuối vô hạn. `countDays(std::int64_t overdueDays)` và `calculateFee(std::int64_t overdueDays)` chỉ tính số ngày thuộc bậc.
- Tariff: cấu hình cho một hãng, một tuyến, khoảng hiệu lực [effectiveFrom, effectiveTo). Tất cả mốc dùng DateTime của Phú. Cước, số ngày miễn DEM/DET dùng optional; phụ phí thiếu được biểu diễn bằng key không tồn tại, danh sách bậc thiếu bằng vector rỗng. Không đồng nhất thiếu cấu hình với giá trị 0. Cấu hình bậc DEM/DET nếu có phải nối tiếp từ ngày 1, đơn giá tăng dần và bậc cuối không giới hạn.

Public API của Tariff:

```cpp
bool appliesTo(const std::string& lineId, const std::string& routeId,
               DateTime time) const;
Money lookupFreightRate(const std::string& lineId,
                        const std::string& routeId, DateTime bookingDate) const;
Money lookupSurcharge(SurchargeType type, const std::string& lineId,
                      const std::string& routeId, DateTime recordedAt) const;
Money lookupCancellationFee(const std::string& lineId,
                            const std::string& routeId,
                            DateTime cancelledAt, DateTime cutOffTime) const;
std::optional<int> getFreeDays(FeeType type) const;
const std::vector<DemDetTier>& getTiers(FeeType type) const &;
std::string getShippingLineId() const;
std::string getRouteId() const;
DateTime getEffectiveFrom() const noexcept;
DateTime getEffectiveTo() const noexcept;
```

- SurchargeType dùng định nghĩa trong domain/booking/SurchargeRecord.h, không khai báo lại.
- Tra cứu sai hãng, tuyến hoặc thời điểm hiệu lực: std::invalid_argument. Thiếu loại phí cần tra cứu: std::runtime_error. Service gọi chịu trách nhiệm thông báo, từ chối nghiệp vụ và ghi nhật ký.
- Phí hủy: số giờ nguyên còn lại trước giờ cắt máng lấy từ cancelledAt.secondsUntil(cutOffTime). Chọn bậc có minHoursBeforeCutOff lớn nhất không vượt số giờ còn lại; đúng ngưỡng dùng bậc đó. Sau cắt máng dùng bậc 0 nếu BookingShipmentService cho phép hủy. Việc cho phép hủy không thuộc Tariff.
- Service gọi chọn đúng một Tariff từ repository.getAllTariffs() qua appliesTo. Không tìm thấy hoặc nhiều biểu phí cùng phù hợp đều không được tự chọn một mức phí.

## 2. Hợp đồng IFeeCalculator với DebitNoteService (Trúc)

```cpp
struct FeeCalculationContext {
    const Booking& booking;
    const Shipment& shipment;
    const ShippingRoute& route;
    const Tariff& tariff;
    DateTime tariffTime;
};

class IFeeCalculator {
public:
    virtual ~IFeeCalculator() = default;
    virtual FeeType getFeeType() const noexcept = 0;
    virtual Money calculate(const FeeCalculationContext& context) const = 0;
};
```

- FreightFeeCalculator: FeeType::Freight; cước = đơn giá theo ngày cấp Booking nhân khoảng cách tuyến.
- DemDetFeeCalculator(FeeType): chỉ nhận DEM hoặc DET. Tính thời gian từ arrivedAt đến completedAt, trừ số ngày miễn riêng, làm tròn lên số ngày vượt và cộng phí từng bậc.
- Context chỉ mượn đối tượng trong phạm vi gọi, không lưu tham chiếu lại. Calculator không sửa Booking, Shipment, Tariff hay DebitNote, không truy cập file hoặc đồng hồ hệ điều hành.
- DebitNoteService nhận ba calculator qua constructor injection. Theo code hiện tại, Trúc chọn hiệu lực cước theo bookingDate, hiệu lực DEM/DET theo arrivedAt. Mốc DEM/DET này cần được nhóm xác nhận nếu D2/D3 điều chỉnh.
- Trúc tổng hợp các khoản phí và xử lý DebitNote; không sao chép công thức của calculator. DemDetAlertService đọc getFreeDays(DEM/DET), phân biệt nullopt và 0 để báo thiếu cấu hình.

## 3. Hợp đồng API với Trần Văn Phú

### DateTime và IClock

- Include domain/common/DateTime.h và domain/interfaces/IClock.h. Dùng class DateTime thật của Phú, không dùng std::chrono::time_point thay thế.
- IClock::now() const trả DateTime. Tính chênh lệch bằng secondsUntil(), so sánh bằng các toán tử DateTime.
- CSV dùng DateTime::parse(), yêu cầu đầy đủ định dạng YYYY-MM-DD HH:MM:SS (19 ký tự, dấu cách giữa ngày và giờ). Dùng toString() khi cần xuất dạng chuẩn.

### IDataRepository

ImportValidator nhận const IDataRepository& và const IClock& qua constructor. Các hàm tra cứu bản const đang sử dụng:

```cpp
const Container* findContainerById(const std::string& id) const;
const Customer* findCustomerById(const std::string& id) const;
const ShippingLine* findShippingLineById(const std::string& id) const;
const ShippingRoute* findShippingRouteById(const std::string& id) const;
std::vector<const Tariff*> getAllTariffs() const;
```

Con trỏ trả về chỉ để quan sát, nullptr là không tìm thấy. Không sở hữu hoặc lưu các con trỏ này qua lần thay đổi Repository. getAllTariffs phục vụ các Service tra biểu phí.

### AuditLog

```cpp
bool recordSuccess(Role role, const std::string& operationType,
                   const std::string& correlationId, AuditActionKind actionKind,
                   std::vector<AffectedObjectChange> affectedObjects);
bool recordFailure(const std::string& rawRoleCode,
                   const std::string& operationType,
                   const std::string& correlationId,
                   std::vector<AffectedObjectChange> affectedObjects,
                   const std::string& rejectionReason);
```

- ImportService nhận AuditLog&. Thành công dùng parseRole và recordSuccess; thao tác bị từ chối dùng recordFailure với mã vai trò gốc. Không gọi API record chung cũ, không ghi trực tiếp file log.
- Nếu nghiệp vụ gốc đã commit nhưng audit thất bại: giữ số dòng đã lưu đúng thực tế, dừng các dòng tiếp theo và trả ImportStatus::AuditFailed. Không tự động thử lại hoặc báo đã rollback nếu dữ liệu đã được lưu.
- Nhật ký lượt nhập không thay thế nhật ký tạo/cập nhật đối tượng nghiệp vụ của Service gốc. Cần thống nhất với Phú và Vân về bảo toàn nhật ký khi nghiệp vụ đã commit nhưng ghi log thất bại.

## 4. Hợp đồng với Nguyễn Anh Phúc

BookingShipmentService là nơi khởi tạo Booking và Shipment từ yêu cầu CSV.

```cpp
BookingShipmentResult createBookingAndShipment(
    const std::string& rawRoleCode,
    const std::string& customerId,
    const std::string& shippingLineId,
    const std::string& routeId,
    const DateTime& cutOffTime,
    const std::vector<CargoItem>& cargoItems,
    const std::string& correlationId = "CREATE_BOOKING_SHIPMENT");
```

ImportService đọc BookingShipmentResult qua các hàm sau:

```cpp
bool succeeded() const noexcept;
BookingShipmentStatus status() const noexcept;
bool auditLogged() const noexcept;
const std::optional<std::string>& bookingId() const noexcept;
const std::optional<Booking>& booking() const noexcept;
const std::optional<Shipment>& shipment() const noexcept;
const std::string& message() const noexcept;
```

- Không dùng các member success/bookingId/message kiểu struct cũ.
- Phúc tự sinh mã, ngày cấp và trạng thái khởi tạo; mã Booking và Shipment đồng bộ. Kiểm tra khách hàng tồn tại. CustomerOperationService phải được truyền vào BookingShipmentService trong Composition Root để tạo CustomerOperation trong cùng giao dịch với Booking và Shipment. ImportService không tự tạo các Entity hoặc giao dịch lồng nhau.
- CargoItem(std::string productName, Money amount); thông tin giá trị hàng hóa dùng Money. Mã nhập requestId không phải mã Booking chính thức.
- Phụ phí và phí hủy Booking: BookingShipmentService cần tự chọn Tariff và gọi lookupSurcharge/lookupCancellationFee theo IClock, không lấy số tiền do nhân viên tự nhập. Đây là yêu cầu tích hợp nghiệp vụ còn chờ Phúc hoàn thiện; API của Vy đã có.

## 5. Hợp đồng với Nguyễn Thị Hồng Vân

```cpp
void ContainerService::registerContainer(
    const std::string& containerId, bool outOfService = false);
```

- ImportService truyền false cho Available, true cho OutOfService. Không nhập Container InUse thiếu liên kết Shipment. Service trả void, lỗi được báo qua ngoại lệ; không gọi addContainer hoặc tự ghi Entity vào Repository.
- ImportValidator tra ShippingLine và ShippingRoute bằng Repository; kiểm tra ShippingRoute::isOperatedBy(lineId) và ShippingLine::operatesShippingRoute(routeId). Calculator sử dụng ShippingRoute::getShippingRouteId() và getDistanceKm().
- Việc lưu/đọc dữ liệu nghiệp vụ thuộc FileDataRepository, không thuộc ImportService. Schema và TariffCodec cần thống nhất với Vân để nạp biểu phí do hãng cung cấp theo C-21A. Hiện chưa có codec Tariff và cơ chế lưu/đọc thực tế hoàn chỉnh. Cần bổ sung cùng Vân, không tự sửa file thuộc người khác.
- ContainerService cần phối hợp bổ sung nhật ký tạo Container theo yêu cầu nhóm (C-45, C-46); ImportService hiện ghi kết quả từng dòng và lượt nhập.

## 6. Hợp đồng nhập CSV

```cpp
class ICsvReader {
public:
    virtual ~ICsvReader() = default;
    virtual CsvRows read(const std::string& path) const = 0;
};
```

CSVReader hiện thực ICsvReader ở Infrastructure, FakeCsvReader hiện thực ở tests. CsvRow chứa line (số dòng vật lý bắt đầu) và fields (vector<string>); CsvRows là vector<CsvRow>. Kết quả trả theo giá trị. CSVReader dùng RAII cho tập tin, hỗ trợ BOM, CRLF, quote, escape quote và trường nhiều dòng. Sai cấu trúc quote hoặc lỗi đọc thì từ chối tập tin.

ImportValidator:

```cpp
ImportValidator(const IDataRepository& repository, const IClock& clock);
ValidationResult validate(const CsvRows& rows, ImportKind kind) const;
ImportRowResult validateRow(const CsvRow& row, ImportKind kind) const;
static BookingImportRequest parseBooking(const CsvRow& row);
```

ImportService:

```cpp
ImportService(const ICsvReader& reader, const ImportValidator& validator,
              ContainerService& containers, BookingShipmentService& bookings,
              AuditLog& audit);
ImportReport previewImport(const std::string& roleCode, ImportKind kind,
                           const std::string& path);
ImportReport confirmImport(const std::string& roleCode, bool confirmed);
```

- Chỉ NVDH được nhập. Preview không thay đổi dữ liệu. Mỗi lần giữ một lượt chờ xác nhận; confirm(false) hủy, confirm(true) kiểm tra lại rồi gọi Service gốc theo từng dòng. Không tái xác nhận bản preview đã sử dụng.
- ImportService không sở hữu Service cộng tác, cấm copy/move; Composition Root hoặc test phải giữ các phụ thuộc sống lâu hơn ImportService. Dữ liệu tạm và báo cáo được lưu theo giá trị.
- ImportReport cung cấp getStatus(), getCounts(), getErrors(), getRows(), getMessage(). Trạng thái báo cáo gồm Preview, Completed, Cancelled, Rejected, AuditFailed. Trạng thái dòng gồm Valid, Invalid, Imported. validRows bao gồm importedRows; totalRows = validRows + invalidRows. Báo cáo chứa số dòng, trường, mã (nếu có), nguyên nhân lỗi. Không giữ tham chiếu tới dữ liệu đã hủy. getRows() không cho gọi trên đối tượng tạm; getMessage() trên đối tượng tạm trả bản sao.

Schema hiện đang được code và kiểm thử (nhóm cần chốt khi tích hợp dữ liệu thật):

**Container**

```csv
containerId,status
C1,Available
C2,OutOfService
```

**Booking**

```csv
requestId,customerId,shippingLineId,routeId,cutOffTime,cargoItems
REQ1,KH1,L,R,2026-12-03 12:00:00,Rice|100;Tea|200
```

ID gồm chữ, số, _ và -. cutOffTime phải sau clock.now(). cargoItems gồm các cặp tên|thành tiền nguyên dương, phân cách bằng dấu ;. Cho phép tên sản phẩm trùng. requestId được dùng để phát hiện trùng trong cùng file và truy vết; không phải BookingId. Chưa có cơ chế chống nhập lại requestId giữa nhiều lượt nhập, cần thống nhất nếu nhóm muốn bổ sung.

## 7. Hợp đồng kiểm thử và Fake

| Class Fake | Người phụ trách | Điểm sử dụng |
| --- | --- | --- |
| FakeCsvReader | Phạm Phương Vy | Thay CSVReader qua ICsvReader; addFile(path, rows), read(path); không cần file thật. |
| FakeDataRepository | Nguyễn Thị Hồng Vân | Thay Repository qua IDataRepository; kiểm tra lưu dữ liệu và rollback qua setFailOnCommit(true). |
| FakeClock | Trần Văn Phú | Thay IClock; thời điểm kiểm thử cố định bằng DateTime. |
| FakeAuditLogger | Trần Văn Phú | Thay IAuditLogger trong AuditLog; kiểm tra lỗi append qua setFailNextAppend(true). |

ImportServiceTest.cpp sử dụng cả bốn Fake thật từ repo, cùng ContainerService, BookingShipmentService và CustomerOperationService thật. Test đã kiểm tra preview không lưu, hủy, sai quyền, nhập Container, tạo Booking–Shipment–CustomerOperation, rollback khi commit lỗi, từ chối xác nhận lặp và lỗi audit sau commit. FakeCsvReaderTest.cpp kiểm thử FakeCsvReader riêng. ImportValidatorTest.cpp kiểm tra parseBooking, ngày và giá trị hàng hóa. CSVReaderTest.cpp sử dụng tập tin tạm thực.

Kết quả 20/12/2026: 5 file test fees và 5 file test import đã biên dịch, liên kết và chạy thành công với GCC C++17 trên mã nguồn hiện tại. Không dùng header giả lập ngoài repo trong lần kiểm tra này. Các file test sử dụng hàm test, được chạy qua runner tạm để kiểm chứng. Đây chưa phải kết quả CTest hay sanitizer toàn repo.

## 8. Tích hợp CMake và quyền sở hữu

Vy quản lý CMakeLists.txt của src/domain/fees, src/domain/import, src/infrastructure/csv, src/presentation/fees, src/presentation/import, tests/src/unit/fees và tests/src/unit/import. Các OBJECT target hiện tại lần lượt là vy_fees, vy_import, vy_csv, vy_fee_menu, vy_import_menu, vy_fee_tests và vy_import_tests.

- Phú quản lý CMakeLists.txt cấp gốc và main.cpp. Cần đăng ký các module của Vy, thống nhất tên target fees với Booking/Documents (hiện các module này kiểm tra logistics_domain_fees) và liên kết một lần, không biên dịch trùng source.
- Test runner phải gọi đủ các hàm test của Vy; testCSVReader nhận std::filesystem::path của thư mục tạm. Target kiểm thử cần link FakeDataRepository.cpp, FakeClock.cpp, FakeAuditLogger.cpp và FakeCsvReader.cpp cùng các module nghiệp vụ thực tế; không đưa Fake vào chương trình vận hành.
- Composition Root khởi tạo reader, validator, services, calculator, repository, clock, audit và các Menu; tiêm phụ thuộc qua constructor. TariffMenu chỉ xem, ImportMenu nhận input và hiển thị kết quả.
- Sau khi ghép root CMake, chạy cmake -S . -B build, cmake --build build và ctest --test-dir build --output-on-failure. Chạy lại với ENABLE_SANITIZERS=ON trên môi trường hỗ trợ. Hiện chưa xác nhận CMake/CTest toàn nhóm.

Các mục cần chốt tiếp: nạp/lưu Tariff (Vy–Vân); tra phụ phí, phí hủy (Phúc–Vy); nhật ký tạo Container (Vân–Phú–Vy); root CMake, Composition Root và runner chung (Phú cùng các thành viên). Không xem các mục này là đã hoàn thành chỉ vì test riêng đã pass.
