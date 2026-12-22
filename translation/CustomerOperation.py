"""Python 3 translation of logistics::CustomerOperation & CustomerOperationStatus.

Preserves 100% of the C++17 contracts from:
- include/domain/customer/CustomerOperationStatus.h
- include/domain/customer/CustomerOperation.h
- src/domain/customer/CustomerOperation.cpp
- include/domain/common/StringUtils.h
"""

from __future__ import annotations

from enum import Enum
from typing import Dict, Optional

__all__ = [
    "CustomerOperationStatus",
    "InvalidStateTransitionError",
    "is_ascii_whitespace",
    "trim_ascii",
    "require_identifier",
    "is_valid_customer_operation_status",
    "is_terminal_customer_operation_status",
    "to_string",
    "parse_customer_operation_status",
    "CustomerOperation",
]

# Exact 6 ASCII whitespace characters from logistics::text::isAsciiWhitespace.
# Do NOT use str.strip() / str.isspace() because Python treats Unicode spaces
# such as U+00A0 (NBSP) as whitespace, which would diverge from C++17.
_ASCII_WHITESPACE = frozenset((" ", "\t", "\n", "\r", "\f", "\v"))


def is_ascii_whitespace(ch: str) -> bool:
    """Return True iff ch is one of the 6 standard ASCII whitespace characters."""
    return len(ch) == 1 and ch in _ASCII_WHITESPACE


def trim_ascii(value: str) -> str:
    """Trim leading and trailing ASCII whitespace only (locale-independent)."""
    if not isinstance(value, str):
        raise TypeError("value must be a str.")

    start = 0
    end = len(value)
    while start < end and value[start] in _ASCII_WHITESPACE:
        start += 1
    while end > start and value[end - 1] in _ASCII_WHITESPACE:
        end -= 1
    return value[start:end]


def require_identifier(value: str, field_name: str) -> str:
    """Trim ASCII whitespace; reject non-str, empty/blank, or internal ASCII whitespace.

    Mirrors logistics::text::requireIdentifier(value, fieldName):
    - Non-str input -> TypeError (guards Python's dynamic typing).
    - Empty or ASCII-whitespace-only -> ValueError (maps to std::invalid_argument).
    - Contains internal ASCII whitespace -> ValueError (maps to std::invalid_argument).
    """
    if not isinstance(value, str):
        raise TypeError(f"{field_name} must be a str.")

    trimmed = trim_ascii(value)
    if not trimmed:
        raise ValueError(f"{field_name} must not be empty or whitespace.")

    for ch in trimmed:
        if ch in _ASCII_WHITESPACE:
            raise ValueError(f"{field_name} must not contain internal whitespace.")

    return trimmed


class InvalidStateTransitionError(RuntimeError):
    """Raised when a CustomerOperation state transition violates the state machine.

    Maps to C++17 std::logic_error, kept distinct from ValueError
    (std::invalid_argument) and TypeError (runtime type mismatch).
    """


class CustomerOperationStatus(Enum):
    """Closed 4-state set for CustomerOperation (C1-12, C1-13), distinct from ShipmentStatus."""

    InProgress = "InProgress"
    Completed = "Completed"
    CancelledPendingDebitNote = "CancelledPendingDebitNote"
    Cancelled = "Cancelled"


_STATUS_BY_NAME: Dict[str, CustomerOperationStatus] = {
    status.value: status for status in CustomerOperationStatus
}

_TERMINAL_STATUSES = frozenset(
    (CustomerOperationStatus.Completed, CustomerOperationStatus.Cancelled)
)


def is_valid_customer_operation_status(status: object) -> bool:
    """Return True iff status is one of the 4 closed CustomerOperationStatus members."""
    return isinstance(status, CustomerOperationStatus)


def is_terminal_customer_operation_status(status: object) -> bool:
    """Return True iff status is Completed or Cancelled."""
    return isinstance(status, CustomerOperationStatus) and status in _TERMINAL_STATUSES


def to_string(status: object) -> str:
    """Return the canonical name for a valid status, or empty string if invalid."""
    if isinstance(status, CustomerOperationStatus):
        return status.value
    return ""


def parse_customer_operation_status(value: object) -> Optional[CustomerOperationStatus]:
    """Strictly parse a status filter string (EC1-13).

    Exact case-sensitive match without trimming; returns None for any non-str
    or value outside the 4 valid constants.
    """
    if not isinstance(value, str):
        return None
    return _STATUS_BY_NAME.get(value)


class CustomerOperation:
    """Entity tracking a customer's operation lifecycle linked to a Booking by ID.

    Invariants (P1 / C1-0, C1-10, C1-12..C1-17):
    - customer_id and booking_id are non-blank ASCII-trimmed identifiers without
      internal ASCII whitespace, immutable after construction.
    - Always initialized to InProgress with issued_debit_note_id = None.
    - Cross-field invariant:
        * InProgress or CancelledPendingDebitNote <=> issued_debit_note_id is None.
        * Completed or Cancelled <=> issued_debit_note_id is a valid non-empty str.
    - Exactly 3 unidirectional transitions; completely immutable once terminal.
    - Entity equality compares booking_id only; __hash__ is consistent with __eq__.
    """

    __slots__ = ("_customer_id", "_booking_id", "_status", "_issued_debit_note_id")

    def __init__(self, customer_id: str, booking_id: str) -> None:
        self._customer_id: str = require_identifier(customer_id, "customerId")
        self._booking_id: str = require_identifier(booking_id, "bookingId")
        self._status: CustomerOperationStatus = CustomerOperationStatus.InProgress
        self._issued_debit_note_id: Optional[str] = None

    @property
    def customer_id(self) -> str:
        return self._customer_id

    @property
    def booking_id(self) -> str:
        return self._booking_id

    @property
    def status(self) -> CustomerOperationStatus:
        return self._status

    @property
    def issued_debit_note_id(self) -> Optional[str]:
        return self._issued_debit_note_id

    def is_terminal(self) -> bool:
        return is_terminal_customer_operation_status(self._status)

    def mark_cancelled_pending_debit_note(self) -> None:
        """Transition InProgress -> CancelledPendingDebitNote."""
        if self._status is not CustomerOperationStatus.InProgress:
            raise InvalidStateTransitionError(
                "markCancelledPendingDebitNote is only allowed from InProgress."
            )
        self._status = CustomerOperationStatus.CancelledPendingDebitNote

    def mark_completed(self, debit_note_id: str) -> None:
        """Transition InProgress -> Completed with a valid issued debit_note_id."""
        if self._status is not CustomerOperationStatus.InProgress:
            raise InvalidStateTransitionError(
                "markCompleted is only allowed from InProgress."
            )
        validated_debit_note_id = require_identifier(debit_note_id, "debitNoteId")

        self._issued_debit_note_id = validated_debit_note_id
        self._status = CustomerOperationStatus.Completed

    def mark_cancelled(self, debit_note_id: str) -> None:
        """Transition CancelledPendingDebitNote -> Cancelled with a valid debit_note_id."""
        if self._status is not CustomerOperationStatus.CancelledPendingDebitNote:
            raise InvalidStateTransitionError(
                "markCancelled is only allowed from CancelledPendingDebitNote."
            )
        validated_debit_note_id = require_identifier(debit_note_id, "debitNoteId")

        self._issued_debit_note_id = validated_debit_note_id
        self._status = CustomerOperationStatus.Cancelled

    def clone(self) -> CustomerOperation:
        """Return an independent working-copy preserving all 4 fields (anti-aliasing)."""
        cls = type(self)
        cloned = cls.__new__(cls)
        cloned._customer_id = self._customer_id
        cloned._booking_id = self._booking_id
        cloned._status = self._status
        cloned._issued_debit_note_id = self._issued_debit_note_id
        return cloned

    def __copy__(self) -> CustomerOperation:
        return self.clone()

    def __deepcopy__(self, memo: Dict[int, object]) -> CustomerOperation:
        cloned = self.clone()
        memo[id(self)] = cloned
        return cloned

    def __eq__(self, other: object) -> bool:
        if not isinstance(other, CustomerOperation):
            return NotImplemented
        return self._booking_id == other._booking_id

    def __ne__(self, other: object) -> bool:
        if not isinstance(other, CustomerOperation):
            return NotImplemented
        return self._booking_id != other._booking_id

    def __hash__(self) -> int:
        # booking_id is immutable after construction and is the sole key in __eq__.
        return hash(self._booking_id)

    def __repr__(self) -> str:
        return (
            f"CustomerOperation(customer_id={self._customer_id!r}, "
            f"booking_id={self._booking_id!r}, "
            f"status={self._status.name}, "
            f"issued_debit_note_id={self._issued_debit_note_id!r})"
        )
