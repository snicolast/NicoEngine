"""The made-up game of program.py on the Model 2 board kit: recompiled by
tools/model2 (board_check) and run by MAME's i960 interpreter on the same
board (i960_reference), with the same players' inputs, it must end with the
same registers and the same bytes in every RAM, on both boards.

Usage: python compare.py BOARD_CHECK I960_REFERENCE FOLDER [STEPS]
"""
import os
import re
import subprocess
import sys

try:
    import resource

    def windows_stack():                                                     # the megabyte a program has there, here too
        resource.setrlimit(resource.RLIMIT_STACK, (1 << 20, resource.getrlimit(resource.RLIMIT_STACK)[1]))
except ImportError:
    windows_stack = None

INPUTS = ["--guns", "100", "600", "30", "430", "--press", "2", "3", "start1", "--press", "4", "3", "trigger2",
          "--aim", "2", "0.25", "0.75", "--aim2", "5", "1.5", "0.5"]


def run(program, folder, board, dump, steps, *more):
    path = os.path.join(folder, dump)
    if os.path.exists(path):
        os.remove(path)
    r = subprocess.run([program, "--image", os.path.join(folder, "program.bin"), "--board", board, "--steps", str(steps),
                        "--dump", path, *INPUTS, *more], capture_output=True, text=True, preexec_fn=windows_stack)
    if r.returncode or not os.path.exists(path):
        raise SystemExit("FAIL %s (%d)\n%s%s" % (" ".join(r.args), r.returncode, r.stdout[-2000:], r.stderr[-2000:]))
    with open(path, "rb") as f:
        return r.stdout, f.read()


def main():
    if len(sys.argv) < 4:
        raise SystemExit(__doc__)
    check, reference, folder = sys.argv[1:4]
    steps = int(sys.argv[4]) if len(sys.argv) > 4 else 2000000
    failures, states = 0, []

    def expect(ok, what):
        nonlocal failures
        print(("ok   " if ok else "FAIL ") + what)
        failures += not ok
    for board in ("2a", "original"):
        said, state = run(check, folder, board, "recompiled.bin", steps)
        _, wanted = run(reference, folder, board, "reference.bin", steps)
        first = next((i for i in range(min(len(state), len(wanted))) if state[i] != wanted[i]), None)
        expect(state == wanted, f"{board}: the recompiled program and the interpreter end the same"
               + ("" if first is None else f" (first difference at byte {first:#x})"))
        expect(run(check, folder, board, "recompiled.bin", steps, "--interpret-tgp")[1] == wanted,
               f"{board}: and with its geometry program interpreted")
        print(said)

        def number(pattern):
            found = re.search(pattern, said)
            return int(found.group(1)) if found else 0
        expect(number(r"(\d+) frames,") >= 8 and number(r"3D lists sent in (\d+)") >= 8, f"{board}: its frames go by")
        expect("recompiled program in use" in said and number(r"in use, (\d+) runs") > 100 and " unimpl 0," in said
               and ", 0 handed back" in said, f"{board}: the geometry program is the one translated")
        expect(number(r"uart: (\d+) bytes") > 50, f"{board}: sound bytes, one behind another by its interrupt")
        states.append(state)
    expect(states[0] != states[1], "each board gives the inputs its own way")
    said, _ = run(check, folder, "2a", "recompiled.bin", steps, "--wav", os.path.join(folder, "sound.wav"))
    expect(re.search(r"68000 recompiled .*, 0 instructions handed to the interpreter", said) is not None
           and int(re.search(r"peak level (\d+)", said).group(1)) > 1000, "2a: with its sound board, which sounds")
    said, _ = run(check, folder, "2a", "recompiled.bin", steps, "--scene", "--pictures", folder, "5", "0")
    picture = os.path.join(folder, "frame_000005.bmp")
    expect("0 objects and 0 lists differ" in said and os.path.getsize(picture) == 54 + 496 * 384 * 3,
           "2a: its display lists read as the board does, and a picture")
    for name in ("recompiled.bin", "reference.bin", "sound.wav", "frame_000005.bmp"):
        os.remove(os.path.join(folder, name))
    if failures:
        raise SystemExit(f"{failures} failed")
    print("all passed")


if __name__ == "__main__":
    main()
