"""Python 3 translation of logistics::AffectedObjectChange & logistics::UndoResult.

Preserves 100% of the C++17 contracts from:
- include/domain/audit/AuditLogEntry.h (AffectedObjectChange)
- include/domain/undo/UndoResult.h
- src/domain/undo/UndoResult.cpp
"""

from __future__ import annotations

from typing import Any, Iterable, Tuple

__all__ = [
    "AffectedObjectChange",
    "UndoResult",
]

# Exact 6 ASCII whitespace characters (matches C++17 classic-locale std::isspace).
_ASCII_WHITESPACE = frozenset((" ", "\t", "\n", "\r", "\f", "\v"))
_FACTORY_TOKEN = object()


def _is_blank_ascii(value: str) -> bool:
    return not value or all(ch in _ASCII_WHITESPACE for ch in value)


def _require_non_blank_str(value: Any, field_name: str) -> str:
    if not isinstance(value, str):
        raise TypeError(f"{field_name} must be a str.")
    if _is_blank_ascii(value):
        raise ValueError(f"{field_name} must not be empty or whitespace.")
    return value


def _require_str(value: Any, field_name: str) -> str:
    if not isinstance(value, str):
        raise TypeError(f"{field_name} must be a str.")
    return value


class AffectedObjectChange:
    """Immutable Value Object representing a before/after snapshot of one object."""

    __slots__ = ("_object_type", "_object_id", "_before_value", "_after_value")

    def __init__(
        self,
        object_type: str,
        object_id: str,
        before_value: str,
        after_value: str,
    ) -> None:
        ot = _require_non_blank_str(object_type, "object_type")
        oid = _require_non_blank_str(object_id, "object_id")
        bv = _require_str(before_value, "before_value")
        av = _require_str(after_value, "after_value")

        object.__setattr__(self, "_object_type", ot)
        object.__setattr__(self, "_object_id", oid)
        object.__setattr__(self, "_before_value", bv)
        object.__setattr__(self, "_after_value", av)

    def __setattr__(self, name: str, value: Any) -> None:
        raise AttributeError("AffectedObjectChange is immutable.")

    def __delattr__(self, name: str) -> None:
        raise AttributeError("AffectedObjectChange is immutable.")

    @property
    def object_type(self) -> str:
        return self._object_type

    @property
    def object_id(self) -> str:
        return self._object_id

    @property
    def before_value(self) -> str:
        return self._before_value

    @property
    def after_value(self) -> str:
        return self._after_value

    def __eq__(self, other: object) -> bool:
        if not isinstance(other, AffectedObjectChange):
            return NotImplemented
        return (
            self._object_type == other._object_type
            and self._object_id == other._object_id
            and self._before_value == other._before_value
            and self._after_value == other._after_value
        )

    def __ne__(self, other: object) -> bool:
        eq = self.__eq__(other)
        return NotImplemented if eq is NotImplemented else not eq

    def __hash__(self) -> int:
        return hash((self._object_type, self._object_id, self._before_value, self._after_value))

    def __repr__(self) -> str:
        return (
            f"AffectedObjectChange(object_type={self._object_type!r}, "
            f"object_id={self._object_id!r}, before_value={self._before_value!r}, "
            f"after_value={self._after_value!r})"
        )


class UndoResult:
    """Immutable Value Object representing the outcome of an undo operation.

    Mirrors C++17 private constructor + static factory methods:
    call UndoResult.success(...) or UndoResult.failure(...) only.
    """

    __slots__ = ("_succeeded", "_operation_type", "_affected_objects", "_rejection_reason")

    def __init__(
        self,
        succeeded: bool,
        operation_type: str,
        affected_objects: Iterable[AffectedObjectChange],
        rejection_reason: str,
        *,
        _token: object = None,
    ) -> None:
        if _token is not _FACTORY_TOKEN:
            raise TypeError(
                "UndoResult cannot be constructed directly; use UndoResult.success() or UndoResult.failure()."
            )
        if not isinstance(succeeded, bool):
            raise TypeError("succeeded must be a bool.")

        op_type = _require_non_blank_str(operation_type, "operation_type")
        reason = _require_str(rejection_reason, "rejection_reason")

        if isinstance(affected_objects, (str, bytes)):
            raise TypeError("affected_objects must be a sequence/iterable of AffectedObjectChange.")
        items: Tuple[AffectedObjectChange, ...] = tuple(affected_objects)
        if not items:
            raise ValueError("UndoResult must contain at least one affected object.")
        for item in items:
            if not isinstance(item, AffectedObjectChange):
                raise TypeError("Every element of affected_objects must be an AffectedObjectChange.")

        if succeeded:
            if reason != "":
                raise ValueError("Succeeded UndoResult must have an empty rejection_reason.")
        else:
            if _is_blank_ascii(reason):
                raise ValueError("Failed UndoResult requires a non-blank rejection_reason (C-44).")
            for item in items:
                if item.before_value != item.after_value:
                    raise ValueError(
                        "Failed UndoResult requires unchanged before_value and after_value (C-46)."
                    )

        object.__setattr__(self, "_succeeded", succeeded)
        object.__setattr__(self, "_operation_type", op_type)
        object.__setattr__(self, "_affected_objects", items)
        object.__setattr__(self, "_rejection_reason", reason)

    @classmethod
    def success(
        cls,
        operation_type: str,
        affected_objects: Iterable[AffectedObjectChange],
    ) -> UndoResult:
        return cls(True, operation_type, affected_objects, "", _token=_FACTORY_TOKEN)

    @classmethod
    def failure(
        cls,
        operation_type: str,
        affected_objects: Iterable[AffectedObjectChange],
        rejection_reason: str,
    ) -> UndoResult:
        return cls(False, operation_type, affected_objects, rejection_reason, _token=_FACTORY_TOKEN)

    def __setattr__(self, name: str, value: Any) -> None:
        raise AttributeError("UndoResult is immutable.")

    def __delattr__(self, name: str) -> None:
        raise AttributeError("UndoResult is immutable.")

    @property
    def succeeded(self) -> bool:
        return self._succeeded

    @property
    def operation_type(self) -> str:
        return self._operation_type

    @property
    def affected_objects(self) -> Tuple[AffectedObjectChange, ...]:
        return self._affected_objects

    @property
    def rejection_reason(self) -> str:
        return self._rejection_reason

    def __eq__(self, other: object) -> bool:
        if not isinstance(other, UndoResult):
            return NotImplemented
        return (
            self._succeeded == other._succeeded
            and self._operation_type == other._operation_type
            and self._affected_objects == other._affected_objects
            and self._rejection_reason == other._rejection_reason
        )

    def __ne__(self, other: object) -> bool:
        eq = self.__eq__(other)
        return NotImplemented if eq is NotImplemented else not eq

    def __hash__(self) -> int:
        return hash((self._succeeded, self._operation_type, self._affected_objects, self._rejection_reason))

    def __repr__(self) -> str:
        return (
            f"UndoResult(succeeded={self._succeeded!r}, operation_type={self._operation_type!r}, "
            f"affected_objects={self._affected_objects!r}, rejection_reason={self._rejection_reason!r})"
        )
