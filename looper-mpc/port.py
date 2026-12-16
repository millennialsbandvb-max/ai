#!/usr/bin/env python3
"""Changes upstream MPC Looper (sttm/mpc-looper, MIT) for the firmware: upstream keeps Content/ (Sessions, Exports)
next to the plugin on a drive; in the firmware the plugin sits on the read-only rootfs, so its folder is
LOOPER_DATA_DIR (the MPC's internal storage) unless MPC_PLUGIN_FOLDER is set (tests)."""
import sys, pathlib
p = pathlib.Path(sys.argv[1]) / "plugins/MPC Looper Disk/src/MPCLooper.cpp"
s = p.read_text()
old = "root_=mpc::detail::computePluginFolder();"
new = ('{const char* env=std::getenv("MPC_PLUGIN_FOLDER");'
       'root_=(env&&*env)?std::string(env):std::string(LOOPER_DATA_DIR);}')
assert s.count(old) == 1, "port.py: upstream changed (plugin folder line)"
s = s.replace(old, '#ifdef LOOPER_DATA_DIR\n        ' + new + '\n#else\n        ' + old + '\n#endif')
p.write_text(s)
# glibc here marks nice() warn_unused_result; upstream builds with -Werror, so a (void) cast still fails: drop -Werror
m = p.parent.parent / "Makefile"
m.write_text(m.read_text().replace(" -Werror", ""))
print("ported", p)
