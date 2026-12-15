/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once

// Each callback represents one complete attempt. A failed or cancelled phase
// never reaches a later phase; no request is retried by this scheduler.
namespace SkinChangeSequence {
enum class Phase { Refresh, Primary, Cape, Reload, Complete };
enum class Outcome { Succeeded, Failed, Cancelled };

struct Result {
    Phase phase;
    Outcome outcome;
};

template <typename Refresh, typename Primary, typename Cape, typename Reload>
constexpr Result run(Refresh refresh, Primary primary, Cape cape, Reload reload)
{
    if (const auto outcome = refresh(); outcome != Outcome::Succeeded)
        return { Phase::Refresh, outcome };
    if (const auto outcome = primary(); outcome != Outcome::Succeeded)
        return { Phase::Primary, outcome };
    if (const auto outcome = cape(); outcome != Outcome::Succeeded)
        return { Phase::Cape, outcome };
    if (const auto outcome = reload(); outcome != Outcome::Succeeded)
        return { Phase::Reload, outcome };
    return { Phase::Complete, Outcome::Succeeded };
}
}  // namespace SkinChangeSequence
