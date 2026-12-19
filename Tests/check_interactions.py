"""Verify isolated mesh signals, controls, and the pixel comparison of a saved UE run."""
import csv
import sys
from pathlib import Path


def lines(folder, name, tag):
    text = (folder / name).read_text(encoding="utf-8-sig")
    assert "TIDELITE_PROBE_DONE" in text and "TIDELITE_FAILED" not in text
    for line in text.splitlines():
        if tag+" " in line:
            key, *pairs = line.split(tag+" ", 1)[1].split()
            yield key, dict(pair.split("=", 1) for pair in pairs)


def check(folder):
    for on, filename in ((True,"fixedOn.log"), (False,"fixedOff.log")):
        rows = dict(lines(folder, filename, "TIDELITE_PROBE"))
        assert set(rows) == {"overview","boat","dolphin","crate","swimmer"}
        for kind in ("boat","dolphin","crate","swimmer"):
            r = rows[kind]
            assert int(r["frames"]) > 0 and r["wrong"] == "0"
            if on:
                assert 0 < int(r["signal"]) <= int(r["frames"])
                assert float(r["crest_cm"]) > 0 > float(r["trough_cm"])
            else:
                assert all(float(r[key]) == 0 for key in ("signal","crest_cm","trough_cm","foam"))
        events = list(lines(folder, filename, "TIDELITE_CONTACT"))
        if not on:
            assert not events
            continue
        assert rows["boat"]["left"] == rows["boat"]["right"] == "1"
        dolphin = [r for kind,r in events if kind=="dolphin"]
        assert [r["action"] for r in dolphin[:2]] == ["exit","entry"]
        assert float(dolphin[0]["trough_cm"]) < -.1 and float(dolphin[1]["crest_cm"]) > .1
        swimmer = [r for kind,r in events if kind=="swimmer"]
        assert len(swimmer) >= 2 and all(r["signal"]=="1" for _,r in events)
        assert all(a["hand"]!=b["hand"] for a,b in zip(swimmer,swimmer[1:]))
        assert int(swimmer[-1]["alternations"]) == len(swimmer)-1
    with (folder / "pixels.csv").open(encoding="utf-8-sig") as stream:
        pairs = list(csv.DictReader(stream))
    assert len(pairs) == 7
    for p in pairs:
        assert 0 < int(p["Changed"]) < int(p["Total"]) and int(p["Identical"])>0
        for prefix in ("Tide","Still"):
            assert (folder / "Frames" / (prefix+"_"+p["Pair"]+".png")).is_file()
    print("PASS mesh, muted controls, bilateral wake, dolphin exit/entry, alternating strokes and 7 image pairs")


if __name__ == "__main__":
    check(Path(sys.argv[1]) if len(sys.argv)>1 else Path("Docs/UE59"))
