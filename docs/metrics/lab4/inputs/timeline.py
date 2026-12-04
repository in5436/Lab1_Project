import csv
import json
from pathlib import Path


HERE = Path(__file__).resolve().parent
s3 = []
functional = []


def command(events, ms, text):
    events.append((ms, "COMMAND", 0, text + "\r\n"))


def pulse(events, when, kind, width):
    events.extend(((when, kind, 1, None), (when + width, kind, 0, None)))


command(s3, 1000, "build")
command(s3, 2000, "stats reset")
command(s3, 3000, "uart reset")
pulse(s3, 4200, "DOOR", 34)
for cycle in range(34):
    begin = 6000 + 5500 * cycle
    command(s3, begin, "load 4096")
    pulse(s3, begin + 80 + (cycle * 31) % 190, "DOOR", 730)
    if cycle % 3 == 0:
        pulse(s3, begin + 115, "TEMP", 560)
    if cycle % 3 == 1:
        pulse(s3, begin + 165, "SHOCK", 560)
    if cycle % 7 == 2:
        pulse(s3, begin + 1200, "DOOR", 350)
    if cycle % 5 == 2:
        command(s3, begin + 2500, "status")
    if cycle % 9 == 2:
        command(s3, begin + 2900, "probe")
for when, line in ((191000, "stats"), (192000, "mem"), (193000, "uart stats"),
                   (194000, "tasks"), (195500, "maint"), (198500, "status"),
                   (201000, "active"), (202500, "clear"), (204000, "status")):
    command(s3, when, line)
for kind in ("DOOR", "TEMP", "SHOCK"):
    pulse(s3, 197000, kind, 600)

pulse(functional, 4800, "DOOR", 34)
for begin, kind, width in ((5500, "DOOR", 750), (5600, "TEMP", 600), (5800, "SHOCK", 600),
                           (8200, "DOOR", 600), (8800, "TEMP", 600),
                           (11200, "DOOR", 650), (11400, "SHOCK", 650)):
    pulse(functional, begin, kind, width)
for kind in ("DOOR", "TEMP", "SHOCK"):
    pulse(functional, 19000, kind, 700)

scenarios = {
    "s3": [event for event in s3 if event[1] != "COMMAND"],
    "functional": functional,
    "fault_runtime": [(10000, "FAULT", 1, None), (22000, "FAULT", 0, None)],
    "fault_startup": [(10000, "FAULT", 0, None)],
}

with (HERE / "timeline.h").open("w") as header:
    for name, events in scenarios.items():
        header.write(f"static const event_t {name}[] = {{\n")
        for ms, kind, value, _ in sorted(events):
            header.write(f"    {{ {ms}U, {kind}, {value}U }},\n")
        header.write("};\n\n")

with (HERE / "stimuli.csv").open("w", newline="") as table:
    writer = csv.writer(table)
    writer.writerow(("scenario", "sim_ms", "event", "value", "uart_command"))
    for name, events in scenarios.items():
        writer.writerows((name, ms, kind, value, (message or "").strip())
                         for ms, kind, value, message in sorted(events))

with (HERE / "commands.csv").open("w", newline="") as table:
    writer = csv.writer(table)
    writer.writerow(("sim_ms", "command"))
    writer.writerows((ms, message.strip()) for ms, kind, _, message in sorted(s3)
                     if kind == "COMMAND")
