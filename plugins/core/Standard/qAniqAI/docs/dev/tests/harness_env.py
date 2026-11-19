"""How the test tools start a harness copy: never with anything of the installed program (C:\\CloudCompare). 18 Nov 2026:
the tools put the installed program's folder on the PATH and read its file plugins, and a harness started from that
folder loaded its Qt (the folder a program starts in is searched for DLLs before the PATH) - which locked its files while
a new version was installed.

harness_command(dir, tool, args) -> (command, environment); start it with cwd=dir. With a run.cmd beside the harness (a
self-contained copy: its libraries, laszip3.dll and the file plugins in io\\ beside it), through that; else the harness
itself with a PATH of its folder, Qt and Windows only and the file plugins of its own io\\ folder - refused when there is
none, or when Qt's platform plugins are missing (without them Qt put a message box on the screen of whoever is at the PC)."""
import os
import sys

QT = r"C:\Qt\6.11.2\msvc2022_64"


def harness_command(hdir, tool, args):
    env = dict(os.environ)
    env.setdefault("LCM_HARNESS_REQUEST_FILE", os.path.join(os.environ.get("TEMP", "."), "LCM %s requests" % tool, "request.*.json"))
    os.makedirs(os.path.dirname(env["LCM_HARNESS_REQUEST_FILE"]), exist_ok=True)
    run_cmd = os.path.join(hdir, "run.cmd")
    if os.path.isfile(run_cmd):
        # (with either slash: "C:/CloudCompare/CloudCompare" passed - the release check of 19 Nov 2026)
        if "cloudcompare\\cloudcompare" in open(run_cmd, encoding="utf-8", errors="replace").read().lower().replace("/", "\\"):
            sys.exit("refused: %s starts the harness with the installed program's files" % run_cmd)
        return ["cmd", "/c", run_cmd] + list(args), env
    io = os.path.join(hdir, "io")
    if not os.path.isdir(io):
        sys.exit("refused: no run.cmd and no io folder (the file plugins) beside the harness in " + hdir)
    root = os.environ.get("SystemRoot", r"C:\Windows")
    env["PATH"] = ";".join([hdir, os.path.join(QT, "bin"), os.path.join(root, "System32"), root])
    env["QT_PLUGIN_PATH"] = os.path.join(QT, "plugins")
    env["QT_QPA_PLATFORM"] = "offscreen"
    env["QT_QPA_FONTDIR"] = os.path.join(root, "Fonts")
    if not os.path.isfile(os.path.join(env["QT_PLUGIN_PATH"], "platforms", "qoffscreen.dll")):
        sys.exit("refused: Qt's platform plugins are not in " + env["QT_PLUGIN_PATH"])
    return [os.path.join(hdir, "QANIQAI_HARNESS.exe"), "--dll", os.path.join(hdir, "QANIQAI_PLUGIN.dll"), "--io", io] + list(args), env
