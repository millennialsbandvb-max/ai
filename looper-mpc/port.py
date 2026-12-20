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
# Follow MPC (param "Follow MPC Buttons", the page's MPC BUTTONS): the MPC's transport (ctx.transport.recording, no
# add-on needed): recording starts = the first take from the next bar (REC > DUB: it goes on overdubbing) or overdub;
# recording stops = overdub off / the take ends into play, then the loop is exported ("bounced") as a WAV into
# Content/Exports (the user: "overdub a single audio track using regular transport buttons ... bounce it down").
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
#include <glob.h>
#include <unistd.h>
#include "drive_ok.h"   // (tools/: not the MIDI Captain's CIRCUITPY drive)
#include "direct_midi.h"   // (tools/: the controllers read directly when the add-on isn't in MPC)
#define LOOPER_FOOT_CC 106
#define LOOPER_FOLLOW (StartRecordFirst+4)
#define LOOPER_LAYOUT (StartRecordFirst+5)
#define LOOPER_STATE (StartRecordFirst+6)
#define LOOPER_POS (StartRecordFirst+7)
#define LOOPER_SEG (StartRecordFirst+8)
#define LOOPER_COUNTIN (StartRecordFirst+8+128)
#include <fcntl.h>
#include <cstdio>
#include <cstring>
#include <unistd.h>
''' + top, 1)
addp = '''        for(int n=0;n<4;++n)addParam(mpc::boolParam(("loop"+std::to_string(n+1)+"_start_rec").c_str(),("L"+std::to_string(n+1)+" Start Rec").c_str(),false));
'''
assert s.count(addp) == 1, "port.py: upstream changed (Start Rec params)"
s = s.replace(addp, addp + '''        addParam(mpc::boolParam("follow_mpc","Follow MPC Buttons",true));   // (ours: LOOPER_FOLLOW)
        {   // (ours: the one-loop page's ring: layout (unused), state, beat, then 128 pieces' frames)
            auto ro=[](mpc::Param p){p.automatable=false;return p;};
            addParam(ro(mpc::intParam("ring_layout","Ring Layout",0,3,2)));
            addParam(ro(mpc::choiceParam("ring_state","Looper",{"EMPTY","ARMED","REC","PLAY","STOP","DUB"},0)));
            addParam(ro(mpc::intParam("ring_pos","Position",0,127,0)));
            for(int k=0;k<128;++k)addParam(ro(mpc::intParam(("ring_seg"+std::to_string(k+1)).c_str(),("Seg "+std::to_string(k+1)).c_str(),0,25,0)));
            addParam(mpc::choiceParam("count_in","Count In",{"MPC","On","Off"},0));   // (ours: LOOPER_COUNTIN, after the ring)
        }
''', 1)
fv = "    bool formatValue(int index,float value,std::string& out) override {\n"
assert s.count(fv) == 1, "port.py: upstream changed (formatValue)"
s = s.replace(fv, fv + "        if(index==LOOPER_POS){out=posText_;return true;}\n", 1)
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
    std::string posText_="4 BARS";
    bool hostRec_=false,bouncePending_=false;
    // count-in (the user: "doesn't account for count in": MPC's REC + PLAY with its count-in made the looper record
    // the count-in bar): a recording start waits. MPC's position during the count-in is unknown, so: if it reports a
    // negative position, or one that stands still, the take starts as it passes 0 / starts moving; if it moves
    // forward from the start, Count In (our param, default on) skips one bar. The take then starts with no grid
    // wait (quantOff_: Quantize Off for that block), so it lands on the bar the MPC records from.
    // Count In = MPC (default): the MPC's own Count-In setting (Off / Record / Record + Play, saved as metronomeCountIn
    // in MPC.settings; read by the worker thread every second; -1 = not found, then count-in is assumed on)
    std::atomic<int> mpcCountIn_{-1};unsigned cntPoll_=0;
    void mpcCountInPoll(){
        if(cntPoll_++%20)return;
        const char* env=std::getenv("LOOPER_MPC_SETTINGS");
        std::string path=env?env:"";
        if(!env){glob_t g{};if(::glob("/media/az01-internal/Settings/*/MPC.settings",0,nullptr,&g)==0&&g.gl_pathc)path=g.gl_pathv[0];globfree(&g);}
        int v=-1;
        if(FILE* f=path.empty()?nullptr:std::fopen(path.c_str(),"rb")){
            std::string all;char b[8192];size_t n;while((n=std::fread(b,1,sizeof b,f))>0&&all.size()<(8u<<20))all.append(b,n);std::fclose(f);
            size_t at=all.find("metronomeCountIn");
            if(at!=std::string::npos){std::string w=all.substr(at+16,80);
                for(size_t i=0;i<w.size();++i){char c=w[i];
                    if(c>='0'&&c<='9'){v=c=='0'?0:1;break;}
                    if(!w.compare(i,3,"Off")||!w.compare(i,3,"off")){v=0;break;}
                    if(!w.compare(i,3,"Rec")||!w.compare(i,3,"rec")){v=1;break;}
                    if(!w.compare(i,4,"true")){v=1;break;}
                    if(!w.compare(i,5,"false")){v=0;break;}}}
        }
        mpcCountIn_.store(v);
    }
    bool countInOn(){const int m=getInt(LOOPER_COUNTIN);if(m==1)return true;if(m==2)return false;const int v=mpcCountIn_.load();return v!=0;}
    // transport log (what the MPC reports around a recording, for count-in questions): the audio thread fills a ring,
    // the worker appends it to <first writable drive>/mpc-looper-transport.txt (else internal storage), up to 400 KB
    struct TLog{double ppq,barStart,bpm;unsigned block;char kind,play,rec,st;};
    std::array<TLog,4096> tlogs_{};std::atomic<unsigned> tlogHead_{0};unsigned tlogTail_=0,tlogBlock_=0;int tlogLeft_=0;bool tlogFire_=false;
    void tlog(const mpc::Transport& t,char k){
        if(tlogFire_){tlogFire_=false;if(k!='F')tlog(t,'F');}
        const unsigned h=tlogHead_.load(std::memory_order_relaxed);
        tlogs_[h%tlogs_.size()]={t.ppqValid?t.ppqPos:-9999.,t.barStartPpq,t.bpm,tlogBlock_,k,char(t.playing?'P':'-'),char(t.recording?'R':'-'),char('0'+std::clamp(getInt(ix(0,STATUS)),0,9))};
        tlogHead_.store(h+1,std::memory_order_release);}
    void tlogFlush(){
        const unsigned h=tlogHead_.load(std::memory_order_acquire);if(h==tlogTail_)return;
        if(h-tlogTail_>tlogs_.size())tlogTail_=h-unsigned(tlogs_.size());
        std::string path;if(const char* e=std::getenv("LOOPER_LOG"))path=e;
        else{glob_t g{};if(::glob("/media/*",GLOB_ONLYDIR,nullptr,&g)==0)for(size_t i=0;i<g.gl_pathc&&path.empty();++i){
                std::string d=g.gl_pathv[i];if(d.find("az01-internal")==std::string::npos&&drive_ok(d.c_str()))path=d+"/mpc-looper-transport.txt";}
            globfree(&g);if(path.empty())path=root_+"/mpc-looper-transport.txt";}
        {std::error_code ec;if(std::filesystem::file_size(path,ec)>400000&&!ec){tlogTail_=h;return;}}
        if(FILE* f=std::fopen(path.c_str(),"a")){
            for(;tlogTail_!=h;++tlogTail_){const TLog& e=tlogs_[tlogTail_%tlogs_.size()];
                std::fprintf(f,"%c block %u ppq %.4f barStart %.3f bpm %.2f %c%c looper %c%s\\n",e.kind,e.block,e.ppq,e.barStart,e.bpm,e.play,e.rec,e.st,
                    e.kind=='R'?"  <- MPC recording on":e.kind=='r'?"  <- MPC recording off":e.kind=='F'?"  <- looper starts its take/overdub":e.kind=='J'?"  <- position jumped back":"");}
            std::fclose(f);}else tlogTail_=h;
    }
    int cntAct_=0;bool cntNeg_=false,cntFrozen_=false,quantOff_=false,quantBack_=false;double cntAt_=0,cntLast_=0;int cntBlocks_=0;
    void cntFire(int st){tlogFire_=true;const int a=cntAct_;cntAct_=0;quantOff_=true;
        if(a==1&&(st==F_EMPTY||st==F_ARMED)){set(RecAction,0);mark(RecAction);footSend(0,REC);}
        else if(a==2&&(st==F_PLAY||st==F_STOP))footSend(0,DUB);
        footArm_[0]=false;}
    void followRecording(const mpc::Transport& t){   // the MPC's own REC / OVERDUB / PLAY / STOP, from its transport
#ifndef LOOPER_ONE
        (void)t;return;
#endif
        if(!getBool(LOOPER_FOLLOW)||!t.valid)return;
        const bool rec=t.recording&&t.playing;
        const int st=getInt(ix(0,STATUS));
        const double bar=double(std::clamp(t.timeSigNumerator,1,32))*4/std::clamp(t.timeSigDenominator,1,32);
        if(rec!=hostRec_){tlogLeft_=1400;tlog(t,rec?'R':'r');}   // ~16 s of the transport after each edge, for the log
        else if(tlogLeft_>0&&--tlogLeft_%4==0)tlog(t,cntAct_?'w':'.');
        if(rec&&!hostRec_){   // the MPC started recording: first take (then overdub on), or overdub, after a count-in
            footArm_[0]=false;cntAct_=0;
            if(st==F_EMPTY){cntAct_=1;footArm_[0]=true;}
            else if(st==F_PLAY||st==F_STOP)cntAct_=2;
            cntNeg_=t.ppqValid&&t.ppqPos<-1e-6;cntFrozen_=false;cntAt_=cntLast_=t.ppqPos;cntBlocks_=0;
            if(cntAct_&&!t.ppqValid)cntFire(st);   // (no position: start now)
        }else if(rec&&cntAct_){   // waiting out the count-in
            const double q=t.ppqPos;++cntBlocks_;
            if(q<-1e-6)cntNeg_=true;
            if(std::fabs(q-cntLast_)<1e-9)cntFrozen_=true;
            const bool moving=q>cntLast_+1e-9;
            if(q<cntLast_-1e-3&&!cntNeg_){tlog(t,'J');cntFire(st);}   // the position jumped back: the count-in ran
            //   forward from the start and recording begins at the start again (fw311w was a bar late on the device)
            else if(cntNeg_){if(q>=-1e-6)cntFire(st);}   // count-in before 0: start as it passes 0
            else if(cntFrozen_){if(moving)cntFire(st);}   // count-in while the position stood still
            else if(!countInOn()){if(moving)cntFire(st);}   // no count-in: start now
            else if(q>=cntAt_+bar-1e-6)cntFire(st);   // count-in in the position: one bar after the start
            if(cntBlocks_>20000)cntFire(st);   // (never wait forever)
            cntLast_=q;
        }else if(!rec&&hostRec_&&cntAct_){   // stopped during the count-in: nothing was recorded
            cntAct_=0;footArm_[0]=false;
        }else if(!rec&&hostRec_){   // it stopped recording: overdub off, keep playing, then bounce to a WAV
            if(st==F_REC){set(RecAction,1);mark(RecAction);footSend(0,REC);bouncePending_=true;}
            else if(st==F_DUB){footSend(0,DUB);bouncePending_=true;}
            else if(st==F_ARMED)footSend(0,REC);
        }
        hostRec_=rec;
        if(bouncePending_&&!rec&&(st==F_PLAY||st==F_STOP)){   // once the overdub is on disk (else the export refuses)
            auto* eng=active_.load();
            if(eng&&!eng->editInProgress.load(std::memory_order_acquire)){bouncePending_=false;footSend(0,EXPORT);}
        }
    }
    void rings(){   // one looper, always synced: loop 1 only, Sync on, bar grid, a set length; the ring = its beats
#ifdef LOOPER_ONE   // (the firmware's build and our test; upstream's own tests run four free loops)
        if(getInt(SelectedLoop)!=0){set(SelectedLoop,0);mark(SelectedLoop);}
        if(!getBool(SlotSyncFirst)){set(SlotSyncFirst,1);mark(SlotSyncFirst);}
        if(quantOff_){quantOff_=false;quantBack_=true;set(SlotQuantFirst,0);mark(SlotQuantFirst);}   // (a take after a count-in)
        else if(getInt(SlotQuantFirst)!=2){quantBack_=false;set(SlotQuantFirst,2);mark(SlotQuantFirst);}
        if(getInt(ix(0,LENGTH))==0){set(ix(0,LENGTH),3);mark(ix(0,LENGTH));}   // (no Free: 4 bars)
#endif
        static const int group[13]={0,1,2,3,4,5,5,4,4,4,0,0,0};   // EMPTY ARMED REC PLAY STOP DUB FINISH BUSY .. errors
        int st=getInt(ix(0,STATUS));if(footArm_[0]&&(st==0||st==4))st=1;
        const int g=group[std::clamp(st,0,12)];
        // RC-600 style: the circle is the whole loop, one segment per quarter note (128 pieces grouped: 1 bar = 32
        // pieces a beat .. 32 bars = 1), each bar its own colour (4 colours in turn); beats passed lit, the rest
        // dim, the current beat flashing for the first half of each beat. Piece frame: 0/1 dark, else
        // 2 + (colour*3 + level)*2 + end (level 0 dim, 1 lit, 2 flash; end = the piece ends a beat: gap).
        const int bars=1<<(std::clamp(getInt(ix(0,LENGTH)),1,6)-1),beats=bars*4,pp=128/beats;
        const bool moving=g==2||g==3||g==5;
        const float at=moving?std::clamp(getNormalised(ix(0,PROGRESS)),0.f,0.99999f)*float(beats):0.f;
        const int beat=int(at);const bool flash=at-float(beat)<0.5f;
        for(int k=0;k<128;++k){
            const int sg=k/pp,end=k%pp==pp-1,col=(sg/4)%4;
            int lvl=-1;   // dark
            if(g==1||g==4)lvl=0;
            else if(moving)lvl=sg<beat?1:sg==beat?(flash?2:1):0;
            telemetry(LOOPER_SEG+k,float(lvl<0?end:2+(col*3+lvl)*2+end));
        }
        telemetry(LOOPER_LAYOUT,0.f);
        telemetry(LOOPER_STATE,float(g));
        telemetry(LOOPER_POS,float(std::min(beat,127)));
        char t[32];
        if(moving)std::snprintf(t,sizeof t,"%d.%d  /  %d BAR%s",beat/4+1,beat%4+1,bars,bars>1?"S":"");
        else std::snprintf(t,sizeof t,"%d BAR%s",bars,bars>1?"S":"");
        posText_=t;
    }
    enum { F_EMPTY,F_ARMED,F_REC,F_PLAY,F_STOP,F_DUB };
    void footSend(int n,int what){actions_[n].fetch_or(1u<<what);}
    void footswitches(){
        auto rd=mpc_ext_midi_read?mpc_ext_midi_read:dm_read;
        if(footBlocks_++%256==0)footChannel();
        for(int n=0;n<4;++n){int st=getInt(ix(n,STATUS));if(st==F_REC||st==F_DUB)footUndone_[n]=false;}
        unsigned char m[3];
        while(rd(&footPos_,m)){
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
#ifdef LOOPER_ONE   // the one looper follows the MPC's transport (followRecording, with its count-in) instead: acting on
            continue;   // the REC / PLAY presses too started it before the count-in (fw311y, once the add-on loaded again)
#endif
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
            int n=0,st=getInt(ix(n,STATUS));   // (one looper)
            switch(k){
            case 0:break;   // Cycle: one looper now
            case 100:{   // (the old Cycle, unused)
                footArm_[n]=false;int next=(n+1)%2;   // (two loops: the user's 2-loop page)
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
''' + proc + "        ++tlogBlock_;\n        footswitches();\n        panelButtons();\n        followRecording(ctx.transport);\n        rings();\n", 1)
# upstream tells the host about parameter changes only for the first 4 x 32 = 128 parameters; our ring's pieces are
# 126..253, so most of them never repainted on the MPC (the ring "moved the wrong way", fw311t): 8 banks = 256
nt = "std::array<std::atomic<unsigned>,4> notify_{};"
assert s.count(nt) == 1, "port.py: upstream changed (notify_ banks)"
s = s.replace(nt, "std::array<std::atomic<unsigned>,8> notify_{};")
nw = "            lastNotifiedBlock=block;\n"   # the worker's loop (every 50 ms): MPC's Count-In setting
assert s.count(nw) == 1, "port.py: upstream changed (worker loop)"
s = s.replace(nw, nw + "            mpcCountInPoll();\n            tlogFlush();\n")
p.write_text(s)
# the 2-loop LOOPS tab with round track displays (page/two_loop_main.py) in place of upstream's four columns; the
# other tabs show loops 1-2 only (the engine keeps four; the footswitch Cycle wraps at 2)
ms = p.parent.parent / "tools/make_skin.py"
m = ms.read_text()
a = m.index("main,d=panel('')"); b = m.index("main.save(S/'main.png');mainchildren=children") + len("main.save(S/'main.png');mainchildren=children")
m = m[:a] + (pathlib.Path(__file__).resolve().parent / "page/one_loop_main.py").read_text() + m[b:]
old_q = "[f'{20+b*315} 85 295 450' for b in range(4)] if n==0"
assert m.count(old_q) == 1, "port.py: upstream changed (LOOPS Q-Link bounds)"
m = m.replace(old_q, "['20 76 1240 465'] if n==0")
c = m.index("settings,d=panel(")
tail = m[c:].replace("for n in range(4):", "for n in range(1):").replace("'4 INDEPENDENT LOOPS'", "'ONE LOOPER'")
m = m[:c] + tail
# upstream's preview pictures draw its four columns: ours draws the 2-loop tab (build/UI-preview.png)
a = m.index("# Offline visual preview"); b = m.index("print('Generated physical-material four-loop UI:',S)")
m = m[:a] + '''preview=main.copy()
for k in range(128):   # a 4-bar loop playing at bar 2 beat 3 (beat 6 of 16, flashing: 8 pieces a beat)
 sg=k//8;lvl=1 if sg<6 else 2 if sg==6 else 0;f=2+((sg//4)%4*3+lvl)*2+(k%8==7)
 strip=Image.open(S/f'seg_{k}.png');_,(bx,by,bw,bh)=seg_box[k]
 fr=strip.crop((0,f*bh,bw,(f+1)*bh));preview.paste(fr,(RX+bx,RY+by),fr)
pd=ImageDraw.Draw(preview);text(pd,(RX+RING/2,RY+160),'PLAY',44,GREEN,'mm');text(pd,(RX+RING/2,RY+220),'2.3  /  4 BARS',24,MUTED,'mm')
for fname,px,py in [('oldub_off.png',X,222),('mtstop_off.png',X+320,217),('olundo_off.png',X,330),('olclear_off.png',X+270,330),('olwarp_off.png',X,420),('mpcbuttons_on.png',X+155,420),('cnt_0_on.png',X+385,420),('cnt_1_off.png',X+480,420),('cnt_2_off.png',X+575,420),('save_off.png',1015,11)]+[(f'oln_{c}_{"on" if c==2 else "off"}.png',X+c*110,132) for c in range(6)]:
 im=assets[fname];preview.paste(im,(px,py),im if im.mode=='RGBA' else None)
preview.paste(fader.crop((0,60*150,60,61*150)),(1170,222))
text(pd,(390,16),'120.0',25);text(pd,(850,19),'READY',19)
(ROOT/'build').mkdir(exist_ok=True);preview.save(ROOT/'build/UI-preview.png')
''' + m[b:]
ms.write_text(m)
# tools/direct_midi.h next to the source (both our build and upstream's Makefile find it there)
import shutil
shutil.copy(pathlib.Path(__file__).resolve().parent.parent / "tools/direct_midi.h", p.parent / "direct_midi.h")
shutil.copy(pathlib.Path(__file__).resolve().parent.parent / "tools/drive_ok.h", p.parent / "drive_ok.h")
# our Follow MPC Buttons + 131 ring parameters + Count In make 255: upstream's integration test counts them
t = p.parent.parent / "tests/integration_test.cpp"
tt = t.read_text()
assert tt.count("plugin.numParams()==122") == 1, "port.py: upstream changed (integration_test param count)"
t.write_text(tt.replace("plugin.numParams()==122", "plugin.numParams()==255"))
# glibc here marks nice() warn_unused_result; upstream builds with -Werror, so a (void) cast still fails: drop -Werror
m = p.parent.parent / "Makefile"
m.write_text(m.read_text().replace(" -Werror", ""))
print("ported", p)
