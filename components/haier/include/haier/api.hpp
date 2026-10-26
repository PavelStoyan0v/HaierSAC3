#pragma once
#include "core.hpp"
#include <cmath>
#include <cstring>

namespace haier {
inline bool api_command(const char *control, const char *text, bool numeric,
                        double number, const Config &cfg, Command &out) {
    if (!control) return false;
    if (!std::strcmp(control,"mode")) {
        if (!text || numeric) return false;
        out.kind=Kind::State;
        if (!std::strcmp(text,"off")) out.value=0;
        else if (!std::strcmp(text,"heat")) out.value=4;
        else if (!std::strcmp(text,"cool")) out.value=3;
        else return false;
    } else if (!std::strcmp(control,"preset")) {
        if (!text || numeric) return false;
        out.kind=Kind::Preset;
        if (!std::strcmp(text,"eco")) out.value=0;
        else if (!std::strcmp(text,"quiet")) out.value=1;
        else if (!std::strcmp(text,"turbo")) out.value=2;
        else return false;
    } else if (!std::strcmp(control,"heat_setpoint") || !std::strcmp(control,"cool_setpoint")) {
        if (!numeric || text || !std::isfinite(number) || number<cfg.min_centi/100.0 ||
            number>cfg.max_centi/100.0 || std::floor(number*2)!=number*2) return false;
        out.kind=!std::strcmp(control,"heat_setpoint") ? Kind::HeatSetpoint : Kind::CoolSetpoint;
        out.value=int16_t(number*100);
    } else return false;
    return true;
}
} // namespace haier
