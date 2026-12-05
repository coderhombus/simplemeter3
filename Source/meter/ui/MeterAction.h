#pragma once

namespace asx::meter
{
/** A request from the meter UI (click, menu, dialog button). MeterUi applies it to both
    meters, so every way of resetting resets both. */
enum class MeterAction
{
    None,
    ResetHolds,    ///< hold lines, peak/RMS maxima, bar fall-back (UI state)
    ResetLoudness  ///< new loudness measurement: integrated, LRA, M/S maxima (audio side)
};
} // namespace asx::meter
