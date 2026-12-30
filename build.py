#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Makes the firmware from your own copy of the stock Analog-Heat OS 1.22 (MKI).
Needs https://github.com/mischa85/elektron-firmware-tool and m68k-linux-gnu-gcc."""
import argparse,subprocess,sys,hashlib,os,tempfile
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--tool',required=True,help='the built elektron-firmware-tool')
p.add_argument('--stock',required=True,help='Analog-Heat_OS1.22.syx from Elektron')
p.add_argument('--out',required=True,help='the .syx to write')
p.add_argument('--meter',action='store_true',help='show the audio load in AUDIO ROUTING, in place of the USB TO MAIN label')
a=p.parse_args()
tool,stock,out=map(os.path.abspath,(a.tool,a.stock,a.out));meter=a.meter;here=os.path.dirname(os.path.abspath(__file__))
B=0x40000400;END=0x40072FB4
# the factory test console, its helpers and its messages
ROOM={'.all':(0x40071ED8,END),'.ui1':(0x40071D18,0x40071EC6),'.ui2':(0x40071968,0x40071AEE),'.spare':(0x400EC910,0x400ECAC8),'.ui5':(0x40051A8C,0x40051BD6),'.ui6':(0x40051E30,0x40051F16),'.exp':(0x40071B44,0x40071C52),'.ui4':(0x4006B0A4,0x4006B928)}
if not hashlib.sha256(open(stock,'rb').read()).hexdigest().__eq__('4473055689e5982df49406a76e818c06dcf82d3831cfb86c587b97b88f33e109'): sys.exit('not the stock Analog-Heat OS 1.22')
run=lambda *a,**k:subprocess.run(a,check=True,capture_output=True,text=True,**k).stdout
with tempfile.TemporaryDirectory() as t:
    run(sys.executable,here+'/tables.py',cwd=here)
    run('m68k-linux-gnu-gcc','-mcpu=54415','-Os','-ffreestanding','-fno-pic','-fno-common','-fomit-frame-pointer','-ffixed-a3','-fno-tree-loop-distribute-patterns','-Wall',*['-DMETER']*meter,'-nostdlib','-Wl,--build-id=none','-T',here+'/vinyl.ld',here+'/vinyl.c','-o',t+'/v.elf')
    sym={l.split()[2]:int(l.split()[0],16) for l in run('m68k-linux-gnu-nm',t+'/v.elf').splitlines()}
    run(tool,'-i',stock,'-o',t+'/s')
    m=bytearray(open(t+'/s/section_3_MAIN_OS.bin','rb').read())
    def put(at,old,new):
        assert m[at-B:at-B+len(old)]==old and len(old)==len(new),hex(at); m[at-B:at-B+len(new)]=new
    w=lambda a:a.to_bytes(4,'big');j=lambda a:b'\x4e\xb9'+w(a)
    used=[]
    for name,(at,end) in ROOM.items():
        run('m68k-linux-gnu-objcopy','-O','binary','-j',name,'--set-section-flags',name+'=alloc,load,contents',t+'/v.elf',t+'/v.bin')
        code=open(t+'/v.bin','rb').read();used.append(f'{name} {len(code)}/{end-at}')
        assert len(code)<=end-at,used
        m[at-B:at-B+len(code)]=code
    put(END,bytes.fromhex('48780400'),bytes.fromhex('4e754e71'))  # the console is never started
    put(0x40070032,j(0x40046AA8),j(sym['begin']))
    put(0x40070372,j(0x4007118A),j(sym['before']))
    put(0x4007051C,j(0x400711C6),j(sym['after']))
    if meter: put(0x40070A5E,bytes.fromhex('40c046fc2700'),j(sym['tail']))
    put(0x400701CA,bytes.fromhex('202b0018660e'),b'\x4e\xf9'+w(sym['pick']))  # reads ANALOG IN/OUT
    put(0x4005CCCC,j(0x400A82BA),j(sym['add']))                   # after LFO PAGE 2/2
    put(0x40057C06,j(0x40069CFE),j(sym['fetch']))                 # a preset is read,
    put(0x40057D0C,j(0x4006995C),j(sym['store']))                 # written,
    put(0x4005BC9A,j(0x4005757C),j(sym['plain']))                 # made new
    put(0x4006B928,bytes.fromhex('70052f0a'),bytes.fromhex('4e754e75'))  # the factory test's own audio interrupt is gone
    put(0x400BB7CC,w(0x4004897E),w(sym['control']))               # MIDI handler for control changes
    open(t+'/m','wb').write(m);run(tool,'-i',stock,'-c','3',t+'/m','-o',out);run(tool,'-i',out,'-o',t+'/n')
    for f in os.listdir(t+'/s'):
        a,b=(open(f'{t}/{d}/{f}','rb').read() for d in 'sn')
        assert (b==bytes(m)) if 'MAIN' in f else a==b,f
    print(*used,' file',os.path.getsize(out),'stock',os.path.getsize(stock),hashlib.sha256(open(out,'rb').read()).hexdigest()[:16])
