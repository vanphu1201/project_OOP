"""Unit tests for Python 3 translation of UndoResult & IUndoableCommand (YCTC5)."""

import copy
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from IUndoableCommand import IUndoableCommand, Role, UndoableOperationType
from UndoResult import AffectedObjectChange, UndoResult


class _StubUndoCommand(IUndoableCommand):
    def __init__(self, role: Role = Role.NVDH) -> None:
        self._role = role
        self.called = 0

    def allowed_role(self) -> Role:
        return self._role

    def operation_type(self) -> UndoableOperationType:
        return UndoableOperationType.AllocateContainer

    def description(self) -> str:
        return "Stub allocate container"

    def undo(self) -> UndoResult:
        self.called += 1
        return UndoResult.success(
            self.operation_type().value,
            [AffectedObjectChange("Container", "CNT020", "InUse", "Available")],
        )


class _IncompleteCommand(IUndoableCommand):
    def allowed_role(self) -> Role:
        return Role.NVDH


class TestUndoResult(unittest.TestCase):
    def _change(self, before: str = "InUse", after: str = "Available") -> AffectedObjectChange:
        return AffectedObjectChange("Container", "CNT020", before, after)

    def test_valid_success_and_value_equality(self) -> None:
        r1 = UndoResult.success("AllocateContainer", [self._change()])
        r2 = UndoResult.success("AllocateContainer", (self._change(),))
        self.assertTrue(r1.succeeded)
        self.assertEqual(r1.operation_type, "AllocateContainer")
        self.assertEqual(r1.rejection_reason, "")
        self.assertEqual(r1, r2)
        self.assertFalse(r1 != r2)
        self.assertIsNot(r1, r2)
        self.assertEqual(hash(r1), hash(r2))

    def test_valid_failure_with_unchanged_snapshot(self) -> None:
        r = UndoResult.failure("AllocateContainer", [self._change("InUse", "InUse")], "Already changed")
        self.assertFalse(r.succeeded)
        self.assertEqual(r.rejection_reason, "Already changed")

    def test_valid_failure_for_missing_object_empty_before_after(self) -> None:
        r = UndoResult.failure(
            "RecordSurcharge",
            [AffectedObjectChange("Shipment", "BKG-9999", "", "")],
            "Object not found",
        )
        self.assertFalse(r.succeeded)
        self.assertEqual(r.affected_objects[0].before_value, "")
        self.assertEqual(r.affected_objects[0].after_value, "")

    def test_aliasing_prevented_by_tuple(self) -> None:
        src = [self._change()]
        r = UndoResult.success("AllocateContainer", src)
        src.clear()
        self.assertEqual(len(r.affected_objects), 1)
        self.assertIsInstance(r.affected_objects, tuple)

    def test_immutability_blocks_attribute_assignment(self) -> None:
        c = self._change()
        r = UndoResult.success("AllocateContainer", [c])
        with self.assertRaises(AttributeError):
            c.object_id = "CNT999"  # type: ignore[misc]
        with self.assertRaises(AttributeError):
            r.rejection_reason = "Tampered"  # type: ignore[misc]

    def test_direct_constructor_forbidden(self) -> None:
        with self.assertRaises(TypeError):
            UndoResult(True, "AllocateContainer", [self._change()], "")

    def test_reject_invalid_invariants(self) -> None:
        with self.assertRaises(ValueError):
            UndoResult.success("   ", [self._change()])
        with self.assertRaises(ValueError):
            UndoResult.success("AllocateContainer", [])
        with self.assertRaises(ValueError):
            UndoResult.failure("AllocateContainer", [self._change("A", "A")], "   ")
        with self.assertRaises(ValueError):
            UndoResult.failure("AllocateContainer", [self._change("A", "B")], "Changed!")
        with self.assertRaises(ValueError):
            AffectedObjectChange(" ", "ID1", "", "")
        with self.assertRaises(TypeError):
            UndoResult.success("AllocateContainer", [123])  # type: ignore[list-item]


class TestIUndoableCommand(unittest.TestCase):
    def test_cannot_instantiate_interface_or_incomplete_subclass(self) -> None:
        with self.assertRaises(TypeError):
            IUndoableCommand()  # type: ignore[abstract]
        with self.assertRaises(TypeError):
            _IncompleteCommand()  # type: ignore[abstract]

    def test_polymorphic_dispatch_and_closed_enums(self) -> None:
        cmd: IUndoableCommand = _StubUndoCommand(Role.NVCT)
        self.assertEqual(cmd.allowed_role(), Role.NVCT)
        self.assertEqual(cmd.operation_type(), UndoableOperationType.AllocateContainer)
        self.assertEqual(len(Role), 2)
        self.assertEqual(len(UndoableOperationType), 4)
        res = cmd.undo()
        self.assertTrue(res.succeeded)
        self.assertEqual(cmd.called, 1)

    def test_copy_and_deepcopy_disabled(self) -> None:
        cmd = _StubUndoCommand()
        with self.assertRaises(TypeError):
            copy.copy(cmd)
        with self.assertRaises(TypeError):
            copy.deepcopy(cmd)


if __name__ == "__main__":
    unittest.main()
