#pragma once

namespace a0::m2::experimental {
// The seam gate's line, kept as one function so that the photo correction's decision, the warning of a pair capture and the text of the gate
// read it the same way. Header only and free of every other library of the project (it reads the standard library only), so that a part
// that needs nothing else of the gate can include it.
//
// Whether a maximum of the seam gate is beyond the line: the maximum plus the guard band is above the limit. It is the bare expression: a
// value that is not a number is "not beyond" (every comparison with it is false), so a caller that has to tell it from a measured value
// checks it first. The operands are taken in this order: the maximum, the guard band, the limit.
//
// Scope: the maximum of a gate result against the lines of the condition. The point-by-point and fit-by-fit expressions inside the gate
// take other inputs and are not this function's.
[[nodiscard]] constexpr bool SeamLineExceeded(double maximum_px,double guard_band_px,double limit_px){
    return maximum_px+guard_band_px>limit_px;
}
}
