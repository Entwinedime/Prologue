"""Fit nonnegative service models on independent coordinates."""

from collections import defaultdict
from collections.abc import Callable
from dataclasses import dataclass
from itertools import combinations, pairwise
from math import sqrt
from statistics import mean, median, stdev
from typing import assert_never

from .catalog import (
    AffineModel,
    AffineTerm,
    Axes,
    BoundedCurveModel,
    ConstantModel,
    PiecewiseAffineModel,
    Segment,
    SegmentBody,
    ServiceModel,
    SupportRange,
    service_ns,
)


@dataclass(frozen=True, slots=True)
class Point:
    axes: Axes
    ns: float
    relative_mad: float = 0.0


@dataclass(frozen=True, slots=True)
class Fit:
    model: ServiceModel
    zero_coeff_axes: tuple[str, ...]


def measurements(rows: list[tuple[Axes, tuple[int, ...]]]) -> list[Point]:
    observations = defaultdict(list)
    for axes, ns in rows:
        observations[tuple(sorted(axes.items()))].extend(ns)
    points = []
    for key, values in sorted(observations.items()):
        center = median(values)
        scatter = median(abs(ns - center) for ns in values) / max(center, 1)
        points.append(Point(dict(key), center, scatter))
    return points


def _solve(matrix: list[list[float]], target: list[float]) -> list[float] | None:
    equations = [row + [value] for row, value in zip(matrix, target, strict=True)]
    size = len(equations)
    for column in range(size):
        pivot = max(range(column, size), key=lambda row: abs(equations[row][column]))
        equations[column], equations[pivot] = equations[pivot], equations[column]
        row = equations[column]
        scale = row[column]
        if abs(scale) < 1e-10:
            return None
        row[column:] = [value / scale for value in row[column:]]
        for other in range(size):
            if other != column:
                factor = equations[other][column]
                for index in range(column, size + 1):
                    equations[other][index] -= factor * row[index]
    return [row[-1] for row in equations]


def relative_nnls(columns: list[list[float]], observed: list[float]) -> list[float]:
    """Enumerate feasible active subsets after scaling columns of the weighted system."""
    weights = [max(1.0, ns) for ns in observed]
    target = [ns / weight for ns, weight in zip(observed, weights, strict=True)]
    scaled = [[x / weight for x, weight in zip(col, weights, strict=True)] for col in columns]
    norms = [sqrt(sum(x * x for x in col)) for col in scaled]
    vectors = [[x / (norm or 1.0) for x in col] for col, norm in zip(scaled, norms, strict=True)]

    def dot(left: list[float], right: list[float]) -> float:
        return sum(x * y for x, y in zip(left, right, strict=True))

    gram = [[dot(left, right) for right in vectors] for left in vectors]
    response = [dot(vector, target) for vector in vectors]
    winner, best = [0.0] * len(vectors), dot(target, target)
    for count in range(1, min(len(vectors), len(observed)) + 1):
        for active in combinations(range(len(vectors)), count):
            if count == len(observed) and 0 not in active:
                continue
            fit = _solve([[gram[i][j] for j in active] for i in active], [response[i] for i in active])
            if fit is None or min(fit) <= 0:
                continue
            error = sum(
                (actual - sum(rate * vectors[i][row] for i, rate in zip(active, fit, strict=True))) ** 2
                for row, actual in enumerate(target)
            )
            if error + 1e-12 < best:
                best = error
                winner = [0.0] * len(vectors)
                for i, rate in zip(active, fit, strict=True):
                    winner[i] = rate / norms[i]
    return winner


def _support(points: list[Point], axis: str) -> SupportRange:
    values = [point.axes[axis] for point in points]
    return SupportRange(min(values), max(values))


def _constant(points: list[Point], axes: tuple[str, ...]) -> ConstantModel:
    duration = relative_nnls([[1.0] * len(points)], [point.ns for point in points])[0]
    return ConstantModel(duration, tuple((axis, _support(points, axis)) for axis in axes))


def _affine(points: list[Point], axes: tuple[str, ...]) -> SegmentBody:
    ranges = {axis: _support(points, axis) for axis in axes}
    varying = [axis for axis, bounds in ranges.items() if bounds.lo < bounds.hi]
    if not varying:
        return _constant(points, axes)
    columns = [[1.0] * len(points), *[[point.axes[axis] for point in points] for axis in varying]]
    startup, *rates = relative_nnls(columns, [point.ns for point in points])
    terms = tuple(
        AffineTerm(axis, rate, ranges[axis])
        for axis, rate in zip(varying, rates, strict=True)
        if rate > 0 and rate * ranges[axis].hi > 1e-12
    )
    return AffineModel(startup, terms) if terms else _constant(points, tuple(varying))


def _curve(points: list[Point], axis: str) -> BoundedCurveModel:
    by_x = defaultdict(list)
    for point in points:
        by_x[point.axes[axis]].append(point.ns)
    knots = []
    for x, values in sorted(by_x.items()):
        ns = service_ns(median(values))
        assert ns is not None
        knots.append((x, ns))
    return BoundedCurveModel(axis, tuple(knots))


def _predict(model: ServiceModel, axes: Axes) -> float:
    match model:
        case PiecewiseAffineModel(axis, segments):
            x = axes[axis]
            body = next(row.body for row in segments if row.max_value is None or x <= row.max_value)
            return _predict(body, axes)
        case BoundedCurveModel(axis, knots):
            x = axes[axis]
            if x <= knots[0][0]:
                return knots[0][1]
            for (x1, y1), (x2, y2) in pairwise(knots):
                if x <= x2:
                    return y1 + (y2 - y1) * (x - x1) / (x2 - x1)
            return knots[-1][1]
        case ConstantModel(startup, _):
            return startup
        case AffineModel(startup, terms):
            for term in terms:
                startup += axes[term.axis] * term.rate
            return startup
        case _:
            assert_never(model)


def _body_fitter(model: SegmentBody) -> Callable[[list[Point], tuple[str, ...]], SegmentBody]:
    match model:
        case AffineModel():
            return _affine
        case ConstantModel():
            return _constant
        case _:
            assert_never(model)


def _relative_error(model: ServiceModel, point: Point) -> float:
    return (_predict(model, point.axes) - point.ns) / max(point.ns, 1)


def _loss(model: ServiceModel, points: list[Point]) -> float:
    return mean(_relative_error(model, point) ** 2 for point in points)


Fold = tuple[list[Point], list[Point]]


def _coordinate_folds(points: list[Point], axes: tuple[str, ...]) -> list[Fold]:
    by_coordinate = defaultdict(list)
    for point in points:
        by_coordinate[tuple(point.axes[axis] for axis in axes)].append(point)
    if len(by_coordinate) < 3:
        return []
    # Keep each coordinate intact and score the entire span, including both endpoints.
    count = min(len(by_coordinate), 6)
    buckets = [[] for _ in range(count)]
    for index, coordinate in enumerate(sorted(by_coordinate)):
        buckets[index % count].extend(by_coordinate[coordinate])
    return [
        ([point for j, bucket in enumerate(buckets) if j != i for point in bucket], validation)
        for i, validation in enumerate(buckets)
    ]


def _cross_loss(models: list[ServiceModel], folds: list[Fold]) -> float:
    return mean(
        _relative_error(model, point) ** 2
        for model, (_, validation) in zip(models, folds, strict=True)
        for point in validation
    )


def _prefer_affine(
    affine: SegmentBody,
    constant: ConstantModel,
    points: list[Point],
    axes: tuple[str, ...],
    folds: list[Fold],
) -> SegmentBody:
    match affine:
        case ConstantModel():
            return constant
        case AffineModel() if _loss(affine, points) >= 0.9 * _loss(constant, points):
            return constant

    if folds:
        trend = _cross_loss([_affine(training, axes) for training, _ in folds], folds)
        flat = _cross_loss([_constant(training, ()) for training, _ in folds], folds)
        if trend >= 0.9 * flat:
            return constant
    return affine


def _segment_fit(points: list[Point], axes: tuple[str, ...], axis: str, regularize: bool) -> SegmentBody:
    affine = _affine(points, axes)
    if not regularize:
        return affine
    return _prefer_affine(affine, _constant(points, (axis,)), points, axes, _coordinate_folds(points, (axis,)))


def _curve_improves(curve: BoundedCurveModel, baseline: SegmentBody, validation: list[Point], noise: float) -> bool:
    by_coordinate = defaultdict(list)
    for point in validation:
        flat = _relative_error(baseline, point) ** 2
        gain = flat - _relative_error(curve, point) ** 2
        by_coordinate[point.axes[curve.axis]].append((flat, gain))
    baseline_mse = mean(mean(flat for flat, _ in pairs) for pairs in by_coordinate.values())
    gains = [mean(gain for _, gain in pairs) for pairs in by_coordinate.values()]
    return (
        len(gains) >= 3
        and baseline_mse > max(0.15, noise) ** 2
        and mean(gains) > max(0.5 * baseline_mse, stdev(gains) / sqrt(len(gains)))
    )


def _split(
    points: list[Point], axes: tuple[str, ...], axis: str, cut: float, *, regularize: bool = False
) -> PiecewiseAffineModel | None:
    lower = [point for point in points if point.axes[axis] <= cut]
    upper = [point for point in points if point.axes[axis] > cut]
    if not lower or not upper:
        return None
    return PiecewiseAffineModel(
        axis,
        (
            Segment(cut, _support(lower, axis), _segment_fit(lower, axes, axis, regularize)),
            Segment(None, _support(upper, axis), _segment_fit(upper, axes, axis, regularize)),
        ),
    )


def _hold(points: list[Point], axis: str, coordinates: list[float]) -> Fold:
    held = set(coordinates)
    return (
        [point for point in points if point.axes[axis] not in held],
        [point for point in points if point.axes[axis] in held],
    )


def _select_split(points: list[Point], axes: tuple[str, ...], regime: str, baseline: SegmentBody) -> ServiceModel:
    coordinates = sorted({point.axes[regime] for point in points})
    fit_body = _body_fitter(baseline)
    best: ServiceModel = baseline
    best_loss = 0.9 * _loss(baseline, points)
    for index in range(2, len(coordinates) - 1):
        cut = coordinates[index - 1]

        # Preserve each proposed regime's boundary anchors while testing its interior.
        interior = coordinates[1 : index - 1] + coordinates[index + 1 : -1]
        folds = [_hold(points, regime, interior[start::2]) for start in range(min(2, len(interior)))]
        if not folds:
            continue
        candidate = _split(points, axes, regime, cut, regularize=True)
        assert candidate is not None
        loss = _loss(candidate, points)
        if loss >= best_loss:
            continue
        splits = []
        for training, _ in folds:
            trial = _split(training, axes, regime, cut)
            assert trial is not None
            splits.append(trial)
        if _cross_loss(splits, folds) < 0.9 * _cross_loss([fit_body(training, axes) for training, _ in folds], folds):
            best, best_loss = candidate, loss
    return best


def fit_service(
    points: list[Point], candidates: tuple[str, ...], *, regime: str | None = None, allow_curve: bool = False
) -> Fit | None:
    if not points:
        return None
    present = tuple(axis for axis in candidates if all(axis in point.axes for point in points))
    axes = tuple(axis for axis in present if (span := _support(points, axis)).lo < span.hi)[:6]
    constant = _constant(points, axes or present)

    if regime is not None and not all(regime in point.axes for point in points):
        regime = None
    folds = _coordinate_folds(points, (regime,) if regime is not None else axes)
    baseline = _prefer_affine(_affine(points, axes), constant, points, axes, folds)
    model: ServiceModel = baseline
    if regime is not None:
        model = _select_split(points, axes, regime, baseline)
    elif allow_curve and axes:
        comparison = axes[0]
        coordinates = sorted({point.axes[comparison] for point in points})
        withheld = coordinates[1:-1:2]
        if len(withheld) >= 3:
            training, validation = _hold(points, comparison, withheld)
            trial = (_body_fitter(baseline))(training, axes)
            curve = _curve(training, comparison)
            noise = sqrt(mean(point.relative_mad**2 for point in training))
            if _curve_improves(curve, trial, validation, noise):
                model = _curve(points, comparison)

    match model:
        case PiecewiseAffineModel(_, segments):
            bodies = [segment.body for segment in segments]
        case _:
            bodies = [model]

    active = set()
    for body in bodies:
        match body:
            case AffineModel(_, terms):
                active.update(term.axis for term in terms)

    return Fit(model, tuple(axis for axis in (axes or present) if axis not in active))
