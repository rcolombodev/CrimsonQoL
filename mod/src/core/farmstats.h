#pragma once
#include <cstdint>

namespace ml
{
    // Hourly farm metrics derived from loot::SessionStats. Header-only so it can be unit tested.
    namespace FarmStats
    {
        struct Rates
        {
            uint32_t  elapsedSec     = 0;
            bool      ratesValid     = false; // false in the first seconds: extrapolating 3 s to an hour is noise
            long long itemsPerHour   = 0;
            long long copperPerHour  = 0;
        };

        // startedAtMs == 0 means "no session yet". Uses unsigned subtraction so GetTickCount wraparound is harmless.
        inline Rates Compute(uint32_t startedAtMs, uint32_t nowMs, long totalItems, long long totalCopper,
                             uint32_t minSecondsForRates = 10)
        {
            Rates r;
            if (!startedAtMs) return r;
            r.elapsedSec = static_cast<uint32_t>((nowMs - startedAtMs) / 1000u);
            if (r.elapsedSec < minSecondsForRates || r.elapsedSec == 0) return r; // never divide by zero
            const double hours = static_cast<double>(r.elapsedSec) / 3600.0;
            r.itemsPerHour  = static_cast<long long>(static_cast<double>(totalItems) / hours);
            r.copperPerHour = static_cast<long long>(static_cast<double>(totalCopper) / hours);
            r.ratesValid = true;
            return r;
        }
    }
}
