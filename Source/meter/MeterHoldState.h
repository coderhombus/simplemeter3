#pragma once

#include "meter/dsp/MeterScale.h"

#include <cstdint>

namespace asx::meter
{
/** UI-thread state of one meter that survives closing and reopening the editor: the summary
    "max" readouts (infinite hold until reset). Owned by the processor, which outlives every
    editor; read and written only from the editor's render callback. */
struct MeterHoldState
{
    float maxPeakDb = dsp::kFloorDb;
    float maxRmsDb  = dsp::kFloorDb;
    std::uint32_t seenResetGeneration = 0; ///< last MeterEngine reset generation applied
};
} // namespace asx::meter
