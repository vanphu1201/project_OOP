"""Bản dịch Python của Container.h / Container.cpp."""

from __future__ import annotations

from enum import Enum

_ASCII_WS = " \t\n\v\f\r"


def _trim(value: str) -> str:
    return value.strip(_ASCII_WS)


def _require_non_empty(value: str, field_name: str) -> str:
    cleaned = _trim(value)
    if not cleaned:
        raise ValueError(f"{field_name} khong duoc rong.")
    return cleaned


class ContainerStatus(Enum):
    AVAILABLE = "Available"
    IN_USE = "InUse"
    OUT_OF_SERVICE = "OutOfService"


class Container:
    """
    Biểu diễn một vỏ container trong bãi / đang khai thác.
    Invariant (theo D2 C-14, C-15, C-16, C-17):
    - container_id không rỗng sau khi trim.
    - Khi status là AVAILABLE hoặc OUT_OF_SERVICE: shipping_route_id và shipment_id phải rỗng.
    - Khi status là IN_USE: shipping_route_id và shipment_id phải khác rỗng.
    - Không có thao tác chuyển Container vào/ra khỏi trạng thái OUT_OF_SERVICE.
    """

    def __init__(
        self,
        container_id: str,
        status: ContainerStatus = ContainerStatus.AVAILABLE,
        shipping_route_id: str = "",
        shipment_id: str = "",
    ) -> None:
        if not isinstance(status, ContainerStatus):
            raise ValueError("status phai la ContainerStatus hop le.")

        cleaned_id = _require_non_empty(container_id, "containerId")
        cleaned_route_id = _trim(shipping_route_id)
        cleaned_shipment_id = _trim(shipment_id)

        if status == ContainerStatus.IN_USE:
            if not cleaned_route_id or not cleaned_shipment_id:
                raise ValueError(
                    "Khi Container o trang thai InUse, shippingRouteId va shipmentId phai khac rong."
                )
        else:
            if cleaned_route_id or cleaned_shipment_id:
                raise ValueError(
                    "Khi Container o trang thai Available hoac OutOfService, shippingRouteId va shipmentId phai rong."
                )

        self._container_id: str = cleaned_id
        self._status: ContainerStatus = status
        self._shipping_route_id: str = cleaned_route_id
        self._shipment_id: str = cleaned_shipment_id

    @property
    def container_id(self) -> str:
        return self._container_id

    @property
    def status(self) -> ContainerStatus:
        return self._status

    @property
    def shipping_route_id(self) -> str:
        return self._shipping_route_id

    @property
    def shipment_id(self) -> str:
        return self._shipment_id

    def is_available(self) -> bool:
        return self._status == ContainerStatus.AVAILABLE

    def is_in_use(self) -> bool:
        return self._status == ContainerStatus.IN_USE

    def is_out_of_service(self) -> bool:
        return self._status == ContainerStatus.OUT_OF_SERVICE

    def allocate(self, shipping_route_id: str, shipment_id: str) -> None:
        if self._status != ContainerStatus.AVAILABLE:
            raise RuntimeError("Chi co the phan bo container dang o trang thai Available.")
        cleaned_route_id = _require_non_empty(shipping_route_id, "shippingRouteId")
        cleaned_shipment_id = _require_non_empty(shipment_id, "shipmentId")

        self._shipping_route_id = cleaned_route_id
        self._shipment_id = cleaned_shipment_id
        self._status = ContainerStatus.IN_USE

    def release(self) -> None:
        if self._status != ContainerStatus.IN_USE:
            raise RuntimeError("Chi co the thu hoi container dang o trang thai InUse.")
        self._shipping_route_id = ""
        self._shipment_id = ""
        self._status = ContainerStatus.AVAILABLE

    def copy(self) -> Container:
        """Tạo bản sao theo giá trị để giữ ngữ nghĩa sao chép trước khi sửa của C++."""
        return Container(
            container_id=self._container_id,
            status=self._status,
            shipping_route_id=self._shipping_route_id,
            shipment_id=self._shipment_id,
        )

    def __eq__(self, other: object) -> bool:
        if not isinstance(other, Container):
            return NotImplemented
        return (
            self._container_id == other._container_id
            and self._status == other._status
            and self._shipping_route_id == other._shipping_route_id
            and self._shipment_id == other._shipment_id
        )

    def __repr__(self) -> str:
        return (
            f"Container(container_id={self._container_id!r}, status={self._status!r}, "
            f"shipping_route_id={self._shipping_route_id!r}, shipment_id={self._shipment_id!r})"
        )