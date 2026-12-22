"""
Bản dịch Python 3 từ C++17: Cụm chứng từ DebitNote & AdjustmentNote.
Tác giả: Lâm Thanh Trúc
Nguồn gốc C++17:
- include/domain/documents/AdjustmentNote.h, src/domain/documents/AdjustmentNote.cpp
- include/domain/documents/DebitNote.h, src/domain/documents/DebitNote.cpp
- include/domain/fees/Money.h, src/domain/fees/Money.cpp (hỗ trợ độc lập)
- include/domain/common/DateTime.h (hỗ trợ độc lập)

Chỉ sử dụng thư viện chuẩn Python 3, giữ nguyên toàn bộ cam kết (P1),
ngữ nghĩa sở hữu/không cho phép sao chép của DebitNote (P3), phân biệt
Entity equality vs Value Object equality và an toàn ngoại lệ mạnh.
"""

from __future__ import annotations

from enum import Enum
from typing import Iterable, Optional

INT64_MIN: int = -(1 << 63)
INT64_MAX: int = (1 << 63) - 1
_ASCII_WHITESPACE: frozenset[str] = frozenset(" \t\n\r\f\v")


class InvalidDebitNoteStateError(RuntimeError):
    """Tương ứng std::logic_error trong C++17 cho vi phạm trạng thái/quy tắc nghiệp vụ."""


def _is_ascii_space(ch: str) -> bool:
    return ch in _ASCII_WHITESPACE


def _trim_and_require_non_blank(value: str, owner_name: str, field_name: str) -> str:
    """Cắt đúng 6 ký tự khoảng trắng ASCII hai đầu như C++17 (không cắt khoảng trắng Unicode)."""
    if not isinstance(value, str):
        raise TypeError(f"{owner_name} {field_name} must be a str")
    begin = 0
    end = len(value)
    while begin < end and _is_ascii_space(value[begin]):
        begin += 1
    while end > begin and _is_ascii_space(value[end - 1]):
        end -= 1
    if begin == end:
        raise ValueError(f"{owner_name} {field_name} must not be blank")
    return value[begin:end]


def _require_int(value: int, field_name: str) -> int:
    """Từ chối bool (dù bool kế thừa int trong Python) và các kiểu không phải int."""
    if isinstance(value, bool) or not isinstance(value, int):
        raise TypeError(f"{field_name} must be an int (not bool)")
    return value


def _require_int64(value: int, field_name: str) -> int:
    checked = _require_int(value, field_name)
    if checked < INT64_MIN or checked > INT64_MAX:
        raise OverflowError(f"{field_name} out of int64 range")
    return checked


def _c_div_trunc(a: int, b: int) -> int:
    """Chia nguyên cắt về 0 giống toán tử / trên số nguyên có dấu của C++17."""
    q, r = divmod(abs(a), abs(b))
    _ = r
    return -q if (a < 0) ^ (b < 0) else q


# =============================================================================
# Kiểu hỗ trợ Value Object: Money & DateTime (khớp hợp đồng C++17 để chạy độc lập)
# =============================================================================

class Money:
    """Value Object: Giá trị tiền tệ nguyên không âm trong miền [0, INT64_MAX]."""

    __slots__ = ("_value",)

    def __init__(self, value: int = 0) -> None:
        checked = _require_int(value, "Money value")
        if checked < 0:
            raise ValueError("Gia tri tien am")
        if checked > INT64_MAX:
            raise OverflowError("Gia tri tien vuot gioi han int64")
        self._value: int = checked

    def get_value(self) -> int:
        return self._value

    @property
    def value(self) -> int:
        return self._value

    def __add__(self, other: object) -> Money:
        if not isinstance(other, Money):
            return NotImplemented
        if other._value > INT64_MAX - self._value:
            raise OverflowError("Tran so khi cong tien")
        return Money(self._value + other._value)

    def __sub__(self, other: object) -> Money:
        if not isinstance(other, Money):
            return NotImplemented
        if other._value > self._value:
            raise ValueError("Ket qua tien am")
        return Money(self._value - other._value)

    def __mul__(self, factor: object) -> Money:
        if isinstance(factor, bool) or not isinstance(factor, int):
            return NotImplemented
        if factor < 0:
            raise ValueError("He so nhan am")
        if factor != 0 and self._value > INT64_MAX // factor:
            raise OverflowError("Tran so khi nhan tien")
        return Money(self._value * factor)

    def __eq__(self, other: object) -> bool:
        if not isinstance(other, Money):
            return NotImplemented
        return self._value == other._value

    def __ne__(self, other: object) -> bool:
        if not isinstance(other, Money):
            return NotImplemented
        return self._value != other._value

    def __lt__(self, other: object) -> bool:
        if not isinstance(other, Money):
            return NotImplemented
        return self._value < other._value

    def __le__(self, other: object) -> bool:
        if not isinstance(other, Money):
            return NotImplemented
        return self._value <= other._value

    def __gt__(self, other: object) -> bool:
        if not isinstance(other, Money):
            return NotImplemented
        return self._value > other._value

    def __ge__(self, other: object) -> bool:
        if not isinstance(other, Money):
            return NotImplemented
        return self._value >= other._value

    def __hash__(self) -> int:
        return hash(self._value)

    def __repr__(self) -> str:
        return f"Money({self._value})"


class DateTime:
    """Value Object: Thời điểm dương lịch bất biến trong [1970-01-01 00:00:00, 9999-12-31 23:59:59]."""

    __slots__ = ("_year", "_month", "_day", "_hour", "_minute", "_second")

    MIN_YEAR: int = 1970
    MAX_YEAR: int = 9999
    SECONDS_PER_MINUTE: int = 60
    SECONDS_PER_HOUR: int = 3600
    SECONDS_PER_DAY: int = 86400

    def __init__(
        self,
        year: int,
        month: int,
        day: int,
        hour: int = 0,
        minute: int = 0,
        second: int = 0,
    ) -> None:
        y = _require_int(year, "DateTime year")
        m = _require_int(month, "DateTime month")
        d = _require_int(day, "DateTime day")
        h = _require_int(hour, "DateTime hour")
        mi = _require_int(minute, "DateTime minute")
        s = _require_int(second, "DateTime second")

        if y < self.MIN_YEAR or y > self.MAX_YEAR:
            raise ValueError("DateTime year out of range [1970, 9999]")
        if m < 1 or m > 12:
            raise ValueError("DateTime month out of range [1, 12]")
        max_day = self.days_in_month(y, m)
        if d < 1 or d > max_day:
            raise ValueError("DateTime day out of range for given month/year")
        if h < 0 or h > 23:
            raise ValueError("DateTime hour out of range [0, 23]")
        if mi < 0 or mi > 59:
            raise ValueError("DateTime minute out of range [0, 59]")
        if s < 0 or s > 59:
            raise ValueError("DateTime second out of range [0, 59]")

        self._year: int = y
        self._month: int = m
        self._day: int = d
        self._hour: int = h
        self._minute: int = mi
        self._second: int = s

    @staticmethod
    def is_leap_year(year: int) -> bool:
        y = _require_int(year, "DateTime year")
        return (y % 4 == 0 and y % 100 != 0) or (y % 400 == 0)

    @classmethod
    def days_in_month(cls, year: int, month: int) -> int:
        y = _require_int(year, "DateTime year")
        m = _require_int(month, "DateTime month")
        if m in (1, 3, 5, 7, 8, 10, 12):
            return 31
        if m in (4, 6, 9, 11):
            return 30
        if m == 2:
            return 29 if cls.is_leap_year(y) else 28
        raise ValueError("DateTime month out of range [1, 12]")

    @staticmethod
    def _days_from_civil(y: int, m: int, d: int) -> int:
        yr = y - (1 if m <= 2 else 0)
        era = _c_div_trunc(yr if yr >= 0 else yr - 399, 400)
        yoe = yr - era * 400
        mp = m + (-3 if m > 2 else 9)
        doy = (153 * mp + 2) // 5 + d - 1
        doe = yoe * 365 + yoe // 4 - yoe // 100 + doy
        return era * 146097 + doe - 719468

    @staticmethod
    def _civil_from_days(z: int) -> tuple[int, int, int]:
        z += 719468
        era = _c_div_trunc(z if z >= 0 else z - 146096, 146097)
        doe = z - era * 146097
        yoe = (doe - doe // 1460 + doe // 36524 - doe // 146096) // 365
        yr = yoe + era * 400
        doy = doe - (365 * yoe + yoe // 4 - yoe // 100)
        mp = (5 * doy + 2) // 153
        d = doy - (153 * mp + 2) // 5 + 1
        m = mp + (3 if mp < 10 else -9)
        yr += 1 if m <= 2 else 0
        return (yr, m, d)

    @classmethod
    def _max_epoch_seconds(cls) -> int:
        return cls._days_from_civil(cls.MAX_YEAR, 12, 31) * cls.SECONDS_PER_DAY + (
            cls.SECONDS_PER_DAY - 1
        )

    @classmethod
    def from_epoch_seconds(cls, epoch_seconds: int) -> DateTime:
        sec = _require_int64(epoch_seconds, "DateTime epochSeconds")
        if sec < 0 or sec > cls._max_epoch_seconds():
            raise ValueError("DateTime epochSeconds out of supported range")
        days, sec_of_day = divmod(sec, cls.SECONDS_PER_DAY)
        y, m, d = cls._civil_from_days(days)
        h = sec_of_day // cls.SECONDS_PER_HOUR
        mi = (sec_of_day % cls.SECONDS_PER_HOUR) // cls.SECONDS_PER_MINUTE
        s = sec_of_day % cls.SECONDS_PER_MINUTE
        return cls(y, m, d, h, mi, s)

    @staticmethod
    def _parse_fixed_digits(part: str) -> int:
        value = 0
        for ch in part:
            if ch < "0" or ch > "9":
                raise ValueError("Invalid non-digit character in DateTime string")
            value = value * 10 + (ord(ch) - ord("0"))
        return value

    @classmethod
    def parse(cls, text: str) -> DateTime:
        if not isinstance(text, str):
            raise TypeError("DateTime text must be a str")
        if len(text) == 10:
            if text[4] != "-" or text[7] != "-":
                raise ValueError("Invalid DateTime date separator")
            y = cls._parse_fixed_digits(text[0:4])
            m = cls._parse_fixed_digits(text[5:7])
            d = cls._parse_fixed_digits(text[8:10])
            return cls(y, m, d, 0, 0, 0)
        if len(text) == 19:
            if (
                text[4] != "-"
                or text[7] != "-"
                or text[10] != " "
                or text[13] != ":"
                or text[16] != ":"
            ):
                raise ValueError("Invalid DateTime format; expected YYYY-MM-DD HH:MM:SS")
            y = cls._parse_fixed_digits(text[0:4])
            m = cls._parse_fixed_digits(text[5:7])
            d = cls._parse_fixed_digits(text[8:10])
            h = cls._parse_fixed_digits(text[11:13])
            mi = cls._parse_fixed_digits(text[14:16])
            s = cls._parse_fixed_digits(text[17:19])
            return cls(y, m, d, h, mi, s)
        raise ValueError("Invalid DateTime string length")

    @property
    def year(self) -> int:
        return self._year

    @property
    def month(self) -> int:
        return self._month

    @property
    def day(self) -> int:
        return self._day

    @property
    def hour(self) -> int:
        return self._hour

    @property
    def minute(self) -> int:
        return self._minute

    @property
    def second(self) -> int:
        return self._second

    def to_epoch_seconds(self) -> int:
        days = self._days_from_civil(self._year, self._month, self._day)
        return (
            days * self.SECONDS_PER_DAY
            + self._hour * self.SECONDS_PER_HOUR
            + self._minute * self.SECONDS_PER_MINUTE
            + self._second
        )

    def to_string(self) -> str:
        return (
            f"{self._year:04d}-{self._month:02d}-{self._day:02d} "
            f"{self._hour:02d}:{self._minute:02d}:{self._second:02d}"
        )

    def to_date_string(self) -> str:
        return f"{self._year:04d}-{self._month:02d}-{self._day:02d}"

    def add_seconds(self, seconds: int) -> DateTime:
        delta = _require_int64(seconds, "DateTime seconds")
        current = self.to_epoch_seconds()
        max_sec = self._max_epoch_seconds()
        if delta > 0 and delta > max_sec - current:
            raise ValueError("DateTime addSeconds exceeds maximum supported date")
        if delta < 0 and -current > delta:
            raise ValueError("DateTime addSeconds precedes minimum supported date")
        return self.from_epoch_seconds(current + delta)

    def add_minutes(self, minutes: int) -> DateTime:
        return self._add_scaled(minutes, self.SECONDS_PER_MINUTE, "DateTime addMinutes overflow")

    def add_hours(self, hours: int) -> DateTime:
        return self._add_scaled(hours, self.SECONDS_PER_HOUR, "DateTime addHours overflow")

    def add_days(self, days: int) -> DateTime:
        return self._add_scaled(days, self.SECONDS_PER_DAY, "DateTime addDays overflow")

    def seconds_until(self, other: DateTime) -> int:
        if not isinstance(other, DateTime):
            raise TypeError("other must be a DateTime instance")
        return other.to_epoch_seconds() - self.to_epoch_seconds()

    def days_until(self, other: DateTime) -> int:
        return _c_div_trunc(self.seconds_until(other), self.SECONDS_PER_DAY)

    def calendar_days_until(self, other: DateTime) -> int:
        if not isinstance(other, DateTime):
            raise TypeError("other must be a DateTime instance")
        return self._days_from_civil(other._year, other._month, other._day) - self._days_from_civil(
            self._year, self._month, self._day
        )

    def _add_scaled(self, amount: int, factor: int, message: str) -> DateTime:
        val = _require_int64(amount, "DateTime amount")
        if val > _c_div_trunc(INT64_MAX, factor) or val < _c_div_trunc(INT64_MIN, factor):
            raise ValueError(message)
        return self.add_seconds(val * factor)

    def _as_tuple(self) -> tuple[int, int, int, int, int, int]:
        return (self._year, self._month, self._day, self._hour, self._minute, self._second)

    def __eq__(self, other: object) -> bool:
        if not isinstance(other, DateTime):
            return NotImplemented
        return self._as_tuple() == other._as_tuple()

    def __ne__(self, other: object) -> bool:
        if not isinstance(other, DateTime):
            return NotImplemented
        return self._as_tuple() != other._as_tuple()

    def __lt__(self, other: object) -> bool:
        if not isinstance(other, DateTime):
            return NotImplemented
        return self.to_epoch_seconds() < other.to_epoch_seconds()

    def __le__(self, other: object) -> bool:
        if not isinstance(other, DateTime):
            return NotImplemented
        return self.to_epoch_seconds() <= other.to_epoch_seconds()

    def __gt__(self, other: object) -> bool:
        if not isinstance(other, DateTime):
            return NotImplemented
        return self.to_epoch_seconds() > other.to_epoch_seconds()

    def __ge__(self, other: object) -> bool:
        if not isinstance(other, DateTime):
            return NotImplemented
        return self.to_epoch_seconds() >= other.to_epoch_seconds()

    def __hash__(self) -> int:
        return hash(self._as_tuple())

    def __repr__(self) -> str:
        return f"DateTime({self.to_string()!r})"


# =============================================================================
# 1. Enum đóng: DebitNoteStatus + 4 hàm tiện ích
# =============================================================================

class DebitNoteStatus(Enum):
    """Tập đóng đúng 2 trạng thái phát hành của DebitNote (C-34, C-39, C-40)."""

    Draft = "DRAFT"
    Issued = "ISSUED"


def is_valid_debit_note_status(status: object) -> bool:
    return isinstance(status, DebitNoteStatus)


def debit_note_status_to_string(status: object) -> str:
    if status is DebitNoteStatus.Draft:
        return "DRAFT"
    if status is DebitNoteStatus.Issued:
        return "ISSUED"
    raise ValueError("Invalid DebitNoteStatus enum value")


def debit_note_status_to_display_label(status: object) -> str:
    if status is DebitNoteStatus.Draft:
        return "Chưa phát hành"
    if status is DebitNoteStatus.Issued:
        return "Đã phát hành"
    raise ValueError("Invalid DebitNoteStatus enum value")


def parse_debit_note_status(code: object) -> Optional[DebitNoteStatus]:
    """Phân tích mã chuỗi nghiêm ngặt (phân biệt hoa/thường, không tự trim)."""
    if not isinstance(code, str):
        return None
    if code == "DRAFT":
        return DebitNoteStatus.Draft
    if code == "ISSUED":
        return DebitNoteStatus.Issued
    return None


# =============================================================================
# 2. Value Object: DebitNoteFeeItem
# =============================================================================

class DebitNoteFeeItem:
    """
    Value Object bất biến biểu diễn một khoản phí cấu thành trên DebitNote.
    So sánh bằng theo toàn bộ nội dung giá trị (fee_item_id, label, amount).
    """

    __slots__ = ("_fee_item_id", "_label", "_amount")

    def __init__(self, fee_item_id: str, label: str, amount: Money) -> None:
        normalized_id = _trim_and_require_non_blank(fee_item_id, "DebitNoteFeeItem", "feeItemId")
        normalized_label = _trim_and_require_non_blank(label, "DebitNoteFeeItem", "label")
        if not isinstance(amount, Money):
            raise TypeError("DebitNoteFeeItem amount must be a Money instance")
        self._fee_item_id: str = normalized_id
        self._label: str = normalized_label
        self._amount: Money = amount

    @property
    def fee_item_id(self) -> str:
        return self._fee_item_id

    @property
    def label(self) -> str:
        return self._label

    @property
    def amount(self) -> Money:
        return self._amount

    def __eq__(self, other: object) -> bool:
        if not isinstance(other, DebitNoteFeeItem):
            return NotImplemented
        return (
            self._fee_item_id == other._fee_item_id
            and self._label == other._label
            and self._amount == other._amount
        )

    def __ne__(self, other: object) -> bool:
        if not isinstance(other, DebitNoteFeeItem):
            return NotImplemented
        return not self.__eq__(other)

    def __hash__(self) -> int:
        return hash((self._fee_item_id, self._label, self._amount))

    def __repr__(self) -> str:
        return (
            f"DebitNoteFeeItem(fee_item_id={self._fee_item_id!r}, "
            f"label={self._label!r}, amount={self._amount!r})"
        )


# =============================================================================
# 3. Entity bất biến: AdjustmentNote
# =============================================================================

class AdjustmentNote:
    """
    Entity bất biến biểu diễn phiếu điều chỉnh chi phí gắn với một khoản phí trên DebitNote nháp.
    Invariants (P1 — C-34, C-35, C-49, EC-8, EC-12):
    - adjustment_id, debit_note_id, fee_item_id, reason khác rỗng sau khi cắt khoảng trắng ASCII.
    - adjustment_amount là số nguyên int64 có dấu khác 0; nếu âm thì |adjustment_amount| <= original_fee_amount;
      nếu dương thì original_fee_amount + adjustment_amount không tràn INT64_MAX.
    - Bất biến sau khởi tạo; Entity equality so sánh theo adjustment_id.
    """

    __slots__ = (
        "_adjustment_id",
        "_debit_note_id",
        "_fee_item_id",
        "_adjustment_amount",
        "_reason",
        "_created_at",
    )

    def __init__(
        self,
        adjustment_id: str,
        debit_note_id: str,
        fee_item_id: str,
        adjustment_amount: int,
        original_fee_amount: Money,
        reason: str,
        created_at: DateTime,
    ) -> None:
        norm_adj_id = _trim_and_require_non_blank(adjustment_id, "AdjustmentNote", "adjustmentId")
        norm_dn_id = _trim_and_require_non_blank(debit_note_id, "AdjustmentNote", "debitNoteId")
        norm_fee_id = _trim_and_require_non_blank(fee_item_id, "AdjustmentNote", "feeItemId")
        checked_amount = _require_int64(adjustment_amount, "AdjustmentNote adjustmentAmount")
        if not isinstance(original_fee_amount, Money):
            raise TypeError("AdjustmentNote originalFeeAmount must be a Money instance")
        norm_reason = _trim_and_require_non_blank(reason, "AdjustmentNote", "reason")
        if not isinstance(created_at, DateTime):
            raise TypeError("AdjustmentNote createdAt must be a DateTime instance")

        if checked_amount == 0:
            raise ValueError("AdjustmentNote adjustmentAmount must be non-zero")

        original_value = original_fee_amount.value
        if checked_amount < 0:
            if checked_amount < -original_value:
                raise ValueError(
                    "AdjustmentNote negative adjustment exceeds original fee item amount"
                )
        elif checked_amount > INT64_MAX - original_value:
            raise OverflowError("AdjustmentNote positive adjustment overflows Money range")

        self._adjustment_id: str = norm_adj_id
        self._debit_note_id: str = norm_dn_id
        self._fee_item_id: str = norm_fee_id
        self._adjustment_amount: int = checked_amount
        self._reason: str = norm_reason
        self._created_at: DateTime = created_at

    @property
    def adjustment_id(self) -> str:
        return self._adjustment_id

    @property
    def debit_note_id(self) -> str:
        return self._debit_note_id

    @property
    def fee_item_id(self) -> str:
        return self._fee_item_id

    @property
    def adjustment_amount(self) -> int:
        return self._adjustment_amount

    @property
    def reason(self) -> str:
        return self._reason

    @property
    def created_at(self) -> DateTime:
        return self._created_at

    def __eq__(self, other: object) -> bool:
        if not isinstance(other, AdjustmentNote):
            return NotImplemented
        return self._adjustment_id == other._adjustment_id

    def __ne__(self, other: object) -> bool:
        if not isinstance(other, AdjustmentNote):
            return NotImplemented
        return self._adjustment_id != other._adjustment_id

    def __hash__(self) -> int:
        return hash(self._adjustment_id)

    def __repr__(self) -> str:
        return (
            f"AdjustmentNote(adjustment_id={self._adjustment_id!r}, "
            f"debit_note_id={self._debit_note_id!r}, fee_item_id={self._fee_item_id!r}, "
            f"adjustment_amount={self._adjustment_amount})"
        )


# =============================================================================
# 4. Entity chính: DebitNote (Non-copyable, Composition + Snapshot)
# =============================================================================

class DebitNote:
    """
    Entity đại diện chứng từ tổng hợp chi phí của một Lô hàng.
    Invariants (P1 — C-31..C-40, EC-11..EC-14, YCTC5):
    - debit_note_id và shipment_id khác rỗng sau cắt khoảng trắng ASCII; bất biến sau khởi tạo.
    - Danh sách fee_items không rỗng, không trùng fee_item_id, tổng ban đầu > Money(0).
    - Trạng thái đóng {Draft, Issued}. Khởi tạo luôn ở Draft với adjustments rỗng.
    - C-36: Trên cùng một fee_item_id chỉ áp dụng AdjustmentNote mới nhất (không cộng dồn).
    - C-37, C-39, C-40: create_issued_snapshot() chỉ thành công trên Draft khi tổng sau điều chỉnh
      > Money(0), trả về DebitNote Issued mới bất biến hoàn toàn, không sửa bản nháp gốc.
    - YCTC5: can_revoke_draft() chỉ True khi Draft và không còn AdjustmentNote phụ thuộc.
    - Không cho phép copy (__copy__/__deepcopy__ ném TypeError tương ứng Copy = delete ở C++17).
    - Entity equality so sánh theo debit_note_id.
    """

    __slots__ = (
        "_debit_note_id",
        "_shipment_id",
        "_status",
        "_created_at",
        "_issued_at",
        "_source_draft_id",
        "_fee_items",
        "_adjustments",
    )

    def __init__(
        self,
        debit_note_id: str,
        shipment_id: str,
        created_at: DateTime,
        fee_items: Iterable[DebitNoteFeeItem],
    ) -> None:
        norm_dn_id = _trim_and_require_non_blank(debit_note_id, "DebitNote", "debitNoteId")
        norm_shp_id = _trim_and_require_non_blank(shipment_id, "DebitNote", "shipmentId")
        if not isinstance(created_at, DateTime):
            raise TypeError("DebitNote createdAt must be a DateTime instance")
        if isinstance(fee_items, (str, bytes)):
            raise TypeError("DebitNote feeItems must be an iterable of DebitNoteFeeItem")

        items_list: list[DebitNoteFeeItem] = []
        seen_fee_ids: set[str] = set()
        initial_total = Money(0)
        for item in fee_items:
            if not isinstance(item, DebitNoteFeeItem):
                raise TypeError("Every element of feeItems must be a DebitNoteFeeItem")
            if item.fee_item_id in seen_fee_ids:
                raise ValueError(f"DebitNote duplicate feeItemId: {item.fee_item_id}")
            seen_fee_ids.add(item.fee_item_id)
            initial_total = initial_total + item.amount
            items_list.append(item)

        if not items_list:
            raise ValueError("DebitNote requires at least one fee item")
        if initial_total <= Money(0):
            raise ValueError("DebitNote initial total must be strictly positive")

        self._debit_note_id: str = norm_dn_id
        self._shipment_id: str = norm_shp_id
        self._status: DebitNoteStatus = DebitNoteStatus.Draft
        self._created_at: DateTime = created_at
        self._issued_at: Optional[DateTime] = None
        self._source_draft_id: Optional[str] = None
        self._fee_items: tuple[DebitNoteFeeItem, ...] = tuple(items_list)
        self._adjustments: list[AdjustmentNote] = []

    @classmethod
    def _create_issued_internal(
        cls,
        issued_debit_note_id: str,
        shipment_id: str,
        created_at: DateTime,
        issued_at: DateTime,
        source_draft_id: str,
        fee_items: tuple[DebitNoteFeeItem, ...],
        effective_adjustments: list[AdjustmentNote],
    ) -> DebitNote:
        """Tương đương private constructor tạo bản chụp Issued trong C++17."""
        instance = cls.__new__(cls)
        instance._debit_note_id = issued_debit_note_id
        instance._shipment_id = shipment_id
        instance._status = DebitNoteStatus.Issued
        instance._created_at = created_at
        instance._issued_at = issued_at
        instance._source_draft_id = source_draft_id
        instance._fee_items = fee_items
        instance._adjustments = list(effective_adjustments)
        return instance

    # Cưỡng chế non-copyable tương ứng DebitNote(const DebitNote&) = delete
    def __copy__(self) -> DebitNote:
        raise TypeError("DebitNote is non-copyable; use create_issued_snapshot() to issue")

    def __deepcopy__(self, memo: dict[int, object]) -> DebitNote:
        raise TypeError("DebitNote is non-copyable; use create_issued_snapshot() to issue")

    @property
    def debit_note_id(self) -> str:
        return self._debit_note_id

    @property
    def shipment_id(self) -> str:
        return self._shipment_id

    @property
    def status(self) -> DebitNoteStatus:
        return self._status

    @property
    def is_draft(self) -> bool:
        return self._status is DebitNoteStatus.Draft

    @property
    def is_issued(self) -> bool:
        return self._status is DebitNoteStatus.Issued

    @property
    def created_at(self) -> DateTime:
        return self._created_at

    @property
    def issued_at(self) -> Optional[DateTime]:
        return self._issued_at

    @property
    def source_draft_id(self) -> Optional[str]:
        return self._source_draft_id

    @property
    def fee_items(self) -> tuple[DebitNoteFeeItem, ...]:
        return self._fee_items

    @property
    def adjustments(self) -> tuple[AdjustmentNote, ...]:
        """Trả về tuple bất biến để chặn sửa lén danh sách nội bộ từ bên ngoài."""
        return tuple(self._adjustments)

    def find_fee_item(self, fee_item_id: str) -> Optional[DebitNoteFeeItem]:
        if not isinstance(fee_item_id, str):
            return None
        for item in self._fee_items:
            if item.fee_item_id == fee_item_id:
                return item
        return None

    def has_fee_item(self, fee_item_id: str) -> bool:
        return self.find_fee_item(fee_item_id) is not None

    def has_adjustment(self, adjustment_id: str) -> bool:
        if not isinstance(adjustment_id, str):
            return False
        return any(adj.adjustment_id == adjustment_id for adj in self._adjustments)

    def calculate_initial_total(self) -> Money:
        total = Money(0)
        for item in self._fee_items:
            total = total + item.amount
        return total

    def effective_adjustments(self) -> tuple[AdjustmentNote, ...]:
        result: list[AdjustmentNote] = []
        for item in self._fee_items:
            latest = self._find_latest_adjustment_for_fee(self._adjustments, item.fee_item_id)
            if latest is not None:
                result.append(latest)
        return tuple(result)

    def calculate_adjusted_fee_items(self) -> tuple[DebitNoteFeeItem, ...]:
        adjusted: list[DebitNoteFeeItem] = []
        for item in self._fee_items:
            latest = self._find_latest_adjustment_for_fee(self._adjustments, item.fee_item_id)
            if latest is None:
                adjusted.append(item)
            else:
                updated_amount = self._apply_adjustment_to_fee(
                    item.amount, latest.adjustment_amount
                )
                adjusted.append(DebitNoteFeeItem(item.fee_item_id, item.label, updated_amount))
        return tuple(adjusted)

    def calculate_adjusted_total(self) -> Money:
        total = Money(0)
        for item in self._fee_items:
            latest = self._find_latest_adjustment_for_fee(self._adjustments, item.fee_item_id)
            item_amount = (
                item.amount
                if latest is None
                else self._apply_adjustment_to_fee(item.amount, latest.adjustment_amount)
            )
            total = total + item_amount
        return total

    def add_adjustment(self, adjustment: AdjustmentNote) -> None:
        if not isinstance(adjustment, AdjustmentNote):
            raise TypeError("adjustment must be an AdjustmentNote instance")
        if self._status is not DebitNoteStatus.Draft:
            raise InvalidDebitNoteStateError("Cannot add AdjustmentNote to an issued DebitNote")
        if adjustment.debit_note_id != self._debit_note_id:
            raise ValueError("AdjustmentNote debitNoteId does not match this DebitNote")
        if self.has_adjustment(adjustment.adjustment_id):
            raise ValueError(f"Duplicate AdjustmentNote adjustmentId: {adjustment.adjustment_id}")

        fee_item = self.find_fee_item(adjustment.fee_item_id)
        if fee_item is None:
            raise ValueError(
                f"AdjustmentNote references non-existent feeItemId: {adjustment.fee_item_id}"
            )

        adjusted_fee_amount = self._apply_adjustment_to_fee(
            fee_item.amount, adjustment.adjustment_amount
        )

        # Kiểm tra trước nguy cơ tràn tổng tiền Money (strong exception safety)
        simulated_total = Money(0)
        for item in self._fee_items:
            effective_amount = item.amount
            current_latest = self._find_latest_adjustment_for_fee(
                self._adjustments, item.fee_item_id
            )
            if item.fee_item_id == adjustment.fee_item_id:
                if current_latest is None or adjustment.created_at >= current_latest.created_at:
                    effective_amount = adjusted_fee_amount
                else:
                    effective_amount = self._apply_adjustment_to_fee(
                        item.amount, current_latest.adjustment_amount
                    )
            elif current_latest is not None:
                effective_amount = self._apply_adjustment_to_fee(
                    item.amount, current_latest.adjustment_amount
                )
            simulated_total = simulated_total + effective_amount
        _ = simulated_total

        self._adjustments.append(adjustment)

    def remove_adjustment(self, adjustment_id: str) -> AdjustmentNote:
        if not isinstance(adjustment_id, str):
            raise TypeError("adjustmentId must be a str")
        if self._status is not DebitNoteStatus.Draft:
            raise InvalidDebitNoteStateError(
                "Cannot remove AdjustmentNote from an issued DebitNote"
            )
        for idx, adj in enumerate(self._adjustments):
            if adj.adjustment_id == adjustment_id:
                return self._adjustments.pop(idx)
        raise ValueError(f"AdjustmentNote not found: {adjustment_id}")

    def can_revoke_draft(self) -> bool:
        return self._status is DebitNoteStatus.Draft and len(self._adjustments) == 0

    def create_issued_snapshot(self, issued_debit_note_id: str, issued_at: DateTime) -> DebitNote:
        if self._status is not DebitNoteStatus.Draft:
            raise InvalidDebitNoteStateError(
                "Cannot create issued snapshot from an already issued DebitNote"
            )

        normalized_issued_id = _trim_and_require_non_blank(
            issued_debit_note_id, "DebitNote", "issuedDebitNoteId"
        )
        if normalized_issued_id == self._debit_note_id:
            raise ValueError(
                "Issued DebitNote must have a new debitNoteId distinct from draft debitNoteId"
            )
        if not isinstance(issued_at, DateTime):
            raise TypeError("DebitNote issuedAt must be a DateTime instance")
        if issued_at < self._created_at:
            raise ValueError("DebitNote issuedAt cannot precede createdAt")

        final_total = self.calculate_adjusted_total()
        if final_total <= Money(0):
            raise InvalidDebitNoteStateError(
                "Cannot issue DebitNote when adjusted total is not strictly positive"
            )

        return DebitNote._create_issued_internal(
            issued_debit_note_id=normalized_issued_id,
            shipment_id=self._shipment_id,
            created_at=self._created_at,
            issued_at=issued_at,
            source_draft_id=self._debit_note_id,
            fee_items=self._fee_items,
            effective_adjustments=list(self.effective_adjustments()),
        )

    def __eq__(self, other: object) -> bool:
        if not isinstance(other, DebitNote):
            return NotImplemented
        return self._debit_note_id == other._debit_note_id

    def __ne__(self, other: object) -> bool:
        if not isinstance(other, DebitNote):
            return NotImplemented
        return self._debit_note_id != other._debit_note_id

    def __hash__(self) -> int:
        return hash(self._debit_note_id)

    def __repr__(self) -> str:
        return (
            f"DebitNote(debit_note_id={self._debit_note_id!r}, "
            f"shipment_id={self._shipment_id!r}, status={self._status.value!r})"
        )

    @staticmethod
    def _find_latest_adjustment_for_fee(
        adjustments: list[AdjustmentNote],
        fee_item_id: str,
    ) -> Optional[AdjustmentNote]:
        latest: Optional[AdjustmentNote] = None
        for adj in adjustments:
            if adj.fee_item_id != fee_item_id:
                continue
            if latest is None or adj.created_at >= latest.created_at:
                latest = adj
        return latest

    @staticmethod
    def _apply_adjustment_to_fee(original_amount: Money, adjustment_amount: int) -> Money:
        if adjustment_amount == 0:
            raise ValueError("Adjustment amount must be non-zero")
        original_value = original_amount.value
        if adjustment_amount < 0:
            if adjustment_amount < -original_value:
                raise ValueError("Negative adjustment exceeds original fee item amount")
            return Money(original_value + adjustment_amount)
        if adjustment_amount > INT64_MAX - original_value:
            raise OverflowError("Positive adjustment overflows Money range")
        return Money(original_value + adjustment_amount)
