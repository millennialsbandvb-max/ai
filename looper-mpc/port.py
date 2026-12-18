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
# Footswitches (ours, Dec 2026, the user's ask: an 8-button page on their MIDI foot controller for loops 1 and 2).
# MPC gives effects no MIDI, so CCs come from the firmware's add-on ring (mpc_ext_midi_read, mpc-buttons.so, as
# picklist.h reads it). Any channel, a press = value 64+ after a lower one (a switch sending 127 only works too):
#   CC 106 L1 Rec/Play  107 L1 Overdub  108 L1 Stop  109 L1 Clear
#   CC 110 L2 Rec/Play  111 L2 Overdub  112 L2 Stop  113 L2 Clear      (extras: 114 L1 Undo, 115 L2 Undo)
# Each press does what the loop's own button on the page does (the same actions_ bit).
# MIDI channel: 0dd Rig's MIDI Ch (it writes it to /dev/shm/other-things-rig-ch; LOOPER_RIG_CH for tests), read
# every ~256 blocks; no file / Omni there = any channel. The user's ask: one channel for the rig and the looper.
top = "enum { Reserved,"
assert s.count(top) == 1, "port.py: upstream changed (enum)"
s = s.replace(top, '''extern "C" int mpc_ext_midi_read(unsigned* pos,unsigned char msg[3]) __attribute__((weak,visibility("default")));
#define LOOPER_FOOT_CC 106
#include <fcntl.h>
#include <unistd.h>
''' + top, 1)
proc = "    void process(mpc::ProcessContext& ctx) override {\n"
assert s.count(proc) == 1, "port.py: upstream changed (process)"
s = s.replace(proc, '''    unsigned footPos_=0xffffffffu;unsigned char footHigh_[16]={};int footCh_=0;unsigned footBlocks_=0;
    void footChannel(){   // 0dd Rig's MIDI Ch (0 = Omni)
        const char* path=std::getenv("LOOPER_RIG_CH");if(!path||!*path)path="/dev/shm/other-things-rig-ch";
        char t[8]={};int fd=::open(path,O_RDONLY|O_CLOEXEC),ch=0;
        if(fd>=0){if(::read(fd,t,sizeof t-1)>0)ch=std::atoi(t);::close(fd);}
        footCh_=ch<0||ch>16?0:ch;
    }
    void footswitches(){
        if(!mpc_ext_midi_read)return;
        if(footBlocks_++%256==0)footChannel();
        unsigned char m[3];
        while(mpc_ext_midi_read(&footPos_,m)){
            if((m[0]&0xf0)!=0xb0)continue;
            if(footCh_&&(m[0]&15)!=footCh_-1)continue;
            int k=int(m[1])-LOOPER_FOOT_CC;if(k<0||k>9)continue;
            bool on=m[2]>=64,press=on&&!footHigh_[k];footHigh_[k]=on;
            if(m[2]==127)footHigh_[k]=0;   // (a switch that sends 127 only: every 127 is a press)
            if(!press)continue;
            static const int act[8]={REC,DUB,STOP,CLEAR,REC,DUB,STOP,CLEAR};
            int loop=k<8?k/4:k-8,what=k<8?act[k]:UNDO;
            actions_[loop].fetch_or(1u<<what);
        }
    }
''' + proc + "        footswitches();\n", 1)
p.write_text(s)
# glibc here marks nice() warn_unused_result; upstream builds with -Werror, so a (void) cast still fails: drop -Werror
m = p.parent.parent / "Makefile"
m.write_text(m.read_text().replace(" -Werror", ""))
print("ported", p)
