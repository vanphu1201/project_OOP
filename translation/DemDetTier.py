"""Python 3 translation of logistics::DemDetTier.

Author: Pham Phuong Vy
Preserves 100% of the C++17 contracts from:
- include/domain/fees/DemDetTier.h
- src/domain/fees/DemDetTier.cpp

Pure Python 3 standard library (no third-party dependencies).
"""

from __future__ import annotations

import copy
from typing import Dict, Optional, final

try:
    from .Money import INT64_MAX, Money, require_strict_int
except ImportError:
    from Money import INT64_MAX, Money, require_strict_int

__all__ = [
    "DemDetTier",
]


@final
class DemDetTier:
    """Immutable Value Object representing one progressive DEM/DET overdue-day tier.

    Both start_day and end_day bounds are inclusive (C-29).
    end_day = None represents the unbounded final tier (std::nullopt in C++17).

    Invariants (P1 / C-29):
    - start_day is an int > 0 (within 64-bit bounds).
    - end_day is None or an int >= start_day (within 64-bit bounds).
    - daily_rate is strictly a Money instance > Money(0) (no implicit int coercion).
    - Immutable after construction; unidirectional references only (no cyclic GC refs).
    - Continuity/monotonicity across multiple tiers remains Tariff's responsibility.
    - Value equality compares (start_day, end_day, daily_rate) with matching __hash__.
    """

    __slots__ = ("_start_day", "_end_day", "_daily_rate")

    def __init__(
        self,
        start_day: int,
        end_day: Optional[int],
        daily_rate: Money,
    ) -> None:
        checked_start = require_strict_int(start_day, "startDay")
        if checked_start > INT64_MAX:
            raise OverflowError("startDay vuot gioi han int64")

        checked_end: Optional[int]
        if end_day is None:
            checked_end = None
        else:
            checked_end = require_strict_int(end_day, "endDay")
            if checked_end > INT64_MAX:
                raise OverflowError("endDay vuot gioi han int64")

        if not isinstance(daily_rate, Money):
            raise TypeError("dailyRate must be a Money instance.")

        if (
            checked_start <= 0
            or (checked_end is not None and checked_end < checked_start)
            or daily_rate <= Money(0)
        ):
            raise ValueError("Bac phi khong hop le")

        object.__setattr__(self, "_start_day", checked_start)
        object.__setattr__(self, "_end_day", checked_end)
        object.__setattr__(self, "_daily_rate", daily_rate)

    def __setattr__(self, name: str, value: object) -> None:
        raise AttributeError("DemDetTier is immutable and does not allow attribute assignment.")

    def __delattr__(self, name: str) -> None:
        raise AttributeError("DemDetTier is immutable and does not allow attribute deletion.")

    @property
    def start_day(self) -> int:
        return self._start_day

    @property
    def end_day(self) -> Optional[int]:
        return self._end_day

    @property
    def daily_rate(self) -> Money:
        return self._daily_rate

    def get_start_day(self) -> int:
        """Mirror C++17 DemDetTier::getStartDay() const noexcept."""
        return self._start_day

    def get_end_day(self) -> Optional[int]:
        """Mirror C++17 DemDetTier::getEndDay() const noexcept."""
        return self._end_day

    def get_daily_rate(self) -> Money:
        """Mirror C++17 DemDetTier::getDailyRate() const noexcept."""
        return self._daily_rate

    def count_days(self, overdue_days: int) -> int:
        """Count the number of overdue days falling within this tier (both ends inclusive).

        Mirrors C++17 DemDetTier::countDays(std::int64_t overdueDays) const.
        """
        checked_overdue = require_strict_int(overdue_days, "overdueDays")
        if checked_overdue < 0:
            raise ValueError("So ngay vuot am")
        if checked_overdue > INT64_MAX:
            raise OverflowError("overdueDays vuot gioi han int64")
        if checked_overdue < self._start_day:
            return 0
        last = (
            min(checked_overdue, self._end_day)
            if self._end_day is not None
            else checked_overdue
        )
        return last - self._start_day + 1

    def calculate_fee(self, overdue_days: int) -> Money:
        """Calculate the fee for overdue_days in this tier by delegating to Money.__mul__.

        Mirrors C++17 DemDetTier::calculateFee(std::int64_t overdueDays) const.
        Inherits Money's 64-bit overflow check automatically.
        """
        return self._daily_rate * self.count_days(overdue_days)

    def __eq__(self, other: object) -> bool:
        if not isinstance(other, DemDetTier):
            return NotImplemented
        return (
            self._start_day == other._start_day
            and self._end_day == other._end_day
            and self._daily_rate == other._daily_rate
        )

    def __ne__(self, other: object) -> bool:
        if not isinstance(other, DemDetTier):
            return NotImplemented
        return not self.__eq__(other)

    def __hash__(self) -> int:
        return hash((self._start_day, self._end_day, self._daily_rate))

    def __copy__(self) -> DemDetTier:
        return DemDetTier(
            self._start_day,
            self._end_day,
            copy.copy(self._daily_rate),
        )

    def __deepcopy__(self, memo: Dict[int, object]) -> DemDetTier:
        cloned = DemDetTier(
            self._start_day,
            self._end_day,
            copy.deepcopy(self._daily_rate, memo),
        )
        memo[id(self)] = cloned
        return cloned

    def __repr__(self) -> str:
        return (
            f"DemDetTier(start_day={self._start_day!r}, "
            f"end_day={self._end_day!r}, "
            f"daily_rate={self._daily_rate!r})"
        )
