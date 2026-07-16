from __future__ import annotations

from typing import Any


def need_after(predicted: float | None, threshold: float) -> bool | None:
    if predicted is None:
        return None
    return bool(predicted < threshold)


def estimate_minutes(
    current: float | None,
    predicted_30m: float | None,
    predicted_60m: float | None,
    threshold: float,
) -> int | str | None:
    if current is None or predicted_30m is None or predicted_60m is None:
        return None
    if current <= threshold:
        return 0
    if predicted_30m <= threshold:
        denominator = current - predicted_30m
        if denominator <= 0:
            return 30
        return max(0, min(30, round(30 * (current - threshold) / denominator)))
    if predicted_60m <= threshold:
        denominator = predicted_30m - predicted_60m
        if denominator <= 0:
            return 60
        return max(30, min(60, round(30 + 30 * (predicted_30m - threshold) / denominator)))
    return "> 60 phút"


def drying_class(
    soil_now: float | None,
    soil_60m_ago: float | None,
    q33: float,
    q66: float,
) -> tuple[str | None, float | None]:
    if soil_now is None or soil_60m_ago is None:
        return None, None
    rate = float(soil_now - soil_60m_ago)
    if rate < q33:
        label = "SLOW"
    elif rate <= q66:
        label = "NORMAL"
    else:
        label = "FAST"
    return label, rate

