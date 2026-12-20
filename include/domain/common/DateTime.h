#pragma once

#include <cstdint>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace logistics {

// Value Object: DateTime
// Invariants (P1 — D2 C-49 & PDF Mục 6.2):
// - year_ thuộc đoạn [1970, 9999].
// - month_ thuộc đoạn [1, 12].
// - day_ thuộc đoạn [1, daysInMonth(year_, month_)] (tính chính xác năm nhuận dương lịch).
// - hour_ thuộc [0, 23], minute_ thuộc [0, 59], second_ thuộc [0, 59].
// - Đối tượng bất biến sau khi khởi tạo (không cung cấp setter); mọi dữ liệu đầu vào
//   vi phạm cam kết đều bị từ chối bằng std::invalid_argument.
// - Tuân thủ Rule of Zero; so sánh bằng (==, !=) và thứ tự (<, <=, >, >=) theo nội dung
//   thời điểm, hoàn toàn độc lập với múi giờ và đồng hồ hệ điều hành (không dùng <ctime>/<chrono>).
class DateTime {
public:
    static constexpr int kMinYear = 1970;
    static constexpr int kMaxYear = 9999;
    static constexpr std::int64_t kSecondsPerMinute = 60;
    static constexpr std::int64_t kSecondsPerHour = 3600;
    static constexpr std::int64_t kSecondsPerDay = 86400;

    // Constructor thiết lập toàn bộ cam kết của DateTime ngay khi tạo.
    explicit DateTime(int year,
                      int month,
                      int day,
                      int hour = 0,
                      int minute = 0,
                      int second = 0)
        : year_(year),
          month_(month),
          day_(day),
          hour_(hour),
          minute_(minute),
          second_(second) {
        if (year_ < kMinYear || year_ > kMaxYear) {
            throw std::invalid_argument("DateTime year out of range [1970, 9999]");
        }
        if (month_ < 1 || month_ > 12) {
            throw std::invalid_argument("DateTime month out of range [1, 12]");
        }
        const int maxDay = daysInMonth(year_, month_);
        if (day_ < 1 || day_ > maxDay) {
            throw std::invalid_argument("DateTime day out of range for given month/year");
        }
        if (hour_ < 0 || hour_ > 23) {
            throw std::invalid_argument("DateTime hour out of range [0, 23]");
        }
        if (minute_ < 0 || minute_ > 59) {
            throw std::invalid_argument("DateTime minute out of range [0, 59]");
        }
        if (second_ < 0 || second_ > 59) {
            throw std::invalid_argument("DateTime second out of range [0, 59]");
        }
    }

    // Kiểm tra năm nhuận theo lịch dương (Gregorian).
    static bool isLeapYear(int year) noexcept {
        return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
    }

    // Trả về số ngày của tháng trong năm cho trước; ném lỗi nếu tháng ngoài [1, 12].
    static int daysInMonth(int year, int month) {
        switch (month) {
            case 1: case 3: case 5: case 7: case 8: case 10: case 12:
                return 31;
            case 4: case 6: case 9: case 11:
                return 30;
            case 2:
                return isLeapYear(year) ? 29 : 28;
            default:
                throw std::invalid_argument("DateTime month out of range [1, 12]");
        }
    }

    // Tạo DateTime từ số giây tính từ mốc 1970-01-01 00:00:00.
    // Từ chối an toàn nếu vượt ngoài phạm vi [1970-01-01 00:00:00, 9999-12-31 23:59:59].
    static DateTime fromEpochSeconds(std::int64_t epochSeconds) {
        if (epochSeconds < 0 || epochSeconds > maxEpochSeconds()) {
            throw std::invalid_argument("DateTime epochSeconds out of supported range");
        }
        const std::int64_t days = epochSeconds / kSecondsPerDay;
        const std::int64_t secOfDay = epochSeconds % kSecondsPerDay;

        int y = 0;
        int m = 0;
        int d = 0;
        civilFromDays(days, y, m, d);

        const int h = static_cast<int>(secOfDay / kSecondsPerHour);
        const int min = static_cast<int>((secOfDay % kSecondsPerHour) / kSecondsPerMinute);
        const int s = static_cast<int>(secOfDay % kSecondsPerMinute);
        return DateTime(y, m, d, h, min, s);
    }

    // Phân tích chặt chẽ chuỗi "YYYY-MM-DD HH:MM:SS" hoặc "YYYY-MM-DD" (mặc định 00:00:00).
    // Mọi sai lệch định dạng, ký tự thừa hoặc ngày không tồn tại đều ném std::invalid_argument.
    static DateTime parse(std::string_view text) {
        if (text.size() == 10) {
            if (text[4] != '-' || text[7] != '-') {
                throw std::invalid_argument("Invalid DateTime date separator");
            }
            const int y = parseFixedDigits(text.substr(0, 4));
            const int m = parseFixedDigits(text.substr(5, 2));
            const int d = parseFixedDigits(text.substr(8, 2));
            return DateTime(y, m, d, 0, 0, 0);
        }
        if (text.size() == 19) {
            if (text[4] != '-' || text[7] != '-' || text[10] != ' ' ||
                text[13] != ':' || text[16] != ':') {
                throw std::invalid_argument("Invalid DateTime format; expected YYYY-MM-DD HH:MM:SS");
            }
            const int y = parseFixedDigits(text.substr(0, 4));
            const int m = parseFixedDigits(text.substr(5, 2));
            const int d = parseFixedDigits(text.substr(8, 2));
            const int h = parseFixedDigits(text.substr(11, 2));
            const int min = parseFixedDigits(text.substr(14, 2));
            const int s = parseFixedDigits(text.substr(17, 2));
            return DateTime(y, m, d, h, min, s);
        }
        throw std::invalid_argument("Invalid DateTime string length");
    }

    int year() const noexcept { return year_; }
    int month() const noexcept { return month_; }
    int day() const noexcept { return day_; }
    int hour() const noexcept { return hour_; }
    int minute() const noexcept { return minute_; }
    int second() const noexcept { return second_; }

    // Quy đổi sang số giây kể từ 1970-01-01 00:00:00 (thuần toán học, không phụ thuộc OS).
    std::int64_t toEpochSeconds() const noexcept {
        const std::int64_t days = daysFromCivil(year_, month_, day_);
        return days * kSecondsPerDay
             + static_cast<std::int64_t>(hour_) * kSecondsPerHour
             + static_cast<std::int64_t>(minute_) * kSecondsPerMinute
             + static_cast<std::int64_t>(second_);
    }

    // Định dạng chuẩn thống nhất cho lưu file, CSV và nhật ký: "YYYY-MM-DD HH:MM:SS".
    std::string toString() const {
        std::ostringstream oss;
        oss.imbue(std::locale::classic());
        oss << std::setfill('0')
            << std::setw(4) << year_ << '-'
            << std::setw(2) << month_ << '-'
            << std::setw(2) << day_ << ' '
            << std::setw(2) << hour_ << ':'
            << std::setw(2) << minute_ << ':'
            << std::setw(2) << second_;
        return oss.str();
    }

    // Định dạng chỉ phần ngày: "YYYY-MM-DD".
    std::string toDateString() const {
        std::ostringstream oss;
        oss.imbue(std::locale::classic());
        oss << std::setfill('0')
            << std::setw(4) << year_ << '-'
            << std::setw(2) << month_ << '-'
            << std::setw(2) << day_;
        return oss.str();
    }

    // Cộng/trừ giây, trả về DateTime mới (không làm thay đổi đối tượng hiện tại).
    // Kiểm tra tràn số nguyên có dấu trước khi tính để tránh Undefined Behavior.
    DateTime addSeconds(std::int64_t seconds) const {
        const std::int64_t current = toEpochSeconds();
        const std::int64_t maxSec = maxEpochSeconds();
        if (seconds > 0 && seconds > maxSec - current) {
            throw std::invalid_argument("DateTime addSeconds exceeds maximum supported date");
        }
        if (seconds < 0 && -current > seconds) {
            throw std::invalid_argument("DateTime addSeconds precedes minimum supported date");
        }
        return fromEpochSeconds(current + seconds);
    }

    DateTime addMinutes(std::int64_t minutes) const {
        return addScaled(minutes, kSecondsPerMinute, "DateTime addMinutes overflow");
    }

    DateTime addHours(std::int64_t hours) const {
        return addScaled(hours, kSecondsPerHour, "DateTime addHours overflow");
    }

    DateTime addDays(std::int64_t days) const {
        return addScaled(days, kSecondsPerDay, "DateTime addDays overflow");
    }

    // Hiệu số giây (other - *this); âm nếu other sớm hơn *this.
    std::int64_t secondsUntil(const DateTime& other) const noexcept {
        return other.toEpochSeconds() - toEpochSeconds();
    }

    // Số ngày tròn 24 giờ từ *this đến other (other - *this).
    std::int64_t daysUntil(const DateTime& other) const noexcept {
        return secondsUntil(other) / kSecondsPerDay;
    }

    // Chênh lệch ngày theo lịch (bỏ qua giờ/phút/giây).
    std::int64_t calendarDaysUntil(const DateTime& other) const noexcept {
        return daysFromCivil(other.year_, other.month_, other.day_)
             - daysFromCivil(year_, month_, day_);
    }

    // So sánh giá trị theo thời điểm.
    bool operator==(const DateTime& other) const noexcept {
        return year_ == other.year_ && month_ == other.month_ && day_ == other.day_
            && hour_ == other.hour_ && minute_ == other.minute_ && second_ == other.second_;
    }

    bool operator!=(const DateTime& other) const noexcept {
        return !(*this == other);
    }

    bool operator<(const DateTime& other) const noexcept {
        return toEpochSeconds() < other.toEpochSeconds();
    }

    bool operator<=(const DateTime& other) const noexcept {
        return toEpochSeconds() <= other.toEpochSeconds();
    }

    bool operator>(const DateTime& other) const noexcept {
        return toEpochSeconds() > other.toEpochSeconds();
    }

    bool operator>=(const DateTime& other) const noexcept {
        return toEpochSeconds() >= other.toEpochSeconds();
    }

private:
    int year_;
    int month_;
    int day_;
    int hour_;
    int minute_;
    int second_;

    DateTime addScaled(std::int64_t amount,
                       std::int64_t factor,
                       const char* overflowMessage) const {
        const std::int64_t maxVal = std::numeric_limits<std::int64_t>::max();
        const std::int64_t minVal = std::numeric_limits<std::int64_t>::min();
        if (amount > maxVal / factor || amount < minVal / factor) {
            throw std::invalid_argument(overflowMessage);
        }
        return addSeconds(amount * factor);
    }

    // Thuật toán chuyển đổi ngày dương lịch <-> số ngày kể từ 1970-01-01
    // (Howard Hinnant, public domain civil/days formulas — thuần toán học, không phụ thuộc OS).
    static std::int64_t daysFromCivil(int y, int m, int d) noexcept {
        std::int64_t yr = static_cast<std::int64_t>(y) - (m <= 2 ? 1 : 0);
        const std::int64_t era = (yr >= 0 ? yr : yr - 399) / 400;
        const std::int64_t yoe = yr - era * 400;
        const std::int64_t mp = m + (m > 2 ? -3 : 9);
        const std::int64_t doy = (153 * mp + 2) / 5 + d - 1;
        const std::int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
        return era * 146097 + doe - 719468;
    }

    static void civilFromDays(std::int64_t z, int& y, int& m, int& d) noexcept {
        z += 719468;
        const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
        const std::int64_t doe = z - era * 146097;
        const std::int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
        std::int64_t yr = yoe + era * 400;
        const std::int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
        const std::int64_t mp = (5 * doy + 2) / 153;
        d = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
        m = static_cast<int>(mp + (mp < 10 ? 3 : -9));
        yr += (m <= 2 ? 1 : 0);
        y = static_cast<int>(yr);
    }

    static std::int64_t maxEpochSeconds() noexcept {
        return daysFromCivil(kMaxYear, 12, 31) * kSecondsPerDay + (kSecondsPerDay - 1);
    }

    static int parseFixedDigits(std::string_view part) {
        int value = 0;
        for (char ch : part) {
            if (ch < '0' || ch > '9') {
                throw std::invalid_argument("Invalid non-digit character in DateTime string");
            }
            value = value * 10 + (ch - '0');
        }
        return value;
    }
};

} // namespace logistics
