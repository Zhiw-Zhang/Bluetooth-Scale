"""Run the V1.4 NGspice acceptance decks and write compact CSV results."""
import argparse
import csv
from pathlib import Path
from shutil import copyfile
from subprocess import run
from tempfile import TemporaryDirectory
from zipfile import ZipFile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
ANALOG_DECKS = (
    ("equivalent", "scale_equivalent.cir", 47, "2u"),
    ("ti47_2us", "scale_ti_transient.cir", 47, "2u"),
    ("ti47_0.2us", "scale_ti_transient.cir", 47, "0.2u"),
    ("ti100_2us", "scale_ti_transient.cir", 100, "2u"),
    ("ti100_0.2us", "scale_ti_transient.cir", 100, "0.2u"),
)
CASES = (("smoke", "smoke.cir", 0, ""), *ANALOG_DECKS, ("power", "power_buzzer.cir", 0, "2u"))


def local_path(value):
    path = Path(value).resolve()
    if not path.is_relative_to(ROOT):
        raise argparse.ArgumentTypeError("请把文件和仿真工具放在当前项目内")
    return path


def read_model(path):
    if path.suffix.lower() == ".zip":
        with ZipFile(path) as archive:
            files = [n for n in archive.namelist() if Path(n).name.lower() == "ina333.lib"]
            return archive.read(files[0])
    return path.read_bytes()


def read_table(path):
    with path.open() as stream:
        header = stream.readline().split()
        rows = [tuple(map(float, line.split())) for line in stream if line.strip()]
    return header, rows


def write_csv(path, header, rows):
    with path.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(header)
        writer.writerows(rows)


def samples(rows, stride):
    # Retain min/max ADC samples in each block rather than averaging away ripple.
    for i in range(0, len(rows), stride):
        block = rows[i : i + stride]
        chosen = {block[0], block[-1], min(block, key=lambda b: b[4]), max(block, key=lambda b: b[4])}
        yield from sorted(chosen)


def run_case(case, executable, model, work, results):
    name, filename, resistance, step = case
    folder = work / name
    folder.mkdir()
    content = (HERE / filename).read_text(encoding="utf-8")
    if filename == "scale_ti_transient.cir":
        (folder / "INA333.lib").write_bytes(model)
        for reference in ("adc_p", "adc_n"):
            content = content.replace(f"{reference} 47", f"{reference} {resistance}")
        content = content.replace("tran 2u 20m 0 2u", f"tran {step} 20m 0 {step}")
    for startup in (".spiceinit", "spice.rc"):
        copyfile(HERE / "spice.rc", folder / startup)
    (folder / "deck.cir").write_text(content, encoding="ascii")
    run([str(executable), "-b", "-o", "run.log", "deck.cir"], check=True, cwd=folder, timeout=300)
    log = (folder / "run.log").read_text(encoding="utf-8", errors="replace").replace("\r\n", "\n")
    if name == "smoke":
        header, rows = read_table(folder / "smoke.dat")
        if len(rows) != 1 or abs(rows[0][-1] - 2.5) > 1e-6:
            raise RuntimeError("引擎自检中点电压应为 2.5 V")
        return []
    if name == "power":
        header, rows = read_table(folder / "power.dat")
        if rows[-1][0] < 0.01499:
            raise RuntimeError("供电瞬态输出没有到达 15 ms")
        checkpoints = {
            "adapter_idle": 0.0008,
            "adapter_led_buzzer_tare_on": 0.002,
            "adapter_tare_released": 0.0048,
            "jp2_open_adapter_only": 0.007,
            "jp2_open_adapter_and_usb": 0.011,
            "jp2_open_usb_only": 0.0118,
            "battery_jp2_installed": 0.0148,
        }
        measured = []
        by_name = {}
        columns = [*(field.lower() for field in header), "buzzer_current_A"]
        for case_name, time in checkpoints.items():
            row = min(rows, key=lambda values: abs(values[0] - time))
            buzzer_current = (row[1] - row[5]) / 250
            measured.append((case_name, time, *row, buzzer_current))
            by_name[case_name] = dict(zip(columns, (*row, buzzer_current)))

        idle = by_name["adapter_idle"]
        active = by_name["adapter_led_buzzer_tare_on"]
        released = by_name["adapter_tare_released"]
        adapter_only = by_name["jp2_open_adapter_only"]
        adapter_and_usb = by_name["jp2_open_adapter_and_usb"]
        usb = by_name["jp2_open_usb_only"]
        battery = by_name["battery_jp2_installed"]
        if not (4.9 < idle["v(esp5)"] < 5.1 and 3.2 < idle["v(a3v3)"] < 3.4 and idle["v(tare)"] > 3.2):
            raise RuntimeError("J1 供电或去皮键未按下时的高电平检测未通过")
        if not (0.018 < active["buzzer_current_A"] < 0.020 and 0.0005 < active["i(vledsense)"] < 0.002
                and active["v(tare)"] < 0.1):
            raise RuntimeError("蜂鸣器、LED 或去皮键导通工况未通过")
        if not (abs(released["buzzer_current_A"]) < 1e-5 and abs(released["i(vledsense)"]) < 1e-5
                and released["v(tare)"] > 2.5):
            raise RuntimeError("蜂鸣器、LED 关断或去皮键释放工况未通过")
        if not (adapter_only["v(sys5)"] > 4.9 and abs(adapter_only["v(esp5)"]) < 0.001
                and 4.9 < adapter_and_usb["v(sys5)"] < 5.05 and adapter_and_usb["v(esp5)"] > 5.1
                and abs(usb["v(sys5)"]) < 0.001 and usb["v(esp5)"] > 5.0):
            raise RuntimeError("JP2 开路时 USB 对 5V_SYS 的隔离测试失败")
        if not (4.9 < battery["v(esp5)"] < 5.1 and battery["i(vb)"] < -0.04
                and abs(battery["i(va)"]) < 1e-6 and abs(battery["i(vusb)"]) < 1e-6):
            raise RuntimeError("JP1 切到 J2 后的供电与未选电源隔离测试失败")
        power_header = ["case", "test_time_s", *header, "buzzer_current_A"]
        write_csv(results / "power-buzzer.csv", power_header, measured)
        return []
    header, rows = read_table(folder / "tran.dat")
    if rows[-1][0] < 0.01999:
        raise RuntimeError(f"{name} 瞬态输出没有到达 20 ms")
    if name in ("equivalent", "ti47_0.2us", "ti100_0.2us"):
        write_csv(results / (name + "_waveform.csv"), header, samples(rows, max(10, len(rows)//600)))
    metrics = []
    for window, first, last in (
        ("no_load", 0.0032, 0.0048),
        ("full_load", 0.010, 0.0118),
        ("unloaded", 0.018, 0.0198),
    ):
        a = [r for r in rows if first <= r[0] <= last]
        bmin, bmax = min(r[2] for r in a), max(r[2] for r in a)
        pmin, pmax = min(r[3] for r in a), max(r[3] for r in a)
        dmin, dmax = min(r[4] for r in a), max(r[4] for r in a)
        metrics.append((name, resistance, step, window, first, last, bmin, bmax, pmin, pmax,
                        pmax-pmin, dmin, dmax, dmax-dmin))
    if name == "equivalent":
        dc_header, dc = read_table(folder / "dc.dat")
        zero_to_full = [r for r in dc if -1e-6 <= r[1] <= 10.000001]
        assert len(zero_to_full) == 2001
        assert all(b[4] > a[4] for a, b in zip(zero_to_full, zero_to_full[1:]))
        write_csv(results / "dc-sweep.csv", dc_header, zero_to_full)
    if "aborted" in log.lower():
        raise RuntimeError(f"{name} 仿真中止")
    return metrics


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ngspice", required=True, type=local_path)
    parser.add_argument("--ina333", required=True, type=local_path)
    args = parser.parse_args()
    results = HERE / "results"
    results.mkdir(exist_ok=True)
    results_rows = []
    with TemporaryDirectory(prefix=".run-", dir=HERE) as temporary:
        model = read_model(args.ina333)
        for case in CASES:
            results_rows.extend(run_case(case, args.ngspice, model, Path(temporary), results))
    write_csv(results / "transient-checks.csv",
              ("model", "R4_R5_Ohm", "max_step", "window", "start_s", "end_s", "bridge_min_V",
               "bridge_max_V", "TP5_min_V", "TP5_max_V", "TP5_pp_V", "ADC_diff_min_V",
               "ADC_diff_max_V", "ADC_diff_pp_V"), results_rows)


if __name__ == "__main__":
    main()
