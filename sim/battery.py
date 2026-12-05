from __future__ import annotations

import bisect
import random
from dataclasses import dataclass, field

OCV = [
    (0.00, 2.50), (0.02, 2.90), (0.05, 3.10), (0.10, 3.20), (0.20, 3.25), (0.30, 3.28), (0.40, 3.29), (0.50, 3.30),
    (0.60, 3.31), (0.70, 3.32), (0.80, 3.33), (0.90, 3.34), (0.95, 3.36), (0.98, 3.40), (0.99, 3.45), (1.00, 3.60),
]
XS = [x for x, _ in OCV]


def ocv(soc: float) -> float:
    if soc >= 1.0:
        return 3.60 + (soc - 1.0) * 40
    if soc <= 0.0:
        return 2.50 + soc * 20
    i = bisect.bisect_right(XS, soc)
    (x0, y0), (x1, y1) = OCV[i - 1], OCV[i]
    return y0 + (y1 - y0) * (soc - x0) / (x1 - x0)


@dataclass
class Pack:
    cells: int = 16
    capacity_ah: float = 100.0
    soc: float = 0.6
    r_cell: float = 0.0008
    ambient_c: float = 27.0
    spread: float = 0.03
    seed: int = 7
    current_a: float = 0.0
    charge_mos: bool = True
    discharge_mos: bool = True
    faults: bytearray = field(default_factory=lambda: bytearray(7))
    trips: list = field(default_factory=list)

    def __post_init__(self):
        rng = random.Random(self.seed)
        self.caps = [self.capacity_ah * (1 + rng.uniform(-self.spread, self.spread)) for _ in range(self.cells)]
        self.caps[5] = self.capacity_ah * (1 - self.spread)
        self.q = [c * self.soc for c in self.caps]

    def cell_soc(self) -> list[float]:
        return [q / c for q, c in zip(self.q, self.caps, strict=True)]

    def cell_v(self) -> list[float]:
        return [ocv(s) + self.current_a * self.r_cell for s in self.cell_soc()]

    def pack_v(self) -> float:
        return sum(self.cell_v())

    def pack_soc(self) -> float:
        return max(0.0, min(1.0, sum(self.q) / sum(self.caps)))

    def temp_c(self) -> tuple[float, float]:
        rise = abs(self.current_a) * 0.02
        return self.ambient_c + rise, self.ambient_c + rise * 0.5

    def step(self, dt_s: float, requested_a: float) -> None:
        i = requested_a
        if i > 0 and not self.charge_mos:
            i = 0.0
        if i < 0 and not self.discharge_mos:
            i = 0.0
        self.current_a = i
        for k in range(self.cells):
            self.q[k] = max(0.0, self.q[k] + i * dt_s / 3600)
        self.protect()

    def protect(self) -> None:
        v = self.cell_v()
        hi, lo = max(v), min(v)
        if hi >= 3.65 and self.charge_mos:
            self.charge_mos = False
            self.trips.append(("charge", hi))
        elif hi < 3.40 and not self.charge_mos:
            self.charge_mos = True
        if lo <= 2.70 and self.discharge_mos:
            self.discharge_mos = False
            self.trips.append(("discharge", lo))
