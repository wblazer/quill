"""Run from repo root after make build/helix-driver; requires stock hx and tmux."""
import os
import re
import subprocess
import tempfile
import time
from pathlib import Path

driver = Path("build/helix-driver").resolve()
default = "abc\ndef\nghi\n"
repeat = "aa bb aa bb aa\n"
wrapped = "ab " * 120 + "\ndef\nghi\n"
cases = [(default, k) for k in (
    "d.", "iZ<Esc>d.", "2Xd", "<End>d", "<Del>", "jGd", "l0d",
    "l<Backspace>d", "vlms(d", "dvuld", "iZ<Left>Q<Esc>u",
    "2oZ<Esc>", "2OZ<Esc>", "xC,d", 'yl""p', "2Gd", "l<Home>d",
    "iZ<Left>Q<Esc>.", "vlms(ld", "l<Ctrl+X>", "vld.",
)] + [(repeat, k) for k in (
    "%saa<Return>2),d", "/aa<Return>vnd", "%saa<Return>,nd",
    '/aa<Return>"/P', "%saa<Return><Space>y,<Space>P",
    "%saa<Return><Space>Y,<Space>P",
)] + [(default, k) for k in ("<Ctrl+A>d", "<Ctrl+X>", "vl<Ctrl+X>", "v<Ctrl+A>d",
                           "C<Space>y<Space>P", "C<Space>Y<Space>P")] + [
    ("abcd\nx\n1234\n", "2lCd"), ("Aa aa AA\n", "%saa<Return>d"),
    ("abc\ndef", "xyjp"), (wrapped, "gjd"), (wrapped, "jghd"),
    (wrapped, "gjgkd"), (wrapped, "gjkghd"), (default, "vl>ld"),
    (repeat, "/aa<Return>vNd"), (repeat, "%saa<Return>2(,d"),
]


def compare(text, keys):
    tokens = [a or b for a, b in re.findall(r"<([^>]+)>|(.)", keys)]
    with tempfile.TemporaryDirectory() as home:
        path = Path(home, "fixture.md")
        path.write_text(text)
        actual = subprocess.check_output([driver, path, " ".join(tokens)]).decode()
        env = dict(os.environ, HOME=home, XDG_CONFIG_HOME=home, XDG_CACHE_HOME=home,
                   XDG_DATA_HOME=home, XDG_STATE_HOME=home)

        def tmux(*args):
            return subprocess.check_output(["tmux", "-S", home + "/sock", *args],
                                           cwd=home, env=env).decode()

        config = Path(home, "config.toml")
        config.write_text('[editor]\nclipboard-provider = "tmux"\n[editor.soft-wrap]\nenable = true\n')
        tmux("-f", "/dev/null", "new-session", "-d", "hx", "-c", str(config), "fixture.md")
        try:
            for _ in range(100):
                if "NOR" in tmux("capture-pane", "-p"):
                    break
                time.sleep(.02)
            else:
                raise RuntimeError("hx did not start")
            names = {"Del": "DC", "Backspace": "BSpace", "Return": "Enter", "Esc": "Escape"}
            for t in tokens:
                tmux("send-keys", "--", names.get(t, t.replace("Ctrl+", "C-")))
                if t == "Esc":
                    time.sleep(.08)
            tmux("send-keys", "Escape")
            time.sleep(.08)
            tmux("send-keys", ":", "wq!", "Enter")
            for _ in range(100):
                if subprocess.run(["tmux", "-S", home + "/sock", "has-session"],
                                  stderr=subprocess.DEVNULL).returncode:
                    break
                time.sleep(.02)
            else:
                raise RuntimeError(tmux("capture-pane", "-p"))
        except Exception:
            tmux("kill-server")
            raise
        expected = path.read_text()
        if expected != actual:
            print(keys, "hx:", repr(expected), "Quill:", repr(actual), flush=True)
        return expected == actual


if __name__ == "__main__":
    passed = sum(compare(*case) for case in cases)
    print(f"{passed}/{len(cases)} matched")
    raise SystemExit(passed != len(cases))
