"""Python 3 translation of logistics::Money.

Author: Pham Phuong Vy
Preserves 100% of the C++17 contracts from:
- include/domain/fees/Money.h
- src/domain/fees/Money.cpp

Pure Python 3 standard library (no third-party dependencies).
"""

from __future__ import annotations

from typing import Dict, final

__all__ = [
    "INT64_MAX",
    "require_strict_int",
    "Money",
]

# Upper bound of C++17 std::int64_t (2^63 - 1).
INT64_MAX: int = (1 << 63) - 1


def require_strict_int(value: object, field_name: str) -> int:
    """Validate that value is an exact int (explicitly rejecting bool).

    In Python, bool is a subclass of int (isinstance(True, int) is True),
    so bool must be rejected explicitly to preserve C++17 static type safety.
    """
    if isinstance(value, bool) or not isinstance(value, int):
        raise TypeError(f"{field_name} must be an int (not bool).")
    return value


@final
class Money:
    """Immutable Value Object representing a non-negative 64-bit integer monetary value.

    Invariants (P1 / C-04):
    - 0 <= value <= INT64_MAX (matches non-negative std::int64_t).
    - Immutable after construction; arithmetic operators (+, -, *) always return
      a new Money instance without mutating operands.
    - Explicit type safety: never implicitly coerces int/float/bool/duck-typed
      objects to Money.
    - Value equality and total ordering (==, !=, <, <=, >, >=) compare _value only,
      with __hash__ consistent with __eq__.
    - Note on Python encapsulation: __slots__, read-only @property, and locked
      __setattr__/__delattr__ guard against normal mutation, though Python as a
      dynamic language cannot strictly prevent deliberate object.__setattr__ calls.
    """

    __slots__ = ("_value",)

    def __init__(self, value: int = 0) -> None:
        checked = require_strict_int(value, "value")
        if checked < 0:
            raise ValueError("Gia tri tien am")
        if checked > INT64_MAX:
            raise OverflowError("Gia tri tien vuot gioi han int64")
        object.__setattr__(self, "_value", checked)

    def __setattr__(self, name: str, value: object) -> None:
        raise AttributeError("Money is immutable and does not allow attribute assignment.")

    def __delattr__(self, name: str) -> None:
        raise AttributeError("Money is immutable and does not allow attribute deletion.")

    @property
    def value(self) -> int:
        return self._value

    def get_value(self) -> int:
        """Mirror C++17 Money::getValue() const noexcept."""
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
        if factor > INT64_MAX:
            raise OverflowError("He so nhan vuot gioi han int64")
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

    def __copy__(self) -> Money:
        return Money(self._value)

    def __deepcopy__(self, memo: Dict[int, object]) -> Money:
        cloned = Money(self._value)
        memo[id(self)] = cloned
        return cloned

    def __repr__(self) -> str:
        return f"Money({self._value})"
