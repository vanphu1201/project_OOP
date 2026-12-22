"""Python 3 translation of logistics::IUndoableCommand, UndoableOperationType & Role.

Preserves 100% of the C++17 contracts from:
- include/domain/common/Role.h
- include/domain/undo/IUndoableCommand.h
"""

from __future__ import annotations

from abc import ABC, abstractmethod
from enum import Enum
from typing import Any

from UndoResult import UndoResult

__all__ = [
    "Role",
    "UndoableOperationType",
    "IUndoableCommand",
]


class Role(Enum):
    """Closed role set for Logistics-FCL (matches logistics::Role)."""

    NVDH = "NVDH"
    NVCT = "NVCT"


class UndoableOperationType(Enum):
    """Exact 4 operations allowed to be undone under YCTC5."""

    RecordSurcharge = "RecordSurcharge"
    AllocateContainer = "AllocateContainer"
    CreateDraftDebitNote = "CreateDraftDebitNote"
    CreateAdjustment = "CreateAdjustment"


class IUndoableCommand(ABC):
    """Pure polymorphic interface for undoable domain commands.

    Mirrors C++17:
    - Abstract contract enforced via ABC + @abstractmethod (cannot instantiate directly
      or instantiate a subclass missing any method).
    - Copy/Move disabled (= delete in C++17) via __copy__ and __deepcopy__ raising TypeError
      to prevent duplicating the same undo command.
    - Ownership is logically unique to UndoService (Python uses GC instead of unique_ptr).
    """

    def __copy__(self) -> Any:
        raise TypeError("IUndoableCommand cannot be copied (mirrors C++17 = delete).")

    def __deepcopy__(self, memo: Any) -> Any:
        raise TypeError("IUndoableCommand cannot be deep-copied (mirrors C++17 = delete).")

    @abstractmethod
    def allowed_role(self) -> Role:
        """Role permitted to execute this undo command (NVDH or NVCT)."""

    @abstractmethod
    def operation_type(self) -> UndoableOperationType:
        """Operation type belonging to the closed 4-member YCTC5 set."""

    @abstractmethod
    def description(self) -> str:
        """Short human-readable description for history / debugging."""

    @abstractmethod
    def undo(self) -> UndoResult:
        """Re-validate business rules by ID and perform the undo safely."""
