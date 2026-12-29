// What is lost in several formats, reported in the same words. The writers do this and not the
// readers, so that a warning is about instruments that are converted.
#pragma once

#include "model/instrument.hpp"
#include "model/report.hpp"

namespace fm {

inline void reportCutValues(const Instrument& instrument, Report& report) {
    if (instrument.wasCut) report.loss("have values above their range; only the bits that belong to them are used", nameOf(instrument));
}

inline void reportTransposition(const Instrument& instrument, Report& report) {
    if (instrument.transposition != 0) report.loss("have a transposition, which is lost", nameOf(instrument));
}

inline void reportFixedNote(const Instrument& instrument, Report& report) {
    if (instrument.percussive && instrument.fixedNote != 0) report.loss("have a fixed note, which is lost", nameOf(instrument));
}

// For formats that know only melodic instruments with two operators.
inline void reportMelodicUse(const Instrument& instrument, Report& report) {
    reportCutValues(instrument, report);
    if (usesOneOperator(instrument))
        report.loss("are percussion with a single operator; written like melodic ones with two (--melodic-only leaves them out)",
                    nameOf(instrument) + " " + kindOf(instrument), 50);
    reportTransposition(instrument, report);
}

} // namespace fm
