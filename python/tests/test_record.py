"""Plan serialization."""
import json
import math

import numpy as np
import pytest

from a0seam import record, request
from a0seam.errors import InputError


def _layout(left, left_turns, right, right_turns):
    return {"left": {"camera": left, "quarterTurns": left_turns}, "right": {"camera": right, "quarterTurns": right_turns}}


@pytest.mark.parametrize("layout", [None, _layout("CAM-A", 0, "CAM-B", 0), _layout("CAM-A", 2, "CAM-B", 2)])
def test_todays_placement_is_taken(layout):
    record.check_today_placement(layout)


@pytest.mark.parametrize("layout, words", [
    (_layout("CAM-B", 0, "CAM-A", 0), "CAM-B at the left"),
    (_layout("CAM-B", 2, "CAM-A", 2), "CAM-B at the left"),
    (_layout("CAM-A", 1, "CAM-B", 1), "by 90 degrees"),
    (_layout("CAM-A", 3, "CAM-B", 3), "by 270 degrees"),
    (_layout("CAM-A", 1, "CAM-B", 3), "differently"),
    (_layout("CAM-A", 0, "CAM-B", 2), "differently"),
])
def test_another_placement_is_refused_with_its_reason(layout, words):
    with pytest.raises(InputError, match=words):
        record.check_today_placement(layout)


@pytest.mark.parametrize("layout", [
    [],
    {"left": {"camera": "CAM-A", "quarterTurns": 0}},
    dict(_layout("CAM-A", 0, "CAM-B", 0), extra=1),
    {"left": {"camera": "CAM-A"}, "right": {"camera": "CAM-B", "quarterTurns": 0}},
    _layout("CAM-C", 0, "CAM-B", 0),
    _layout("CAM-A", 4, "CAM-B", 0),
    _layout("CAM-A", -1, "CAM-B", 0),
    _layout("CAM-A", True, "CAM-B", True),
    _layout("CAM-A", 0.0, "CAM-B", 0.0),
    _layout("CAM-A", 0, "CAM-A", 0),
])
def test_a_malformed_placement_is_refused(layout):
    with pytest.raises(InputError):
        record.check_today_placement(layout)


def test_a_request_that_says_another_placement_is_refused(tmp_path):
    # The request reader makes the plan for today's placement only: a request saying another is refused before anything else is read from it.
    path = tmp_path / "request.json"
    path.write_text(json.dumps({"schema": request.SCHEMA, "rigLayout": _layout("CAM-B", 0, "CAM-A", 0)}), encoding="utf-8")
    with pytest.raises(InputError, match="rigLayout"):
        request.load_request(path)


def test_numbers_use_six_decimals_and_no_negative_zero():
    text = record.dumps({"a": 1.0, "b": -0.0000001, "c": 1 / 3, "d": 12, "e": np.float64(2.5), "f": np.int64(7)})
    assert text == '{\n  "a": 1.000000,\n  "b": 0.000000,\n  "c": 0.333333,\n  "d": 12,\n  "e": 2.500000,\n  "f": 7\n}\n'


def test_layout_is_fixed():
    doc = {"x": [1.5, 2.5, 3.5], "k": [{"u": True, "v": None}, {"u": False, "v": "s"}], "e": {}}
    assert record.dumps(doc) == (
        '{\n'
        '  "x": [1.500000, 2.500000, 3.500000],\n'
        '  "k": [\n'
        '    {\n      "u": true,\n      "v": null\n    },\n'
        '    {\n      "u": false,\n      "v": "s"\n    }\n'
        '  ],\n'
        '  "e": {}\n'
        '}\n')


@pytest.mark.parametrize("bad", [math.nan, math.inf, -math.inf])
def test_non_finite_numbers_are_refused(bad):
    with pytest.raises(ValueError):
        record.dumps({"x": bad})


def test_digest_ignores_only_the_environment_block_of_the_diagnostics():
    def plan(python, v, other="x"):
        return {"schema": "s", "knots": [v], "diagnostics": {"environment": {"python": python}, "other": other}}

    base = plan("3.12.10", 1.0)
    assert record.digest_without_environment(base) == record.digest_without_environment(plan("3.13.0", 1.0))
    assert record.digest_without_environment(base) != record.digest_without_environment(plan("3.12.10", 1.000001))
    assert record.digest_without_environment(base) != record.digest_without_environment(plan("3.12.10", 1.0, "y"))


def test_strings_are_escaped_as_json():
    doc = {"key\nline": "tab\tquote\" back\\ bell\u0007 snow\u2603"}
    text = record.dumps(doc)
    assert json.loads(text) == doc
    assert text.count("\n") == 3              # the control characters did not add lines
