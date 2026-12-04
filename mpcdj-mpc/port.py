#!/usr/bin/env python3
"""Port MPC DJ (github.com/bigdoodah/mpc-dj v1.1.0, GPL-2.0-only; MPC-DJ-1.1.0-source.zip at the repo root) to the
user's MPC Live II (Gen1, 32-bit ARM, our Hakai 3.10.0 firmware). Applied to the unpacked source by build.sh; each
edit must match exactly once, so an upstream change fails here instead of silently building something else.

    port.py <unpacked source dir>

Changes (ours, under the same GPL-2.0-only):
 1. Where it keeps things: upstream keeps samples, banks, takes, exports and DJ-controller maps in "samples" next to
    its .so (the plugin folder on a drive). In our firmware the .so lives in the read-only system area
    (/usr/lib/nam-mpc/plugins), so with VS_DATA_DIR (build.sh: /data/other-things/mpc-dj) those go to
    VS_DATA_DIR/samples (made on first use) and raw-touch.conf is read from VS_DATA_DIR (its defaults = upstream's file).
 3. 32-bit ARM: the MIDI event list offset (VstEvents) follows the pointer size instead of upstream's fixed 16.
 2. Decoding: upstream runs its bundled 64-bit FFmpeg for compressed files. That build can't run here and a 32-bit one
    doesn't fit in the firmware, so with VS_MPG123 MP3 goes through the MPC's own /usr/bin/mpg123 (same pipe of
    44.1 kHz stereo float32, same 45 s cap); WAV keeps the built-in reader; other formats aren't listed.
"""
import sys

root = sys.argv[1]


def edit(rel, old, new, count=1):
    p = "%s/%s" % (root, rel)
    s = open(p).read()
    if s.count(old) != count:
        sys.exit("port.py: %s: expected %d match(es), found %d: %r" % (rel, count, s.count(old), old[:70]))
    open(p, "w").write(s.replace(old, new))


# 1. the data folder
edit("native/vst2_arm64_bridge.c", "    s->deck=s->api->create(sampledir[0]?sampledir:NULL);", r'''#ifdef VS_DATA_DIR
    {   /* (Gen1 port) the plugin's folder is read-only system space: samples, banks, takes, exports and controller maps
         * go to VS_DATA_DIR/samples, raw-touch.conf is read from VS_DATA_DIR */
        char made[4096];
        snprintf(made,sizeof made,"%s",VS_DATA_DIR);
        for(char*q=made+1;*q;q++)if(*q=='/'){*q=0;mkdir(made,0755);*q='/';}
        mkdir(made,0755);
        snprintf(sampledir,sizeof sampledir,"%s/samples",VS_DATA_DIR);
        mkdir(sampledir,0755);
        snprintf(s->raw.config,sizeof s->raw.config,"%s/raw-touch.conf",VS_DATA_DIR);
        for(int i=0;i<DJ_PROFILES;i++){
            int n=snprintf(s->dj_path[i],sizeof s->dj_path[i],"%s/.mpc-dj-controller-%d.conf",sampledir,i+1);
            if(n<0||(size_t)n>=sizeof s->dj_path[i])s->dj_path[i][0]=0;
            dj_init(&s->dj[i]);
            dj_load(&s->dj[i],s->dj_path[i]);
        }
    }
#endif
    s->deck=s->api->create(sampledir[0]?sampledir:NULL);''')
edit("native/vst2_arm64_bridge.c", "#include <dlfcn.h>\n", "#include <dlfcn.h>\n#include <sys/stat.h>\n")

# 2. MP3 through the MPC's mpg123
edit("native/decode_ffmpeg.h", "static int vs_load_with_ffmpeg(sample_t *s,const char *path){\n    char executable[4096];\n    if (!vs_ffmpeg_executable(executable, sizeof executable)) return -1;",
     r'''static int vs_load_with_ffmpeg(sample_t *s,const char *path){
    char executable[4096];
    int mpg123=0;
#ifdef VS_MPG123
    {   /* (Gen1 port) no bundled FFmpeg: MP3 through the MPC's own mpg123, the same raw 44.1 kHz stereo float32 */
        const char*dot=strrchr(path,'.');
        if(!dot||strcasecmp(dot,".mp3")||access(VS_MPG123,X_OK)!=0)return -1;
        snprintf(executable,sizeof executable,"%s",VS_MPG123);
        mpg123=1;
    }
#else
    if (!vs_ffmpeg_executable(executable, sizeof executable)) return -1;
#endif''')
edit("native/decode_ffmpeg.h", "    pid_t child=-1;\n    int spawned=posix_spawn(&child,executable,&acts,NULL,argv,environ);",
     r'''    /* mpg123: -s raw to stdout, -e f32 float32, -r 44100 resampled, --stereo, -n 1800 frames (~47 s, the cap
     * below stops it at 45 s like FFmpeg's -t 45) */
    char *const argv_mpg123[]={executable,(char*)"-q",(char*)"-s",(char*)"-e",(char*)"f32",(char*)"-r",(char*)"44100",
                               (char*)"--stereo",(char*)"-n",(char*)"1800",(char*)path,NULL};
    pid_t child=-1;
    int spawned=posix_spawn(&child,executable,&acts,NULL,mpg123?argv_mpg123:argv,environ);''')
edit("native/browser.c", '''#ifdef VS_ENABLE_FFMPEG
    const char *const ext[]={".wav",".wave",".mp3",".flac",".m4a",".aac",".aif",".aiff",".ogg",".opus",".wma",".mp4",".caf"};''',
     '''#if defined(VS_MPG123)
    const char *const ext[]={".wav",".wave",".mp3"};   /* (Gen1 port: WAV built in, MP3 through mpg123) */
#elif defined(VS_ENABLE_FFMPEG)
    const char *const ext[]={".wav",".wave",".mp3",".flac",".m4a",".aac",".aif",".aiff",".ogg",".opus",".wma",".mp4",".caf"};''')
# 3. 32-bit: VstEvents is {int32 numEvents; intptr_t reserved; VstEvent *events[]}, so the list starts at byte 8 on
#    32-bit ARM (16 on 64-bit, which upstream hard-codes): read at 16 every MIDI event crashed the plugin (found by
#    upstream's test_vst2_state under qemu)
edit("native/vst2_arm64_bridge.c", "(const unsigned char*const*)(evs+16);", "(const unsigned char*const*)(evs+2*sizeof(void*));")
edit("native/decode_ffmpeg.h", "static int vs_ffmpeg_executable(", "static __attribute__((unused)) int vs_ffmpeg_executable(")
print("port.py: MPC DJ ported (data folder, mpg123)")
