"""Minimal libretro frontend: run a core with a scripted pad from power-on.
usage: libretro_run.py <core.so> <rom> <save.srm|-> <input> <outdir> <frames> <png-every|0>
Writes outdir/stats.txt: frame, mean brightness, then the work RAM bytes
named in WATCH (hex offsets, WATCH=000B,12FB)."""
import ctypes as C, sys, os
from PIL import Image
core, rom, srm, script, outdir, nframes, every = sys.argv[1:8]
nframes=int(nframes); every=int(every)
lib=C.CDLL(core)
fmt=[0]
ENV=C.CFUNCTYPE(C.c_bool,C.c_uint,C.c_void_p)
VID=C.CFUNCTYPE(None,C.c_void_p,C.c_uint,C.c_uint,C.c_size_t)
AS=C.CFUNCTYPE(None,C.c_int16,C.c_int16)
ASB=C.CFUNCTYPE(C.c_size_t,C.c_void_p,C.c_size_t)
IP=C.CFUNCTYPE(None)
IS=C.CFUNCTYPE(C.c_int16,C.c_uint,C.c_uint,C.c_uint,C.c_uint)
def env(cmd,data):
    if cmd==10:
        fmt[0]=C.cast(data,C.POINTER(C.c_int))[0]; return True
    if cmd==52 or cmd==(52|0x10000):
        return False
    if cmd in (9,31): 
        C.cast(data,C.POINTER(C.c_char_p))[0]=b'/tmp'; return True
    return False
last=[None]
def vid(data,w,h,pitch):
    if data: last[0]=(C.string_at(data,pitch*h),w,h,pitch)
held=set(); NAMES='B Y SELECT START UP DOWN LEFT RIGHT A X L R'.split()
calls={}
def inst(port,dev,idx,id_):
    calls[(port,dev,idx,id_)]=calls.get((port,dev,idx,id_),0)+1
    if port!=0 or (dev&0xff)!=1: return 0
    if id_==256: return sum(1<<i for i,n in enumerate(NAMES) if n in held)
    return 1 if id_<12 and NAMES[id_] in held else 0
cbs=[ENV(env),VID(vid),AS(lambda l,r:None),ASB(lambda d,n:n),IP(lambda:None),IS(inst)]
lib.retro_set_environment(cbs[0]); lib.retro_set_video_refresh(cbs[1]); lib.retro_set_audio_sample(cbs[2])
lib.retro_set_audio_sample_batch(cbs[3]); lib.retro_set_input_poll(cbs[4]); lib.retro_set_input_state(cbs[5])
lib.retro_init()
ENVQ=None
class GI(C.Structure): _fields_=[('path',C.c_char_p),('data',C.c_void_p),('size',C.c_size_t),('meta',C.c_char_p)]
romb=open(rom,'rb').read(); buf=C.create_string_buffer(romb,len(romb))
gi=GI(rom.encode(),C.cast(buf,C.c_void_p),len(romb),None)
assert lib.retro_load_game(C.byref(gi))
lib.retro_get_memory_data.restype=C.c_void_p; lib.retro_get_memory_size.restype=C.c_size_t
if srm!='-':
    s=open(srm,'rb').read(); p=lib.retro_get_memory_data(0); n=lib.retro_get_memory_size(0)
    C.memmove(p,s,min(n,len(s)))
lib.retro_set_controller_port_device(0,1)
DUMPS={int(x) for x in os.environ.get('DUMPS','').split(',') if x}
WATCH=[int(x,16) for x in os.environ.get('WATCH','').split(',') if x]
ev={}
for line in open(script):
    f,b=line.split(); ev[int(f)]=b
os.makedirs(outdir,exist_ok=True)
stats=open(f'{outdir}/stats.txt','w')
def save(i):
    d,w,h,pitch=last[0]
    if fmt[0]==1 or (fmt[0]!=2 and pitch>=w*4):
        im=Image.frombuffer('RGBX',(w,h),d,'raw','BGRX',pitch,1).convert('RGB')
    elif fmt[0]==2:
        im=Image.frombuffer('RGB',(w,h),d,'raw','BGR;16',pitch,1)
    else:
        im=Image.frombuffer('RGB',(w,h),d,'raw','BGR;15',pitch,1)
    im.save(f'{outdir}/f{i:06d}.png')
for i in range(nframes):
    if i in ev:
        held.clear()
        if ev[i]!='-': held.update(ev[i].split('+'))
    lib.retro_run()
    if i==nframes-1 and last[0]: print('FMT',fmt[0],last[0][1:])
    if last[0]:
        d,w,h,pitch=last[0]
        import array
        # mean of a subsampled row set, 16-bit RGB565 (fmt 2) or XRGB8888
        if fmt[0]==1:
            b=d[::97]; lum=sum(b)/len(b)
        else:
            a=array.array('H',d[:pitch*h]); sm=a[::53]
            lum=sum(((v>>11)&31)+((v>>5)&63)/2+(v&31) for v in sm)/len(sm)
        p=lib.retro_get_memory_data(2)
        stats.write(f"{i} {lum:.2f} {' '.join('%02X' % C.string_at(p+w,1)[0] for w in WATCH)}\n")
    if every and i%every==0 and last[0]: save(i)
    if i in DUMPS:
        p=lib.retro_get_memory_data(2); n=lib.retro_get_memory_size(2)
        open(f'{outdir}/wram{i}.bin','wb').write(C.string_at(p,n))

print(sorted(calls.items())[:20])
