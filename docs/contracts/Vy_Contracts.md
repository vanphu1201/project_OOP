# Hợp đồng phần Phạm Phương Vy (đề xuất tích hợp)

Đối chiếu nháp.docx mục 2.3, 3.1, 4, 7–9; D3 mục 2.1, 2.2, 4.1.8, 4.1.9, 4.1.22; D2 C-03 đến C-09, C-14 đến C-17, C-21 đến C-29, YC2 EC1–EC6, C1–C8.

## Public API do Vy quản lý

- Money(int64_t): không âm; getValue; +, -, *, ==, !=, <, <=, >, >=. Giá trị điều chỉnh có dấu dùng int64_t nhưng thuộc AdjustmentNote (Trúc).
- DemDetTier(startDay, optional<int> endDay, Money dailyRate): ngày bắt đầu dương, ngày kết thúc bao gồm chính ngày đó; nullopt là bậc cuối vô hạn; calculateFee và countDays.
- Tariff: cấu hình theo hãng, tuyến và khoảng thời gian [effectiveFrom, effectiveTo). Thiếu từng loại dữ liệu được biểu diễn bằng optional, map không có key hoặc vector rỗng; tra cứu phí cần tính phải báo lỗi, không mặc định 0. Đơn giá dương; danh sách bậc hoàn chỉnh nối tiếp từ ngày 1, giá tăng dần. D2 giả định cấu hình hợp lệ; kiểm tra tối thiểu trong constructor bảo vệ invariant D3.
- lookupFreightRate(line, route, bookingDate), lookupSurcharge(type, line, route, recordedAt), lookupCancellationFee(line, route, cancelledAt, cutOffTime). Ngưỡng phí hủy lấy bậc có minHoursBeforeCutOff lớn nhất không vượt số giờ còn lại. 0 giờ là bậc mặc định; đúng ngưỡng được hưởng bậc đó. Sau cắt máng dùng bậc 0 nếu nghiệp vụ vẫn cho hủy. Phúc cần xác nhận quy ước ngưỡng.
- IFeeCalculator::calculate(const FeeCalculationContext&) const trả Money, báo thiếu/sai qua ngoại lệ chuẩn. getFeeType() phân biệt Freight, DEM, DET. Trúc tạo 3 đối tượng: FreightFeeCalculator, DemDetFeeCalculator(DEM), DemDetFeeCalculator(DET), tiêm tham chiếu hằng vào DebitNoteService và chọn từng biểu phí đúng mốc. Context mượn Booking, Shipment, ShippingRoute, Tariff trong phạm vi gọi, không lưu tham chiếu sau phép tính. Freight sử dụng ngày Booking, DEM/DET dùng tariffTime do dịch vụ gọi truyền; D2 không chốt rõ mốc hiệu lực DEM/DET nên cần thống nhất.
- DEM và DET cùng lấy từ arrivedAt đến completedAt theo D2 C-27; số ngày miễn phí riêng, làm tròn lên phần vượt (C-28), cộng từng bậc. Không dùng clock hệ điều hành.
- ICsvReader::read(path) const -> CsvRows (kèm số dòng vật lý bắt đầu và dữ liệu theo giá trị); CSVReader dùng RAII, hỗ trợ BOM, CRLF, quote, escape quote và trường nhiều dòng; lỗi cấu trúc quote từ chối cả file.
- ImportValidator(const IDataRepository&, const IClock&) chỉ đọc, validate(rows, kind), validateRow(rows, kind). ImportService previewImport(roleCode, kind, path) và confirmImport(roleCode, confirmed). Chỉ một lượt chờ xác nhận, không nhập lại bằng confirm cũ, gọi service nghiệp vụ mỗi dòng.
- ImportReport đếm từ các bản ghi theo giá trị; validRows bao gồm importedRows; totalRows = validRows + invalidRows. Khi AuditFailed, các dòng chưa chạy giữ Valid, không đồng nghĩa đã nhập.

## Những hợp đồng cần xác nhận với chủ sở hữu trước khi merge

Không có mã nguồn repo thật trong tài liệu gửi kèm. Lần truy cập Git không thành công do TLS. Bộ thử nghiệm dùng header giả lập đặt riêng ngoài github/; không sao chép các header này vào repo nhóm.

1. Phú: DateTime là std::chrono::time_point<std::chrono::system_clock, std::chrono::seconds> (đề xuất). Cần thống nhất múi giờ/parse DateTime; code fixture dùng YYYY-MM-DDTHH:MM:SS theo trục thời gian mô phỏng. IClock::now() const trả DateTime. Nếu DateTime hoặc Role thực khác thì chỉnh chỗ gọi, không thay file của Phú.
2. Phú: IDataRepository có findContainer/findCustomer/findShippingLine/findShippingRoute(id) const trả optional theo UML. AuditLog::record(roleCode, action, ids, before, after, result, optional<reason>) trả bool. Cần thống nhất log trường hợp role không hợp lệ và before/after theo đúng API thực.
3. Phúc: SurchargeType được khai báo qua domain/booking/SurchargeRecord.h; CargoItem(name, Money). Booking, Shipment cung cấp getter đúng sơ đồ 4.1.2. createBookingAndShipment(roleCode, customerId, shippingLineId, routeId, cutOffTime, cargoItems) trả BookingShipmentResult {success, bookingId, message}. Phúc thực hiện transaction tạo Booking + Shipment + CustomerOperation, tự sinh Booking ID/ngày cấp theo IClock, không lưu nửa chừng. Nếu API dùng Role enum hoặc DTO khác, điều chỉnh call tại ImportService.cpp.
4. Vân: ContainerService::addContainer(roleCode, id, statusCode) trả bool. Đề xuất chấp nhận Available và OutOfService cho danh mục, không tạo InUse thiếu liên kết. ShippingLine::isActive(), ShippingRoute::getShippingRouteId(), getDistanceKm(), getShippingLineIds() const. Nếu addContainer dùng ContainerStatus enum cần đổi tại call, không khai báo lại enum của Vân.
5. Vân và Phú: schema tải biểu phí do hãng cung cấp, codec, tìm biểu phí đúng hãng/tuyến/mốc, bắt chồng thời gian giữa nhiều Tariff, trách nhiệm commit/audit. Constructor Tariff bảo vệ từng biểu phí; việc chọn duy nhất giữa nhiều phiên bản thuộc repository/service. Menu Tariff chỉ xem, không cho người dùng chỉnh giá (C-21A).
6. Log nhập: mỗi service gốc phải bảo đảm transaction và audit theo hợp đồng nhóm. ImportService ghi thêm nhật ký lượt nhập; nếu ghi log lượt nhập lỗi sau commit nghiệp vụ thì dừng các dòng sau, gắn AuditFailed và giữ số dòng đã commit, không giả báo thành công hoặc rollback bừa. Chính sách nguyên tử giữa hai file vẫn cần Phú/Vân chốt.

## Schema CSV tạm đề xuất (không phải schema nhóm đã duyệt)

Container: containerId,status. ID ký tự ASCII chữ/số/_/-, không rỗng. status Available hoặc OutOfService.
Booking: requestId,customerId,shippingLineId,routeId,cutOffTime,cargoItems. requestId chỉ dùng phát hiện trùng trong cùng file và truy vết, KHÔNG phải BookingId. C-03/C-07 quy định mã Booking và ngày Booking tự sinh. cargoItems là các cặp tên|thànhTiền phân cách bằng dấu chấm phẩy; tên không chứa | hoặc ;. Có thể có tên trùng, giá dương nguyên. Thời điểm cắt máng phải sau now().
Dữ liệu Booking giống nhau nhưng requestId khác không mặc nhiên bị từ chối vì D2 cho phép phát sinh yêu cầu giống nhau; chống nhập lại requestId giữa các lượt cần thêm trường idempotency trong kho do nhóm chốt.

## Tích hợp CMake

Vy quản lý đúng bảy CMakeLists.txt của module mình: src/domain/fees, src/domain/import, src/infrastructure/csv, src/presentation/fees, src/presentation/import, tests/src/unit/fees, tests/src/unit/import. Không sửa CMakeLists.txt cấp gốc của Phú hoặc tạo file CMake chung trong tests/src/fakes. FakeCsvReader.cpp được đăng ký từ module test import.

Phú cần chốt cách nối các module với cấu hình gốc. Mỗi module cung cấp OBJECT target, với tên:
- vy_fees, vy_import, vy_csv, vy_fee_menu, vy_import_menu (mã sản phẩm).
- vy_fee_tests, vy_import_tests (mã test, target import kèm FakeCsvReader.cpp).

Nếu dùng các target này, Phú thêm add_subdirectory tương ứng và target_link_libraries cho executable/library của nhóm; ví dụ add_subdirectory(src/domain/fees) rồi target_link_libraries(<tên target của nhóm> PRIVATE vy_fees). Không đồng thời glob lại các .cpp đã đưa vào OBJECT target để tránh định nghĩa lặp. Nếu CMake gốc đã có quy ước khác, thống nhất cách đăng ký source trước khi ghép. Cấu hình kích hoạt C++17, cảnh báo và sanitizer theo ENABLE_SANITIZERS trên GCC/Clang.

Test unit có hàm logistics::testClassName(); riêng logistics::testCSVReader(const std::filesystem::path&) nhận thư mục tạm. Phú đăng ký test trong harness chung; test nghiệp vụ liên module hiện chạy bởi bộ thử riêng. Không sao chép CMakeLists.txt hoặc contract_stubs từ bộ kiểm thử độc lập vào repo.

Sau khi thống nhất API với các thành viên và tích hợp root CMake thật, chạy từ repo:
    cmake -S . -B build
    cmake --build build
    ctest --test-dir build --output-on-failure
Bật sanitizer bằng -DENABLE_SANITIZERS=ON theo README trên nền tảng hỗ trợ.
Bộ kiểm thử độc lập đã chạy g++ sạch cảnh báo với hợp đồng giả lập; CMake/CTest chưa thực thi trong môi trường tạo gói (không cài cmake). Không tuyên bố build toàn repo đạt.

## Rà soát an toàn bổ sung
- ImportReport::getMessage() trên lvalue trả const std::string&, trên đối tượng tạm trả std::string theo giá trị; không trả tham chiếu vào đối tượng đã hết vòng đời. Không tạo báo cáo Completed còn dòng Valid chưa xử lý.
- ImportValidator từ chối ImportKind ngoài hai giá trị quy định. Các thuộc tính và cấu trúc DTO công khai vẫn giữ tên theo hợp đồng đề xuất; thuộc tính private dùng hậu tố _.
