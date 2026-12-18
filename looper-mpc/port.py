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
# picklist.h reads it). Any channel, a press = value 64+ after a lower one (a switch sending 127 only works too).
# Second layout (the user, Dec 2026: "a loop cycle button ... the buttons just function for the selected loop ...
# like MPC: record arms, play starts the loop, after a cycle it's in overdub, record turns that off"):
#   CC 106 Cycle   the selected loop 1 > 2 > 3 > 4 > 1 (the page's green heading follows)
#   CC 108 Record  empty loop: arm / disarm (ours: nothing starts); recording (Free length): end the take into
#                  overdub; overdub: off (keeps playing); playing: overdub on; stopped: arm an overdub
#   CC 107 Play    armed empty loop: start recording (Rec Action set to REC > DUB, so a fixed Length goes into
#                  overdub after its cycle); armed stopped / playing loop: play + overdub; recording: end the take
#                  and play; overdub: off; stopped: play
#   CC 109 Stop    CC 110 Undo (also brings back a cleared loop)   CC 111 Redo (only after an Undo)   CC 112 Clear
#   CC 113 All Play / All Stop (any loop playing: stop all; else play all)
# Each sends the same engine command (actions_ bit) as the page's own buttons; quantize / length as set on the page.
#   CC 114 Follow MPC Buttons on / off.
# Follow MPC Buttons (the user's ask, Dec 2026: overdub with the MPC's own transport buttons; MPC's audio recording
# itself can't overdub): a parameter at the end (default On). The add-on copies the panel's messages into a second
# ring (mpc_panel_midi_read, extmidi.c); the codes are the ones the browser remote learned (Learn buttons) in
# /data/mpc-remote/buttons.conf (LOOPER_BUTTONS for tests), re-read every ~12 s. REC and OVERDUB = Record above,
# PLAY and PLAY START = Play, STOP = stop every loop (and disarm). MPC still does its own thing with each button.
# MIDI channel: 0dd Rig's MIDI Ch (it writes it to /dev/shm/other-things-rig-ch; LOOPER_RIG_CH for tests), read
# every ~256 blocks; no file / Omni there = any channel. The user's ask: one channel for the rig and the looper.
top = "enum { Reserved,"
assert s.count(top) == 1, "port.py: upstream changed (enum)"
s = s.replace(top, '''extern "C" int mpc_ext_midi_read(unsigned* pos,unsigned char msg[3]) __attribute__((weak,visibility("default")));
extern "C" int mpc_panel_midi_read(unsigned* pos,unsigned char msg[3]) __attribute__((weak,visibility("default")));
#define LOOPER_FOOT_CC 106
#define LOOPER_FOLLOW (StartRecordFirst+4)
#include <fcntl.h>
#include <cstdio>
#include <cstring>
#include <unistd.h>
''' + top, 1)
addp = '''        for(int n=0;n<4;++n)addParam(mpc::boolParam(("loop"+std::to_string(n+1)+"_start_rec").c_str(),("L"+std::to_string(n+1)+" Start Rec").c_str(),false));
'''
assert s.count(addp) == 1, "port.py: upstream changed (Start Rec params)"
s = s.replace(addp, addp + '''        addParam(mpc::boolParam("follow_mpc","Follow MPC Buttons",true));   // (ours: LOOPER_FOLLOW)
''', 1)
proc = "    void process(mpc::ProcessContext& ctx) override {\n"
assert s.count(proc) == 1, "port.py: upstream changed (process)"
s = s.replace(proc, '''    unsigned footPos_=0xffffffffu;unsigned char footHigh_[16]={};int footCh_=0;unsigned footBlocks_=0;
    void footChannel(){   // 0dd Rig's MIDI Ch (0 = Omni)
        const char* path=std::getenv("LOOPER_RIG_CH");if(!path||!*path)path="/dev/shm/other-things-rig-ch";
        char t[8]={};int fd=::open(path,O_RDONLY|O_CLOEXEC),ch=0;
        if(fd>=0){if(::read(fd,t,sizeof t-1)>0)ch=std::atoi(t);::close(fd);}
        footCh_=ch<0||ch>16?0:ch;
    }
    bool footArm_[4]={},footUndone_[4]={};
    enum { F_EMPTY,F_ARMED,F_REC,F_PLAY,F_STOP,F_DUB };
    void footSend(int n,int what){actions_[n].fetch_or(1u<<what);}
    void footswitches(){
        if(!mpc_ext_midi_read)return;
        if(footBlocks_++%256==0)footChannel();
        for(int n=0;n<4;++n){int st=getInt(ix(n,STATUS));if(st==F_REC||st==F_DUB)footUndone_[n]=false;}
        unsigned char m[3];
        while(mpc_ext_midi_read(&footPos_,m)){
            if((m[0]&0xf0)!=0xb0)continue;
            if(footCh_&&(m[0]&15)!=footCh_-1)continue;
            int k=int(m[1])-LOOPER_FOOT_CC;if(k<0||k>8)continue;
            bool on=m[2]>=64,press=on&&!footHigh_[k];footHigh_[k]=on;
            if(m[2]==127)footHigh_[k]=0;   // (a switch that sends 127 only: every 127 is a press)
            if(!press)continue;
            if(k==8){set(LOOPER_FOLLOW,getBool(LOOPER_FOLLOW)?0.f:1.f);mark(LOOPER_FOLLOW);continue;}
            if(k==1||k==2)k=3-k;   // (CC 107 = Play, 108 = Record: the user's order, Cycle Play Record Stop ...)
            footDo(k);
        }
    }
    // MPC's own buttons (Follow MPC Buttons): codes from the remote's buttons.conf
    struct PanelCode { bool set=false; unsigned char on[3]{},off[3]{}; };
    PanelCode panel_[5];   // rec, overdub, play, playstart, stop
    unsigned panelPos_=0xffffffffu,panelBlocks_=0;
    void panelCodes(){
        const char* path=std::getenv("LOOPER_BUTTONS");if(!path||!*path)path="/data/mpc-remote/buttons.conf";
        static const char* const names[5]={"rec","overdub","play","playstart","stop"};
        PanelCode got[5];
        if(FILE* f=std::fopen(path,"r")){
            char name[32];unsigned v[6];
            while(std::fscanf(f,"%31s %x %x %x %x %x %x",name,&v[0],&v[1],&v[2],&v[3],&v[4],&v[5])==7)
                for(int i=0;i<5;++i)if(!std::strcmp(name,names[i])){got[i].set=true;for(int j=0;j<3;++j){got[i].on[j]=(unsigned char)v[j];got[i].off[j]=(unsigned char)v[3+j];}}
            std::fclose(f);
        }
        for(int i=0;i<5;++i)panel_[i]=got[i];
    }
    static bool panelIs(const PanelCode& c,const unsigned char m[3]){   // a press of that button
        if(!c.set||m[0]!=c.on[0]||m[1]!=c.on[1])return false;
        if(c.off[0]!=c.on[0]||c.off[1]!=c.on[1])return (m[0]&0xf0)!=0x90||m[2]>0;   // (its release is another message)
        return m[2]==c.on[2];
    }
    void panelButtons(){
        if(!mpc_panel_midi_read)return;
        if(panelBlocks_++%4096==0)panelCodes();
        unsigned char m[3];
        while(mpc_panel_midi_read(&panelPos_,m)){
            if(!getBool(LOOPER_FOLLOW))continue;
            if(panelIs(panel_[0],m)||panelIs(panel_[1],m))footDo(1);
            else if(panelIs(panel_[2],m)||panelIs(panel_[3],m))footDo(2);
            else if(panelIs(panel_[4],m)){
                for(auto& a:footArm_)a=false;
                bool any=false;for(int j=0;j<4;++j){int sj=getInt(ix(j,STATUS));any|=sj==F_PLAY||sj==F_DUB||sj==F_REC||sj==F_ARMED;}
                if(any){set(AllStop,1);mark(AllStop);}
            }
        }
    }
    void footDo(int k){
            flushFaderSelection();
            int n=std::clamp(getInt(SelectedLoop),0,3),st=getInt(ix(n,STATUS));
            switch(k){
            case 0:{   // Cycle
                footArm_[n]=false;int next=(n+1)%4;
                bool previous=syncing_;syncing_=true;set(SelectedLoop,float(next));
                setNormalised(SelectedLevel,getNormalised(ix(next,LEVEL)));syncing_=previous;
                mark(SelectedLoop);mark(SelectedLevel);break;}
            case 1:   // Record
                if(st==F_EMPTY)footArm_[n]=!footArm_[n];
                else if(st==F_ARMED){footArm_[n]=false;footSend(n,REC);}   // (cancel a take waiting for the grid)
                else if(st==F_REC){set(RecAction+n,0);mark(RecAction+n);footSend(n,REC);}
                else if(st==F_DUB||st==F_PLAY)footSend(n,DUB);
                else if(st==F_STOP)footArm_[n]=!footArm_[n];
                break;
            case 2:   // Play
                if(footArm_[n]&&st==F_EMPTY){footArm_[n]=false;set(RecAction+n,0);mark(RecAction+n);footSend(n,REC);}
                else if(footArm_[n]&&(st==F_STOP||st==F_PLAY)){footArm_[n]=false;footSend(n,DUB);}
                else if(st==F_REC){set(RecAction+n,1);mark(RecAction+n);footSend(n,REC);}   // (REC > PLAY: ends into play)
                else if(st==F_DUB)footSend(n,DUB);
                else if(st==F_STOP)footSend(n,REC);   // (the page's big button on a stopped loop: play)
                break;
            case 3: footArm_[n]=false;footSend(n,STOP);break;
            case 4: if(!footUndone_[n]){footUndone_[n]=true;footSend(n,UNDO);}break;
            case 5: if(footUndone_[n]){footUndone_[n]=false;footSend(n,UNDO);}break;
            case 6: footArm_[n]=false;footUndone_[n]=false;footSend(n,CLEAR);break;
            case 7:{bool any=false;for(int j=0;j<4;++j){int sj=getInt(ix(j,STATUS));any|=sj==F_PLAY||sj==F_DUB||sj==F_REC;}
                set(any?AllStop:AllPlay,1);mark(any?AllStop:AllPlay);break;}
            }
    }
''' + proc + "        footswitches();\n        panelButtons();\n", 1)
p.write_text(s)
# our Follow MPC Buttons parameter makes 123: upstream's integration test counts them
t = p.parent.parent / "tests/integration_test.cpp"
tt = t.read_text()
assert tt.count("plugin.numParams()==122") == 1, "port.py: upstream changed (integration_test param count)"
t.write_text(tt.replace("plugin.numParams()==122", "plugin.numParams()==123"))
# glibc here marks nice() warn_unused_result; upstream builds with -Werror, so a (void) cast still fails: drop -Werror
m = p.parent.parent / "Makefile"
m.write_text(m.read_text().replace(" -Werror", ""))
print("ported", p)
