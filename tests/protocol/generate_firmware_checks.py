import sys
from pathlib import Path


def array_literal(encoded):
    values = ", ".join(f"0x{value:02x}" for value in bytes.fromhex(encoded))
    return f"std::array<uint8_t, {len(encoded) // 2}>{{{{{values}}}}}"


def build_checks(vectors):
    uuid_constants = {
        "service": "kServiceUuid",
        "weight": "kWeightUuid",
        "calibration-command": "kCalibrationCommandUuid",
        "calibration-result": "kCalibrationResultUuid",
        "telemetry": "kTelemetryUuid",
        "diagnostics": "kDiagnosticsUuid",
    }
    for row in vectors:
        if not row or row.startswith("#"):
            continue
        kind, name, encoded, *fields = row.split()
        if kind == "uuid":
            yield f'static_assert(std::string_view({uuid_constants[name]}) == "{encoded}", "{name} UUID");'
        elif kind == "weight":
            status, source, sequence, grams = fields
            call = (f"encodeWeight(static_cast<WeightStatus>({status}), static_cast<SampleSource>({source}), "
                    f"{sequence}, {0 if grams == '-' else grams})")
            yield f'static_assert({array_literal(encoded)} == {call}, "{name}");'
        elif kind == "result":
            operation, status, zero, saved, request, revision = fields
            call = (f"encodeCalibrationResult({{static_cast<CalibrationOperation>({operation}), "
                    f"static_cast<CalibrationStatus>({status}), {zero}, {saved}, {request}, {revision}}})")
            yield f'static_assert({array_literal(encoded)} == {call}, "{name}");'
        elif kind == "telemetry":
            batt_pct, batt_mv, range_mode, step_g, flags, cal_pts = fields
            flags_int = int(flags)
            tared = "true" if (flags_int & 1) else "false"
            low_batt = "true" if (flags_int & 2) else "false"
            usb_pwr = "true" if (flags_int & 4) else "false"
            stable = "true" if (flags_int & 8) else "false"
            call = (f"encodeTelemetry({{{batt_pct}, {batt_mv}, static_cast<RangeMode>({range_mode}), "
                    f"{step_g}, {tared}, {low_batt}, {usb_pwr}, {stable}, {cal_pts}}})")
            yield f'static_assert({array_literal(encoded)} == {call}, "{name}");'
        elif kind == "diagnostics":
            flags, noise_pp, raw_code, zero_track_mg, recipe_state = fields
            flags_int = int(flags)
            zt_enabled = "true" if (flags_int & 1) else "false"
            raw_valid = "true" if (flags_int & 2) else "false"
            call = (f"encodeDiagnostics({{{zt_enabled}, {raw_valid}, {noise_pp}, {raw_code}, "
                    f"{zero_track_mg}, static_cast<RecipeAlertState>({recipe_state})}})")
            yield f'static_assert({array_literal(encoded)} == {call}, "{name}");'
        elif kind in {"command", "reject-command"}:
            yield "static_assert([] {"
            yield f"  constexpr auto bytes = {array_literal(encoded)};"
            yield "  CalibrationCommand command{};"
            if kind == "command":
                operation, request, grams = fields
                yield "  return decodeCalibrationCommand(bytes.data(), bytes.size(), command)"
                yield f"      && command.operation == static_cast<CalibrationOperation>({operation})"
                yield f"      && command.requestId == {request} && command.referenceGrams == {grams};"
            else:
                yield "  return !decodeCalibrationCommand(bytes.data(), bytes.size(), command);"
            yield f'}}(), "{name}");'
        elif kind not in {"reject-weight", "reject-result", "reject-telemetry", "reject-diagnostics"}:
            raise ValueError(f"Unknown vector kind: {kind}")


if __name__ == "__main__":
    fixture = Path(__file__).with_name("v1-vectors.txt").read_text(encoding="utf-8")
    checks = list(build_checks(fixture.splitlines()))
    header = '#include "ScaleProtocol.h"\n#include <string_view>\n\nusing namespace scale;\n\n'
    Path(sys.argv[1]).write_text(header + "\n".join(checks) + "\n", encoding="utf-8")
    print(f"Generated {sum(line.startswith('static_assert') for line in checks)} firmware protocol checks.")
