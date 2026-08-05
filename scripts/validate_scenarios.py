#!/usr/bin/env python3

from __future__ import annotations

import json
import math
import sys
from pathlib import Path
from typing import Any


REQUIRED_TOP_LEVEL = {
    "schema_version",
    "simulation",
    "controller",
    "radio",
    "towers",
    "clients",
    "faults",
}


class ValidationError(ValueError):
    pass


def require(condition: bool, message: str) -> None:
    if not condition:
        raise ValidationError(message)


def require_finite(value: Any, label: str) -> None:
    require(
        isinstance(value, (int, float)) and math.isfinite(value),
        f"{label} must be finite",
    )


def validate_scenario(path: Path) -> None:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise ValidationError(f"{path}: cannot parse JSON: {error}") from error

    require(isinstance(data, dict), f"{path}: root must be an object")
    missing = REQUIRED_TOP_LEVEL - data.keys()
    require(not missing, f"{path}: missing keys: {sorted(missing)}")
    require(data["schema_version"] == 1, f"{path}: schema_version must be 1")

    simulation = data["simulation"]
    require(isinstance(simulation, dict), f"{path}: simulation must be an object")
    require(
        isinstance(simulation.get("name"), str) and simulation["name"],
        f"{path}: simulation.name is required",
    )
    require(
        isinstance(simulation.get("duration_ms"), int)
        and simulation["duration_ms"] > 0,
        f"{path}: duration_ms must be positive",
    )
    require(
        isinstance(simulation.get("tick_ms"), int) and simulation["tick_ms"] > 0,
        f"{path}: tick_ms must be positive",
    )

    towers = data["towers"]
    require(isinstance(towers, list) and towers, f"{path}: towers cannot be empty")
    tower_ids: set[str] = set()
    tower_ports: set[int] = set()
    for index, tower in enumerate(towers):
        prefix = f"{path}: towers[{index}]"
        require(isinstance(tower, dict), f"{prefix} must be an object")
        tower_id = tower.get("id")
        port = tower.get("port")
        require(isinstance(tower_id, str) and tower_id, f"{prefix}.id is required")
        require(tower_id not in tower_ids, f"{prefix}: duplicate id {tower_id}")
        require(
            isinstance(port, int) and 1 <= port <= 65535,
            f"{prefix}.port is invalid",
        )
        require(port not in tower_ports, f"{prefix}: duplicate port {port}")
        require(
            isinstance(tower.get("capacity"), int) and tower["capacity"] > 0,
            f"{prefix}.capacity must be positive",
        )
        for field in ("x_m", "y_m", "tx_power_dbm"):
            require_finite(tower.get(field), f"{prefix}.{field}")
        tower_ids.add(tower_id)
        tower_ports.add(port)

    clients = data["clients"]
    require(isinstance(clients, list) and clients, f"{path}: clients cannot be empty")
    client_ids: set[str] = set()
    for index, client in enumerate(clients):
        prefix = f"{path}: clients[{index}]"
        require(isinstance(client, dict), f"{prefix} must be an object")
        client_id = client.get("id")
        require(isinstance(client_id, str) and client_id, f"{prefix}.id is required")
        require(client_id not in client_ids, f"{prefix}: duplicate id {client_id}")
        require(
            isinstance(client.get("traffic_interval_ms"), int)
            and client["traffic_interval_ms"] > 0,
            f"{prefix}.traffic_interval_ms must be positive",
        )
        path_points = client.get("path")
        require(
            isinstance(path_points, list) and len(path_points) >= 2,
            f"{prefix}.path needs at least two points",
        )
        previous_time = -1
        for point_index, point in enumerate(path_points):
            point_prefix = f"{prefix}.path[{point_index}]"
            require(isinstance(point, dict), f"{point_prefix} must be an object")
            at_ms = point.get("at_ms")
            require(
                isinstance(at_ms, int) and at_ms > previous_time,
                f"{point_prefix}.at_ms must be strictly increasing",
            )
            for field in ("x_m", "y_m"):
                require_finite(point.get(field), f"{point_prefix}.{field}")
            previous_time = at_ms
        require(
            path_points[0]["at_ms"] == 0,
            f"{prefix}.path must start at 0 ms",
        )
        client_ids.add(client_id)

    faults = data["faults"]
    require(isinstance(faults, list), f"{path}: faults must be a list")
    for index, fault in enumerate(faults):
        prefix = f"{path}: faults[{index}]"
        require(isinstance(fault, dict), f"{prefix} must be an object")
        require(
            fault.get("type") == "tower_outage",
            f"{prefix}: only tower_outage is supported",
        )
        require(
            fault.get("tower_id") in tower_ids,
            f"{prefix}: tower_id is unknown",
        )
        require(
            isinstance(fault.get("at_ms"), int) and fault["at_ms"] >= 0,
            f"{prefix}.at_ms is invalid",
        )
        require(
            isinstance(fault.get("duration_ms"), int)
            and fault["duration_ms"] > 0,
            f"{prefix}.duration_ms must be positive",
        )


def main(arguments: list[str]) -> int:
    paths = [Path(argument) for argument in arguments]
    if not paths:
        paths = sorted(Path("configs").glob("*.json"))

    if not paths:
        print("No scenario files found", file=sys.stderr)
        return 2

    try:
        for path in paths:
            validate_scenario(path)
            print(f"validated {path}")
    except ValidationError as error:
        print(error, file=sys.stderr)
        return 2

    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
